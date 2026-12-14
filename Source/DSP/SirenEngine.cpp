#include "SirenEngine.h"

namespace siren
{
namespace
{
    /** Names a held-note set as a chord when it matches a template exactly (for the display). */
    int nameChord (Mask pcs) noexcept
    {
        if (popcount12 (pcs) < 2) return 0;
        for (int id = 1; id <= kNumChords; ++id)
            if (chordMask (id) == pcs) return id;
        return 0;
    }
}

void SirenEngine::prepare (double sr)
{
    sampleRate = sr;
    voice.prepare (sr);
    listener.prepare (sr);
    veil.prepare (sr);
    shield.prepare (sr);
    clock.prepare (sr);
    const int maxLatency = (int) std::ceil (sr * 0.016) + 4;
    dryL.prepare (maxLatency);
    dryR.prepare (maxLatency);
    for (auto* f : { &lowCutL, &lowCutR, &sirenHp }) f->prepare (sr);
    sirenHp.set (240.0f, 0.7071f);

    inGain.prepare (sr, 0.02);
    outGain.prepare (sr, 0.02);
    dryAmt.prepare (sr, 0.03);
    wetAmt.prepare (sr, 0.03);
    bypassAmt.prepare (sr, 0.03);
    stackAmt.prepare (sr, 0.03);
    widthAmt.prepare (sr, 0.05);
    sirenAmt.prepare (sr, 0.03);
    hauntAmt.prepare (sr, 0.03);
    glueAmt.prepare (sr, 0.05);
    glueAtt = 1.0f - std::exp (-1.0f / (0.010f * (float) sr));
    glueRel = 1.0f - std::exp (-1.0f / (0.160f * (float) sr));
    fadeStep = 1.0f / std::max (1.0f, kFadeMs * 0.001f * (float) sr);

    stackEnv.prepare (sr, 5.0f, 200.0f);
    veilEnv.prepare (sr, 20.0f, 400.0f);
    reset();
}

void SirenEngine::setLiveLatency (bool live) noexcept
{
    voice.setLowLatency (live);
    voice.reset();
    dryL.reset();
    dryR.reset();
    absSample = 0;   // the voices restart their 32-sample grid at zero
}

void SirenEngine::reset() noexcept
{
    voice.setLowLatency (params.liveLatency);
    voice.reset();
    listener.reset();
    veil.reset();
    shield.reset();
    dryL.reset();
    dryR.reset();
    for (auto* f : { &lowCutL, &lowCutR, &sirenHp }) f->reset();
    airL.reset(); airR.reset();
    lastLowCut = -1.0f;
    lastAir = -100.0f;
    glueEnv = 0.0f;
    glueGain = 1.0f;
    glueMin = 1.0f;
    frameReady = false;
    learnHoldoff = 0;
    transitionWanted = false;
    fade = 1.0f;
    absSample = 0;
    chordInUse = 0; keyInUse = -1; liveChord = 0; mapKey = -1; mapKeyCountdown = 0; mapKeyDirty = true;
    source = ChordSource::None;
    stackEnv.reset(); veilEnv.reset();
    peakIn = peakOut = peakSide = 0.0f;

    const float m = clampf (params.mix, 0.0f, 1.0f);
    inGain.setImmediate (dbToGain (params.inputGainDb));
    outGain.setImmediate (dbToGain (params.outputGainDb));
    dryAmt.setImmediate (std::min (1.0f, 2.0f * (1.0f - m)));
    wetAmt.setImmediate (std::min (1.0f, 2.0f * m));
    bypassAmt.setImmediate (params.bypass ? 1.0f : 0.0f);
    stackAmt.setImmediate (params.stackLevel);
    widthAmt.setImmediate (params.stackWidth);
    sirenAmt.setImmediate (params.sirenLevel);
    hauntAmt.setImmediate (params.sirenHaunt);
    glueAmt.setImmediate (params.stackGlue);
    buildVoiceParams();
    voice.setParams (vp);
    voice.snapToTargets();
}

void SirenEngine::setParams (const EngineParams& p) noexcept
{
    params = p;
    buildVoiceParams();
    voice.setParams (vp);
    listener.setEar (p.ear);
}

void SirenEngine::buildVoiceParams() noexcept
{
    const auto& p = params;
    for (int v = 0; v < kNumHarmonies; ++v)
    {
        const auto& s = p.voice[(size_t) v];
        vp.request[(size_t) v] = { v < p.voices && ! s.mute, intervalFor (p, v), s.shift };
        vp.level[(size_t) v] = s.level;
        vp.pan[(size_t) v] = s.pan;
        vp.formantSemis[(size_t) v] = s.formant;
    }
    vp.characterSemis = p.characterSemis;
    vp.tightness = clampf (p.tightness, 0.0f, 1.0f);
    vp.glideMs = p.glideMs;
    vp.humanize = p.humanize;
    vp.choir = p.choir;
    vp.doubleLevel = p.doubleLevel;
    vp.doubleDetuneCents = p.doubleDetuneCents;
    vp.doubleDelayMs = p.doubleDelayMs;
    vp.doubleSpread = p.doubleSpread;
    vp.sirenSemis = kSirenPitches[(size_t) std::clamp (p.sirenPitch, 0, kNumSirenPitches - 1)].semis;
    vp.sirenAirSemis = 1.0f + 6.0f * clampf (p.sirenAir, 0.0f, 1.0f);
    vp.sirenDrift = p.sirenDrift;
    vp.sirenOn = p.sirenLevel > 0.0f;
    vp.range = p.range;
    vp.sensitivity = p.sensitivity;
    vp.seed = p.seed;
}

void SirenEngine::setHeldNotes (const int* notes, int count) noexcept
{
    heldCount = std::clamp (count, 0, (int) held.size());
    for (int i = 0; i < heldCount; ++i) held[(size_t) i] = notes[i];
    std::sort (held.begin(), held.begin() + heldCount);
}

void SirenEngine::finishSoundChange() noexcept
{
    transitionWanted = false;
    voice.snapToTargets();
    const float m = clampf (params.mix, 0.0f, 1.0f);
    dryAmt.setImmediate (std::min (1.0f, 2.0f * (1.0f - m)));
    wetAmt.setImmediate (std::min (1.0f, 2.0f * m));
    stackAmt.setImmediate (params.stackLevel);
    widthAmt.setImmediate (params.stackWidth);
    sirenAmt.setImmediate (params.sirenLevel);
    hauntAmt.setImmediate (params.sirenHaunt);
    glueAmt.setImmediate (params.stackGlue);
    inGain.setImmediate (dbToGain (params.inputGainDb));
    veil.reset();   // unheard (fully dry): the new sound starts with a clean space
}

// ------------------------------------------------------------------------------------ control
void SirenEngine::control (const TransportClock& clk, int indexInBlock) noexcept
{
    if (clearRequested.exchange (false)) { map.clear(); mapKeyDirty = true; }

    const double pps = clk.getPpqPerSample();
    playing = clk.isPlaying();
    const double ppqNow = clk.ppqAt (indexInBlock);
    ppqOut = ppqNow - (double) voice.getLatency() * pps;
    const auto& r = listener.reading();
    liveChord = r.chord;

    // Learn: one vote per analysed frame, at the song position the frame describes.
    if (frameReady)
    {
        frameReady = false;
        if (playing && learnHoldoff <= 0 && params.mapMode == MapMode::LearnUse && ! learningSuspended.load (std::memory_order_relaxed)
            && r.signal && r.chord > 0 && r.confidence > 0.72f)
            map.learn (ppqNow - (double) listener.lagSamples() * pps, r.chord);
    }

    HarmonyContext ctx;
    ctx.follow = params.follow;
    ctx.heldCount = heldCount;
    for (int i = 0; i < heldCount; ++i) ctx.held[(size_t) i] = held[(size_t) i];

    // Key: manual, or detected (the beat first, then the learned map, then the vocal).
    if (++mapKeyCountdown >= 3000 || mapKeyDirty)   // ~2 s: the map changes slowly
    {
        mapKeyCountdown = 0;
        mapKeyDirty = false;
        float ks = 0.0f;
        const int k = map.filledSlots() > 0 ? estimateKey (map.chroma(), ks) : -1;
        mapKey = ks > 0.3f ? k : -1;
    }
    int detected = -1;
    if (r.key >= 0 && r.keyConfidence > 0.35f) detected = r.key;   // (never from drums alone: 1.1.1)
    else if (mapKey >= 0) detected = mapKey;
    else
    {
        float ks = 0.0f;
        const int k = estimateKey (voice.getVocalChroma(), ks);
        if (k >= 0 && ks > 0.4f) detected = k;
    }
    if (params.key > 0)
    {
        ctx.keyPcs = scaleMask (params.key - 1, params.scale);
        keyInUse = (params.key - 1) + (params.scale == 1 || params.scale == 2 || params.scale == 6 ? 12 : 0);
    }
    else
    {
        keyInUse = detected;
        ctx.keyPcs = detected >= 0 ? keyMask (detected) : 0;
    }
    ctx.key = keyInUse;

    // Chord in use.
    chordInUse = 0;
    source = ChordSource::None;
    Mask pcs = 0;
    if (params.follow == Follow::Beat)
    {
        int mapped = 0;
        if (playing && params.mapMode != MapMode::LiveOnly) mapped = map.lookup (ppqOut + kMapLookaheadBeats);
        if (mapped > 0) { chordInUse = mapped; source = ChordSource::Map; }
        else if (r.chord > 0) { chordInUse = r.chord; source = ChordSource::Beat; }
        else if (keyInUse >= 0) source = ChordSource::Key;
        pcs = chordMask (chordInUse);
    }
    else if (params.follow == Follow::MidiChord)
    {
        for (int i = 0; i < heldCount; ++i) pcs |= (Mask) (1u << pc (held[(size_t) i]));
        if (popcount12 (pcs) >= 2) { chordInUse = nameChord (pcs); source = ChordSource::Midi; }
        else { pcs = 0; if (keyInUse >= 0) source = ChordSource::Key; }
    }
    else if (params.follow == Follow::MidiNotes)
        source = heldCount > 0 ? ChordSource::Midi : ChordSource::None;
    else if (params.follow == Follow::Key)
        source = ChordSource::Key;
    ctx.chord = chordInUse;
    ctx.chordPcs = pcs;

    // The beat's tuning (only when following a beat that has notes: 1.1.1, never from drums alone).
    const float tune = params.follow == Follow::Beat && sideSignal && r.tonal ? clampf (r.tuningCents, -50.0f, 50.0f) * 0.01f : 0.0f;
    voice.setContext (ctx, tune);
    voice.control();

    veil.update (params.sirenSpaceS, kGrid);

    // Stack bus filters (only when a setting moved).
    if (differs (params.stackLowCutHz, lastLowCut))
    {
        lastLowCut = params.stackLowCutHz;
        lowCutL.set (lastLowCut, 0.7071f);
        lowCutR.set (lastLowCut, 0.7071f);
    }
    if (differs (params.stackAirDb, lastAir))
    {
        lastAir = params.stackAirDb;
        airL.setHigh (5500.0f, dbToGain (lastAir), sampleRate);
        airR.setHigh (5500.0f, dbToGain (lastAir), sampleRate);
    }

    const float m = clampf (params.mix, 0.0f, 1.0f);
    inGain.setTarget (dbToGain (params.inputGainDb));
    outGain.setTarget (dbToGain (params.outputGainDb));
    dryAmt.setTarget (std::min (1.0f, 2.0f * (1.0f - m)));
    wetAmt.setTarget (std::min (1.0f, 2.0f * m));
    bypassAmt.setTarget (params.bypass ? 1.0f : 0.0f);
    stackAmt.setTarget (params.stackLevel);
    widthAmt.setTarget (params.stackWidth);
    sirenAmt.setTarget (params.sirenLevel);
    hauntAmt.setTarget (params.sirenHaunt);
    glueAmt.setTarget (params.stackGlue);
}

// ------------------------------------------------------------------------------------ audio
void SirenEngine::process (float* left, float* right, int numSamples, const TransportInfo& transport,
                           const float* sideL, const float* sideR) noexcept
{
    clock.beginBlock (transport);
    if (clock.startedPlaying()) voice.restartDrifts();   // playback equals bounce
    // After a start, a locate or a loop wrap the listener's window still holds audio from
    // before the jump: learn nothing until it has been refilled from the new position.
    if (clock.startedPlaying() || clock.jumped())
        learnHoldoff = (std::int64_t) (ChordListener::kFftSize * (sampleRate / 12000.0)) + listener.lagSamples();
    sideConnected = sideL != nullptr;

    float blockPeakIn = 0.0f, blockPeakOut = 0.0f, blockPeakSide = 0.0f;
    int i = 0;
    while (i < numSamples)
    {
        // Segments never cross the 32-sample grid of absolute time.
        const int toGrid = kGrid - (int) (absSample % kGrid);
        const int len = std::min (toGrid, numSamples - i);
        if (absSample % kGrid == 0) control (clock, i);

        // Sidechain into the listener.
        if (sideL != nullptr)
        {
            float sideMono[kGrid];
            for (int k = 0; k < len; ++k)
            {
                sideMono[k] = 0.5f * (sideL[i + k] + (sideR != nullptr ? sideR[i + k] : sideL[i + k]));
                blockPeakSide = std::max (blockPeakSide, std::abs (sideMono[k]));
            }
            if (listener.push (sideMono, len)) frameReady = true;
            sideSignal = listener.reading().signal;
        }
        else
            sideSignal = false;

        // Voices.
        for (int k = 0; k < len; ++k)
        {
            const float x = 0.5f * (left[i + k] + right[i + k]);
            blockPeakIn = std::max (blockPeakIn, std::abs (x));
            mono[(size_t) k] = x * inGain.next();
        }
        voice.process (mono.data(), stL.data(), stR.data(), sir.data(), dry.data(), len);

        const int lat = voice.getLatency();
        for (int k = 0; k < len; ++k)
        {
            const int s = i + k;
            dryL.push (left[s]);
            dryR.push (right[s]);
            const float dl = dryL.readInt (lat), dr = dryR.readInt (lat);

            // --- Stack bus: Low Cut, Air, Glue, Width, Level ---
            float l = airL.process (lowCutL.process (stL[(size_t) k]).high);
            float r = airR.process (lowCutR.process (stR[(size_t) k]).high);
            const float g = glueAmt.next();
            if (g > 1.0e-4f)
            {
                const float lvl = std::max (std::abs (l), std::abs (r));
                glueEnv += (lvl - glueEnv) * (lvl > glueEnv ? glueAtt : glueRel);
                const float envDb = gainToDb (glueEnv);
                const float thr = -12.0f - 14.0f * g, ratio = 1.0f + 3.0f * g;
                const float grDb = envDb > thr ? (envDb - thr) * (1.0f - 1.0f / ratio) : 0.0f;
                glueGain = dbToGain (-grDb + 3.5f * g);
                glueMin = std::min (glueMin, dbToGain (-grDb));
            }
            else glueGain = 1.0f;
            l *= glueGain;
            r *= glueGain;
            const float w = widthAmt.next();
            const float mid = 0.5f * (l + r), side = 0.5f * (l - r) * w;
            const float st = stackAmt.next();
            l = (mid + side) * st;
            r = (mid - side) * st;

            // --- Siren: breathy voice, direct and into the Veil, plus the Haunt send ---
            const float sv = sirenHp.process (sir[(size_t) k]).high;
            const float sl = sirenAmt.next();
            float vl = 0.0f, vr = 0.0f;
            veil.process (sl * sv + hauntAmt.next() * 0.5f * (l + r), vl, vr);
            const float direct = 0.45f * sl * sv;
            const float wetL = l + direct + vl, wetR = r + direct + vr;
            stackEnv.process (std::max (std::abs (l), std::abs (r)));
            veilEnv.process (std::max (std::abs (vl), std::abs (vr)));

            // --- Mix, sound-change fade, output, bypass ---
            float outL = dl * dryAmt.next() + wetL * wetAmt.next();
            float outR = dr * dryAmt.getCurrent() + wetR * wetAmt.getCurrent();
            if (transitionWanted) fade = std::max (0.0f, fade - fadeStep);
            else if (fade < 1.0f) fade = std::min (1.0f, fade + fadeStep);
            if (fade < 1.0f)
            {
                const float f = fade * fade * (3.0f - 2.0f * fade);   // S-curve: no corner at either end
                outL = dl + f * (outL - dl);
                outR = dr + f * (outR - dr);
            }
            const float og = outGain.next();
            outL *= og;
            outR *= og;
            const float b = bypassAmt.next();
            left[s] = outL + b * (dl - outL);
            right[s] = outR + b * (dr - outR);
        }
        i += len;
        absSample += len;
        learnHoldoff -= len;
    }

    shield.process (left, right, numSamples, params.heatShield && bypassAmt.getCurrent() < 0.999f);
    for (int k = 0; k < numSamples; ++k) blockPeakOut = std::max ({ blockPeakOut, std::abs (left[k]), std::abs (right[k]) });
    clock.endBlock (numSamples);

    peakIn = blockPeakIn;
    peakOut = blockPeakOut;
    peakSide = blockPeakSide;
    publishVisuals();
}

void SirenEngine::publishVisuals() noexcept
{
    constexpr auto rl = std::memory_order_relaxed;
    auto& v = visuals;
    auto maxStore = [] (std::atomic<float>& a, float x) { if (x > a.load (std::memory_order_relaxed)) a.store (x, std::memory_order_relaxed); };
    maxStore (v.inPeak, peakIn);
    maxStore (v.outPeak, peakOut);
    maxStore (v.sidePeak, peakSide);
    const float sh = shield.takeReductionDb();
    if (sh < v.shieldDb.load (rl)) v.shieldDb.store (sh, rl);
    const float gl = gainToDb (glueMin);
    if (gl < v.glueDb.load (rl)) v.glueDb.store (gl, rl);
    glueMin = 1.0f;

    const auto& view = voice.getView();
    v.voiced.store (view.voiced, rl);
    v.voicedEnv.store (view.voicedEnv, rl);
    if (view.voiced) v.inputPitch.store (view.inputPitch, rl);
    v.leadNote.store (view.leadNote, rl);
    for (int h = 0; h < kNumHarmonies; ++h)
    {
        v.harmPitch[(size_t) h].store (view.harmPitch[(size_t) h], rl);
        v.harmLevel[(size_t) h].store (view.harmLevel[(size_t) h] * params.stackLevel, rl);
        v.harmNote[(size_t) h].store (view.harmNote[(size_t) h], rl);
        v.harmPan[(size_t) h].store (params.voice[(size_t) h].pan, rl);
    }
    v.doubleLevel.store (params.doubleLevel, rl);
    v.doubleSpread.store (params.doubleSpread, rl);
    v.sirenPitch.store (view.sirenPitch, rl);
    v.sirenLevel.store (params.sirenLevel, rl);
    v.veilLevel.store (veilEnv.get(), rl);
    v.stackLevel.store (stackEnv.get(), rl);

    v.follow.store ((int) params.follow, rl);
    v.chord.store (chordInUse, rl);
    v.chordSource.store ((int) source, rl);
    v.chordConfidence.store (listener.reading().confidence, rl);
    v.liveChord.store (liveChord, rl);
    v.key.store (keyInUse, rl);
    v.tuningCents.store (listener.reading().tuningCents, rl);
    v.sideSignal.store (sideSignal, rl);
    v.beatTonal.store (listener.reading().tonal, rl);
    v.sideConnected.store (sideConnected, rl);
    v.ppq.store (ppqOut, rl);
    v.playing.store (playing, rl);
    v.mapSlots.store (map.filledSlots(), rl);
    v.swap.store (1.0f - fade, rl);
}
} // namespace siren
