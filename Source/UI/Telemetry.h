#pragma once
// One GUI frame of echo and wash telemetry. The editor fills it at ~60 Hz from
// the engine's VisualState (lock-free atomics), applies meter ballistics and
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
    static constexpr int kHistory = 240;     // level history (4 s at 60 fps)
    static constexpr int kPulses = 6;        // waves rolling toward the wall at once

    double time = 0.0;                        // seconds since the editor opened (animation clock)
    float  dt = 1.0f / 60.0f;

    float inDb = -100.0f, outDb = -100.0f, wetDb = -100.0f;   // peak meters with fall-off
    float shieldDb = 0.0f;                                    // held ~1 s
    float correlation = 1.0f, inLevel = 0.0f;

    // Echo.
    float echo = 0.0f;                        // smoothed output envelope, linear
    float timeMs = 375.0f, timeMsR = 375.0f, feedback = 0.4f;
    int   mode = 2, character = 1;
    float echoFreeze = 0.0f;
    bool  reverse = false;
    int   events = 0;
    std::array<float, VisualState::kMaxEvents> eventMs {}, eventGain {};
    std::array<int, VisualState::kMaxEvents> eventSide {};
    float step = -1.0f;                       // rhythm playhead (steps), -1 = idle
    int   length = 16;

    // Wash.
    float wash = 0.0f;                        // smoothed late-field envelope
    float decay = 2.0f, size = 0.5f;
    int   style = 1;
    float washFreeze = 0.0f, undertow = 0.0f, swap = 0.0f;

    // Dynamics and pads.
    float duckEchoDb = 0.0f, duckWashDb = 0.0f;
    std::array<float, kNumPads> pads {};

    std::array<float, kHistory> history {};   // echo + wash level (dB), oldest -> newest
    std::array<float, kHistory> inHistory {}; // input level (dB)

    /** A wave set off by an input hit: it rolls out through the echo events. */
    struct Pulse { double start = -100.0; float size = 1.0f; };
    std::array<Pulse, kPulses> pulses {};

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
        inDb  = fall (inDb,  toDb (v.inPeak.exchange (0.0f, rl)), 40.0f);
        outDb = fall (outDb, toDb (v.outPeak.exchange (0.0f, rl)), 40.0f);
        wetDb = fall (wetDb, toDb (v.wetPeak.exchange (0.0f, rl)), 40.0f);

        const float red = v.shieldDb.exchange (0.0f, rl);
        if (red < shieldDb) { shieldDb = red; holdTimer = 1.0f; }
        else if ((holdTimer -= dt) <= 0.0f) shieldDb = std::min (0.0f, shieldDb + dt * 20.0f);

        correlation = smooth (correlation, v.correlation.load (rl), 6.0f);
        inLevel     = smooth (inLevel, v.inLevel.load (rl), 20.0f);

        echo        = smooth (echo, v.echoLevel.load (rl), 20.0f);
        timeMs      = smooth (timeMs, v.timeMs.load (rl), 14.0f);
        timeMsR     = smooth (timeMsR, v.timeMsR.load (rl), 14.0f);
        feedback    = smooth (feedback, v.feedback.load (rl), 14.0f);
        mode        = v.mode.load (rl);
        character   = v.character.load (rl);
        echoFreeze  = smooth (echoFreeze, v.echoFreeze.load (rl), 10.0f);
        reverse     = v.reverse.load (rl);
        events = std::min (v.events.load (rl), VisualState::kMaxEvents);
        for (int k = 0; k < events; ++k)
        {
            eventMs[(size_t) k] = v.eventMs[(size_t) k].load (rl);
            eventGain[(size_t) k] = v.eventGain[(size_t) k].load (rl);
            eventSide[(size_t) k] = v.eventSide[(size_t) k].load (rl);
        }
        step   = v.step.load (rl);
        length = v.length.load (rl);

        wash        = smooth (wash, v.washLevel.load (rl), 12.0f);
        decay       = smooth (decay, v.decayS.load (rl), 12.0f);
        size        = smooth (size, v.size.load (rl), 10.0f);
        style       = v.style.load (rl);
        washFreeze  = smooth (washFreeze, v.washFreeze.load (rl), 10.0f);
        undertow    = smooth (undertow, v.undertow.load (rl), 10.0f);
        swap        = v.swap.load (rl);
        duckEchoDb  = v.duckEchoDb.load (rl);
        duckWashDb  = v.duckWashDb.load (rl);
        for (size_t i = 0; i < pads.size(); ++i) pads[i] = smooth (pads[i], v.pad[i].load (rl), 30.0f);

        std::move (history.begin() + 1, history.end(), history.begin());
        history.back() = toDb (echo + wash);
        std::move (inHistory.begin() + 1, inHistory.end(), inHistory.begin());
        inHistory.back() = toDb (inLevel);

        // A wave for every input hit.
        const uint32_t tr = v.transients.load (rl);
        if (tr != lastTransients)
        {
            auto& p = pulses[(size_t) (nextPulse++ % pulses.size())];
            p.start = now;
            p.size = juce::jlimit (0.4f, 1.0f, 0.4f + 3.0f * inLevel);
            lastTransients = tr;
        }
    }

private:
    float smooth (float current, float target, float speed) const
    {
        return current + (target - current) * std::min (1.0f, speed * dt);
    }

    uint32_t lastTransients = 0;
    float holdTimer = 0.0f;
    size_t nextPulse = 0;
};
} // namespace siren::ui
