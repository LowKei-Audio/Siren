#pragma once
// One GUI frame of Siren telemetry. The editor fills it at ~60 Hz from the
// engine's VisualState (lock-free atomics), applies meter ballistics and
// animation envelopes, and every animated view draws from it. Views never touch
// the audio thread themselves.

#include "DSP/VisualState.h"

#include <juce_core/juce_core.h>

#include <array>
#include <cmath>

namespace siren::ui
{
struct Telemetry
{
    static constexpr int kTrail = 180;       // pitch trail (3 s at 60 fps)

    double time = 0.0;                        // seconds since the editor opened (animation clock)
    float  dt = 1.0f / 60.0f;

    float inDb = -100.0f, outDb = -100.0f, sideDb = -100.0f;   // peak meters with fall-off
    float shieldDb = 0.0f, glueDb = 0.0f;                      // held ~1 s

    // The singer.
    float voiced = 0.0f;                      // smoothed voiced envelope 0..1
    float pitch = 60.0f;                      // smoothed sung pitch (MIDI)
    int   leadNote = -1;

    // The stack.
    std::array<float, kNumHarmonies> harmPitch {}, harmLevel {}, harmPan {};
    std::array<int, kNumHarmonies> harmNote {};
    float doubleLevel = 0.0f, doubleSpread = 0.8f;
    float sirenPitch = 72.0f, sirenLevel = 0.0f, veil = 0.0f, stack = 0.0f;

    // The harmony source.
    int follow = 0, chord = 0, chordSource = 0, liveChord = 0, key = -1;
    float chordConfidence = 0.0f, tuningCents = 0.0f;
    bool sideSignal = false, sideConnected = false;
    float sideQuietSeconds = 0.0f;            // 1.0.1: host playing, sidechain connected, no sound on it
    int   midiNotesSeen = 0;                  // 1.0.1: note-ons since load
    int   linkChannel = 1, linkStatus = 0;    // 1.1.0 Beat Link (link::Reader::Status)
    bool  linkInUse = false;                  // 1.1.0: the beat comes from Siren Link now
    bool  beatTonal = true;                   // 1.1.1: the beat has notes (not only drums)
    float midiQuietSeconds = 0.0f;            // 1.0.1: host playing in a MIDI mode, no note has ever arrived
    double chordChangedAt = -10.0;            // animation: when the chord in use last changed

    // The Chord Map lane.
    double ppq = 0.0;
    bool playing = false;
    int mapSlots = 0;
    float swap = 0.0f;

    // Pitch trails (lead and each harmony), oldest -> newest; < 0 = silent.
    std::array<float, kTrail> leadTrail {};
    std::array<std::array<float, kTrail>, kNumHarmonies> harmTrail {};

    Telemetry()
    {
        leadTrail.fill (-1.0f);
        for (auto& t : harmTrail) t.fill (-1.0f);
    }

    void update (VisualState& v, double now)
    {
        constexpr auto rl = std::memory_order_relaxed;
        dt = (float) juce::jlimit (0.001, 0.1, now - time);
        time = now;

        auto fall = [this] (float current, float target, float dbPerSec)
        {
            return target >= current ? target : std::max (target, current - dbPerSec * dt);
        };
        auto toDb = [] (float x) { return 20.0f * std::log10 (std::max (x, 1.0e-6f)); };
        inDb   = fall (inDb,   toDb (v.inPeak.exchange (0.0f, rl)), 40.0f);
        outDb  = fall (outDb,  toDb (v.outPeak.exchange (0.0f, rl)), 40.0f);
        sideDb = fall (sideDb, toDb (v.sidePeak.exchange (0.0f, rl)), 40.0f);

        const float red = v.shieldDb.exchange (0.0f, rl);
        if (red < shieldDb) { shieldDb = red; holdTimer = 1.0f; }
        else if ((holdTimer -= dt) <= 0.0f) shieldDb = std::min (0.0f, shieldDb + dt * 20.0f);
        const float glue = v.glueDb.exchange (0.0f, rl);
        glueDb = glue < glueDb ? glue : std::min (0.0f, glueDb + dt * 15.0f);

        voiced   = smooth (voiced, v.voicedEnv.load (rl), 18.0f);
        const bool isVoiced = v.voiced.load (rl);
        if (isVoiced) pitch = smooth (pitch, v.inputPitch.load (rl), 30.0f);
        leadNote = v.leadNote.load (rl);
        for (int h = 0; h < kNumHarmonies; ++h)
        {
            const float target = v.harmPitch[(size_t) h].load (rl);
            harmPitch[(size_t) h] = std::abs (target - harmPitch[(size_t) h]) > 24.0f ? target : smooth (harmPitch[(size_t) h], target, 30.0f);
            harmLevel[(size_t) h] = smooth (harmLevel[(size_t) h], v.harmLevel[(size_t) h].load (rl), 14.0f);
            harmPan[(size_t) h]   = smooth (harmPan[(size_t) h], v.harmPan[(size_t) h].load (rl), 10.0f);
            harmNote[(size_t) h]  = v.harmNote[(size_t) h].load (rl);
        }
        doubleLevel  = smooth (doubleLevel, v.doubleLevel.load (rl), 10.0f);
        doubleSpread = smooth (doubleSpread, v.doubleSpread.load (rl), 10.0f);
        sirenPitch   = smooth (sirenPitch, v.sirenPitch.load (rl), 20.0f);
        sirenLevel   = smooth (sirenLevel, v.sirenLevel.load (rl), 10.0f);
        veil         = smooth (veil, v.veilLevel.load (rl), 8.0f);
        stack        = smooth (stack, v.stackLevel.load (rl), 16.0f);

        follow = v.follow.load (rl);
        const int c = v.chord.load (rl);
        if (c != chord) chordChangedAt = now;
        chord = c;
        chordSource     = v.chordSource.load (rl);
        liveChord       = v.liveChord.load (rl);
        key             = v.key.load (rl);
        chordConfidence = smooth (chordConfidence, v.chordConfidence.load (rl), 6.0f);
        tuningCents     = smooth (tuningCents, v.tuningCents.load (rl), 4.0f);
        sideSignal      = v.sideSignal.load (rl);
        sideConnected   = v.sideConnected.load (rl);
        linkChannel     = v.linkChannel.load (rl);
        linkStatus      = v.linkStatus.load (rl);
        linkInUse       = v.linkInUse.load (rl);
        beatTonal       = v.beatTonal.load (rl);

        ppq      = v.ppq.load (rl);
        playing  = v.playing.load (rl);
        midiNotesSeen = v.midiNotesSeen.load (rl);
        // A normal pause or a short gap never counts: the hints below wait 4 s of playback.
        sideQuietSeconds = playing && sideConnected && ! sideSignal ? sideQuietSeconds + dt : 0.0f;
        midiQuietSeconds = playing && midiNotesSeen == 0 ? midiQuietSeconds + dt : 0.0f;
        mapSlots = v.mapSlots.load (rl);
        swap     = v.swap.load (rl);

        std::move (leadTrail.begin() + 1, leadTrail.end(), leadTrail.begin());
        leadTrail.back() = isVoiced ? v.inputPitch.load (rl) : -1.0f;
        for (int h = 0; h < kNumHarmonies; ++h)
        {
            auto& t = harmTrail[(size_t) h];
            std::move (t.begin() + 1, t.end(), t.begin());
            t.back() = isVoiced && harmNote[(size_t) h] >= 0 && harmLevel[(size_t) h] > 0.02f ? harmPitch[(size_t) h] : -1.0f;
        }
    }

private:
    float smooth (float current, float target, float speed) const
    {
        return current + (target - current) * std::min (1.0f, speed * dt);
    }

    float holdTimer = 0.0f;
};
} // namespace siren::ui
