#pragma once
// Heat Shield: the output safety stage. A stereo-linked lookahead peak limiter
// plus a hard ceiling clamp and NaN/inf protection. Protects ears and speakers
// from runaway feedback (Collapse at full feedback, Bloom swell, Fusion at full
// drive). Same core as the LowKei family limiter (Nuclear Fission
// "Containment"), but switchable: when the user turns Heat Shield off, the
// limiter stops shaping, yet non-finite samples are still removed and an
// emergency clamp at +12 dBFS still holds, so nothing can explode.
//
// Gain computer: per-sample required gain -> sliding minimum over the lookahead
// window -> instant attack / smooth release -> box filter over the window.
// Every averaged value comes from a window that contains the peak, so the
// applied gain never exceeds what the peak needs: no overshoot by design. The
// final clamp is a belt-and-braces guarantee.
//
// Latency is constant (the lookahead) whether the limiter is on or off, so
// toggling it never shifts timing in the host.

#include "Common.h"

#include <atomic>
#include <vector>

namespace siren
{
class HeatShield
{
public:
    static constexpr float kCeilingDb     = -0.3f;
    static constexpr float kLookaheadMs   = 1.5f;
    static constexpr float kReleaseMs     = 60.0f;
    static constexpr float kEmergencyCeiling = 3.98f;   // +12 dBFS: only reached with the shield off

    void prepare (double sampleRate);
    void reset() noexcept;

    /** In place. `enabled` = false still delays (constant latency), still removes NaN/inf
        and still clamps at kEmergencyCeiling (+12 dBFS). */
    void process (float* l, float* r, int n, bool enabled) noexcept;

    int   getLatencySamples() const noexcept { return lookahead; }
    float getCeilingGain() const noexcept    { return ceiling; }

    /** Deepest gain reduction (dB, <= 0) since the last call. Lock-free, for UI meters. */
    float takeReductionDb() noexcept;

    /** Count of non-finite samples replaced since prepare (diagnostics/tests). */
    int getNonFiniteCount() const noexcept { return nonFinite; }

private:
    float slidingMinPush (float g) noexcept;

    int lookahead = 64;
    float ceiling = 0.966f;
    // The release runs in double: in float, steps near unity fall below half an ulp and the
    // envelope stalls up to ~1e-4 short of 1.0 (a permanent -0.0004 dB, and no exact null).
    double releaseCoef = 0.999, env = 1.0;

    // Delayed signal (ring of `lookahead` samples).
    std::vector<float> delayL, delayR;
    int delayPos = 0;

    // Monotonic deque for the sliding minimum over lookahead + 1 samples.
    std::vector<float>   dqVal;
    std::vector<int64_t> dqIdx;
    int dqHead = 0, dqTail = 0, dqCap = 0;
    int64_t sampleIndex = 0;

    // Box filter (running sum) over the last `lookahead` gain values.
    std::vector<float> box;
    int boxPos = 0;
    double boxSum = 0.0;

    std::atomic<float> reductionDb { 0.0f };
    int nonFinite = 0;
};
} // namespace siren
