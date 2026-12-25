#pragma once
// Siren 1.2.0 motion: three effects on the stack, each one bypassed completely when off.
//
//   PulseGate  - a tempo-locked 16-step gate per voice lane (Voices 1-4, Undertone). Each step
//                has a level (0 = closed). Rate 1/8, 1/16, 1/16 triplet or 1/32; Swing delays
//                the off-beat steps; Smooth rounds each step's edges; Depth blends to open.
//   Freezer    - Hold. Keeps the last 1.5 s of the harmonies; on Hold it takes the loudest
//                400 ms of it and plays it back as overlapping, randomly placed Hann grains:
//                a sustained pad of the chord that was sung, while the lead goes on.
//   ThrowBus   - when the vocal stops (or on THROW), the stack's last word goes into a
//                tempo-synced echo with feedback, tone and ping-pong. The word is written
//                into the delay line behind its write position, where it is still unread: its
//                first echo comes exactly one delay time after the word was sung.
//
// All three are deterministic (seeded hashes, absolute song time) and allocation-free once
// prepared.
#include "Common.h"
#include <array>
#include <vector>

namespace siren
{
inline constexpr int kPulseLanes = 6;   // Voices 1-4, the Undertone and (1.3.0) the Vocoder
inline constexpr int kPulseLanesIn12 = 5; // sessions and presets from 1.2 have no Vocoder lane
inline constexpr int kPulseSteps = 16;

/** The Pulse pattern: one level (0..1) per step and lane. Session data (and user presets). */
struct PulsePattern
{
    std::array<std::array<float, kPulseSteps>, kPulseLanes> step {};
    bool operator== (const PulsePattern& o) const noexcept { return step == o.step; }
    bool operator!= (const PulsePattern& o) const noexcept { return ! (*this == o); }
};

/** The Pulse pattern presets (the editor's menu and the Easy view's Pattern). */
struct PulsePreset { const char* name; std::array<const char*, kPulseLanes> lanes; };
// One character per step: '-' closed, '1'..'9' level 10%..90%, 'x' full.
inline constexpr PulsePreset kPulsePresets[] = {
    { "Straight 8ths",  { "x-x-x-x-x-x-x-x-", "x-x-x-x-x-x-x-x-", "x-x-x-x-x-x-x-x-", "x-x-x-x-x-x-x-x-", "x-x-x-x-x-x-x-x-", "x-x-x-x-x-x-x-x-" } },
    { "16th Stabs",     { "xx-xx-xx-xx-xx-x", "xx-xx-xx-xx-xx-x", "xx-xx-xx-xx-xx-x", "xx-xx-xx-xx-xx-x", "x---x---x---x---", "xx-xx-xx-xx-xx-x" } },
    { "Offbeat Chops",  { "--x---x---x---x-", "--x---x---x---x-", "--x---x---x---x-", "--x---x---x---x-", "x---x---x---x---", "--x---x---x---x-" } },
    { "Trance Gate",    { "x-xxx-xxx-x-xx-x", "x-xxx-xxx-x-xx-x", "x-xxx-xxx-x-xx-x", "x-xxx-xxx-x-xx-x", "x-xxx-xxx-x-xx-x", "x-xxx-xxx-x-xx-x" } },
    { "Call & Answer",  { "xxxxxxxx--------", "--------xxxxxxxx", "xxxxxxxx--------", "--------xxxxxxxx", "xxxxxxxxxxxxxxxx", "xxxxxxxx--------" } },
    { "Ladder",         { "x---x---x---x---", "-x---x---x---x--", "--x---x---x---x-", "---x---x---x---x", "x-------x-------", "x---x---x---x---" } },
    { "Dotted Pump",    { "x--x--x--x--x-x-", "x--x--x--x--x-x-", "x--x--x--x--x-x-", "x--x--x--x--x-x-", "x--x--x--x--x-x-", "x--x--x--x--x-x-" } },
    { "Swell",          { "1234567x1234567x", "1234567x1234567x", "1234567x1234567x", "1234567x1234567x", "xxxxxxxxxxxxxxxx", "1234567x1234567x" } },
    // 1.3.0 (appended: sessions and presets name patterns by index)
    { "Every Step",     { "xxxxxxxxxxxxxxxx", "xxxxxxxxxxxxxxxx", "xxxxxxxxxxxxxxxx", "xxxxxxxxxxxxxxxx", "xxxxxxxxxxxxxxxx", "xxxxxxxxxxxxxxxx" } },
    { "Accent Arp",     { "x7x7x7x7x7x7x7x7", "x7x7x7x7x7x7x7x7", "x7x7x7x7x7x7x7x7", "x7x7x7x7x7x7x7x7", "x---x---x---x---", "x-x-x-x-x-x-x-x-" } },
};
inline constexpr int kNumPulsePresets = (int) (sizeof (kPulsePresets) / sizeof (kPulsePresets[0]));

inline PulsePattern pulsePreset (int index) noexcept
{
    PulsePattern p;
    const auto& pr = kPulsePresets[(size_t) std::clamp (index, 0, kNumPulsePresets - 1)];
    for (int l = 0; l < kPulseLanes; ++l)
        for (int s = 0; s < kPulseSteps; ++s)
        {
            const char c = pr.lanes[(size_t) l][s];
            p.step[(size_t) l][(size_t) s] = c == 'x' ? 1.0f : (c >= '1' && c <= '9') ? 0.1f * (float) (c - '0') : 0.0f;
        }
    return p;
}

inline constexpr int kNumPulseRates = 4;
inline constexpr double kPulseStepsPerBeat[kNumPulseRates] = { 2.0, 4.0, 6.0, 8.0 };   // 1/8, 1/16, 1/16T, 1/32

/** 1.3.0 Arp: the order the harmony voices play in, one per step. */
inline constexpr int kNumArpOrders = 5;   // Up, Down, Up-Down, Random, Played
inline constexpr int kArpVoices = 4;      // the harmony voices (lanes 0-3)

class PulseGate
{
public:
    void prepare (double sampleRate) noexcept { fs = sampleRate; reset(); }
    void reset() noexcept { g.fill (1.0f); }
    void set (const PulsePattern& p, int rate, float swing, float smoothMs, float depth) noexcept
    {
        pattern = p;
        stepsPerBeat = kPulseStepsPerBeat[(size_t) std::clamp (rate, 0, kNumPulseRates - 1)];
        swingFrac = clampf (swing, 0.0f, 1.0f) * (1.0f / 3.0f);   // up to a third of a step late
        coeff = 1.0f - std::exp (-1.0f / (std::max (0.5f, smoothMs) * 0.001f * (float) fs));
        amount = clampf (depth, 0.0f, 1.0f);
    }
    /** 1.3.0 Arp: `on` switches the harmony lanes (0-3) from Gate to Arp. `byPitch` lists the
        voices that sing, lowest first; `byNumber` the same voices in Voice 1-4 order. */
    void setArp (bool on, int order, float gate, const int* byPitch, const int* byNumber, int count) noexcept
    {
        arpOn = on;
        arpOrder = std::clamp (order, 0, kNumArpOrders - 1);
        arpGate = clampf (gate, 0.05f, 1.0f);
        arpCount = std::clamp (count, 0, kArpVoices);
        for (int i = 0; i < arpCount; ++i) { arpPitch[(size_t) i] = byPitch[i]; arpNumber[(size_t) i] = byNumber[i]; }
    }

    /** The step level of each lane at song position `ppq` (as heard), then smoothed. */
    const std::array<float, kPulseLanes>& next (double ppq) noexcept
    {
        const double abs = ppq * stepsPerBeat;
        const double bar = std::floor (abs / (double) kPulseSteps) * (double) kPulseSteps;
        const double pos = abs - bar;   // 0..16
        int s = (int) pos;
        double frac = pos - (double) s;
        // Swing: an odd step starts late; until then the even step before it carries on.
        if ((s & 1) == 1 && frac < (double) swingFrac) { s -= 1; frac += 1.0; }
        s = std::clamp (s, 0, kPulseSteps - 1);
        const int arpVoice = arpOn ? arpVoiceAt ((long long) bar + s, s, frac) : -1;
        for (int l = 0; l < kPulseLanes; ++l)
        {
            float lvl = pattern.step[(size_t) l][(size_t) s];
            if (arpOn && l < kArpVoices && l != arpVoice) lvl = 0.0f;   // Arp: one voice per step
            const float want = 1.0f - amount * (1.0f - lvl);
            g[(size_t) l] += (want - g[(size_t) l]) * coeff;
        }
        return g;
    }

    /** The voice the Arp plays at song position `ppq` (-1 between notes), for the editor. */
    int arpVoiceAtPpq (double ppq) const noexcept
    {
        const double abs = ppq * stepsPerBeat;
        const double bar = std::floor (abs / (double) kPulseSteps) * (double) kPulseSteps;
        int s = (int) (abs - bar);
        double frac = abs - bar - (double) s;
        if ((s & 1) == 1 && frac < (double) swingFrac) { s -= 1; frac += 1.0; }
        s = std::clamp (s, 0, kPulseSteps - 1);
        return arpVoiceAt ((long long) bar + s, s, frac);
    }

    /** The voice the Arp plays on step `n` (counted from the song start), or -1 between notes. */
    int arpVoiceAt (long long n, int stepInBar, double frac) const noexcept
    {
        if (arpCount <= 0) return -1;
        // A note lasts Gate of its step (an even step before a swung one is longer).
        const double len = ((stepInBar & 1) == 0) ? 1.0 + (double) swingFrac : 1.0 - (double) swingFrac;
        if (frac >= (double) arpGate * len) return -1;
        const int c = arpCount;
        const long long k = n < 0 ? 0 : n;
        switch (arpOrder)
        {
            case 0: return arpPitch[(size_t) (k % c)];                     // Up
            case 1: return arpPitch[(size_t) (c - 1 - (int) (k % c))];     // Down
            case 2:                                                        // Up-Down (no repeated ends)
            {
                if (c == 1) return arpPitch[0];
                const int period = 2 * c - 2, i = (int) (k % period);
                return arpPitch[(size_t) (i < c ? i : period - i)];
            }
            case 3:                                                        // Random (repeatable; never twice in a row)
            {
                // Each cycle of `c` steps plays every voice once, in an order shuffled from the cycle
                // number; a cycle never starts on the voice the last one ended on.
                if (c == 2) return arpPitch[(size_t) (k % 2)];
                const long long cycle = k / c;
                const auto perm = [this, c] (long long j)
                {
                    std::array<int, kArpVoices> o {};
                    for (int i = 0; i < c; ++i) o[(size_t) i] = i;
                    std::uint32_t h = (std::uint32_t) (j * 2654435761LL) ^ 0x9e3779b9u;
                    for (int i = c - 1; i > 0; --i)
                    {
                        h ^= h >> 15; h *= 0x85ebca6bu; h ^= h >> 13; h *= 0xc2b2ae35u; h ^= h >> 16;
                        std::swap (o[(size_t) i], o[(size_t) (h % (std::uint32_t) (i + 1))]);
                    }
                    return o;
                };
                auto o = perm (cycle);
                if (cycle > 0 && o[0] == perm (cycle - 1)[(size_t) (c - 1)]) std::swap (o[0], o[1]);
                return arpPitch[(size_t) o[(size_t) (k % c)]];
            }
            default: return arpNumber[(size_t) (k % c)];                   // Played (Voice 1, 2, 3, 4)
        }
    }
    int stepAt (double ppq) const noexcept
    {
        double pos = ppq * stepsPerBeat;
        pos -= std::floor (pos / (double) kPulseSteps) * (double) kPulseSteps;
        return std::clamp ((int) pos, 0, kPulseSteps - 1);
    }

private:
    double fs = 48000.0, stepsPerBeat = 4.0;
    float swingFrac = 0.0f, coeff = 0.1f, amount = 1.0f;
    PulsePattern pattern;
    std::array<float, kPulseLanes> g {};
    bool arpOn = false;
    int arpOrder = 0, arpCount = 0;
    float arpGate = 0.8f;
    std::array<int, kArpVoices> arpPitch {}, arpNumber {};
};

class Freezer
{
public:
    void prepare (double sampleRate)
    {
        fs = sampleRate;
        ringLen = (int) (fs * 1.5);
        ringL.assign ((size_t) ringLen, 0.0f);
        ringR.assign ((size_t) ringLen, 0.0f);
        winLen = (int) (fs * 0.4);
        capL.assign ((size_t) winLen, 0.0f);
        capR.assign ((size_t) winLen, 0.0f);
        grainLen = (int) (fs * 0.09);
        hop = grainLen / kGrains;
        fadeStep = 1.0f / (0.08f * (float) fs);
        reset();
    }
    void reset() noexcept
    {
        std::fill (ringL.begin(), ringL.end(), 0.0f);
        std::fill (ringR.begin(), ringR.end(), 0.0f);
        w = 0;
        held = false;
        x = 0.0f;
        grains.fill ({});
        clock = 0;
        count = 0;
    }
    /** How far the pad has taken over from the live harmonies (0..1). */
    float amount() const noexcept { return x; }
    bool isActive() const noexcept { return held || x > 0.0f; }

    /** One sample: records the live harmonies, and returns the pad (already scaled by amount()). */
    void process (float inL, float inR, bool hold, float& outL, float& outR) noexcept
    {
        ringL[(size_t) w] = inL;
        ringR[(size_t) w] = inR;
        if (++w == ringLen) w = 0;
        if (hold && ! held) capture();
        held = hold;
        x = clampf (x + (held ? fadeStep : -fadeStep), 0.0f, 1.0f);
        outL = outR = 0.0f;
        if (x <= 0.0f) return;
        if (clock-- <= 0)
        {
            clock = hop;
            auto& gr = grains[(size_t) (count % kGrains)];
            gr.start = (int) (hash01 (0x5EEDu, count) * (float) (winLen - grainLen));
            gr.pos = 0;
            gr.on = true;
            ++count;
        }
        float l = 0.0f, r = 0.0f;
        for (auto& gr : grains)
        {
            if (! gr.on) continue;
            const float wnd = hann ((float) gr.pos / (float) grainLen);
            l += wnd * capL[(size_t) (gr.start + gr.pos)];
            r += wnd * capR[(size_t) (gr.start + gr.pos)];
            if (++gr.pos >= grainLen) gr.on = false;
        }
        // Four overlapping Hann grains from unrelated places: keep the live level (RMS).
        constexpr float kNorm = 0.8165f;   // 1 / sqrt (4 x 0.375)
        outL = l * kNorm * x;
        outR = r * kNorm * x;
    }

private:
    static constexpr int kGrains = 4;
    struct Grain { int start = 0, pos = 0; bool on = false; };
    void capture() noexcept
    {
        // The loudest 400 ms of the last 1.5 s, in 50 ms hops (the chord that was sung).
        const int step = (int) (fs * 0.05);
        double best = -1.0;
        int bestAt = 0;
        for (int start = 0; start + winLen <= ringLen; start += step)
        {
            double e = 0.0;
            for (int k = 0; k < winLen; k += 16)
            {
                const int i = (w + start + k) % ringLen;   // w is the oldest sample
                e += (double) ringL[(size_t) i] * ringL[(size_t) i] + (double) ringR[(size_t) i] * ringR[(size_t) i];
            }
            if (e > best) { best = e; bestAt = start; }
        }
        for (int k = 0; k < winLen; ++k)
        {
            const int i = (w + bestAt + k) % ringLen;
            capL[(size_t) k] = ringL[(size_t) i];
            capR[(size_t) k] = ringR[(size_t) i];
        }
        clock = 0;
    }

    double fs = 48000.0;
    std::vector<float> ringL, ringR, capL, capR;
    int ringLen = 1, winLen = 1, grainLen = 1, hop = 1, w = 0, clock = 0;
    std::int64_t count = 0;
    bool held = false;
    float x = 0.0f, fadeStep = 0.001f;
    std::array<Grain, kGrains> grains {};
};

inline constexpr int kNumThrowTimes = 7;
inline constexpr double kThrowBeats[kNumThrowTimes] = { 0.25, 1.0 / 3.0, 0.5, 0.75, 1.0, 1.5, 2.0 };   // 1/16 .. 1/2
inline constexpr int kNumThrowWords = 3;
inline constexpr double kThrowWordBeats[kNumThrowWords] = { 0.25, 0.5, 1.0 };                          // 1/16, 1/8, 1/4

class ThrowBus
{
public:
    void prepare (double sampleRate)
    {
        fs = sampleRate;
        // 8 s: a slot is written, read one delay later (2.5 s at most), and cleared 3 s before
        // it is written again, so a throw pushed later (up to ~1.2 s) is never cleared away.
        len = (int) (fs * 8.0);
        clearAhead = (int) (fs * 3.0);
        bufL.assign ((size_t) len, 0.0f);
        bufR.assign ((size_t) len, 0.0f);
        sendLen = (int) (fs * 2.0);
        sendL.assign ((size_t) sendLen, 0.0f);
        sendR.assign ((size_t) sendLen, 0.0f);
        tone.prepare (fs);
        toneR.prepare (fs);
        hp.prepare (fs);
        hpR.prepare (fs);
        hp.set (180.0f, 0.7071f);
        hpR.set (180.0f, 0.7071f);
        reset();
    }
    void reset() noexcept
    {
        std::fill (bufL.begin(), bufL.end(), 0.0f);
        std::fill (bufR.begin(), bufR.end(), 0.0f);
        std::fill (sendL.begin(), sendL.end(), 0.0f);
        std::fill (sendR.begin(), sendR.end(), 0.0f);
        w = sw = 0;
        tone.reset(); toneR.reset(); hp.reset(); hpR.reset();
        lastTone = -1.0f;
        tail = 0;
    }
    void set (double ppqPerSample, int time, float feedback, float toneAmt, bool pingPong, int word) noexcept
    {
        const double beats = kThrowBeats[(size_t) std::clamp (time, 0, kNumThrowTimes - 1)];
        delay = std::clamp ((int) std::lround (beats / std::max (1.0e-9, ppqPerSample)), 64, (int) (fs * 2.5));
        wordLen = std::clamp ((int) std::lround (kThrowWordBeats[(size_t) std::clamp (word, 0, kNumThrowWords - 1)]
                                                 / std::max (1.0e-9, ppqPerSample)), (int) (fs * 0.05), (int) (fs * 1.0));
        fb = clampf (feedback, 0.0f, 0.9f);
        ping = pingPong;
        if (std::abs (toneAmt - lastTone) > 1.0e-4f)
        {
            lastTone = toneAmt;
            const float fc = 1500.0f * std::pow (8.0f, clampf (toneAmt, 0.0f, 1.0f));   // 1.5 .. 12 kHz
            tone.set (fc, 0.7071f);
            toneR.set (fc, 0.7071f);
        }
    }
    /** Throws the last `word` of the send, sung up to `agoSamples` before now. */
    void trigger (int agoSamples) noexcept
    {
        const int n = wordLen;
        const int end = std::clamp (agoSamples, 0, sendLen - n - 1);
        // Echo k of a sample sung at time s plays at s + k * delay. Its position in the delay
        // line, behind the write head, must still be unread (newer than delay samples ago):
        // if the word is older than that (a short delay), the whole throw is pushed later.
        const int oldest = end + n;                  // samples ago of the word's first sample
        const int late = std::max (0, oldest - (delay - 32));
        for (int k = 0; k < n; ++k)
        {
            const int ago = end + n - 1 - k;         // samples ago of this word sample
            const float wnd = std::min (1.0f, std::min ((float) k, (float) (n - 1 - k)) / (0.006f * (float) fs));
            const int si = ((sw - 1 - ago) % sendLen + sendLen) % sendLen;
            const int di = ((w - 1 - ago + late) % len + len) % len;
            const float ml = sendL[(size_t) si] * wnd, mr = sendR[(size_t) si] * wnd;
            if (ping) { bufL[(size_t) di] += 0.5f * (ml + mr); }    // ping-pong starts left
            else { bufL[(size_t) di] += ml; bufR[(size_t) di] += mr; }
        }
        tail = (int) (fs * 0.5) + delay * 40;
    }
    bool isActive() const noexcept { return tail > 0; }

    /** One sample: records the send, returns the echoes. */
    void process (float inL, float inR, float& outL, float& outR) noexcept
    {
        sendL[(size_t) sw] = inL;
        sendR[(size_t) sw] = inR;
        if (++sw == sendLen) sw = 0;
        const int ri = (w - delay + len) % len;
        const float yl = bufL[(size_t) ri], yr = bufR[(size_t) ri];
        // Feedback: darker and thinner each pass; ping-pong swaps the sides.
        const float fl = hp.process (tone.process (yl).low).high * fb;
        const float fr = hpR.process (toneR.process (yr).low).high * fb;
        bufL[(size_t) w] += ping ? fr : fl;
        bufR[(size_t) w] += ping ? fl : fr;
        const int clearAt = (w + clearAhead) % len;   // long read, never written yet: empty it
        outL = yl;
        outR = yr;
        if (++w == len) w = 0;
        bufL[(size_t) clearAt] = bufR[(size_t) clearAt] = 0.0f;
        if (tail > 0) --tail;
    }

private:
    double fs = 48000.0;
    std::vector<float> bufL, bufR, sendL, sendR;
    int len = 1, sendLen = 1, w = 0, sw = 0, delay = 4800, wordLen = 4800, tail = 0, clearAhead = 1;
    float fb = 0.4f, lastTone = -1.0f;
    bool ping = true;
    Svf tone, toneR, hp, hpR;
};
} // namespace siren
