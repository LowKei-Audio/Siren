#pragma once
// Veil: the space the Siren voice sings into.
//
//   in (mono Siren voice + Haunt send) -> pre-delay (40 ms) -> 4 diffusers
//      -> FDN (16 lines, heavy slow modulation, dark highs) -> stereo
//
// The FDN is Breakwater's (energy-bounded at any setting, Jot decay). The Veil
// is tuned for one sound: a long, smeared, moving cloud that sits far behind
// the stack, so the Siren voice reads as a call from somewhere else.

#include "Fdn.h"

namespace siren
{
class Veil
{
public:
    void prepare (double sr)
    {
        sampleRate = sr;
        fdn.prepare (sr);
        fdn.setGlide (0.25f);
        fdn.setStructure (16, 2.4f, 9.0f, 0x51E7u);
        pre.prepare ((int) std::ceil (sr * 0.05) + 4);
        const float ms[4] = { 4.7f, 7.3f, 11.9f, 17.1f };
        for (int i = 0; i < 4; ++i)
        {
            diff[(size_t) i].prepare ((int) std::ceil (sr * 0.02) + 4);
            diff[(size_t) i].setDelay ((int) std::lround (ms[i] * 0.001 * sr));
        }
        tone.prepare (sr);
        reset();
    }

    void reset() noexcept
    {
        fdn.reset();
        pre.reset();
        for (auto& d : diff) d.reset();
        tone.reset();
        primed = false;
    }

    /** Control rate: decay in seconds (1..20). */
    void update (float decayS, int blockLen) noexcept
    {
        Fdn::Settings s;
        s.meanMs = 62.0f;
        s.t60Mid = clampf (decayS, 0.5f, 30.0f);
        s.t60Low = s.t60Mid * 1.1f;
        s.t60High = s.t60Mid * 0.45f;
        s.lowHz = 300.0f;
        s.highHz = 3500.0f;
        s.loopDiffusion = 0.55f;
        s.modDepthMs = 1.4f;
        s.modRateHz = 0.35f;
        s.drift = 0.7f;
        fdn.update (s, blockLen);
        if (! primed) { tone.setCutoff (7000.0f); primed = true; }
    }

    /** One sample: mono in, stereo out. */
    void process (float x, float& outL, float& outR) noexcept
    {
        pre.push (x);
        float y = pre.readInt (preDelay());
        for (auto& d : diff) y = d.process (y, 0.62f);
        y = tone.process (y);
        fdn.process (y, -y, outL, outR);
    }

    float energy() const noexcept { return fdn.getEnergy(); }

private:
    int preDelay() const noexcept { return (int) (0.04 * sampleRate); }

    double sampleRate = 48000.0;
    Fdn fdn;
    DelayLine pre;
    std::array<Allpass, 4> diff;
    OnePole tone;
    bool primed = false;
};
} // namespace siren
