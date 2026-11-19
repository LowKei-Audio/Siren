#pragma once
// ChordMap: the chords of the song, written onto the host timeline.
//
// The timeline is cut into 16th-note slots (ppq * 4) up to kSlots (4096 bars of
// 4/4). Each slot keeps a chord id and a vote count (0..kMaxVotes). Learning a
// chord at a slot adds a vote when it agrees and removes one when it does not;
// the chord is only replaced once its votes reach zero. A wrong reading on one
// pass therefore never overwrites a chord confirmed on earlier passes, and a
// map learned on a few passes settles on what the beat really plays.
//
// Reading happens at the vocal's own song position plus a short lookahead, so
// harmonies change on the chord instead of ~0.3 s after it (the live listener's
// lag). Single-writer (audio thread); the GUI reads slots racily for display,
// which is harmless (bytes).
//
// The map is part of the session (saved and restored by the processor), not of
// presets: it describes the song, not the sound.

#include "Theory.h"

#include <atomic>
#include <cmath>
#include <cstdint>
#include <string>
#include <vector>

namespace siren
{
class ChordMap
{
public:
    static constexpr int kSlotsPerBeat = 4;
    static constexpr int kSlots = 4096 * 4 * kSlotsPerBeat;
    static constexpr int kMaxVotes = 6;
    static constexpr int kMinVotesToUse = 1;

    ChordMap() : chord ((size_t) kSlots, 0), votes ((size_t) kSlots, 0) {}

    void clear() noexcept
    {
        std::fill (chord.begin(), chord.end(), (std::uint8_t) 0);
        std::fill (votes.begin(), votes.end(), (std::uint8_t) 0);
        filled.store (0);
        changes.fetch_add (1);
    }

    static int slotFor (double ppq) noexcept
    {
        if (! (ppq >= 0.0)) return -1;
        const double s = std::floor (ppq * kSlotsPerBeat);
        return s < (double) kSlots ? (int) s : -1;
    }

    /** Adds a vote for `id` at the slot holding `ppq`. */
    void learn (double ppq, int id) noexcept
    {
        const int s = slotFor (ppq);
        if (s < 0 || id <= 0 || id > kNumChords) return;
        auto& c = chord[(size_t) s];
        auto& v = votes[(size_t) s];
        if (v == 0)
        {
            c = (std::uint8_t) id;
            v = 1;
            filled.fetch_add (1, std::memory_order_relaxed);
            changes.fetch_add (1, std::memory_order_relaxed);
        }
        else if (c == id) { if (v < kMaxVotes) ++v; }
        else if (--v == 0)
        {
            c = (std::uint8_t) id;   // the old chord lost all its votes: the new one takes the slot
            v = 1;
            changes.fetch_add (1, std::memory_order_relaxed);
        }
    }

    /** Chord at the slot holding `ppq` (0 = nothing learned there). */
    int lookup (double ppq) const noexcept
    {
        const int s = slotFor (ppq);
        if (s < 0) return 0;
        return votes[(size_t) s] >= kMinVotesToUse ? chord[(size_t) s] : 0;
    }

    int votesAt (double ppq) const noexcept
    {
        const int s = slotFor (ppq);
        return s < 0 ? 0 : votes[(size_t) s];
    }

    /** Slots with a chord (for "N bars learned"). */
    int filledSlots() const noexcept { return filled.load (std::memory_order_relaxed); }
    /** Bumped on every change (the GUI redraws the lane when it moves). */
    std::uint32_t changeCount() const noexcept { return changes.load (std::memory_order_relaxed); }

    /** Pitch-class weights of every learned chord (for the key estimate). */
    std::array<float, 12> chroma() const noexcept
    {
        std::array<float, 12> c {};
        for (int s = 0; s < kSlots; ++s)
            if (votes[(size_t) s] > 0)
            {
                const Mask m = chordMask (chord[(size_t) s]);
                const int root = chordRoot (chord[(size_t) s]);
                for (int p = 0; p < 12; ++p) if ((m >> p) & 1) c[(size_t) p] += p == root ? 1.4f : 1.0f;
            }
        return c;
    }

    // --- Persistence: "slot:chord:votes:length;" runs of equal slots ---
    std::string serialise() const
    {
        std::string out;
        int s = 0;
        while (s < kSlots)
        {
            if (votes[(size_t) s] == 0) { ++s; continue; }
            int e = s + 1;
            while (e < kSlots && chord[(size_t) e] == chord[(size_t) s] && votes[(size_t) e] == votes[(size_t) s]) ++e;
            out += std::to_string (s) + ":" + std::to_string ((int) chord[(size_t) s]) + ":" + std::to_string ((int) votes[(size_t) s])
                 + ":" + std::to_string (e - s) + ";";
            s = e;
        }
        return out;
    }

    /** Replaces the map with a serialised one (message thread, while the audio thread is
        told to stop learning; see SirenEngine). Malformed runs are skipped. */
    void deserialise (const std::string& text)
    {
        clear();
        int count = 0;
        size_t i = 0;
        while (i < text.size())
        {
            const size_t end = text.find (';', i);
            if (end == std::string::npos) break;
            int f[4] = { 0, 0, 0, 0 };
            int k = 0;
            size_t j = i;
            bool ok = true;
            while (j < end && k < 4)
            {
                const size_t c = text.find (':', j);
                const size_t stop = (c == std::string::npos || c > end) ? end : c;
                try { f[k++] = std::stoi (text.substr (j, stop - j)); } catch (...) { ok = false; break; }
                j = stop + 1;
            }
            if (ok && k == 4 && f[0] >= 0 && f[1] > 0 && f[1] <= kNumChords && f[2] > 0 && f[3] > 0)
                for (int s = f[0]; s < f[0] + f[3] && s < kSlots; ++s)
                {
                    chord[(size_t) s] = (std::uint8_t) f[1];
                    votes[(size_t) s] = (std::uint8_t) std::min (f[2], kMaxVotes);
                    ++count;
                }
            i = end + 1;
        }
        filled.store (count);
        changes.fetch_add (1);
    }

    /** Raw slot access for the GUI lane (racy reads are fine). */
    int chordAtSlot (int s) const noexcept { return s >= 0 && s < kSlots && votes[(size_t) s] > 0 ? chord[(size_t) s] : 0; }

private:
    std::vector<std::uint8_t> chord, votes;
    std::atomic<int> filled { 0 };
    std::atomic<std::uint32_t> changes { 0 };
};
} // namespace siren
