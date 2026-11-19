#pragma once
// Shared DSP utilities for Siren. Header-only, allocation-free, no JUCE.
// Mirrors the LowKei Audio family helpers (Starfire sf::Common, Nuclear Fission nf::Common) so code can
// move into a shared LowKei core library later without behaviour changes.

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <vector>

#if defined(__SSE__) || defined(_M_X64) || (defined(_M_IX86_FP) && _M_IX86_FP >= 1)
  #include <xmmintrin.h>
  #define SIREN_HAS_SSE 1
#endif

namespace siren
{
constexpr float  kPi     = 3.14159265358979323846f;
constexpr float  kTwoPi  = 2.0f * kPi;
constexpr double kTwoPiD = 6.28318530717958647692;

inline float clampf (float v, float lo, float hi) noexcept { return std::min (hi, std::max (lo, v)); }
inline float lerpf  (float a, float b, float t)   noexcept { return a + (b - a) * t; }
inline float dbToGain (float db) noexcept                  { return std::pow (10.0f, db * 0.05f); }
inline float gainToDb (float g) noexcept                   { return 20.0f * std::log10 (std::max (g, 1.0e-9f)); }
/** Memo check for cached coefficients (avoids -Wfloat-equal on intentional exact compares). */
inline bool differs (float a, float b) noexcept { return std::abs (a - b) > 1.0e-6f; }
inline float semisToRatio (float s) noexcept               { return std::exp2 (s / 12.0f); }

/** True for normal numbers and zero; false for NaN and +/-inf. */
inline bool isFiniteSample (float x) noexcept { return std::isfinite (x); }

/** Coefficient for a one-pole smoother reaching ~63% in `ms` milliseconds. */
inline float onePoleCoef (float ms, double sampleRate) noexcept
{
    const double samples = std::max (1.0, (double) ms * 0.001 * sampleRate);
    return (float) std::exp (-1.0 / samples);
}

/** Sets flush-to-zero / denormals-are-zero for the current scope. */
struct ScopedFlushDenormals
{
#if SIREN_HAS_SSE
    ScopedFlushDenormals() noexcept : prev (_mm_getcsr()) { _mm_setcsr (prev | 0x8040); }
    ~ScopedFlushDenormals() noexcept                      { _mm_setcsr (prev); }
    unsigned int prev;
#endif
};

/** Linear ramp smoother for parameters (avoids zipper noise). */
class Smoother
{
public:
    void prepare (double sampleRate, double rampSeconds) noexcept
    {
        rampLen = std::max (1, (int) (sampleRate * rampSeconds));
        countdown = 0;
        current = target;
    }

    void setImmediate (float v) noexcept { current = target = v; countdown = 0; }

    void setTarget (float v) noexcept
    {
        if (std::abs (v - target) < 1.0e-7f) return; // unchanged: don't restart the ramp
        target = v;
        countdown = rampLen;
        step = (target - current) / (float) rampLen;
    }

    float next() noexcept
    {
        if (countdown <= 0) return target;
        current += step;
        if (--countdown == 0) current = target;
        return current;
    }

    /** Advances `n` samples at once (block-rate users); returns the value after the jump. */
    float skip (int n) noexcept
    {
        if (countdown <= 0) return target;
        if (n >= countdown) { countdown = 0; current = target; return target; }
        current += step * (float) n;
        countdown -= n;
        return current;
    }

    float getTarget() const noexcept    { return target; }
    float getCurrent() const noexcept   { return countdown > 0 ? current : target; }
    bool  isSmoothing() const noexcept  { return countdown > 0; }

private:
    float current = 0.0f, target = 0.0f, step = 0.0f;
    int   rampLen = 1, countdown = 0;
};

/** Declick for a cyclic modulation phase (in cycles). After arm(), the next value's jump
    away from the last one is carried as an offset that decays to zero (~15 ms), so a
    host loop wrap or a restart eases the LFO onto its new grid position instead of
    snapping (a snap moves filters and delay times instantly: an audible click).
    The jump is taken the short way round the cycle. Unarmed, it is an exact pass-through. */
class PhaseGlide
{
public:
    void prepare (double sampleRate, double tauSeconds = 0.015) noexcept
    {
        k = std::exp (-1.0 / std::max (1.0, sampleRate * tauSeconds));
        reset();
    }
    void reset() noexcept { offset = 0.0; last = 0.0; armed = gliding = false; }
    void arm() noexcept   { armed = true; }

    double process (double pos) noexcept
    {
        if (armed)
        {
            double d = last - pos;
            d -= std::round (d);                  // shortest way round: -0.5..0.5 cycles
            offset = d;
            gliding = std::abs (d) > 1.0e-7;
            armed = false;
        }
        double out = pos;
        if (gliding)
        {
            out += offset;
            offset *= k;
            if (std::abs (offset) < 1.0e-7) { offset = 0.0; gliding = false; }
        }
        last = out;
        return out;
    }

private:
    double k = 0.999, offset = 0.0, last = 0.0;
    bool armed = false, gliding = false;
};

/** The same declick for a plain modulation value (no wrap): after arm(), the next
    value continues from the last one and eases onto the new value (~15 ms). */
class ValueGlide
{
public:
    void prepare (double sampleRate, double tauSeconds = 0.015) noexcept
    {
        k = (float) std::exp (-1.0 / std::max (1.0, sampleRate * tauSeconds));
        reset();
    }
    void reset() noexcept { offset = 0.0f; last = 0.0f; armed = gliding = false; }
    void arm() noexcept   { armed = true; }

    float process (float v) noexcept
    {
        if (armed) { offset = last - v; gliding = std::abs (offset) > 1.0e-7f; armed = false; }
        float out = v;
        if (gliding)
        {
            out += offset;
            offset *= k;
            if (std::abs (offset) < 1.0e-7f) { offset = 0.0f; gliding = false; }
        }
        last = out;
        return out;
    }

private:
    float k = 0.999f, offset = 0.0f, last = 0.0f;
    bool armed = false, gliding = false;
};

/** One-pole lowpass follower with separate attack and release (linear magnitude in, linear out). */
class EnvelopeFollower
{
public:
    void prepare (double sr, float attackMs, float releaseMs) noexcept
    {
        sampleRate = sr;
        setTimes (attackMs, releaseMs);
        env = 0.0f;
    }
    void setTimes (float attackMs, float releaseMs) noexcept
    {
        att = onePoleCoef (attackMs, sampleRate);
        rel = onePoleCoef (releaseMs, sampleRate);
    }
    float process (float x) noexcept
    {
        const float a = std::abs (x);
        env = a > env ? a + (env - a) * att : a + (env - a) * rel;
        return env;
    }
    float get() const noexcept { return env; }
    void reset() noexcept { env = 0.0f; }

private:
    double sampleRate = 48000.0;
    float att = 0.9f, rel = 0.999f, env = 0.0f;
};

/** Tiny RT-safe pseudo random generator (xorshift32). Seedable, so effects are repeatable. */
class Random
{
public:
    explicit Random (uint32_t seed = 0x9E3779B9u) noexcept : state (seed ? seed : 1u) {}
    void seed (uint32_t s) noexcept { state = s ? s : 1u; }
    uint32_t nextU32() noexcept
    {
        state ^= state << 13; state ^= state >> 17; state ^= state << 5;
        return state;
    }
    /** Uniform in [0, 1). */
    float unipolar() noexcept { return (float) ((nextU32() >> 8) * (1.0 / 16777216.0)); }
    /** Uniform in [-1, 1). */
    float bipolar() noexcept  { return unipolar() * 2.0f - 1.0f; }
private:
    uint32_t state;
};

/** Mixes a user seed with a stream id so each random stream is independent but repeatable. */
inline uint32_t streamSeed (uint32_t userSeed, uint32_t stream) noexcept
{
    uint32_t h = userSeed * 0x9E3779B1u ^ (stream + 0x7F4A7C15u) * 0x85EBCA77u;
    h ^= h >> 16; h *= 0x7FEB352Du; h ^= h >> 15; h *= 0x846CA68Bu; h ^= h >> 16;
    return h ? h : 1u;
}

/** tanh soft clip with first-order antiderivative antialiasing (ADAA): no oversampling, no latency. */
class AdaaTanh
{
public:
    float process (float x) noexcept
    {
        const float d = x - prev;
        float y;
        if (std::abs (d) < 1.0e-4f)
            y = std::tanh (0.5f * (x + prev));
        else
            y = (logCosh (x) - logCosh (prev)) / d;
        prev = x;
        return y;
    }
    void reset() noexcept { prev = 0.0f; }

private:
    static float logCosh (float x) noexcept
    {
        const float a = std::abs (x);
        // log(cosh(x)) = |x| + log1p(exp(-2|x|)) - log 2 : stable for large |x|
        return a + std::log1p (std::exp (-2.0f * a)) - 0.69314718f;
    }
    float prev = 0.0f;
};

/** Topology-preserving state-variable filter (Cytomic / Simper). Mono. */
class Svf
{
public:
    void prepare (double sr) noexcept { sampleRate = sr; reset(); }
    void reset() noexcept { ic1 = ic2 = 0.0f; }

    void set (float cutoffHz, float q) noexcept
    {
        const float fc = clampf (cutoffHz, 10.0f, (float) (sampleRate * 0.49));
        g  = std::tan (kPi * fc / (float) sampleRate);
        k  = 1.0f / std::max (0.05f, q);
        a1 = 1.0f / (1.0f + g * (g + k));
        a2 = g * a1;
        a3 = g * a2;
    }

    struct Out { float low, band, high; };

    Out process (float v0) noexcept
    {
        const float v3 = v0 - ic2;
        const float v1 = a1 * ic1 + a2 * v3;
        const float v2 = ic2 + a2 * ic1 + a3 * v3;
        ic1 = 2.0f * v1 - ic1;
        ic2 = 2.0f * v2 - ic2;
        return { v2, v1, v0 - k * v1 - v2 };
    }

private:
    double sampleRate = 48000.0;
    float g = 0.1f, k = 1.4f, a1 = 0.0f, a2 = 0.0f, a3 = 0.0f;
    float ic1 = 0.0f, ic2 = 0.0f;
};

/** Hann window value for t in [0, 1]. */
inline float hann (float t) noexcept { return 0.5f - 0.5f * std::cos (kTwoPi * clampf (t, 0.0f, 1.0f)); }

/** Fractional read from a circular buffer (linear interpolation). `delay` in samples behind `writePos`. */
/// Integer and fractional parts are kept apart, so precision does not depend on
/// where the write head is (a float `writePos - delay` loses ~0.01 sample in long buffers).
inline float readFrac (const float* buf, int size, int writePos, float delay) noexcept
{
    const float whole = std::floor (delay);
    const float f     = delay - whole;              // 0..1: weight towards the older sample
    int a = writePos - (int) whole;                 // sample `whole` behind the write head
    while (a < 0) a += size;
    int b = a - 1;                                  // one sample older
    if (b < 0) b += size;
    return buf[a] + (buf[b] - buf[a]) * f;
}

// --- Family additions ----------------------------------------------------------------------

inline float smoothstep (float t) noexcept { t = clampf (t, 0.0f, 1.0f); return t * t * (3.0f - 2.0f * t); }

/** Position-keyed random in [0, 1): the same (seed, index) always gives the same value.
    Used where randomness must follow the timeline (synced steps), so playback == bounce. */
inline float hash01 (uint32_t seed, int64_t index) noexcept
{
    uint64_t h = (uint64_t) index * 0x9E3779B97F4A7C15ull ^ ((uint64_t) seed << 1);
    h ^= h >> 33; h *= 0xFF51AFD7ED558CCDull; h ^= h >> 33; h *= 0xC4CEB9FE1A85EC53ull; h ^= h >> 33;
    return (float) ((h >> 40) * (1.0 / 16777216.0));
}

/** One-pole lowpass (6 dB/oct). Cheap tone shaping and smoothing. */
class OnePole
{
public:
    void prepare (double sr) noexcept { sampleRate = sr; z = 0.0f; }
    void setCutoff (float hz) noexcept
    {
        const float fc = clampf (hz, 5.0f, (float) (sampleRate * 0.45));
        a = std::exp (-kTwoPi * fc / (float) sampleRate);
    }
    float process (float x) noexcept { z = x + (z - x) * a; return z; }
    void reset() noexcept { z = 0.0f; }
    float get() const noexcept { return z; }

private:
    double sampleRate = 48000.0;
    float a = 0.0f, z = 0.0f;
};

/** Fixed-size circular delay line (stereo-agnostic: one channel). Write, then read. */
class DelayLine
{
public:
    void prepare (int maxSamples) { buf.assign ((size_t) std::max (4, maxSamples + 2), 0.0f); pos = 0; }
    void reset() noexcept { std::fill (buf.begin(), buf.end(), 0.0f); pos = 0; }
    void push (float x) noexcept { if (++pos == (int) buf.size()) pos = 0; buf[(size_t) pos] = x; }
    /** Delay in samples behind the newest sample (0 = the sample just pushed). */
    float read (float delay) const noexcept
    {
        return readFrac (buf.data(), (int) buf.size(), pos, clampf (delay, 0.0f, (float) buf.size() - 3.0f));
    }
    float readInt (int delay) const noexcept
    {
        int i = pos - delay;
        while (i < 0) i += (int) buf.size();
        return buf[(size_t) i];
    }
    int capacity() const noexcept { return (int) buf.size() - 3; }

private:
    std::vector<float> buf;
    int pos = 0;
};
/** Cheap, smooth soft clip: |out| <= |in| for every input, and slope 1 at zero.
    Inside a feedback loop it can only take energy away, never add it. */
inline float softClip (float x) noexcept
{
    const float a = std::abs (x);
    if (a < 0.5f) return x;
    // 0.5 + (a - 0.5) / (1 + (a - 0.5) * 1.6): continuous slope at 0.5, saturates at ~1.125.
    const float over = a - 0.5f;
    const float y = 0.5f + over / (1.0f + over * 1.6f);
    return x < 0.0f ? -y : y;
}

/** 4-point (3rd-order) Lagrange read from a circular buffer, `delay` >= 1 samples behind
    `writePos`. Its magnitude response never exceeds 1 for fractions in the centre interval,
    so it is safe inside feedback loops, and it keeps far more top end than linear reads. */
inline float readLagrange (const float* buf, int size, int writePos, float delay) noexcept
{
    const float whole = std::floor (delay);
    const float d = delay - whole;                 // 0..1 towards the older sample
    int i1 = writePos - (int) whole;               // x[n - whole]
    while (i1 < 0) i1 += size;
    int i0 = i1 + 1; if (i0 >= size) i0 -= size;   // one newer
    int i2 = i1 - 1; if (i2 < 0) i2 += size;       // one older
    int i3 = i2 - 1; if (i3 < 0) i3 += size;       // two older
    const float xm1 = buf[i0], x0 = buf[i1], x1 = buf[i2], x2 = buf[i3];
    // Lagrange weights for points at -1, 0, 1, 2 evaluated at d.
    const float dm1 = d + 1.0f, dm2 = d - 1.0f, dm3 = d - 2.0f;
    const float c0 = -d * dm2 * dm3 / 6.0f;
    const float c1 = dm1 * dm2 * dm3 / 2.0f;
    const float c2 = -dm1 * d * dm3 / 2.0f;
    const float c3 = dm1 * d * dm2 / 6.0f;
    return c0 * xm1 + c1 * x0 + c2 * x1 + c3 * x2;
}

/** First-order shelf (bilinear, pre-warped). Magnitude moves monotonically between its DC
    gain and its Nyquist gain, so the loss filters built from it can never overshoot. */
class FirstOrderShelf
{
public:
    /** Low shelf: `dcGain` below `hz`, unity above. */
    void setLow (float hz, float dcGain, double sr) noexcept  { design (hz, sr, 1.0f, dcGain); }
    /** High shelf: unity below `hz`, `nyqGain` above. */
    void setHigh (float hz, float nyqGain, double sr) noexcept { design (hz, sr, nyqGain, 1.0f); }
    float process (float x) noexcept
    {
        const float y = n0 * x + s1;
        s1 = n1 * x - d1 * y;
        return y;
    }
    void reset() noexcept { s1 = 0.0f; }

    /** Magnitude at `hz` (for displays that must match the DSP exactly). */
    float magnitude (float hz, double sr) const noexcept
    {
        const double w = 2.0 * 3.14159265358979323846 * (double) hz / sr;
        const double cr = std::cos (w), ci = -std::sin (w);              // z^-1
        const double nr = n0 + n1 * cr, ni = n1 * ci;
        const double dr = 1.0 + d1 * cr, di = d1 * ci;
        return (float) std::sqrt ((nr * nr + ni * ni) / (dr * dr + di * di));
    }

private:
    // H(s) = (hf * s + dc * w) / (s + w), bilinear with K = tan(pi f / fs).
    void design (float hz, double sr, float hf, float dc) noexcept
    {
        const float K = std::tan (kPi * clampf (hz, 10.0f, (float) (sr * 0.45)) / (float) sr);
        const float a0 = 1.0f + K;
        n0 = (hf + dc * K) / a0;
        n1 = (dc * K - hf) / a0;
        d1 = (K - 1.0f) / a0;
    }
    float n0 = 1.0f, n1 = 0.0f, d1 = 0.0f, s1 = 0.0f;
};

/** Schroeder allpass on its own delay buffer (integer delay). Lossless: magnitude exactly 1. */
class Allpass
{
public:
    void prepare (int maxDelay) { buf.assign ((size_t) std::max (2, maxDelay + 1), 0.0f); pos = 0; delay = std::min (delay, (int) buf.size() - 1); }
    void reset() noexcept { std::fill (buf.begin(), buf.end(), 0.0f); pos = 0; }
    void setDelay (int samples) noexcept { delay = std::clamp (samples, 1, (int) buf.size() - 1); }
    int  getDelay() const noexcept { return delay; }
    float process (float x, float g) noexcept
    {
        int r = pos - delay; if (r < 0) r += (int) buf.size();
        const float d = buf[(size_t) r];
        const float v = x + g * d;
        buf[(size_t) pos] = v;
        if (++pos == (int) buf.size()) pos = 0;
        return d - g * v;
    }

private:
    std::vector<float> buf { 0.0f, 0.0f };
    int pos = 0, delay = 1;
};

} // namespace siren
