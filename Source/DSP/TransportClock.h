#pragma once
// Musical time for tempo-synced modules (Solar Wind, Plasma Phaser, Orbit, Pulsar,
// Collapse). Follows the host's PPQ while the transport plays; free-runs from
// the last position (at the last known tempo) while stopped, so the star
// keeps moving when auditioning with the transport off.
//
// Repeatability: `startedPlaying()` is true on the block where the transport
// starts. The engine resets its random state there, so a playback and an
// offline bounce from the same position sound identical.
//
// Jumps: `jumped()` is true on a block where the host moved the playhead while
// playing (a loop wrapping round, a locate). Synced LFOs follow the new position,
// so the engine eases them across the jump instead of letting them snap.

#include <algorithm>

namespace siren
{
struct TransportInfo
{
    double bpm             = 120.0;
    double ppqAtBlockStart = 0.0;
    bool   isPlaying       = false;
    bool   hasPpq          = false;
};

class TransportClock
{
public:
    static constexpr double kFallbackBpm = 120.0;

    void prepare (double newSampleRate) noexcept
    {
        sampleRate = newSampleRate;
        ppq = freePpq = 0.0;
        wasPlaying = started = jump = false;
        ppqPerSample = bpm / 60.0 / sampleRate;
    }

    /** Call at the start of every processed block. */
    void beginBlock (const TransportInfo& t) noexcept
    {
        bpm = (t.bpm > 0.0) ? std::clamp (t.bpm, 20.0, 999.0) : kFallbackBpm;
        ppqPerSample = bpm / 60.0 / sampleRate;
        const bool playing = t.isPlaying && t.hasPpq;
        started = playing && ! wasPlaying;
        // Expected position = where the last block ended (freePpq). More than ~1.3 ms away
        // is a real jump; host rounding and tempo ramps stay far below that.
        jump = playing && wasPlaying && std::abs (t.ppqAtBlockStart - freePpq) > 64.0 * ppqPerSample;
        wasPlaying = playing;
        ppq = playing ? t.ppqAtBlockStart : freePpq;
    }

    /** Call after processing `numSamples` of the block. */
    void endBlock (int numSamples) noexcept { freePpq = ppq + numSamples * ppqPerSample; }

    double ppqAt (int sampleIndex) const noexcept { return ppq + sampleIndex * ppqPerSample; }
    double getPpqPerSample() const noexcept       { return ppqPerSample; }
    double getBpm() const noexcept                { return bpm; }
    double getSampleRate() const noexcept         { return sampleRate; }
    bool   startedPlaying() const noexcept        { return started; }
    bool   isPlaying() const noexcept             { return wasPlaying; }
    bool   jumped() const noexcept                { return jump; }

    /** Seconds per synced step for a kSyncBeats entry. */
    double secondsForBeats (double beats) const noexcept { return beats * 60.0 / bpm; }

private:
    double sampleRate = 48000.0, bpm = kFallbackBpm;
    double ppq = 0.0, freePpq = 0.0, ppqPerSample = 0.0;
    bool wasPlaying = false, started = false, jump = false;
};
} // namespace siren
