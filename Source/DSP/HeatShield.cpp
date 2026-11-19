#include "HeatShield.h"

namespace siren
{
void HeatShield::prepare (double sampleRate)
{
    lookahead   = std::max (1, (int) std::lround (sampleRate * kLookaheadMs * 0.001));
    ceiling     = dbToGain (kCeilingDb);
    releaseCoef = std::exp (-1.0 / std::max (1.0, (double) kReleaseMs * 0.001 * sampleRate));

    delayL.assign ((size_t) lookahead, 0.0f);
    delayR.assign ((size_t) lookahead, 0.0f);
    dqCap = lookahead + 2;
    dqVal.assign ((size_t) dqCap, 1.0f);
    dqIdx.assign ((size_t) dqCap, 0);
    box.assign ((size_t) lookahead, 1.0f);
    nonFinite = 0;
    reset();
}

void HeatShield::reset() noexcept
{
    std::fill (delayL.begin(), delayL.end(), 0.0f);
    std::fill (delayR.begin(), delayR.end(), 0.0f);
    std::fill (box.begin(), box.end(), 1.0f);
    delayPos = boxPos = 0;
    dqHead = dqTail = 0; // dqTail = number of entries
    sampleIndex = 0;
    boxSum = (double) lookahead;
    env = 1.0;
}

float HeatShield::slidingMinPush (float g) noexcept
{
    // Deque stored as (head, count) over a ring of dqCap entries; values increase head -> back.
    auto at = [this] (int k) { return (dqHead + k) % dqCap; };

    while (dqTail > 0 && dqVal[(size_t) at (dqTail - 1)] >= g) --dqTail;   // drop larger tail entries
    dqVal[(size_t) at (dqTail)] = g;
    dqIdx[(size_t) at (dqTail)] = sampleIndex;
    ++dqTail;

    while (dqIdx[(size_t) dqHead] < sampleIndex - lookahead)             // expire entries older than the window
    {
        dqHead = (dqHead + 1) % dqCap;
        --dqTail;
    }
    return dqVal[(size_t) dqHead];
}

void HeatShield::process (float* l, float* r, int n, bool enabled) noexcept
{
    float blockMin = 1.0f;
    const float inv = 1.0f / (float) lookahead;

    for (int i = 0; i < n; ++i)
    {
        float xl = l[i], xr = r[i];
        if (! isFiniteSample (xl)) { xl = 0.0f; ++nonFinite; }
        if (! isFiniteSample (xr)) { xr = 0.0f; ++nonFinite; }

        // Required gain for this incoming sample, then the minimum over the window.
        const float peak = std::max (std::abs (xl), std::abs (xr));
        const float req  = (enabled && peak > ceiling) ? ceiling / peak : 1.0f;
        const float m    = slidingMinPush (req);
        ++sampleIndex;

        // Instant attack, one-pole release (env never rises above m).
        env = ((double) m < env) ? (double) m : (double) m - ((double) m - env) * releaseCoef;
        const float envF = (float) env;

        // Box filter over the lookahead: smooth gain ramp that reaches full reduction in time.
        boxSum += (double) envF - (double) box[(size_t) boxPos];
        box[(size_t) boxPos] = envF;
        if (++boxPos == lookahead)
        {
            boxPos = 0;
            double exact = 0.0; // re-sum once per window to cancel float drift
            for (const float g : box) exact += g;
            boxSum = exact;
        }
        const float gain = (float) boxSum * inv;

        // Lookahead delay: output the sample that entered `lookahead` samples ago.
        float yl = delayL[(size_t) delayPos], yr = delayR[(size_t) delayPos];
        delayL[(size_t) delayPos] = xl;
        delayR[(size_t) delayPos] = xr;
        if (++delayPos == lookahead) delayPos = 0;

        if (enabled)
        {
            yl = clampf (yl * gain, -ceiling, ceiling);
            yr = clampf (yr * gain, -ceiling, ceiling);
            blockMin = std::min (blockMin, gain);
        }
        else
        {
            yl = clampf (yl, -kEmergencyCeiling, kEmergencyCeiling);
            yr = clampf (yr, -kEmergencyCeiling, kEmergencyCeiling);
        }
        l[i] = yl;
        r[i] = yr;
    }

    // Meter hand-off: keep the deepest reduction until the UI reads it.
    const float db = gainToDb (blockMin);
    if (db < reductionDb.load (std::memory_order_relaxed))
        reductionDb.store (db, std::memory_order_relaxed);
}

float HeatShield::takeReductionDb() noexcept
{
    return reductionDb.exchange (0.0f, std::memory_order_relaxed);
}
} // namespace siren
