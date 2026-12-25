#pragma once
// Siren 1.3.0 Vocoder: a talkbox-style layer. The voice (the modulator) is split into bands; an
// internal carrier synth plays the chord Siren is singing (the lead plus every harmony that
// sings) and each of its bands takes the level of the matching voice band.
//
//   Carrier    Saw, Square (both band-limited with polyBLEP) or Choir (three detuned saws per
//              note with a slow vibrato).
//   Bands      8, 16, 24 or 32, log-spaced from 120 Hz to 7.5 kHz. Each carrier band is
//              divided by its own level before the voice's level is applied, so the result
//              has the voice's spectrum whatever the carrier's (no buzzy top, no dull Square).
//   Formant    moves the carrier bands against the voice bands: up is smaller, down is bigger.
//   Sibilance  the voice above 5 kHz passes straight through, so consonants stay clear.
//
// Off (level 0) the engine never calls it. Allocation-free once prepared; deterministic.
#include "Common.h"
#include <array>
#include <cmath>

namespace siren
{
class Vocoder
{
public:
    static constexpr int kMaxBands = 32;
    static constexpr int kMaxNotes = 5;    // the lead and four harmonies
    static constexpr int kNumCarriers = 3; // Saw, Square, Choir
    static constexpr int kNumBandChoices = 4;
    static constexpr int kBandCounts[kNumBandChoices] = { 8, 16, 24, 32 };

    void prepare (double sampleRate) noexcept
    {
        fs = sampleRate;
        sibHp.setHighPass (5000.0f, (float) fs);
        // The bands stop at 7.5 kHz, but their skirts still let the carrier's top through (a saw
        // is bright to the top of the spectrum): four low-passes just above the top band keep the
        // vocoder free of fizz. The air of the voice comes back through Sibilance.
        for (auto& f : topLp) f.setLowPass (std::min (8500.0f, 0.4f * (float) fs), (float) fs);
        att = 1.0f - std::exp (-1.0f / (0.002f * (float) fs));
        rel = 1.0f - std::exp (-1.0f / (0.030f * (float) fs));
        noteGlide = 1.0f - std::exp (-1.0f / (0.012f * (float) fs));
        bands = -1;
        configure (16, 0.0f);
        reset();
    }

    void reset() noexcept
    {
        for (auto& b : mod) b.reset();
        for (auto& b : car) b.reset();
        envM.fill (0.0f);
        envC.fill (0.0f);
        sibHp.reset();
        for (auto& f : topLp) f.reset();
        for (auto& n : notes) { n.phase.fill (0.0f); n.gain = 0.0f; n.targetGain = 0.0f; n.hz = 0.0f; }
        vibPhase = 0.0f;
    }

    /** Called every control step. `bandChoice` 0..3, `formantSemis` -12..12, `sibilance` 0..1. */
    void set (int carrierType, int bandChoice, float formantSemis, float sibilanceAmt) noexcept
    {
        carrier = std::clamp (carrierType, 0, kNumCarriers - 1);
        configure (kBandCounts[(size_t) std::clamp (bandChoice, 0, kNumBandChoices - 1)], formantSemis);
        sibilance = clampf (sibilanceAmt, 0.0f, 1.0f);
    }

    /** The chord to play: up to five notes (Hz, 0 = none) and their levels (0..1). */
    void setNotes (const float* hz, const float* level, int count) noexcept
    {
        for (int i = 0; i < kMaxNotes; ++i)
        {
            auto& n = notes[(size_t) i];
            const float f = i < count ? hz[i] : 0.0f;
            const float g = i < count ? clampf (level[i], 0.0f, 1.0f) : 0.0f;
            if (f > 20.0f && f < 0.45f * (float) fs)
            {
                if (n.hz <= 0.0f || n.gain < 1.0e-4f) n.hz = f;   // a new note starts at its pitch
                n.targetHz = f;
                n.targetGain = g;
            }
            else n.targetGain = 0.0f;
        }
    }

    /** One sample: the voice in, the vocoder out (mono). */
    float process (float voice) noexcept
    {
        // --- carrier ---
        vibPhase += 5.2f / (float) fs;
        if (vibPhase >= 1.0f) vibPhase -= 1.0f;
        const float vib = carrier == 2 ? 0.0025f * std::sin (6.2831853f * vibPhase) : 0.0f;
        float c = 0.0f;
        for (auto& n : notes)
        {
            n.gain += (n.targetGain - n.gain) * noteGlide;
            if (n.gain < 1.0e-5f && n.targetGain <= 0.0f) { n.gain = 0.0f; continue; }
            n.hz += (n.targetHz - n.hz) * noteGlide;
            if (carrier == 2)
            {
                static constexpr float kDetune[3] = { 1.0f, 1.0046f, 0.9954f };   // +-8 cents
                float s = 0.0f;
                for (int k = 0; k < 3; ++k) s += saw (n.phase[(size_t) k], n.hz * kDetune[k] * (1.0f + vib));
                c += n.gain * s * 0.5f;
            }
            else
                c += n.gain * (carrier == 0 ? saw (n.phase[0], n.hz) : square (n.phase[0], n.hz));
        }

        // --- bands ---
        float y = 0.0f;
        for (int b = 0; b < bands; ++b)
        {
            const float m = mod[(size_t) b].process (voice);
            const float k = car[(size_t) b].process (c);
            follow (envM[(size_t) b], std::abs (m));
            follow (envC[(size_t) b], std::abs (k));
            y += k * (envM[(size_t) b] / (envC[(size_t) b] + 1.0e-4f));
        }
        y *= makeup;
        for (auto& f : topLp) y = f.process (y);
        return y + sibilance * sibHp.process (voice);
    }

    int bandCount() const noexcept { return bands; }

private:
    struct Biquad   // RBJ band-pass (constant 0 dB peak) or high-pass, transposed direct form II
    {
        float b0 = 0, b1 = 0, b2 = 0, a1 = 0, a2 = 0, z1 = 0, z2 = 0;
        void reset() noexcept { z1 = z2 = 0.0f; }
        void setBandPass (float hz, float q, float sr) noexcept
        {
            const float w = 6.2831853f * hz / sr, al = std::sin (w) / (2.0f * q), a0 = 1.0f + al;
            b0 = al / a0; b1 = 0.0f; b2 = -al / a0; a1 = -2.0f * std::cos (w) / a0; a2 = (1.0f - al) / a0;
        }
        void setLowPass (float hz, float sr) noexcept
        {
            const float w = 6.2831853f * hz / sr, al = std::sin (w) / (2.0f * 0.7071f), cw = std::cos (w), a0 = 1.0f + al;
            b0 = (1.0f - cw) * 0.5f / a0; b1 = (1.0f - cw) / a0; b2 = b0; a1 = -2.0f * cw / a0; a2 = (1.0f - al) / a0;
        }
        void setHighPass (float hz, float sr) noexcept
        {
            const float w = 6.2831853f * hz / sr, al = std::sin (w) / (2.0f * 0.7071f), cw = std::cos (w), a0 = 1.0f + al;
            b0 = (1.0f + cw) * 0.5f / a0; b1 = -(1.0f + cw) / a0; b2 = b0; a1 = -2.0f * cw / a0; a2 = (1.0f - al) / a0;
        }
        float process (float x) noexcept
        {
            const float y = b0 * x + z1;
            z1 = b1 * x - a1 * y + z2;
            z2 = b2 * x - a2 * y;
            return y;
        }
    };
    struct Note
    {
        std::array<float, 3> phase {};
        float hz = 0.0f, targetHz = 0.0f, gain = 0.0f, targetGain = 0.0f;
    };

    void configure (int count, float formantSemis) noexcept
    {
        if (count == bands && formantSemis == formant) return;
        const bool countChanged = count != bands;
        bands = count;
        formant = formantSemis;
        const float lo = 120.0f, hi = 7500.0f;
        const float ratio = std::pow (hi / lo, 1.0f / (float) (bands - 1));
        const float q = std::sqrt (ratio) / (ratio - 1.0f);   // each band spans its share of the octaves
        const float shift = std::exp2 (clampf (formantSemis, -12.0f, 12.0f) / 12.0f);
        const float nyq = 0.45f * (float) fs;
        for (int b = 0; b < bands; ++b)
        {
            const float f = lo * std::pow (ratio, (float) b);
            mod[(size_t) b].setBandPass (f, q, (float) fs);
            car[(size_t) b].setBandPass (std::min (nyq, f * shift), q, (float) fs);
        }
        // Each band gives back about its share of the voice; fewer, wider bands give a little
        // more, so the sum is scaled by the band count.
        makeup = 0.62f * std::sqrt (16.0f / (float) bands);   // measured: the voice's level (Saw, 16 bands)
        if (countChanged) { envM.fill (0.0f); envC.fill (0.0f); for (auto& f : mod) f.reset(); for (auto& f : car) f.reset(); }
    }

    void follow (float& env, float x) const noexcept { env += (x - env) * (x > env ? att : rel); }

    float polyBlep (float t, float dt) const noexcept
    {
        if (t < dt) { t /= dt; return t + t - t * t - 1.0f; }
        if (t > 1.0f - dt) { t = (t - 1.0f) / dt; return t * t + t + t + 1.0f; }
        return 0.0f;
    }
    float saw (float& ph, float hz) noexcept
    {
        const float dt = hz / (float) fs;
        float y = 2.0f * ph - 1.0f - polyBlep (ph, dt);
        ph += dt;
        if (ph >= 1.0f) ph -= 1.0f;
        return y;
    }
    float square (float& ph, float hz) noexcept
    {
        const float dt = hz / (float) fs;
        float y = (ph < 0.5f ? 1.0f : -1.0f) + polyBlep (ph, dt);
        float t2 = ph + 0.5f;
        if (t2 >= 1.0f) t2 -= 1.0f;
        y -= polyBlep (t2, dt);
        ph += dt;
        if (ph >= 1.0f) ph -= 1.0f;
        return y;
    }

    double fs = 48000.0;
    int carrier = 0, bands = -1;
    float formant = 0.0f, sibilance = 0.5f, makeup = 1.0f;
    float att = 0.1f, rel = 0.01f, noteGlide = 0.01f, vibPhase = 0.0f;
    std::array<Biquad, kMaxBands> mod {}, car {};
    std::array<float, kMaxBands> envM {}, envC {};
    Biquad sibHp;
    std::array<Biquad, 4> topLp {};
    std::array<Note, kMaxNotes> notes {};
};
} // namespace siren
