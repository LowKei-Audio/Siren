#include "VoiceEngine.h"

namespace siren
{
void VoiceEngine::prepare (double sampleRate)
{
    fs = sampleRate;
    detector.prepare (fs);
    int r = 1;
    while (r < (int) (fs * 0.5)) r <<= 1;
    mask = r - 1;
    in.assign ((size_t) r, 0.0f);
    energyRing.assign ((size_t) r, 0.0f);
    accL.assign ((size_t) r, 0.0f);
    accR.assign ((size_t) r, 0.0f);
    accS.assign ((size_t) r, 0.0f);
    for (int g = 0; g < kNumGroups; ++g) { accGL[(size_t) g].assign ((size_t) r, 0.0f); accGR[(size_t) g].assign ((size_t) r, 0.0f); }
    bridgeSamples = (std::int64_t) std::lround (fs * kBridgeMs * 0.001);
    minRise = (float) (fs * kMinRiseMs * 0.001);
    envAttack = 1.0f - std::exp (-1.0f / (0.004f * (float) fs));
    envRelease = 1.0f - std::exp (-1.0f / (0.015f * (float) fs));
    levelSmooth = 1.0f - std::exp (-1.0f / (0.02f * (float) fs));
    energyCoeff = std::exp (-1.0f / (0.0008f * (float) fs));
    setLowLatency (lowLatency);
    reset();
}

void VoiceEngine::reset() noexcept
{
    detector.reset();
    std::fill (in.begin(), in.end(), 0.0f);
    std::fill (energyRing.begin(), energyRing.end(), 0.0f);
    std::fill (accL.begin(), accL.end(), 0.0f);
    std::fill (accR.begin(), accR.end(), 0.0f);
    std::fill (accS.begin(), accS.end(), 0.0f);
    for (int g = 0; g < kNumGroups; ++g)
    {
        std::fill (accGL[(size_t) g].begin(), accGL[(size_t) g].end(), 0.0f);
        std::fill (accGR[(size_t) g].begin(), accGR[(size_t) g].end(), 0.0f);
    }
    n = 0;
    track.fill ({});
    lastTrackK = -1;
    lastVoicedPeriod = (float) (fs / 200.0);
    lastVoicedPitch = 0.0f;
    lastVoicedLevel = 0.0f;
    lastVoicedAt = -1;
    marks.fill ({});
    markCount = 0;
    nextMark = 0.0;
    lastMarkVoiced = false;
    energy = 0.0f;
    hist.fill ({});
    lastBucket = -1;
    for (auto& v : voices) v = {};
    for (int h = 0; h < kNumHarmonies; ++h)
        for (int c = 0; c < kChoirCopies; ++c)
        {
            auto& v = voices[(size_t) (h * kChoirCopies + c)];
            v.kind = HarmonyKind;
            v.harmony = h;
        }
    voices[(size_t) kDoubleA].kind = voices[(size_t) kDoubleA + 1].kind = DoubleKind;
    voices[(size_t) kSirenVoice].kind = SirenKind;
    voices[(size_t) kUnderVoice].kind = UnderKind;
    target.fill (-1);
    underOffset = underGate = 0.0f;
    underTarget = -1;
    offset.fill (0.0f);
    gate.fill (0.0f);
    leadNote = -1;
    corr = 0.0f;
    voicedEnv = 0.0f;
    vocalChroma.fill (0.0f);
    restartDrifts();
    view = {};
    snapPending = true;
}

void VoiceEngine::restartDrifts() noexcept
{
    for (auto& d : drift) d = {};
    sirenPhase = 0.0f;
}

void VoiceEngine::setLowLatency (bool live) noexcept
{
    lowLatency = live;
    latency = std::max (16, (int) std::lround (fs * (live ? 0.003 : 0.015)));
}

void VoiceEngine::setParams (const VoiceParams& p) noexcept
{
    params = p;
    detector.setRange (p.range);
    detector.setSensitivity (p.sensitivity);
}

// ------------------------------------------------------------------------------------ track
void VoiceEngine::writeTrack (const PitchReading& r) noexcept
{
    const int hop = detector.hopSamples();
    const std::int64_t kc = r.centre >= 0 ? r.centre / hop : 0;
    TrackEntry e;
    e.voiced = r.voiced;
    e.period = r.voiced ? r.period : 0.0f;
    e.pitch = r.voiced ? 69.0f + 12.0f * std::log2 (r.hz / 440.0f) : 0.0f;
    e.clarity = r.clarity;
    // 1.1.2: bridge short dropouts. On chords, pads and full samples the detector flickers
    // between voiced and unvoiced from one reading to the next, which gated the harmonies on
    // and off every few milliseconds (a choppy crackle). While the sound carries on at a
    // similar level, a dropout of up to kBridgeMs keeps the last note.
    if (r.voiced)
    {
        lastVoicedPeriod = r.period;
        lastVoicedPitch = e.pitch;
        lastVoicedLevel = r.level;
        lastVoicedAt = r.centre;
    }
    else if (lastVoicedAt >= 0 && r.centre - lastVoicedAt <= bridgeSamples && r.level > 0.35f * lastVoicedLevel)
    {
        e.voiced = true;
        e.period = lastVoicedPeriod;
        e.pitch = lastVoicedPitch;
    }
    if (lastTrackK < 0 || kc - lastTrackK > kTrackSize) lastTrackK = kc - 1;
    for (std::int64_t k = lastTrackK + 1; k <= kc; ++k) track[(size_t) (k & (kTrackSize - 1))] = e;
    lastTrackK = std::max (lastTrackK, kc);
}

const VoiceEngine::TrackEntry& VoiceEngine::trackAt (std::int64_t time) const noexcept
{
    static const TrackEntry none {};
    if (lastTrackK < 0) return none;
    const int hop = detector.hopSamples();
    std::int64_t k = time >= 0 ? time / hop : 0;
    if (k > lastTrackK) k = lastTrackK;
    if (lastTrackK - k >= kTrackSize - 1) return none;
    return track[(size_t) (k & (kTrackSize - 1))];
}

// ------------------------------------------------------------------------------------ marks
void VoiceEngine::placeMarks() noexcept
{
    for (;;)
    {
        const auto& tr = trackAt ((std::int64_t) nextMark);
        const float P = clampf (tr.voiced ? tr.period : lastVoicedPeriod, (float) (fs / 2000.0), (float) (fs / 25.0));
        // Marks sit on the energy peak of each glottal pulse, so every grain is centred on one
        // pulse (its spectrum is the voice's envelope: formants stay put). The first mark of a
        // phrase searches wide; after that a narrow window keeps it locked to the same pulse.
        const bool locked = tr.voiced && lastMarkVoiced;
        const float search = tr.voiced ? (locked ? 0.15f : 0.5f) * P : 0.0f;
        if (nextMark + search + 2.0 >= (double) n) return;

        std::int64_t pos = (std::int64_t) std::llround (nextMark);
        if (tr.voiced)
        {
            std::int64_t best = pos;
            float bv = -1.0f;
            for (std::int64_t q = pos - (std::int64_t) search; q <= pos + (std::int64_t) search; ++q)
            {
                const float v = energyRing[(size_t) (q & mask)];
                if (v > bv) { bv = v; best = q; }
            }
            pos = best;
        }
        if (markCount > 0)
        {
            const auto& prev = marks[(size_t) ((markCount - 1) & (kMarks - 1))];
            const float lo = locked ? 0.7f : 0.5f;
            pos = std::clamp (pos, prev.pos + (std::int64_t) (lo * P), prev.pos + (std::int64_t) (1.5f * P) + 1);
        }
        lastMarkVoiced = tr.voiced;
        marks[(size_t) (markCount & (kMarks - 1))] = { pos, P };
        ++markCount;
        nextMark = (double) pos + P;
    }
}

const VoiceEngine::Mark* VoiceEngine::pickMark (double time) const noexcept
{
    const Mark* best = nullptr;
    double bestD = 1.0e18;
    const std::int64_t newest = n - 1;
    for (int k = 0; k < 256 && k < markCount; ++k)
    {
        const auto& m = marks[(size_t) ((markCount - 1 - k) & (kMarks - 1))];
        if ((double) m.pos + m.period + 2.0 > (double) newest) continue;   // grain not complete yet
        const double d = std::abs ((double) m.pos - time);
        if (d < bestD) { bestD = d; best = &m; }
        else if ((double) m.pos < time) break;   // marks only get further away from here
    }
    return best;
}

// ------------------------------------------------------------------------------------ control
const VoiceEngine::Decision& VoiceEngine::decisionAt (double time) const noexcept
{
    static const Decision none {};
    if (lastBucket < 0) return none;
    std::int64_t b = (std::int64_t) std::floor (std::max (0.0, time)) / kGrid;
    if (b > lastBucket) b = lastBucket;
    if (lastBucket - b >= kHist - 1) b = lastBucket - (kHist - 2);
    return hist[(size_t) (b & (kHist - 1))];
}

float VoiceEngine::advanceDrift (int i, float dt, float rate) noexcept
{
    auto& d = drift[(size_t) i];
    d.timer -= dt * rate;
    if (d.timer <= 0.0f)
    {
        d.timer = 0.18f + 0.3f * hash01 (params.seed + 31u * (std::uint32_t) i, (std::int64_t) d.count);
        d.target = 2.0f * hash01 (params.seed ^ (0xD1F7u + (std::uint32_t) i), (std::int64_t) d.count++) - 1.0f;
    }
    d.value += (d.target - d.value) * (1.0f - std::exp (-dt * rate / 0.15f));
    return d.value;
}

void VoiceEngine::setPan (Voice& v, float pan) noexcept
{
    const float a = (clampf (pan, -1.0f, 1.0f) + 1.0f) * 0.25f * kPi;
    v.panL = std::cos (a);
    v.panR = std::sin (a);
}

void VoiceEngine::control() noexcept
{
    const float dt = (float) kGrid / (float) fs;
    const std::int64_t tOut = n - latency;   // output time of the next sample
    const auto& tr = trackAt (tOut);
    const bool snap = snapPending;

    // Lead note on the beat's tuning grid, with hysteresis: vibrato never flips it.
    const float pitch = tr.voiced ? tr.pitch - tuneSemis : 0.0f;
    if (tr.voiced)
    {
        if (leadNote < 0 || std::abs (pitch - (float) leadNote) > 0.7f) leadNote = (int) std::lround (pitch);
        corr = (float) leadNote - pitch;
        if (tr.clarity > 0.5f) vocalChroma[(size_t) pc (leadNote)] += dt * tr.clarity;

        std::array<VoiceRequest, kNumHarmonies> req = params.request;
        HarmonyBrain::choose (leadNote, ctx, req, target);
        underTarget = params.underLevel > 0.0f ? HarmonyBrain::undertone (leadNote, ctx, params.underOctaves) : -1;
    }

    // Each harmony's interval from the lead note: glides to a new note, but a voice
    // that enters (or a sound change) starts on its note.
    const float glide = params.glideMs <= 1.0f ? 1.0f : 1.0f - std::exp (-dt * 1000.0f / params.glideMs);
    const float gateGlide = 1.0f - std::exp (-dt / 0.02f);
    for (int h = 0; h < kNumHarmonies; ++h)
    {
        const bool on = params.request[(size_t) h].active && target[(size_t) h] >= 0 && leadNote >= 0;
        const float want = on ? (float) (target[(size_t) h] - leadNote) : offset[(size_t) h];
        const float g = on ? 1.0f : 0.0f;
        gate[(size_t) h] = snap ? g : gate[(size_t) h] + (g - gate[(size_t) h]) * gateGlide;
        if (snap || gate[(size_t) h] < 0.05f) offset[(size_t) h] = want;
        else offset[(size_t) h] += glide * (want - offset[(size_t) h]);
        if (std::abs (want - offset[(size_t) h]) < 1.0e-4f) offset[(size_t) h] = want;
    }

    // 1.2.0: the Undertone glides like the harmonies (and enters on its note).
    {
        const bool on = params.underLevel > 0.0f && underTarget >= 0 && leadNote >= 0;
        const float want = on ? (float) (underTarget - leadNote) : underOffset;
        const float g = on ? 1.0f : 0.0f;
        underGate = snap ? g : underGate + (g - underGate) * gateGlide;
        if (snap || underGate < 0.05f) underOffset = want;
        else underOffset += glide * (want - underOffset);
        if (std::abs (want - underOffset) < 1.0e-4f) underOffset = want;
    }

    // Write the decision for this bucket (voices read it at their own source time).
    {
        const std::int64_t bucket = std::max<std::int64_t> (0, tOut) / kGrid;
        Decision d;
        d.corr = corr;
        d.offset = offset;
        d.under = underOffset;
        for (std::int64_t b = std::max (lastBucket + 1, bucket - kHist + 2); b <= bucket; ++b)
            hist[(size_t) (b & (kHist - 1))] = d;
        lastBucket = std::max (lastBucket, bucket);
    }

    const float formantGlide = snap ? 1.0f : 1.0f - std::exp (-dt / 0.02f);
    auto setFormant = [&] (Voice& v, float semis)
    {
        v.formantTarget = std::exp2 (clampf (semis, -24.0f, 24.0f) / 12.0f);
        v.formant += (v.formantTarget - v.formant) * formantGlide;
        if (std::abs (v.formantTarget - v.formant) < 1.0e-5f) v.formant = v.formantTarget;
    };

    // Harmonies, each with up to three choir copies.
    const float hum = clampf (params.humanize, 0.0f, 1.0f);
    const float choir = clampf (params.choir, 0.0f, 1.0f);
    for (int h = 0; h < kNumHarmonies; ++h)
    {
        const float levelDrift = 1.0f + 0.12f * hum * advanceDrift (kNumVoices + h, dt, 0.5f);
        for (int c = 0; c < kChoirCopies; ++c)
        {
            const int vi = h * kChoirCopies + c;
            auto& v = voices[(size_t) vi];
            const float d = advanceDrift (vi, dt);
            const float copyGain = c == 0 ? 1.0f : c == 1 ? clampf (choir * 2.0f, 0.0f, 1.0f) : clampf (choir * 2.0f - 1.0f, 0.0f, 1.0f);
            const float copySign = c == 1 ? -1.0f : 1.0f;
            v.extra = 0.12f * hum * d + (c == 0 ? 0.0f : copySign * (0.06f + 0.06f * choir) + 0.05f * d);
            v.delay = (float) fs * 0.001f * (c == 0 ? 3.0f + 22.0f * hum * (0.5f + 0.5f * d)
                                                    : 12.0f + 14.0f * (float) c + 10.0f * hum * (0.5f + 0.5f * d));
            const float level = params.level[(size_t) h] * gate[(size_t) h] * copyGain * levelDrift * (c == 0 ? 1.0f : 0.8f);
            v.targetLevel = std::max (0.0f, level);
            v.active = v.targetLevel > 0.0f;
            v.unvoiced = 0.0f;
            float fs1 = params.formantSemis[(size_t) h] + params.characterSemis + (c == 0 ? 0.0f : copySign * 0.4f);
            if (params.autoFormant > 0.0f) fs1 += params.autoFormantFor (offset[(size_t) h]);   // 1.3.0 (off: unchanged)
            setFormant (v, fs1);
            setPan (v, params.pan[(size_t) h] + (c == 0 ? 0.0f : copySign * (0.2f + 0.35f * choir)));

        }
        view.harmPitch[(size_t) h] = pitch + offset[(size_t) h] + params.tightness * corr;
        view.harmLevel[(size_t) h] = params.level[(size_t) h] * gate[(size_t) h];
        view.harmNote[(size_t) h] = gate[(size_t) h] > 0.1f ? target[(size_t) h] : -1;
    }

    // Doubles: two takes, early and late, flat and sharp, panned apart. They keep the
    // consonants (a real double take sings them too).
    for (int k = 0; k < 2; ++k)
    {
        auto& v = voices[(size_t) (kDoubleA + k)];
        const float d = advanceDrift (kDoubleA + k, dt);
        const float sign = k == 0 ? -1.0f : 1.0f;
        v.extra = 0.01f * (sign * params.doubleDetuneCents + 0.5f * params.doubleDetuneCents * d * (0.3f + 0.7f * hum));
        v.delay = (float) fs * 0.001f * std::max (1.0f, params.doubleDelayMs * (k == 0 ? 0.6f : 1.4f) * (1.0f + 0.25f * hum * d));
        v.targetLevel = params.doubleLevel;
        v.active = params.doubleLevel > 0.0f;
        v.unvoiced = 0.7f;
        setFormant (v, params.characterSemis * 0.5f);
        setPan (v, sign * params.doubleSpread);
    }

    // The Siren voice: above the lead, airy, slowly drifting.
    {
        auto& v = voices[(size_t) kSirenVoice];
        sirenPhase += dt * 0.23f;
        sirenPhase -= std::floor (sirenPhase);
        const float wob = params.sirenDrift * (0.18f * std::sin (kTwoPi * sirenPhase) + 0.1f * advanceDrift (kSirenVoice, dt, 0.3f));
        v.extra = params.sirenSemis + wob;
        v.delay = (float) fs * 0.001f * 9.0f;
        v.targetLevel = params.sirenOn ? 1.0f : 0.0f;
        v.active = params.sirenOn;
        v.unvoiced = 0.0f;
        setFormant (v, params.sirenAirSemis);
        setPan (v, 0.0f);
        view.sirenPitch = pitch + params.sirenSemis + wob;
    }

    // 1.2.0: the Undertone: one low voice, centred, a touch behind the lead (it keeps no
    // consonants: a bass part sings the vowel).
    {
        auto& v = voices[(size_t) kUnderVoice];
        const float d = advanceDrift (kUnderDrift, dt, 0.5f);
        v.extra = 0.06f * hum * d;
        v.delay = (float) fs * 0.001f * (6.0f + 10.0f * hum * (0.5f + 0.5f * d));
        v.targetLevel = std::max (0.0f, params.underLevel * underGate);
        v.active = v.targetLevel > 0.0f;
        v.unvoiced = 0.0f;
        float fs1 = params.underFormantSemis + params.characterSemis;
        if (params.autoFormant > 0.0f) fs1 += params.autoFormantFor (underOffset);   // 1.3.0
        setFormant (v, fs1);
        setPan (v, 0.0f);
        view.underPitch = pitch + underOffset + params.tightness * corr;
        view.underLevel = params.underLevel * underGate;
        view.underNote = underGate > 0.1f ? underTarget : -1;
    }

    if (snap)
    {
        for (auto& v : voices) v.level = v.targetLevel;
        snapPending = false;
    }

    view.voiced = tr.voiced;
    view.inputPitch = pitch;
    view.leadNote = leadNote;
    view.clarity = tr.clarity;
    view.voicedEnv = voicedEnv;
}

// ------------------------------------------------------------------------------------ audio
void VoiceEngine::process (const float* input, float* stackL, float* stackR, float* siren, float* dryOut, int count,
                           const GroupOut* groups) noexcept
{
    for (int i = 0; i < count; ++i)
    {
        // Input: ring, pulse energy, detector, marks.
        const float x = input[i];
        in[(size_t) (n & mask)] = x;
        energy = x * x + energyCoeff * (energy - x * x);
        energyRing[(size_t) (n & mask)] = energy;
        ++n;
        if (detector.push (x)) writeTrack (detector.reading());
        placeMarks();

        // Output: the sample `latency` behind the input.
        const std::int64_t t = n - 1 - latency;
        const auto& tr = trackAt (t);
        const float want = tr.voiced ? 1.0f : 0.0f;
        voicedEnv += (want - voicedEnv) * (want > voicedEnv ? envAttack : envRelease);

        for (auto& v : voices) emitGrains (v, t);

        const size_t k = (size_t) (t & mask);
        stackL[i] = accL[k];
        stackR[i] = accR[k];
        siren[i] = accS[k];
        accL[k] = accR[k] = accS[k] = 0.0f;
        for (int g = 0; g < kNumGroups; ++g)
        {
            if (groups != nullptr)
            {
                groups->l[(size_t) g][i] = accGL[(size_t) g][k];
                groups->r[(size_t) g][i] = accGR[(size_t) g][k];
            }
            accGL[(size_t) g][k] = accGR[(size_t) g][k] = 0.0f;
        }
        dryOut[i] = t >= 0 ? in[k] : 0.0f;
    }
}

void VoiceEngine::emitGrains (Voice& v, std::int64_t t) noexcept
{
    v.level += (v.targetLevel - v.level) * levelSmooth;
    if (! v.active && v.level < 0.0005f) { v.next = (double) t; return; }
    if (v.next < (double) t - 4.0 * fs / 25.0) v.next = (double) t;   // after a reset or a long idle

    for (int guard = 0; guard < 8; ++guard)
    {
        const double srcTime = v.next - v.delay;
        const auto& dec = decisionAt (srcTime);
        float shift = v.extra;
        if (v.kind == HarmonyKind)
            shift += dec.offset[(size_t) v.harmony] + params.tightness * dec.corr;
        else if (v.kind == UnderKind)
            shift += dec.under + params.tightness * dec.corr;

        const auto* m = pickMark (srcTime);
        const float P = m != nullptr ? m->period : lastVoicedPeriod;
        const float hOut = P / std::max (0.25f, v.formant);
        if (v.next - hOut > (double) t) return;
        // 1.1.2: a grain never starts part-way up its window. When the period (or the formant)
        // grows suddenly, the grain due now reaches back before this sample, and its window
        // used to begin half-way up: a click. Its rising half is squeezed into the time left
        // instead (see writeGrain), so the grains keep their timing. A rise squeezed under
        // kMinRiseMs would click by itself: then the grain waits until it has that much room.
        // (A voice that is only just entering is still silent, and keeps its timing.)
        if (v.level > 0.01f && v.next - (double) t < (double) minRise && ! (v.next - hOut > (double) t - 1.0))
            v.next = (double) t + (double) std::min (minRise, hOut);
        const float ratio = clampf (std::exp2 (shift / 12.0f), 0.25f, 4.0f);
        const float spacing = P / ratio;

        if (m != nullptr && v.level > 0.0001f)
        {
            const float env = voicedEnv + (1.0f - voicedEnv) * v.unvoiced;
            const float gain = v.level * clampf (std::sqrt (spacing / hOut), 0.3f, 1.4f) * env;
            if (gain > 1.0e-6f) writeGrain (*m, v, hOut, gain, t);
        }
        v.next += std::max (2.0f, spacing);
    }
}

void VoiceEngine::writeGrain (const Mark& m, const Voice& v, float hOut, float gain, std::int64_t t) noexcept
{
    const std::int64_t first = std::max (t, (std::int64_t) std::ceil (v.next - hOut));
    const std::int64_t last = (std::int64_t) std::floor (v.next + hOut);
    const float inv = 1.0f / hOut;
    // The rising half fits between the first sample this grain can still reach and its centre.
    const float invRise = 1.0f / std::min (hOut, std::max (1.0f, (float) (v.next - (double) t + 1.0)));
    for (std::int64_t k = first; k <= last; ++k)
    {
        const float j = (float) ((double) k - v.next);
        const float w = 0.5f + 0.5f * std::cos (kPi * j * (j < 0.0f ? invRise : inv));
        const float y = gain * w * sampleAt ((double) m.pos + (double) (j * v.formant));
        const size_t idx = (size_t) (k & mask);
        if (v.kind == SirenKind) accS[idx] += y;
        else
        {
            const float yl = y * v.panL, yr = y * v.panR;
            accL[idx] += yl;
            accR[idx] += yr;
            // 1.2.0: the same grain, by voice (the stack itself is summed exactly as in 1.1).
            const int g = v.kind == HarmonyKind ? v.harmony : v.kind == UnderKind ? kGroupUnder : kGroupDouble;
            accGL[(size_t) g][idx] += yl;
            accGR[(size_t) g][idx] += yr;
        }
    }
}

float VoiceEngine::sampleAt (double pos) const noexcept
{
    // 4-point cubic (Catmull-Rom) read of the input ring.
    const double fl = std::floor (pos);
    const float f = (float) (pos - fl);
    const auto i = (std::int64_t) fl;
    const float xm = in[(size_t) ((i - 1) & mask)], x0 = in[(size_t) (i & mask)];
    const float x1 = in[(size_t) ((i + 1) & mask)], x2 = in[(size_t) ((i + 2) & mask)];
    return x0 + 0.5f * f * (x1 - xm + f * (2.0f * xm - 5.0f * x0 + 4.0f * x1 - x2 + f * (3.0f * (x0 - x1) + x2 - xm)));
}
} // namespace siren
