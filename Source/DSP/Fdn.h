#pragma once
// Feedback delay network: the late reverb of a Siren tank.
//
//   in L/R -> + -> [line i: modulated delay] -> Decay EQ -> loop diffuser -> Thickness -> taps
//             ^                                                                          |
//             +-------------------------- Hadamard matrix (orthonormal) <----------------+
//
// 8, 16 or 32 lines (Eco, Normal, High). Every element of the loop is provably energy-bounded:
//   - the Hadamard matrix is orthonormal (gain exactly 1),
//   - the loop diffusers are allpasses (gain exactly 1),
//   - linear and Lagrange delay reads never exceed 1,
//   - Thickness can only take energy away (|softClip(x)| <= |x|),
//   - the Decay EQ is a gain and two first-order shelves, each monotonic between its two
//     plateaus, and the whole filter's worst case is clamped below 1 (see update()).
// So the tank cannot run away at any setting, Freeze included (a loss of 5e-6 per pass:
// about two hours to fall 60 dB).
//
// Decay EQ: each line's loss is derived from the RT60 the user asked for at low, mid and
// high frequencies and from that line's own length, so the decay time is the same on every
// line (the classic Jot method) and matches the display.

#include "Common.h"

#include <array>
#include <vector>

namespace siren
{
class Fdn
{
public:
    static constexpr int kMaxLines = 32;
    static constexpr float kFreezeGain = 0.999995f;
    static constexpr float kMaxLoopGain = 0.99995f;

    struct Settings
    {
        float meanMs = 40.0f;          // mean line length
        float t60Low = 2.4f, t60Mid = 2.0f, t60High = 1.2f;   // seconds
        float lowHz = 250.0f, highHz = 4000.0f;
        float freeze = 0.0f;           // 0..1 (smoothed by the caller)
        float loopDiffusion = 0.4f;    // 0..~0.7 allpass coefficient
        float modDepthMs = 0.3f;
        float modRateHz = 0.6f;
        float drift = 0.4f;            // 0..1 random share of the modulation
        float thickness = 0.0f;        // 0..1
        bool  lagrange = false;        // High quality reads
    };

    /** Allocates for the longest structure at this sample rate (not real-time). */
    void prepare (double sr)
    {
        sampleRate = sr;
        capacity = (int) std::ceil (sr * 0.62) + 64;   // 220 ms * 3^0.5 * jitter + modulation, with margin
        for (auto& l : lines)
        {
            l.buf.assign ((size_t) capacity, 0.0f);
            l.ap.prepare ((int) std::ceil (sr * 0.025) + 4);
            l.ap2.prepare ((int) std::ceil (sr * 0.025) + 4);
        }
        reset();
    }

    void reset() noexcept
    {
        for (auto& l : lines)
        {
            std::fill (l.buf.begin(), l.buf.end(), 0.0f);
            l.pos = 0;
            l.ap.reset();
            l.ap2.reset();
            l.lowShelf.reset();
            l.highShelf.reset();
            l.rnd = l.rndTarget = 0.0f;
            l.rndSmooth = 0.0f;
        }
        energy = 0.0f;
    }

    /** Fixes the structure for this tank's life: line count, spread of lengths, the loop
        diffusers and the random variation. Call before the first update() after reset(). */
    void setStructure (int numLines, float spread, float loopApMs, uint32_t seed) noexcept
    {
        n = numLines <= 8 ? 8 : (numLines <= 16 ? 16 : 32);
        int bits = 0;
        while ((1 << bits) < n) ++bits;
        Random rng (streamSeed (seed, 0xC157u));
        // Lengths spread geometrically, in bit-reversed order so neighbouring lines (which
        // take the L and R inputs) are never similar in length.
        for (int i = 0; i < n; ++i)
        {
            int k = 0;
            for (int b = 0; b < bits; ++b) if (i & (1 << b)) k |= 1 << (bits - 1 - b);
            const float t = ((float) k + 0.5f) / (float) n - 0.5f;   // -0.5..0.5
            auto& l = lines[(size_t) i];
            l.ratio = std::pow (spread, t) * (1.0f + 0.06f * rng.bipolar());
            l.lfoRate = 0.72f + 0.56f * rng.unipolar();
            l.phase = rng.unipolar();
            // Two loop diffusers per line, of unrelated lengths: they multiply the modal
            // density (smoother, less metallic tails, most audible on small rooms).
            const float apMs = loopApMs * (0.55f + 0.9f * rng.unipolar());
            const float apMs2 = loopApMs * (1.2f + 0.9f * rng.unipolar());
            l.ap.setDelay (std::max (1, (int) std::lround (apMs * 0.001 * sampleRate)));
            l.ap2.setDelay (std::max (1, (int) std::lround (apMs2 * 0.001 * sampleRate)));
            l.rndSeed = rng.nextU32() | 1u;
            l.len = l.lenTarget = 0.0f;
        }
        // Input and output sign patterns: L feeds even lines, R odd ones; the two output
        // patterns are orthogonal, so L and R are decorrelated by construction.
        for (int i = 0; i < n; ++i)
        {
            inSign[(size_t) i] = (rng.unipolar() < 0.5f) ? -1.0f : 1.0f;
            outL[(size_t) i] = (i % 4 < 2) ? 1.0f : -1.0f;
            outR[(size_t) i] = ((i + 1) % 4 < 2) ? 1.0f : -1.0f;
        }
        matNorm = 1.0f / std::sqrt ((float) n);
        outNorm = 1.0f / std::sqrt ((float) n);
        firstUpdate = true;
    }

    int numLines() const noexcept { return n; }

    /** Control-rate update for the next `blockLen` samples. */
    void update (const Settings& s, int blockLen) noexcept
    {
        const float sr = (float) sampleRate;
        const float meanSamples = s.meanMs * 0.001f * sr;
        const float depth = std::max (0.0f, s.modDepthMs) * 0.001f * sr;
        const float dt = (float) blockLen / sr;
        lagrange = s.lagrange;
        apGain = clampf (s.loopDiffusion, 0.0f, 0.72f);
        thickness = clampf (s.thickness, 0.0f, 1.0f);
        invBlock = 1.0f / (float) std::max (1, blockLen);

        for (int i = 0; i < n; ++i)
        {
            auto& l = lines[(size_t) i];
            l.lenTarget = clampf (meanSamples * l.ratio, 8.0f, (float) capacity - depth * 2.0f - 8.0f);
            if (firstUpdate) l.len = l.lenTarget;

            // Modulation at control rate, interpolated per sample: sine LFO blended with a
            // smoothed random walk ("drift").
            l.phase += s.modRateHz * l.lfoRate * dt;
            l.phase -= std::floor (l.phase);
            Random rr (l.rndSeed);
            if (std::abs (l.rndTarget - l.rnd) < 0.02f) { l.rndTarget = rr.bipolar(); l.rndSeed = rr.nextU32() | 1u; }
            const float step = std::max (0.05f, s.modRateHz) * l.lfoRate * dt * 2.5f;
            l.rnd += clampf (l.rndTarget - l.rnd, -step, step);
            l.rndSmooth += (l.rnd - l.rndSmooth) * std::min (1.0f, dt * 12.0f);
            const float m = (1.0f - s.drift) * std::sin (kTwoPi * l.phase) + s.drift * l.rndSmooth;
            const float target = depth * (1.0f + m);
            l.modStep = firstUpdate ? 0.0f : (target - l.mod) * invBlock;
            if (firstUpdate) l.mod = target;

            // Per-line losses for the three decay times (Jot): a pass through this line
            // must lose exactly what the RT60 asks for over its own length.
            const float passSamples = l.lenTarget + (float) (l.ap.getDelay() + l.ap2.getDelay());
            auto gainFor = [&] (float t60) { return std::pow (10.0f, -3.0f * passSamples / (std::max (0.05f, t60) * sr)); };
            float gL = gainFor (s.t60Low), gM = gainFor (s.t60Mid), gH = gainFor (s.t60High);

            // Freeze glides every band to (almost) lossless.
            const float f = clampf (s.freeze, 0.0f, 1.0f);
            gL += (kFreezeGain - gL) * f;
            gM += (kFreezeGain - gM) * f;
            gH += (kFreezeGain - gH) * f;

            // Worst case of gain * low shelf * high shelf, kept below 1.
            const float rl = gL / gM, rh = gH / gM;
            const float bound = gM * std::max (1.0f, rl) * std::max (1.0f, rh);
            const float limit = f > 0.999f ? kFreezeGain : kMaxLoopGain;
            if (bound > limit) gM *= limit / bound;

            l.gain = gM;
            l.lowShelf.setLow (s.lowHz, rl, sampleRate);
            l.highShelf.setHigh (s.highHz, rh, sampleRate);
        }
        firstUpdate = false;
    }

    /** One stereo sample through the network. */
    void process (float inL, float inR, float& yl, float& yr) noexcept
    {
        std::array<float, kMaxLines> v;
        float sl = 0.0f, sr = 0.0f, e = 0.0f;
        for (int i = 0; i < n; ++i)
        {
            auto& l = lines[(size_t) i];
            l.len += (l.lenTarget - l.len) * lenGlide;   // Size changes glide (tape-like, no clicks)
            l.mod += l.modStep;
            const float d = std::max (2.0f, l.len + l.mod);
            float x = lagrange ? readLagrange (l.buf.data(), capacity, l.pos, d)
                               : readFrac (l.buf.data(), capacity, l.pos, d);
            x = l.highShelf.process (l.lowShelf.process (x * l.gain));
            if (apGain > 0.0f) x = l.ap2.process (l.ap.process (x, apGain), -0.8f * apGain);
            if (thickness > 0.0f) x += thickness * (0.5f * softClip (2.0f * x) - x);
            v[(size_t) i] = x;
            sl += outL[(size_t) i] * x;
            sr += outR[(size_t) i] * x;
            e += x * x;
        }
        hadamard (v.data());
        for (int i = 0; i < n; ++i)
        {
            auto& l = lines[(size_t) i];
            const float in = (i & 1) ? inR : inL;
            if (++l.pos == capacity) l.pos = 0;
            l.buf[(size_t) l.pos] = v[(size_t) i] + inSign[(size_t) i] * in;
        }
        yl = sl * outNorm;
        yr = sr * outNorm;
        energy = e;
    }

    /** Sum of squares of the line outputs on the last sample (tail energy). */
    float getEnergy() const noexcept { return energy; }

    /** Length glide per sample (one-pole); set by prepare's caller via setGlide(). */
    void setGlide (float seconds) noexcept { lenGlide = 1.0f - std::exp (-1.0f / (float) std::max (1.0, seconds * sampleRate)); }

private:
    void hadamard (float* x) const noexcept
    {
        for (int h = 1; h < n; h <<= 1)
            for (int i = 0; i < n; i += h << 1)
                for (int j = i; j < i + h; ++j)
                {
                    const float a = x[j], b = x[j + h];
                    x[j] = a + b;
                    x[j + h] = a - b;
                }
        for (int i = 0; i < n; ++i) x[i] *= matNorm;
    }

    struct Line
    {
        std::vector<float> buf;
        int pos = 0;
        float ratio = 1.0f, len = 0.0f, lenTarget = 0.0f;
        float lfoRate = 1.0f, phase = 0.0f, mod = 0.0f, modStep = 0.0f;
        float rnd = 0.0f, rndTarget = 0.0f, rndSmooth = 0.0f;
        uint32_t rndSeed = 1;
        float gain = 0.0f;
        FirstOrderShelf lowShelf, highShelf;
        Allpass ap, ap2;
    };

    double sampleRate = 48000.0;
    int capacity = 4096, n = 16;
    std::array<Line, kMaxLines> lines;
    std::array<float, kMaxLines> inSign {}, outL {}, outR {};
    float apGain = 0.0f, thickness = 0.0f, invBlock = 1.0f / 32.0f;
    float lenGlide = 0.0002f, matNorm = 0.25f, outNorm = 0.25f;
    float energy = 0.0f;
    bool lagrange = false, firstUpdate = true;
};
} // namespace siren
