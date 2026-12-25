#include "ChordListener.h"

namespace siren
{
namespace
{
    float pearson (const std::array<float, 12>& a, const std::array<float, 12>& b, int rot) noexcept
    {
        float ma = 0.0f, mb = 0.0f;
        for (int i = 0; i < 12; ++i) { ma += a[(size_t) i]; mb += b[(size_t) i]; }
        ma /= 12.0f; mb /= 12.0f;
        float num = 0.0f, da = 0.0f, db = 0.0f;
        for (int i = 0; i < 12; ++i)
        {
            const float x = a[(size_t) pc (i + rot)] - ma, y = b[(size_t) i] - mb;
            num += x * y; da += x * x; db += y * y;
        }
        return da > 1.0e-12f && db > 1.0e-12f ? num / std::sqrt (da * db) : 0.0f;
    }

    void normaliseMax (std::array<float, 12>& c) noexcept
    {
        float m = 0.0f;
        for (float v : c) m = std::max (m, v);
        if (m > 1.0e-12f) for (auto& v : c) v /= m;
    }
}

int estimateKey (const std::array<float, 12>& chroma, float& score) noexcept
{
    float total = 0.0f;
    for (float v : chroma) total += v;
    score = 0.0f;
    if (total <= 1.0e-9f) return -1;
    int best = -1;
    float bestR = -2.0f;
    for (int root = 0; root < 12; ++root)
        for (int minor = 0; minor < 2; ++minor)
        {
            const float r = pearson (chroma, minor ? kMinorProfile : kMajorProfile, root);
            if (r > bestR) { bestR = r; best = root + 12 * minor; }
        }
    score = bestR;
    return best;
}

void ChordListener::prepare (double sampleRate)
{
    fs = sampleRate;
    decim = std::max (1, (int) std::lround (fs / 12000.0));
    fsd = fs / decim;
    for (auto* f : { &aa1, &aa2 }) { f->prepare (fs); f->set ((float) (fsd * 0.42), 0.7071f); }
    ring.assign (kFftSize, 0.0f);
    window.resize (kFftSize);
    for (int i = 0; i < kFftSize; ++i) window[(size_t) i] = 0.5f - 0.5f * std::cos (kTwoPi * (float) i / (float) kFftSize);
    mag.assign (kFftSize / 2 + 1, 0.0f);
    prevMag.assign (kFftSize / 2 + 1, 0.0f);
    vibSmooth.assign (1290, 0.0f);
    buf.assign (kFftSize, {});
    fft.prepare (kFftSize);
    reset();
}

void ChordListener::reset() noexcept
{
    aa1.reset(); aa2.reset();
    std::fill (ring.begin(), ring.end(), 0.0f);
    nDec = 0; phase = 0; hopCount = 0;
    chromaS.fill (0.0f); longChroma.fill (0.0f); bassS.fill (0.0f);
    tuneRe = 1.0f; tuneIm = 0.0f;
    cleanTuneRe = 1.0f; cleanTuneIm = 0.0f;
    pending = 0; pendingCount = 0; silentFrames = 0; keyPending = -1; keyPendingCount = 0;
    frames = 0;
    lastFrameTonality = 0.0f;
    result = {};
}

bool ChordListener::push (const float* x, int n) noexcept
{
    bool any = false;
    for (int i = 0; i < n; ++i)
    {
        const float y = aa2.process (aa1.process (x[i]).low).low;
        if (++phase < decim) continue;
        phase = 0;
        ring[(size_t) (nDec & (kFftSize - 1))] = y;
        ++nDec;
        if (++hopCount < kHop) continue;
        hopCount = 0;
        analyse();
        any = true;
    }
    return any;
}

float ChordListener::scoreChord (int id, const std::array<float, 12>& chroma, const std::array<float, 12>& bass) noexcept
{
    if (id <= 0 || id > kNumChords) return 0.0f;
    const auto& t = kChordTypes[(size_t) chordType (id)];
    const int root = chordRoot (id);
    float dot = 0.0f, ww = 0.0f, cc = 0.0f;
    for (float v : chroma) cc += v * v;
    if (cc <= 1.0e-12f) return 0.0f;
    for (size_t k = 0; k < 4; ++k)
        if (t.tones[k] >= 0)
        {
            dot += t.weight[k] * chroma[(size_t) pc (root + t.tones[k])];
            ww += t.weight[k] * t.weight[k];
        }
    // The bass note usually names the chord (and tells Am7 from C6, E from Em/E5).
    return dot / std::sqrt (ww * cc) + t.prior + 0.08f * bass[(size_t) root];
}

void ChordListener::analyse() noexcept
{
    ++frames;
    if (nDec < kFftSize) return;

    // Window and level.
    double e = 0.0;
    for (int i = 0; i < kFftSize; ++i)
    {
        const float v = ring[(size_t) ((nDec - kFftSize + i) & (kFftSize - 1))];
        e += (double) v * v;
        buf[(size_t) i] = { v * window[(size_t) i], 0.0f };
    }
    const float rms = (float) std::sqrt (e / kFftSize);
    const bool silent = rms < 0.002f;   // about -54 dBFS
    result.signal = ! silent;

    std::array<float, 12> frame {}, bass {};
    if (! silent)
    {
        fft.forward (buf.data());
        const int half = kFftSize / 2;
        for (int k = 0; k <= half; ++k) mag[(size_t) k] = std::abs (buf[(size_t) k]);

        const float binHz = (float) (fsd / kFftSize);
        const int kLo = std::max (2, (int) (38.0f / binHz)), kHi = std::min (half - 2, (int) (2100.0f / binHz));
        float maxMag = 0.0f;
        for (int k = kLo; k <= kHi; ++k) maxMag = std::max (maxMag, mag[(size_t) k]);
        const float absFloor = maxMag * 0.012f;   // -38 dB under the loudest peak

        float tRe = 0.0f, tIm = 0.0f, tW = 0.0f, sW = 0.0f;
        int tN = 0;
        int peakCount = 0;   // 1.2.0
        if (result.vibratoMode) std::fill (vibSmooth.begin(), vibSmooth.end(), 0.0f);
        const float tuneOffset = std::atan2 (tuneIm, tuneRe) / kTwoPi;   // semitones (-0.5..0.5)
        for (int k = kLo; k <= kHi; ++k)
        {
            const float b = mag[(size_t) k];
            if (b < absFloor || b <= mag[(size_t) k - 1] || b < mag[(size_t) k + 1]) continue;
            // Local floor: the mean of the neighbourhood (a peak must stand out of it).
            float local = 0.0f;
            int cnt = 0;
            for (int j = std::max (1, k - 10); j <= std::min (half, k + 10); ++j)
                if (std::abs (j - k) > 1) { local += mag[(size_t) j]; ++cnt; }
            local /= (float) std::max (1, cnt);
            if (b < 1.8f * local) continue;

            const float a = std::log (mag[(size_t) k - 1] + 1.0e-9f), c = std::log (mag[(size_t) k + 1] + 1.0e-9f), m = std::log (b + 1.0e-9f);
            const float den = a - 2.0f * m + c;
            const float delta = std::abs (den) > 1.0e-9f ? clampf (0.5f * (a - c) / den, -0.5f, 0.5f) : 0.0f;
            const float hz = ((float) k + delta) * binHz;
            if (hz < 38.0f) continue;
            const float midiRaw = 69.0f + 12.0f * std::log2 (hz / 440.0f);
            const float w = std::sqrt (b - local);   // compressive: many quiet notes still count
            if (peakCount < kMaxPeaks && hz > 90.0f && hz < 1600.0f)
            {
                const float before = std::max ({ prevMag[(size_t) k - 1], prevMag[(size_t) k], prevMag[(size_t) k + 1] });
                peakMidi[(size_t) peakCount] = midiRaw;
                peakW[(size_t) peakCount] = w;
                peakStill[(size_t) peakCount] = before > 0.0f && std::abs (std::log (b / before)) < 0.173f;
                ++peakCount;
            }

            // Tuning: offset of each clear peak from the nearest semitone (circular mean).
            if (hz > 90.0f && hz < 1600.0f)
            {
                const float dev = midiRaw - std::round (midiRaw);
                tRe += w * std::cos (kTwoPi * dev);
                tIm += w * std::sin (kTwoPi * dev);
                tW += w;
                ++tN;
                // Stationary: the same peak, within 1.5 dB, one hop ago.
                const float before = std::max ({ prevMag[(size_t) k - 1], prevMag[(size_t) k], prevMag[(size_t) k + 1] });
                if (before > 0.0f && std::abs (std::log (b / before)) < 0.173f) sW += w;
            }

            if (result.vibratoMode)
            {
                // 1.2.0: a deep vibrato's note is the centre of its swing. Spread the peak
                // over +-150 cents (a Gaussian, 50 cents wide) and read the summits below.
                const float x = (midiRaw - tuneOffset) * 10.0f;
                const int c = (int) std::lround (x);
                for (int j = -15; j <= 15; ++j)
                {
                    const int bin = c + j;
                    if (bin < 0 || bin >= (int) vibSmooth.size()) continue;
                    const float d = ((float) bin - x) / 5.0f;
                    vibSmooth[(size_t) bin] += w * std::exp (-0.5f * d * d);
                }
                continue;
            }
            const float midi = midiRaw - tuneOffset;
            const float rounded = std::round (midi);
            const float off = std::abs (midi - rounded);
            if (off > 0.42f) continue;   // between two notes: not a note
            const float wt = w * (1.0f - 1.6f * off);
            const int p = pc ((int) rounded);
            if (hz >= 52.0f) frame[(size_t) p] += wt;
            if (hz <= 260.0f) bass[(size_t) p] += wt * (hz < 130.0f ? 1.0f : 0.6f);
        }

        // 1.1.1 tonality: how well this frame's peaks agree on one tuning grid (1 = all on
        // one grid), discounted when there are fewer than kFullPeaks of them (two or three
        // drum partials can agree by chance). Averaged over ~1 s, with hysteresis.
        constexpr int kFullPeaks = 6;
        constexpr float kAvg = 1.0f / 24.0f, kOn = 0.55f, kOff = 0.45f, kFrameForTuning = 0.6f;
        const float coherence = tW > 0.0f ? std::sqrt (tRe * tRe + tIm * tIm) / tW : 0.0f;
        const float gridded = coherence * std::min (1.0f, (float) tN / (float) kFullPeaks);
        const float stationary = tW > 0.0f ? sW / tW : 0.0f;
        // 1.2.0: deep vibrato. Its spectrum splits each note into a pair of peaks about a
        // semitone apart (the two ends of the swing), and a pair at +-50 cents looks exactly
        // like a record tuned a quarter tone off. Share of peak weight with such a partner:
        {
            float paired = 0.0f, all = 0.0f;
            for (int a = 0; a < peakCount; ++a)
            {
                all += peakW[(size_t) a];
                for (int b = 0; b < peakCount; ++b)
                {
                    const float d = std::abs (peakMidi[(size_t) b] - peakMidi[(size_t) a]);
                    if (b == a || d < 0.75f || d > 1.25f || peakW[(size_t) b] < 0.5f * peakW[(size_t) a] || peakW[(size_t) b] > 2.0f * peakW[(size_t) a])
                        continue;
                    // Two notes a semitone apart both sit on the grid, so their midpoint is off
                    // it; a vibrato's two ends sit off the grid with the note's centre on it.
                    // (On A440 or on the tuning learned so far: a deep vibrato may already have
                    // pulled that tuning half a semitone off.)
                    const float mid = 0.5f * (peakMidi[(size_t) a] + peakMidi[(size_t) b]);
                    bool vib = false;
                    for (const float ref : { 0.0f, tuneOffset })
                    {
                        auto offGrid = [ref] (float m) { const float x = m - ref; return std::abs (x - std::round (x)); };
                        vib = vib || (offGrid (peakMidi[(size_t) a]) > 0.3f && offGrid (mid) < 0.2f);
                    }
                    // A vibrato's peaks also move from frame to frame (a detuned record's do not).
                    if (vib && ! (peakStill[(size_t) a] && peakStill[(size_t) b])) { paired += peakW[(size_t) a]; break; }
                }
            }
            const float share = all > 0.0f ? paired / all : 0.0f;
            result.vibrato += (share - result.vibrato) * (1.0f / 24.0f);
        }
        // Hysteresis: on above 0.14, off below 0.07 (measured: anything without vibrato 0.05
        // at most; +-50 cents 0.2, +-60 cents 0.4). Switching on restores the tuning from
        // before the vibrato (which may have pulled it toward a quarter tone).
        if (! result.vibratoMode && result.vibrato > 0.14f)
        {
            result.vibratoMode = true;
            tuneRe = cleanTuneRe;
            tuneIm = cleanTuneIm;
            result.tuningCents = 100.0f * std::atan2 (tuneIm, tuneRe) / kTwoPi;
        }
        else if (result.vibratoMode && result.vibrato < 0.07f) result.vibratoMode = false;
        if (result.vibrato < 0.03f) { cleanTuneRe = tuneRe; cleanTuneIm = tuneIm; }

        if (result.vibratoMode)   // the summits of the spread peaks are the notes
        {
            float top = 0.0f;
            for (float v : vibSmooth) top = std::max (top, v);
            for (int bin = 1; bin + 1 < (int) vibSmooth.size(); ++bin)
            {
                const float v = vibSmooth[(size_t) bin];
                if (v < 0.05f * top || v <= vibSmooth[(size_t) bin - 1] || v < vibSmooth[(size_t) bin + 1]) continue;
                const float midi = (float) bin * 0.1f;
                const float rounded = std::round (midi);
                const float off = std::abs (midi - rounded);
                if (off > 0.42f) continue;
                const float hz = 440.0f * std::exp2 ((midi + tuneOffset - 69.0f) / 12.0f);
                const float wt = v * (1.0f - 1.6f * off);
                const int p = pc ((int) rounded);
                if (hz >= 52.0f) frame[(size_t) p] += wt;
                if (hz <= 260.0f) bass[(size_t) p] += wt * (hz < 130.0f ? 1.0f : 0.6f);
            }
        }
        lastFrameTonality = std::max (gridded, stationary);
        result.tonality += (lastFrameTonality - result.tonality) * kAvg;
        if (result.tonal && result.tonality < kOff) result.tonal = false;
        else if (! result.tonal && result.tonality > kOn) result.tonal = true;

        // Tuning moves slowly (a few seconds): it is a property of the record. 1.1.1: only
        // frames whose notes agree on a grid teach it (a drum hit never moves it).
        if (result.tonal && gridded >= kFrameForTuning && ! result.vibratoMode)
        {
            tuneRe = 0.97f * tuneRe + 0.03f * tRe;
            tuneIm = 0.97f * tuneIm + 0.03f * tIm;
            result.tuningCents = 100.0f * std::atan2 (tuneIm, tuneRe) / kTwoPi;
        }

        std::copy (mag.begin(), mag.end(), prevMag.begin());
        normaliseMax (frame);
        normaliseMax (bass);
        silentFrames = 0;
    }
    else
        ++silentFrames;

    // Smoothing: a short memory for chords, a long one for the key.
    for (int i = 0; i < 12; ++i)
    {
        chromaS[(size_t) i] = silent ? chromaS[(size_t) i] : 0.55f * chromaS[(size_t) i] + 0.45f * frame[(size_t) i];
        bassS[(size_t) i]   = silent ? bassS[(size_t) i]   : 0.55f * bassS[(size_t) i] + 0.45f * bass[(size_t) i];
        if (! silent && result.tonal) longChroma[(size_t) i] += (frame[(size_t) i] - longChroma[(size_t) i]) * (1.0f / 230.0f);
    }

    // 1.1.1: no notes (drums only): no chord and no key, so Beat mode follows the vocal's key.
    if (! silent && ! result.tonal)
    {
        result.chord = 0; result.confidence = 0.0f; pending = 0; pendingCount = 0;
        result.key = -1; result.keyConfidence = 0.0f; keyPending = -1; keyPendingCount = 0;
        return;
    }

    // Silence: hold the last chord ~2 s (a break in the beat), then let go.
    if (silent)
    {
        if (silentFrames * kHop * decim > (int) (2.0 * fs)) { result.chord = 0; result.confidence = 0.0f; pending = 0; pendingCount = 0; }
        return;
    }

    // Best chord for this frame.
    std::array<float, 12> bassN = bassS;
    normaliseMax (bassN);
    int best = 0;
    float bestScore = 0.0f;
    for (int id = 1; id <= kNumChords; ++id)
    {
        const float s = scoreChord (id, chromaS, bassN);
        if (s > bestScore) { bestScore = s; best = id; }
    }
    const float currentScore = result.chord > 0 ? scoreChord (result.chord, chromaS, bassN) : 0.0f;

    if (bestScore < 0.62f) best = 0;   // nothing chord-like (a solo line, a vocal sample)
    if (best == 0 || best == result.chord)
    {
        pendingCount = 0;
        pending = 0;
    }
    else
    {
        if (best == pending) ++pendingCount;
        else { pending = best; pendingCount = 1; }
        // A clearly better chord for long enough takes over; the very first one is taken quickly.
        const bool first = result.chord == 0;
        if (pendingCount >= (first ? std::max (1, framesNeeded - 1) : framesNeeded) && bestScore > currentScore + 0.015f)
        {
            result.chord = best;
            pending = 0;
            pendingCount = 0;
        }
    }
    result.confidence = result.chord > 0 ? clampf (scoreChord (result.chord, chromaS, bassN), 0.0f, 1.0f) : 0.0f;

    // Key (slow, with its own hysteresis).
    float ks = 0.0f;
    const int k = estimateKey (longChroma, ks);
    if (k == result.key || result.key < 0) { result.key = k; keyPendingCount = 0; }
    else
    {
        if (k == keyPending) ++keyPendingCount;
        else { keyPending = k; keyPendingCount = 1; }
        if (keyPendingCount >= 24) { result.key = k; keyPendingCount = 0; }
    }
    result.keyConfidence = ks;
}
} // namespace siren
