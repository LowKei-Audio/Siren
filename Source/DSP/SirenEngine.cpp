#include "SirenEngine.h"

namespace siren
{
namespace
{
    float midiToHz (float m) noexcept { return 440.0f * std::exp2 ((m - 69.0f) / 12.0f); }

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
    pulse.prepare (sr);
    freezer.prepare (sr);
    throws.prepare (sr);
    throwAmt.prepare (sr, 0.03);
    vocoder.prepare (sr);
    vocAmt.prepare (sr, 0.03);
    for (auto& d : auxDelay) d.prepare ((int) (sr * 0.01) + 8);   // more than the Heat Shield lookahead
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
    pulse.reset();
    freezer.reset();
    for (auto& d : auxDelay) d.reset();
    throws.reset();
    throwPending = wasVoiced = false;
    voicedRun = unvoicedRun = 0;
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
    // 1.3.0 MIDI out: anything still sounding is let go at once (nothing is left hanging).
    midiHead = midiTail = 0;
    for (auto& n : midiSounding) { if (n >= 0) pushMidi (0, n, 0); n = -1; }
    vocoder.reset();
    vocAmt.setImmediate (params.vocLevel);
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
    vp.underLevel = clampf (p.underLevel, 0.0f, 1.0f);
    vp.underOctaves = p.underOctaves;
    vp.underFormantSemis = p.underFormant;
    vp.autoFormant = clampf (p.autoFormant, 0.0f, 1.0f);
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
    throwAmt.setImmediate (params.throwLevel);
    vocAmt.setImmediate (params.vocLevel);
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

    // --- 1.2.0 motion ---
    // Pulse runs on the song position as it is heard (the host shifts this output earlier by
    // the latency it is told about).
    ppqPerSampleNow = pps;
    ppqHeardAtGrid = ppqNow - (double) getLatencySamples() * pps;
    pulse.set (params.pulse, params.pulseRate, params.pulseSwing, params.pulseSmoothMs, params.pulseDepth);
    throws.set (pps, params.throwTime, params.throwFeedback, params.throwTone, params.throwPingPong, params.throwWord);
    throwAmt.setTarget (params.throwLevel);
    vocAmt.setTarget (params.vocLevel);
    updateArpAndVocoder();
    // A phrase ends when the vocal stops for 90 ms after singing for at least 200 ms.
    const bool voicedNow = voice.getView().voiced;
    const auto rate = (std::int64_t) sampleRate;
    if (voicedNow) { voicedRun = wasVoiced ? voicedRun + kGrid : kGrid; unvoicedRun = 0; }
    else
    {
        if (wasVoiced) unvoicedRun = 0;
        unvoicedRun += kGrid;
        if (voicedRun >= rate / 5 && unvoicedRun >= (rate * 9) / 100 && unvoicedRun < (rate * 9) / 100 + kGrid)
        {
            if (params.throwAuto && params.throwLevel > 0.0f) { throwPending = true; throwAgo = (int) unvoicedRun; }
            voicedRun = 0;
        }
    }
    wasVoiced = voicedNow;
    if (throwRequested.exchange (false) && params.throwLevel > 0.0f) { throwPending = true; throwAgo = 0; }
}

// ------------------------------------------------------------------------------------ audio
void SirenEngine::process (float* left, float* right, int numSamples, const TransportInfo& transport,
                           const float* sideL, const float* sideR, const AuxOut* aux) noexcept
{
    bool anyAux = false;
    if (aux != nullptr)
        for (int a = 0; a < kNumAuxOuts; ++a) anyAux = anyAux || (aux->l[(size_t) a] != nullptr && aux->r[(size_t) a] != nullptr);
    if (! anyAux) aux = nullptr;
    auto routed = [aux] (int a) { return aux != nullptr && aux->l[(size_t) a] != nullptr && aux->r[(size_t) a] != nullptr; };
    GroupOut groups;
    for (int g = 0; g < kNumGroups; ++g) { groups.l[(size_t) g] = grpL[(size_t) g].data(); groups.r[(size_t) g] = grpR[(size_t) g].data(); }
    int lastStep = -1;
    blockStartAbs = absSample;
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
        voice.process (mono.data(), stL.data(), stR.data(), sir.data(), dry.data(), len, &groups);
        if (throwPending) { throws.trigger (throwAgo); throwPending = false; }

        const int lat = voice.getLatency();
        for (int k = 0; k < len; ++k)
        {
            const int s = i + k;
            dryL.push (left[s]);
            dryR.push (right[s]);
            const float dl = dryL.readInt (lat), dr = dryR.readInt (lat);

            // --- 1.2.0 motion: Pulse, Hold, Throws and the per-voice outputs ---
            // The stack itself is never re-summed: what a feature removes from it is
            // subtracted, so with every feature off it is the 1.1 stack, bit for bit.
            float stackInL = stL[(size_t) k], stackInR = stR[(size_t) k];
            std::array<float, kPulseLanes> pg;
            pg.fill (1.0f);
            if (params.pulseOn)
            {
                pg = pulse.next (ppqHeardAtGrid + (double) k * ppqPerSampleNow);
                if (k == 0) lastStep = pulse.stepAt (ppqHeardAtGrid);
            }
            // 1.3.0: the Vocoder (lane 6) is not part of the 1.1 stack: it is added, never subtracted.
            // Off, its lane is not visited at all (the 1.2 sums stay bit for bit).
            const bool vocActive = params.vocLevel > 0.0f || vocAmt.getCurrent() > 0.0f;
            if (vocActive) voc[(size_t) k] = vocAmt.next() * vocoder.process (0.5f * (dl + dr) * inGain.getCurrent());
            const int lanes = vocActive ? kPulseLanes : kPulseLanesIn12;
            float harmL = 0.0f, harmR = 0.0f, cutL = 0.0f, cutR = 0.0f, sendL = 0.0f, sendR = 0.0f, vocInL = 0.0f, vocInR = 0.0f;
            for (int g = 0; g < lanes; ++g)
            {
                const bool isVoc = g == kPulseLanesIn12;
                const float gl = isVoc ? voc[(size_t) k] : grpL[(size_t) g][(size_t) k];
                const float gr = isVoc ? voc[(size_t) k] : grpR[(size_t) g][(size_t) k];
                const float pv = pg[(size_t) g];
                const int a = g < kNumHarmonies ? g : isVoc ? kAuxVocoder : kAuxUnder;
                if (isVoc)
                {
                    if (! routed (a)) { vocInL = pv * gl; vocInR = pv * gr; harmL += vocInL; harmR += vocInR; }
                }
                else if (routed (a)) { cutL += gl; cutR += gr; }
                else
                {
                    if (pv < 1.0f) { cutL += (1.0f - pv) * gl; cutR += (1.0f - pv) * gr; }
                    harmL += pv * gl;
                    harmR += pv * gr;
                }
                sendL += params.throwSend[(size_t) g] * pv * gl;
                sendR += params.throwSend[(size_t) g] * pv * gr;
            }
            if (vocActive) { stackInL += vocInL; stackInR += vocInR; }
            if (routed (kAuxDouble)) { cutL += grpL[(size_t) kGroupDouble][(size_t) k]; cutR += grpR[(size_t) kGroupDouble][(size_t) k]; }
            float padL = 0.0f, padR = 0.0f;
            freezer.process (harmL, harmR, params.hold, padL, padR);
            const float hx = freezer.amount();
            if (k == 0) updateMidi (pg, hx, s);
            if (params.pulseOn || hx > 0.0f || aux != nullptr)
            {
                stackInL = stackInL - cutL - hx * harmL + params.holdLevel * padL;
                stackInR = stackInR - cutR - hx * harmR + params.holdLevel * padR;
            }
            float thL = 0.0f, thR = 0.0f;
            throws.process (sendL, sendR, thL, thR);
            const float ta = throwAmt.next();
            if (aux != nullptr)
            {
                for (int g = 0; g < lanes; ++g)
                {
                    const bool isVoc = g == kPulseLanesIn12;
                    const int a = g < kNumHarmonies ? g : isVoc ? kAuxVocoder : kAuxUnder;
                    if (! routed (a)) continue;
                    const float sc = pg[(size_t) g] * (1.0f - hx);
                    aux->l[(size_t) a][s] = sc * (isVoc ? voc[(size_t) k] : grpL[(size_t) g][(size_t) k]);
                    aux->r[(size_t) a][s] = sc * (isVoc ? voc[(size_t) k] : grpR[(size_t) g][(size_t) k]);
                }
                if (! vocActive && routed (kAuxVocoder)) { aux->l[(size_t) kAuxVocoder][s] = 0.0f; aux->r[(size_t) kAuxVocoder][s] = 0.0f; }
                if (routed (kAuxDouble))
                {
                    aux->l[(size_t) kAuxDouble][s] = grpL[(size_t) kGroupDouble][(size_t) k];
                    aux->r[(size_t) kAuxDouble][s] = grpR[(size_t) kGroupDouble][(size_t) k];
                }
            }

            // --- Stack bus: Low Cut, Air, Glue, Width, Level ---
            float l = airL.process (lowCutL.process (stackInL).high);
            float r = airR.process (lowCutR.process (stackInR).high);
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
            float wetL = l + direct + vl, wetR = r + direct + vr;
            if (routed (kAuxSiren))   // 1.2.0: the Siren layer (voice and Veil) on its own output
            {
                wetL = l;
                wetR = r;
                aux->l[(size_t) kAuxSiren][s] = direct + vl;
                aux->r[(size_t) kAuxSiren][s] = direct + vr;
            }
            if (ta > 0.0f || throws.isActive()) { wetL += ta * thL; wetR += ta * thR; }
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
            if (aux != nullptr)
            {
                // The outputs follow Mix, the sound-change fade, Output and Bypass (never the dry).
                float as = wetAmt.getCurrent() * og * (1.0f - b);
                if (fade < 1.0f) as *= fade * fade * (3.0f - 2.0f * fade);
                for (int a = 0; a < kNumAuxOuts; ++a)
                    if (routed (a)) { aux->l[(size_t) a][s] *= as; aux->r[(size_t) a][s] *= as; }
            }
        }
        i += len;
        absSample += len;
        learnHoldoff -= len;
    }

    shield.process (left, right, numSamples, params.heatShield && bypassAmt.getCurrent() < 0.999f);
    if (aux != nullptr)   // aligned with the main out (which the Heat Shield delays), and finite
    {
        const int la = shield.getLatencySamples();
        for (int a = 0; a < kNumAuxOuts; ++a)
        {
            if (! routed (a)) continue;
            for (int ch = 0; ch < 2; ++ch)
            {
                float* x = ch == 0 ? aux->l[(size_t) a] : aux->r[(size_t) a];
                auto& d = auxDelay[(size_t) (2 * a + ch)];
                for (int k = 0; k < numSamples; ++k)
                {
                    d.push (std::isfinite (x[k]) ? x[k] : 0.0f);
                    x[k] = d.readInt (la);
                }
            }
        }
    }
    pulseStepNow.store (params.pulseOn ? lastStep : -1, std::memory_order_relaxed);
    arpVoiceNow.store (params.pulseOn && params.pulseMode == 1
                           ? pulse.arpVoiceAtPpq (ppqHeardAtGrid) : -1, std::memory_order_relaxed);
    holdNow.store (freezer.amount(), std::memory_order_relaxed);
    throwNow.store (throws.isActive() && params.throwLevel > 0.0f, std::memory_order_relaxed);
    for (int k = 0; k < numSamples; ++k) blockPeakOut = std::max ({ blockPeakOut, std::abs (left[k]), std::abs (right[k]) });
    clock.endBlock (numSamples);

    peakIn = blockPeakIn;
    peakOut = blockPeakOut;
    peakSide = blockPeakSide;
    publishVisuals();
}

// ------------------------------------------------------------------------------- 1.3.0
void SirenEngine::updateArpAndVocoder() noexcept
{
    const auto& view = voice.getView();
    // Arp: the voices that sing (in the Arrangement, not muted, with a level), by pitch and by number.
    std::array<int, kNumHarmonies> byNum {}, byPitch {};
    int n = 0;
    for (int h = 0; h < kNumHarmonies; ++h)
        if (h < params.voices && ! params.voice[(size_t) h].mute && params.voice[(size_t) h].level > 0.0f) byNum[(size_t) n++] = h;
    byPitch = byNum;
    std::stable_sort (byPitch.begin(), byPitch.begin() + n,
                      [&view] (int a, int b) { return view.harmPitch[(size_t) a] < view.harmPitch[(size_t) b]; });
    pulse.setArp (params.pulseMode == 1, params.arpOrder, params.arpGate, byPitch.data(), byNum.data(), n);

    if (params.vocLevel <= 0.0f && vocAmt.getCurrent() <= 0.0f) return;
    // Vocoder: the chord being sung, the lead and every harmony that sings.
    vocoder.set (params.vocCarrier, params.vocBands, params.vocFormant, params.vocSibilance);
    std::array<float, Vocoder::kMaxNotes> hz {}, lv {};
    int c = 0;
    if (view.voiced) { hz[(size_t) c] = midiToHz (view.inputPitch); lv[(size_t) c++] = 1.0f; }
    for (int h = 0; h < kNumHarmonies; ++h)
        if (view.harmLevel[(size_t) h] > 0.0f) { hz[(size_t) c] = midiToHz (view.harmPitch[(size_t) h]); lv[(size_t) c++] = view.harmLevel[(size_t) h]; }
    vocoder.setNotes (hz.data(), lv.data(), c);
}

void SirenEngine::pushMidi (std::int64_t when, int note, int vel) noexcept
{
    const int next = (midiHead + 1) % kMidiRing;
    if (next == midiTail) return;   // full (never in practice: 5 voices, a few events a step)
    midiRing[(size_t) midiHead] = { when, (std::uint8_t) std::clamp (note, 0, 127), (std::uint8_t) std::clamp (vel, 0, 127) };
    midiHead = next;
}

void SirenEngine::updateMidi (const std::array<float, kPulseLanes>& gates, float holdAmount, int indexInBlock) noexcept
{
    // Notes change on the 32-sample control grid; each event goes out with the audio it belongs
    // to (the latency later). While Hold freezes the pad, the notes hold too.
    (void) indexInBlock;
    const std::int64_t when = absSample + getLatencySamples();   // absSample: this control step
    const auto& view = voice.getView();
    // The lead must be singing: a note starts once the voice is in (envelope above 0.3) and every
    // note ends when it has gone (below 0.1), so consonants do not retrigger them.
    if (view.voicedEnv > 0.3f) midiVoiced = true;
    else if (view.voicedEnv < 0.1f) midiVoiced = false;
    const bool on = params.midiOut && ! params.bypass && fade > 0.5f && midiVoiced;
    if (params.midiOut && holdAmount > 0.5f) return;
    for (int l = 0; l <= kNumHarmonies; ++l)
    {
        const bool under = l == kNumHarmonies;
        const int note = under ? view.underNote : view.harmNote[(size_t) l];
        const float level = under ? view.underLevel : view.harmLevel[(size_t) l];
        const float gate = params.pulseOn ? gates[(size_t) l] : 1.0f;
        const int want = (on && note >= 0 && level > 0.02f && gate > 0.5f) ? note : -1;
        int& cur = midiSounding[(size_t) l];
        if (want == cur) continue;
        if (cur >= 0) pushMidi (when, cur, 0);
        if (want >= 0) pushMidi (when, want, (int) std::lround (40.0f + 87.0f * std::min (1.0f, level)));
        cur = want;
    }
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
