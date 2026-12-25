#pragma once
// HarmonyBrain: which note each harmony voice sings.
//
//   Beat / MIDI Chord   lead on a chord tone   -> the chord tone in the voice's direction
//                                                 nearest the interval's natural size
//                       lead on a passing note -> scale steps in the song's key
//   Key                                        -> scale steps in the key (a lead outside
//                                                 the scale is snapped onto it first)
//   MIDI Notes                                 -> voice k sings the k-th held note (lowest first)
//   Fixed                                      -> lead + the voice's own Shift (parallel)
//
// Octave intervals are always exact octaves. Two voices never sing the same note:
// a duplicate moves one more chord (or scale) step in its own direction.
// Pure functions of their inputs: deterministic, allocation-free, testable.

#include "Theory.h"

#include <array>
#include <algorithm>
#include <cmath>
#include <cstdlib>

namespace siren
{
inline constexpr int kNumHarmonies = 4;

struct HarmonyContext
{
    Follow follow = Follow::Beat;
    int chord = 0;          // chord id in use (Beat: heard or mapped; MIDI Chord: from held notes)
    Mask chordPcs = 0;      // pitch classes of that chord (MIDI Chord may hold any set)
    int key = -1;           // detected key (root + 12 * minor), informational
    Mask keyPcs = 0;        // the scale in use: passing notes, and every note in Key mode
                            // (manual key + scale, or the detected key; 0 = none known yet)
    std::array<int, 16> held {};   // held MIDI notes, ascending
    int heldCount = 0;
};

struct VoiceRequest
{
    bool active = false;
    int interval = Iv3Up;   // kIntervals index
    int shift = 0;          // Fixed mode, semitones
};

class HarmonyBrain
{
public:
    /** Fills `out` with each voice's target note (-1 = this voice is silent). */
    static void choose (int leadNote, const HarmonyContext& ctx, const std::array<VoiceRequest, kNumHarmonies>& voices,
                        std::array<int, kNumHarmonies>& out) noexcept
    {
        std::array<int, kNumHarmonies + 1> used {};
        int usedCount = 0;
        used[(size_t) usedCount++] = leadNote;

        for (int v = 0; v < kNumHarmonies; ++v)
        {
            const auto& req = voices[(size_t) v];
            out[(size_t) v] = -1;
            if (! req.active) continue;

            if (ctx.follow == Follow::Fixed) { out[(size_t) v] = clampNote (leadNote + req.shift); continue; }
            if (ctx.follow == Follow::MidiNotes)
            {
                if (v < ctx.heldCount) out[(size_t) v] = ctx.held[(size_t) v];
                continue;
            }

            const auto& iv = kIntervals[(size_t) std::clamp (req.interval, 0, kNumIntervals - 1)];
            int note = pickNote (leadNote, iv, ctx);
            // No unisons inside the stack: step further out in the same direction.
            for (int tries = 0; tries < 3 && contains (used, usedCount, note); ++tries)
                note = stepFurther (note, iv.steps > 0 ? 1 : -1, leadNote, ctx);
            note = clampNote (note);
            out[(size_t) v] = note;
            if (usedCount < (int) used.size()) used[(size_t) usedCount++] = note;
        }
    }

    /** 1.2.0 Undertone: the note under the stack, `octaves` (1 or 2) below the lead. Beat and
        MIDI Chord sing the chord's root; Key the key's tonic; MIDI Notes the lowest held note
        `octaves` down; Fixed (or nothing known yet) the lead itself, `octaves` down. The root
        is placed nearest that octave, leaning down (never more than two semitones above it). */
    static int undertone (int leadNote, const HarmonyContext& ctx, int octaves) noexcept
    {
        octaves = std::clamp (octaves, 1, 2);
        const int base = leadNote - 12 * octaves;
        if (ctx.follow == Follow::MidiNotes)
            return ctx.heldCount > 0 ? clampNote (ctx.held[0] - 12 * octaves) : -1;
        int root = -1;
        if ((ctx.follow == Follow::Beat || ctx.follow == Follow::MidiChord) && ctx.chord > 0) root = chordRoot (ctx.chord);
        else if (ctx.follow != Follow::Fixed && ctx.key >= 0) root = ctx.key % 12;
        if (root < 0) return clampNote (base);
        int d = ((root - base) % 12 + 12) % 12;   // 0..11 above the base
        if (d > 2) d -= 12;                       // lean down: -9..+2
        return clampNote (base + d);
    }

    /** The scale Siren assumes under a chord when the key is unknown. */
    static Mask impliedScale (int chord) noexcept
    {
        if (chord <= 0) return 0;
        const int root = chordRoot (chord), type = chordType (chord);
        switch (type)
        {
            case 1: case 4: return scaleMask (root, 3);   // minor, m7: Dorian (the hip-hop minor)
            case 7:         return scaleMask (root, 1);   // dim: minor
            case 2:         return scaleMask (root, 4);   // dominant 7: Mixolydian
            default:        return scaleMask (root, 0);   // major, maj7, sus, power: major
        }
    }

    /** Walks `steps` notes of `scale` from `from` (snapped onto the scale first). */
    static int scaleStep (int from, int steps, Mask scale) noexcept
    {
        if (scale == 0 || popcount12 (scale) < 3) scale = kScales[0].mask;   // never walk an empty set
        int n = snapToSet (from, scale);
        const int dir = steps > 0 ? 1 : -1;
        for (int k = 0; k < std::abs (steps); ++k)
        {
            do n += dir; while (! hasPc (scale, n));
        }
        return n;
    }

    /** Snaps a note onto a pitch-class set (nearest; ties go down). */
    static int snapToSet (int note, Mask set) noexcept
    {
        if (set == 0 || hasPc (set, note)) return note;
        for (int d = 1; d <= 6; ++d)
        {
            if (hasPc (set, note - d)) return note - d;
            if (hasPc (set, note + d)) return note + d;
        }
        return note;
    }

private:
    static int clampNote (int n) noexcept { return std::clamp (n, 12, 115); }

    static bool contains (const std::array<int, kNumHarmonies + 1>& used, int count, int n) noexcept
    {
        for (int i = 0; i < count; ++i) if (used[(size_t) i] == n) return true;
        return false;
    }

    static Mask passingScale (const HarmonyContext& ctx) noexcept
    {
        if (ctx.keyPcs != 0) return ctx.keyPcs;          // the key in use (manual, or detected)
        if (ctx.key >= 0) return keyMask (ctx.key);
        if (ctx.chord > 0) return impliedScale (ctx.chord);
        return 0;
    }

    static bool chordMode (const HarmonyContext& ctx) noexcept
    {
        return (ctx.follow == Follow::Beat || ctx.follow == Follow::MidiChord) && popcount12 (ctx.chordPcs) >= 2;
    }

    static int pickNote (int lead, const IntervalDef& iv, const HarmonyContext& ctx) noexcept
    {
        if (iv.steps % 7 == 0) return lead + 12 * (iv.steps / 7);   // octaves are octaves

        if (chordMode (ctx))
        {
            if (hasPc (ctx.chordPcs, lead)) return chordTone (lead, iv, ctx.chordPcs);
            return scaleStep (lead, iv.steps, passingScale (ctx));
        }
        // Key mode (and Beat / MIDI Chord with nothing to follow yet).
        return scaleStep (lead, iv.steps, passingScale (ctx));
    }

    /** The chord tone in the interval's direction whose distance from the lead is nearest the
        interval's natural size. A minor second away is a clash: only used if nothing else fits. */
    static int chordTone (int lead, const IntervalDef& iv, Mask chord) noexcept
    {
        const int dir = iv.steps > 0 ? 1 : -1;
        const float want = std::abs (iv.semis);
        int best = lead + dir * (int) std::lround (want);
        float bestCost = 1.0e9f;
        for (int d = 1; d <= 26; ++d)
        {
            const int n = lead + dir * d;
            if (! hasPc (chord, n) || d % 12 == 0) continue;
            const float cost = std::abs ((float) d - want) + (d == 1 ? 4.0f : 0.0f);
            if (cost < bestCost) { bestCost = cost; best = n; }
        }
        return best;
    }

    static int stepFurther (int note, int dir, int lead, const HarmonyContext& ctx) noexcept
    {
        if (chordMode (ctx) && hasPc (ctx.chordPcs, lead))
        {
            for (int d = 1; d <= 12; ++d)
                if (hasPc (ctx.chordPcs, note + dir * d)) return note + dir * d;
            return note + dir * 12;
        }
        return scaleStep (note, dir, passingScale (ctx));
    }
};
} // namespace siren
