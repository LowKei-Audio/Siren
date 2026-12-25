#include "PluginProcessor.h"
#include "PluginEditor.h"
#include "Params/ParameterLayout.h"

#include <optional>

namespace
{
    // Helpers for the binding table (plain function pointers: no allocation, no captures).
    float pct (float v) noexcept { return v * 0.01f; }
    bool  on  (float v) noexcept { return v >= 0.5f; }
    int   idx (float v) noexcept { return (int) std::lround (v); }

    /** One Ripple rule: a parameter and its musical range in displayed units. A rule with
        `chance` > 0 is a switch that turns on with that probability. `steps` lists allowed
        values (used instead of the range when not empty). */
    struct Rule
    {
        juce::String id;
        float lo, hi;
        float chance = 0.0f;
        std::vector<float> steps {};
    };

    const std::vector<Rule>& rulesFor (int group)
    {
        namespace P = siren::pid;
        static const std::array<std::vector<Rule>, SirenProcessor::kNumGroups> rules {{
            /* Harmony */  { { P::arrangement, 0, 0, 0.0f, { 1, 1, 2, 3, 3, 4, 5, 6, 7, 8, 9 } },
                             { P::voices, 0, 0, 0.0f, { 1, 2, 2, 3, 3, 4 } },
                             { P::tightness, 10, 70 }, { P::glide, 15, 120 } },
            /* Voices */   { { P::level (0), 55, 95 }, { P::level (1), 45, 90 }, { P::level (2), 40, 85 }, { P::level (3), 40, 85 },
                             { P::pan (0), -70, -20 }, { P::pan (1), 20, 70 }, { P::pan (2), -45, 45 }, { P::pan (3), -45, 45 },
                             { P::formant (0), -1.5f, 1.5f }, { P::formant (1), -1.5f, 1.5f }, { P::formant (2), -2, 1 }, { P::formant (3), -3, 0 } },
            /* Ensemble */ { { P::humanize, 15, 75 }, { P::choir, 0, 0, 0.0f, { 0, 0, 20, 40, 70 } }, { P::character, -2.5f, 2.5f } },
            /* Double */   { { P::dblLevel, 0, 0, 0.0f, { 0, 0, 30, 45, 60 } }, { P::dblDetune, 4, 16 }, { P::dblDelay, 10, 32 },
                             { P::dblSpread, 50, 100 } },
            /* Siren */    { { P::sirenLevel, 0, 0, 0.0f, { 0, 0, 0, 25, 45 } }, { P::sirenPitch, 0, 0, 0.0f, { 0, 0, 1, 2, 3, 4 } },
                             { P::sirenAir, 20, 80 }, { P::sirenDrift, 10, 60 }, { P::sirenSpace, 4, 14 },
                             { P::sirenHaunt, 0, 0, 0.0f, { 0, 0, 15, 30 } } },
            /* Stack */    { { P::stackLevel, 60, 95 }, { P::stackLowCut, 80, 260 }, { P::stackAir, 0, 4 }, { P::stackGlue, 10, 60 },
                             { P::stackWidth, 80, 170 } },
            /* Motion (1.3.0): mostly off, so a Ripple stays a harmony first */
                           { { P::pulseOn, 0, 0, 0.35f }, { P::pulseMode, 0, 0, 0.0f, { 0, 0, 1 } }, { P::pulseRate, 0, 0, 0.0f, { 0, 1, 1, 2 } },
                             { P::pulseSwing, 0, 0, 0.0f, { 0, 0, 15, 30 } }, { P::pulseSmooth, 2, 12 }, { P::pulseDepth, 70, 100 },
                             { P::arpOrder, 0, 0, 0.0f, { 0, 1, 2, 3, 4 } }, { P::arpGate, 50, 95 },
                             { P::underLevel, 0, 0, 0.0f, { 0, 0, 0, 30, 50 } }, { P::underOctave, 0, 0, 0.0f, { 0, 0, 1 } },
                             { P::throwLevel, 0, 0, 0.0f, { 0, 0, 0, 30, 45 } }, { P::throwTime, 0, 0, 0.0f, { 2, 3, 4, 5 } },
                             { P::throwFeedback, 25, 60 },
                             { P::vocLevel, 0, 0, 0.0f, { 0, 0, 0, 0, 40 } }, { P::vocCarrier, 0, 0, 0.0f, { 0, 1, 2 } },
                             { P::autoFormant, 0, 0, 0.0f, { 0, 0, 25, 50 } } },
        }};
        return rules[(size_t) juce::jlimit (0, SirenProcessor::kNumGroups - 1, group)];
    }
}

juce::String SirenProcessor::groupName (int group)
{
    static const juce::StringArray names { "Harmony", "Voices", "Ensemble", "Double", "Siren", "Stack", "Motion" };
    return names[juce::jlimit (0, kNumGroups - 1, group)];
}

SirenProcessor::SirenProcessor()
    : AudioProcessor (BusesProperties()
                          .withInput  ("Input",  juce::AudioChannelSet::stereo(), true)
                          .withOutput ("Output", juce::AudioChannelSet::stereo(), true)
                          .withInput  ("Beat (Sidechain)", juce::AudioChannelSet::stereo(), false)
                          // 1.2.0 per-voice outputs, after the main output (its place never moves).
                          // Off until the host turns them on, and used only with Settings > Multi-Out.
                          .withOutput ("Voice 1", juce::AudioChannelSet::stereo(), false)
                          .withOutput ("Voice 2", juce::AudioChannelSet::stereo(), false)
                          .withOutput ("Voice 3", juce::AudioChannelSet::stereo(), false)
                          .withOutput ("Voice 4", juce::AudioChannelSet::stereo(), false)
                          .withOutput ("Undertone", juce::AudioChannelSet::stereo(), false)
                          .withOutput ("Double", juce::AudioChannelSet::stereo(), false)
                          .withOutput ("Siren", juce::AudioChannelSet::stereo(), false)
                          .withOutput ("Vocoder", juce::AudioChannelSet::stereo(), false)),   // 1.3.0
      apvts (*this, nullptr, siren::state::kRootType, siren::createParameterLayout()),
      presets (apvts, &soundGate),
      midiLearn (*this)
{
    using E = siren::EngineParams;
    auto bind = [this] (const juce::String& id, void (*apply) (E&, float, int), int index = 0)
    {
        auto* v = apvts.getRawParameterValue (id);
        jassert (v != nullptr); // every ID used here must exist in the layout
        bindings.push_back ({ v, apply, index });
    };
    namespace P = siren::pid;

    // --- Global ---
    bind (P::inputGain,   [] (E& e, float v, int) { e.inputGainDb = v; });
    bind (P::outputGain,  [] (E& e, float v, int) { e.outputGainDb = v; });
    bind (P::mix,         [] (E& e, float v, int) { e.mix = pct (v); });
    bind (P::bypass,      [] (E& e, float v, int) { e.bypass = on (v); });
    bind (P::heatShield,  [] (E& e, float v, int) { e.heatShield = on (v); });
    bind (P::range,       [] (E& e, float v, int) { e.range = idx (v); });
    bind (P::sensitivity, [] (E& e, float v, int) { e.sensitivity = pct (v); });
    bind (P::seed,        [] (E& e, float v, int) { e.seed = (uint32_t) juce::jmax (1, idx (v)); });

    // --- Harmony ---
    bind (P::follow,      [] (E& e, float v, int) { e.follow = (siren::Follow) juce::jlimit (0, siren::kNumFollow - 1, idx (v)); });
    bind (P::key,         [] (E& e, float v, int) { e.key = juce::jlimit (0, 12, idx (v)); });
    bind (P::scale,       [] (E& e, float v, int) { e.scale = juce::jlimit (0, siren::kNumScales - 1, idx (v)); });
    bind (P::arrangement, [] (E& e, float v, int) { e.arrangement = juce::jlimit (0, siren::kNumArrangements - 1, idx (v)); });
    bind (P::voices,      [] (E& e, float v, int) { e.voices = juce::jlimit (1, siren::kNumHarmonies, idx (v)); });
    bind (P::tightness,   [] (E& e, float v, int) { e.tightness = pct (v); });
    bind (P::glide,       [] (E& e, float v, int) { e.glideMs = v; });
    bind (P::ear,         [] (E& e, float v, int) { e.ear = juce::jlimit (0, 2, idx (v)); });
    bind (P::mapMode,     [] (E& e, float v, int) { e.mapMode = (siren::MapMode) juce::jlimit (0, siren::kNumMapModes - 1, idx (v)); });

    // --- Voices ---
    for (int k = 0; k < siren::kNumHarmonies; ++k)
    {
        bind (P::interval (k), [] (E& e, float v, int i) { e.voice[(size_t) i].interval = juce::jlimit (0, siren::kNumIntervals - 1, idx (v)); }, k);
        bind (P::shift (k),    [] (E& e, float v, int i) { e.voice[(size_t) i].shift = juce::jlimit (-24, 24, idx (v)); }, k);
        bind (P::level (k),    [] (E& e, float v, int i) { e.voice[(size_t) i].level = pct (v); }, k);
        bind (P::pan (k),      [] (E& e, float v, int i) { e.voice[(size_t) i].pan = pct (v); }, k);
        bind (P::formant (k),  [] (E& e, float v, int i) { e.voice[(size_t) i].formant = v; }, k);
        bind (P::mute (k),     [] (E& e, float v, int i) { e.voice[(size_t) i].mute = on (v); }, k);
    }

    // --- Ensemble ---
    bind (P::humanize,    [] (E& e, float v, int) { e.humanize = pct (v); });
    bind (P::choir,       [] (E& e, float v, int) { e.choir = pct (v); });
    bind (P::character,   [] (E& e, float v, int) { e.characterSemis = v; });

    // --- Double ---
    bind (P::dblLevel,    [] (E& e, float v, int) { e.doubleLevel = pct (v); });
    bind (P::dblDetune,   [] (E& e, float v, int) { e.doubleDetuneCents = v; });
    bind (P::dblDelay,    [] (E& e, float v, int) { e.doubleDelayMs = v; });
    bind (P::dblSpread,   [] (E& e, float v, int) { e.doubleSpread = pct (v); });

    // --- Siren ---
    bind (P::sirenLevel,  [] (E& e, float v, int) { e.sirenLevel = pct (v); });
    bind (P::sirenPitch,  [] (E& e, float v, int) { e.sirenPitch = juce::jlimit (0, siren::kNumSirenPitches - 1, idx (v)); });
    bind (P::sirenAir,    [] (E& e, float v, int) { e.sirenAir = pct (v); });
    bind (P::sirenDrift,  [] (E& e, float v, int) { e.sirenDrift = pct (v); });
    bind (P::sirenSpace,  [] (E& e, float v, int) { e.sirenSpaceS = v; });
    bind (P::sirenHaunt,  [] (E& e, float v, int) { e.sirenHaunt = pct (v); });

    // --- Stack ---
    bind (P::stackLevel,  [] (E& e, float v, int) { e.stackLevel = pct (v); });
    bind (P::stackLowCut, [] (E& e, float v, int) { e.stackLowCutHz = v; });
    bind (P::stackAir,    [] (E& e, float v, int) { e.stackAirDb = v; });
    bind (P::stackGlue,   [] (E& e, float v, int) { e.stackGlue = pct (v); });
    bind (P::stackWidth,  [] (E& e, float v, int) { e.stackWidth = pct (v); });

    // --- 1.2.0 ---
    bind (P::underLevel,    [] (E& e, float v, int) { e.underLevel = pct (v); });
    bind (P::underOctave,   [] (E& e, float v, int) { e.underOctaves = juce::jlimit (1, 2, idx (v) + 1); });
    bind (P::underFormant,  [] (E& e, float v, int) { e.underFormant = v; });
    bind (P::pulseOn,       [] (E& e, float v, int) { e.pulseOn = on (v); });
    bind (P::pulseRate,     [] (E& e, float v, int) { e.pulseRate = juce::jlimit (0, siren::kNumPulseRates - 1, idx (v)); });
    bind (P::pulseSwing,    [] (E& e, float v, int) { e.pulseSwing = pct (v); });
    bind (P::pulseSmooth,   [] (E& e, float v, int) { e.pulseSmoothMs = v; });
    bind (P::pulseDepth,    [] (E& e, float v, int) { e.pulseDepth = pct (v); });
    bind (P::hold,          [] (E& e, float v, int) { e.hold = on (v); });
    bind (P::holdLevel,     [] (E& e, float v, int) { e.holdLevel = pct (v); });
    bind (P::throwLevel,    [] (E& e, float v, int) { e.throwLevel = pct (v); });
    bind (P::throwAuto,     [] (E& e, float v, int) { e.throwAuto = on (v); });
    bind (P::throwTime,     [] (E& e, float v, int) { e.throwTime = juce::jlimit (0, siren::kNumThrowTimes - 1, idx (v)); });
    bind (P::throwFeedback, [] (E& e, float v, int) { e.throwFeedback = pct (v); });
    bind (P::throwTone,     [] (E& e, float v, int) { e.throwTone = pct (v); });
    bind (P::throwPing,     [] (E& e, float v, int) { e.throwPingPong = on (v); });
    bind (P::throwWord,     [] (E& e, float v, int) { e.throwWord = juce::jlimit (0, siren::kNumThrowWords - 1, idx (v)); });
    for (int k = 0; k < siren::kPulseLanes; ++k)
        bind (P::throwSend (k), [] (E& e, float v, int i) { e.throwSend[(size_t) i] = pct (v); }, k);
    bind (P::throwNow,      [] (E&, float, int) {});   // a rising edge throws (see updateEngineParams)

    // --- 1.3.0 ---
    bind (P::autoFormant,   [] (E& e, float v, int) { e.autoFormant = pct (v); });
    bind (P::pulseMode,     [] (E& e, float v, int) { e.pulseMode = juce::jlimit (0, 1, idx (v)); });
    bind (P::arpOrder,      [] (E& e, float v, int) { e.arpOrder = juce::jlimit (0, siren::kNumArpOrders - 1, idx (v)); });
    bind (P::arpGate,       [] (E& e, float v, int) { e.arpGate = pct (v); });
    bind (P::vocLevel,      [] (E& e, float v, int) { e.vocLevel = pct (v); });
    bind (P::vocCarrier,    [] (E& e, float v, int) { e.vocCarrier = juce::jlimit (0, siren::Vocoder::kNumCarriers - 1, idx (v)); });
    bind (P::vocBands,      [] (E& e, float v, int) { e.vocBands = juce::jlimit (0, siren::Vocoder::kNumBandChoices - 1, idx (v)); });
    bind (P::vocFormant,    [] (E& e, float v, int) { e.vocFormant = v; });
    bind (P::vocSibilance,  [] (E& e, float v, int) { e.vocSibilance = pct (v); });
    bind (P::midiOut,       [] (E& e, float v, int) { e.midiOut = on (v); });
    bind (P::midiOutChannel,[] (E& e, float v, int) { e.midiOutChannel = juce::jlimit (1, 16, idx (v) + 1); });

    // Every automatable parameter must be bound, or it would silently do nothing.
    jassert ((int) bindings.size() == getParameters().size());

    bypassParam = apvts.getParameter (P::bypass);

    siren::state::migrate (apvts.state);
    apvts.state.setProperty (siren::state::kUiMode, "easy", nullptr);
    apvts.state.setProperty (siren::state::kPresetName, "Init", nullptr);

    slots[0] = slots[1] = captureValues();

    // 1.2.0: presets bring their Pulse pattern (a 1.1 user preset has none: the default).
    readPulseFromTree (apvts.state);
    presets.onPulse = [this] (int factoryPattern, const juce::ValueTree* userTree)
    {
        if (userTree != nullptr) { readPulseFromTree (*userTree); writePulseToTree (apvts.state); }
        else setPulsePattern (siren::pulsePreset (factoryPattern));
    };

    // Beat Link: map the shared region (a failure leaves Link unavailable, nothing else changes).
    if (const char* region = std::getenv ("SIREN_LINK_REGION")) linkMap.open (region);
    else linkMap.open();

    // After a host load: snap each parameter to its exact saved value (see PresetManager).
    stateGuard.onApplied = [this] { siren::PresetManager::syncParametersToState (apvts); };
    startTimerHz (30);
    addListener (&gestures);   // 1.3.0: gestures make Undo steps
}

SirenProcessor::~SirenProcessor()
{
    removeListener (&gestures);
    stopTimer();
}

bool SirenProcessor::isBusesLayoutSupported (const BusesLayout& layouts) const
{
    // Main: stereo in/out, or mono in/out.
    const auto out = layouts.getMainOutputChannelSet();
    if (out != juce::AudioChannelSet::stereo() && out != juce::AudioChannelSet::mono()) return false;
    if (layouts.getMainInputChannelSet() != out) return false;

    // Sidechain (optional): disabled, mono or stereo.
    if (layouts.inputBuses.size() > 1)
    {
        const auto sc = layouts.getChannelSet (true, 1);
        if (! sc.isDisabled() && sc != juce::AudioChannelSet::mono() && sc != juce::AudioChannelSet::stereo()) return false;
    }
    // 1.2.0 per-voice outputs: each disabled, mono or stereo.
    for (int b = 1; b < layouts.outputBuses.size(); ++b)
    {
        const auto o = layouts.getChannelSet (false, b);
        if (! o.isDisabled() && o != juce::AudioChannelSet::mono() && o != juce::AudioChannelSet::stereo()) return false;
    }
    return true;
}

void SirenProcessor::prepareToPlay (double sampleRate, int samplesPerBlock)
{
    currentSampleRate = sampleRate;
    scratch.setSize (4, juce::jmax (1, samplesPerBlock));
    auxScratch.setSize (2 * siren::kNumAuxOuts, juce::jmax (1, samplesPerBlock));
    noteOn = {};
    updateEngineParams();
    seenSoundChange = soundGate.current();   // a change made while stopped is simply current now
    holdingSound = false;
    liveLatencyActive = liveLatencyWanted.load();
    engineParams.liveLatency = liveLatencyActive;
    engine.setParams (engineParams);
    engine.prepare (sampleRate);
    audition.prepare (sampleRate);
    beatAudition.prepare (sampleRate);
    host.sampleRate.store (sampleRate);
    linkReader.prepare (sampleRate);
    sideProbe.prepare (sampleRate);
    sideQuietSamples = std::numeric_limits<juce::int64>::max() / 2;
    setLatencySamples (engine.getLatencySamples());
}

siren::TransportInfo SirenProcessor::readTransport() const
{
    siren::TransportInfo t;
    if (auto* head = getPlayHead())
        if (const auto pos = head->getPosition())
        {
            if (const auto bpm = pos->getBpm())         t.bpm = *bpm;
            if (const auto ppq = pos->getPpqPosition()) { t.ppqAtBlockStart = *ppq; t.hasPpq = true; }
            t.isPlaying = pos->getIsPlaying();
        }
    return t;
}

void SirenProcessor::updateEngineParams() noexcept
{
    auto& p = engineParams;   // every bound field is overwritten below
    for (const auto& b : bindings)
        b.apply (p, b.value->load (std::memory_order_relaxed), b.index);
    p.liveLatency = liveLatencyActive;
    p.pulse = getPulsePattern();   // 1.2.0
    // 1.2.0 THROW parameter (automation, MIDI learn): a rising edge throws.
    if (auto* t = apvts.getRawParameterValue (siren::pid::throwNow))
    {
        const float v = t->load (std::memory_order_relaxed);
        if (v >= 0.5f && lastThrowNow < 0.5f) engine.requestThrow();
        lastThrowNow = v;
    }
    engine.setParams (p);
}

void SirenProcessor::updateSound() noexcept
{
    // A sound change (preset, program, A/B, Ripple, state load) was started or made since the
    // last swap: keep the old settings and fade to the dry vocal; once fully dry and every new
    // value is written, take them all at once (voices snap, unheard) and fade back in.
    const uint32_t change = soundGate.current();
    if (! holdingSound && change != seenSoundChange)
    {
        holdingSound = true;
        engine.beginSoundChange();
    }
    if (! holdingSound) { updateEngineParams(); return; }

    if (! soundGate.busy() && engine.isFullyDry())
    {
        seenSoundChange = soundGate.current();
        holdingSound = false;
        updateEngineParams();
        engine.finishSoundChange();
    }
}

void SirenProcessor::handleMidi (const juce::MidiBuffer& midi) noexcept
{
    bool changed = false;
    for (const auto meta : midi)
    {
        const auto m = meta.getMessage();
        // 1.2.0: C0 toggles Hold, D0 throws. Neither is ever sung.
        if (m.isNoteOn() && m.getNoteNumber() == siren::pid::kHoldNote) { holdToggleRequested.store (true); continue; }
        if (m.isNoteOn() && m.getNoteNumber() == siren::pid::kThrowNote) { engine.requestThrow(); continue; }
        if (m.isNoteOff() && (m.getNoteNumber() == siren::pid::kHoldNote || m.getNoteNumber() == siren::pid::kThrowNote)) continue;
        if (m.isNoteOn())
        {
            noteOn[(size_t) m.getNoteNumber()] = true; changed = true;
            const int seen = host.midiNotes.fetch_add (1, std::memory_order_relaxed) + 1;
            engine.getVisualState().midiNotesSeen.store (seen, std::memory_order_relaxed);
        }
        else if (m.isNoteOff()) { noteOn[(size_t) m.getNoteNumber()] = false; changed = true; }
        else if (m.isAllNotesOff() || m.isAllSoundOff()) { noteOn = {}; changed = true; }
        else if (m.isController()) { midiLearn.handleCc (m.getControllerNumber(), m.getControllerValue()); host.midiCcs.fetch_add (1, std::memory_order_relaxed); }
    }
    if (! changed) return;
    std::array<int, 16> held {};
    int count = 0;
    for (int note = 0; note < 128 && count < (int) held.size(); ++note)
        if (noteOn[(size_t) note]) held[(size_t) count++] = note;
    engine.setHeldNotes (held.data(), count);
}

void SirenProcessor::processBlock (juce::AudioBuffer<float>& buffer, juce::MidiBuffer& midi)
{
    juce::ScopedNoDenormals noDenormals;
    const int n = buffer.getNumSamples();
    handleMidi (midi);
    if (n == 0) return;

    // Latency mode change (Settings menu or a loaded session): the host was told on the
    // message thread; the voices restart on the new grid.
    if (const bool want = liveLatencyWanted.load(); want != liveLatencyActive)
    {
        liveLatencyActive = want;
        engine.setLiveLatency (want);
    }

    auto mainIn = getBusBuffer (buffer, true, 0);
    auto mainOut = getBusBuffer (buffer, false, 0);
    const int channels = mainOut.getNumChannels();
    for (int c = mainIn.getNumChannels(); c < channels; ++c) mainOut.clear (c, 0, n);
    if (channels == 0) return;

    updateSound();

    // Grow scratch only if a host exceeds its announced block size (rare, but some do).
    if (scratch.getNumSamples() < n) scratch.setSize (4, n, false, false, true);
    if (auxScratch.getNumSamples() < n) auxScratch.setSize (2 * siren::kNumAuxOuts, n, false, false, true);

    // 1.2.0 per-voice outputs: an output in use (Multi-Out on, the host's bus on) takes its
    // layer out of the main mix. Every other output is silent.
    siren::AuxOut aux;
    const bool multi = multiOutWanted.load (std::memory_order_relaxed);
    for (int a = 0; a < siren::kNumAuxOuts; ++a)
    {
        const int busIndex = 1 + a;
        if (busIndex >= getBusCount (false)) break;
        auto* bus = getBus (false, busIndex);
        if (bus == nullptr || ! bus->isEnabled()) continue;
        auto ob = getBusBuffer (buffer, false, busIndex);
        if (ob.getNumChannels() == 0) continue;
        for (int c = 0; c < ob.getNumChannels(); ++c) ob.clear (c, 0, n);
        if (! multi) continue;
        aux.l[(size_t) a] = ob.getWritePointer (0);
        aux.r[(size_t) a] = ob.getNumChannels() > 1 ? ob.getWritePointer (1) : auxScratch.getWritePointer (2 * a + 1);
    }

    // Sidechain: the beat (if the host enabled and fed the bus).
    const float* scL = nullptr;
    const float* scR = nullptr;
    if (getBusCount (true) > 1 && getBus (true, 1)->isEnabled())
    {
        auto side = getBusBuffer (buffer, true, 1);
        if (side.getNumChannels() > 0)
        {
            scL = side.getReadPointer (0);
            scR = side.getReadPointer (side.getNumChannels() > 1 ? 1 : 0);
        }
    }

    auto* l = mainOut.getWritePointer (0);
    auto* r = channels >= 2 ? mainOut.getWritePointer (1) : scratch.getWritePointer (0);
    if (channels < 2) std::copy (l, l + n, r);

    // Standalone: the vocal file plays as the input, the beat file into the sidechain (and
    // into the output after processing, so you hear what Siren follows).
    float* beatL = nullptr;
    float* beatR = nullptr;
    if (isStandalone())
    {
        audition.render (l, r, n);
        beatL = scratch.getWritePointer (1);
        beatR = scratch.getWritePointer (2);
        if (beatAudition.render (beatL, beatR, n)) { scL = beatL; scR = beatR; }
        else beatL = beatR = nullptr;
    }

    // The host's own sidechain (not the standalone's beat file): its peak decides whether it
    // is in charge, and feeds the Host readout.
    const bool hostSide = scL != nullptr && scL != beatL;
    float hostSidePeak = 0.0f;
    if (hostSide)
        for (int i = 0; i < n; ++i) hostSidePeak = std::max (hostSidePeak, std::max (std::abs (scL[i]), std::abs (scR[i])));

    // 1.1.0 Beat Link: Siren Link's beat when no beat file plays and the sidechain is not in charge.
    if (beatL == nullptr) pullLinkedBeat (scL, scR, hostSide, hostSidePeak, n);

    const auto transport = readTransport();
    {
        // Host readout (observation only).
        constexpr auto rl = std::memory_order_relaxed;
        host.bpm.store (transport.bpm, rl);
        host.hasBpm.store (transport.bpm > 0.0, rl);
        host.hasPpq.store (transport.hasPpq, rl);
        host.ppq.store (transport.ppqAtBlockStart, rl);
        host.playing.store (transport.isPlaying, rl);
        host.block.store (n, rl);
        host.blocks.fetch_add (1, rl);
        host.sideBus.store (hostSide, rl);
        if (hostSide && hostSidePeak > host.sidePeak.load (rl)) host.sidePeak.store (hostSidePeak, rl);
    }
    engine.process (l, r, n, transport, scL, scR, &aux);
    for (int a = 0; a < siren::kNumAuxOuts; ++a)   // a mono output gets both sides
    {
        if (aux.l[(size_t) a] == nullptr || aux.r[(size_t) a] != auxScratch.getWritePointer (2 * a + 1)) continue;
        for (int i = 0; i < n; ++i) aux.l[(size_t) a][i] = 0.5f * (aux.l[(size_t) a][i] + aux.r[(size_t) a][i]);
    }

    // 1.3.0 MIDI out: Siren's own notes replace the input (which it has already read). Each note
    // goes out on the channel it started on, so changing the channel never leaves one hanging.
    midi.clear();
    {
        const int ch = juce::jlimit (1, 16, engine.getParams().midiOutChannel);
        engine.takeMidi (n, [&] (int offset, int note, int vel)
        {
            if (vel > 0) { midiChannelSent = ch; midi.addEvent (juce::MidiMessage::noteOn (ch, note, (juce::uint8) vel), offset); }
            else midi.addEvent (juce::MidiMessage::noteOff (midiChannelSent, note), offset);
        });
    }

    if (beatL != nullptr)
        for (int i = 0; i < n; ++i) { l[i] += 0.8f * beatL[i]; r[i] += 0.8f * beatR[i]; }
    if (channels < 2)
        for (int i = 0; i < n; ++i) l[i] = 0.5f * (l[i] + r[i]);
}

void SirenProcessor::pullLinkedBeat (const float*& scL, const float*& scR, bool hostSide, float hostSidePeak, int n) noexcept
{
    using siren::link::Reader;
    constexpr auto rl = std::memory_order_relaxed;
    auto& v = engine.getVisualState();

    const int wanted = linkChannelWanted.load (rl);
    if (wanted != linkReader.getChannel()) linkReader.setChannel (wanted);

    // A routed sidechain that carries sound stays in charge until it has been quiet for 1 s
    // (FL Studio and the rest work exactly as before). A connected but never-sounding sidechain
    // (Serato Studio) is never in charge.
    if (hostSide && hostSidePeak > 1.0e-4f) sideQuietSamples = 0;
    else sideQuietSamples += n;

    // 1.1.1: is the sidechain tonal (notes) or drums only? Probed all the time, so a hand-over
    // either way is decided on the sidechain's own sound (Siren's listener may be on the link).
    if (hostSide)
        for (int i = 0; i < n; i += 256)
        {
            float mono[256];
            const int len = std::min (256, n - i);
            for (int k = 0; k < len; ++k) mono[k] = 0.5f * (scL[i + k] + scR[i + k]);
            sideProbe.push (mono, len);
        }
    const bool sideSounding = hostSide && sideQuietSamples < (juce::int64) currentSampleRate;
    const bool sidechainInCharge = sideSounding && sideProbe.reading().tonal;
    sideDrumsOnly.store (sideSounding && ! sideProbe.reading().tonal, rl);

    Reader::Status status;
    bool inUse = false;
    if (sidechainInCharge)
        status = linkReader.skip (n);   // stay current, so a hand-over is seamless
    else
    {
        auto* buf = scratch.getWritePointer (3);
        status = linkReader.read (buf, n);
        if (status == Reader::Status::Live) { scL = scR = buf; inUse = true; }
    }
    v.linkChannel.store (wanted, rl);
    v.linkStatus.store ((int) status, rl);
    v.linkInUse.store (inUse, rl);
}

void SirenProcessor::timerCallback()
{
    midiLearn.applyPending();
    // 1.2.0: MIDI C0 latches Hold (the parameter changes on the message thread, so the host
    // records it like a click on HOLD).
    if (holdToggleRequested.exchange (false))
        if (auto* h = apvts.getParameter (siren::pid::hold))
        {
            h->beginChangeGesture();
            h->setValueNotifyingHost (h->getValue() >= 0.5f ? 0.0f : 1.0f);
            h->endChangeGesture();
        }
}

void SirenProcessor::setMultiOut (bool on)
{
    multiOutWanted.store (on);   // saved by writeSessionState
}

siren::PulsePattern SirenProcessor::getPulsePattern() const noexcept
{
    siren::PulsePattern p;
    for (int l = 0; l < siren::kPulseLanes; ++l)
        for (int s = 0; s < siren::kPulseSteps; ++s)
            p.step[(size_t) l][(size_t) s] = pulseSteps[(size_t) (l * siren::kPulseSteps + s)].load (std::memory_order_relaxed);
    return p;
}

void SirenProcessor::setPulsePattern (const siren::PulsePattern& p)
{
    for (int l = 0; l < siren::kPulseLanes; ++l)
        for (int s = 0; s < siren::kPulseSteps; ++s)
            pulseSteps[(size_t) (l * siren::kPulseSteps + s)].store (juce::jlimit (0.0f, 1.0f, p.step[(size_t) l][(size_t) s]), std::memory_order_relaxed);
    writePulseToTree (apvts.state);
}

void SirenProcessor::setPulseStep (int lane, int step, float level)
{
    // One click is one Undo step; a drag across steps is one step if the editor brackets it.
    beginUndoStep();
    auto p = getPulsePattern();
    p.step[(size_t) juce::jlimit (0, siren::kPulseLanes - 1, lane)][(size_t) juce::jlimit (0, siren::kPulseSteps - 1, step)] = level;
    setPulsePattern (p);
    endUndoStep();
}

void SirenProcessor::writePulseToTree (juce::ValueTree& root) const
{
    // <Pulse data="lane0 steps;lane1 steps;..."/>: part of the sound (presets keep it).
    juce::StringArray lanes;
    const auto p = getPulsePattern();
    for (int l = 0; l < siren::kPulseLanes; ++l)
    {
        juce::StringArray steps;
        for (int s = 0; s < siren::kPulseSteps; ++s) steps.add (juce::String (p.step[(size_t) l][(size_t) s], 3));
        lanes.add (steps.joinIntoString (","));
    }
    auto child = root.getOrCreateChildWithName (siren::state::kPulse, nullptr);
    child.setProperty (siren::state::kData, lanes.joinIntoString (";"), nullptr);
}

void SirenProcessor::readPulseFromTree (const juce::ValueTree& root)
{
    // Missing (a 1.1 session or preset): the default pattern.
    auto p = siren::pulsePreset (0);
    const auto child = root.getChildWithName (siren::state::kPulse);
    if (child.isValid())
    {
        juce::StringArray lanes;
        lanes.addTokens (child.getProperty (siren::state::kData).toString(), ";", {});
        for (int l = 0; l < juce::jmin (siren::kPulseLanes, lanes.size()); ++l)
        {
            juce::StringArray steps;
            steps.addTokens (lanes[l], ",", {});
            for (int s = 0; s < juce::jmin (siren::kPulseSteps, steps.size()); ++s)
                p.step[(size_t) l][(size_t) s] = juce::jlimit (0.0f, 1.0f, steps[s].getFloatValue());
        }
        // 1.3.0: a 1.2 pattern has no Vocoder lane: the Vocoder follows Voice 1.
        for (int l = juce::jmax (1, lanes.size()); l < siren::kPulseLanes; ++l) p.step[(size_t) l] = p.step[0];
    }
    for (int l = 0; l < siren::kPulseLanes; ++l)
        for (int s = 0; s < siren::kPulseSteps; ++s)
            pulseSteps[(size_t) (l * siren::kPulseSteps + s)].store (p.step[(size_t) l][(size_t) s], std::memory_order_relaxed);
}

juce::String SirenProcessor::hostReport()
{
    constexpr auto rl = std::memory_order_relaxed;
    auto& v = engine.getVisualState();
    const float peak = host.sidePeak.exchange (0.0f, rl);
    static const char* follows[] { "Beat", "Key", "MIDI Chord", "MIDI Notes", "Fixed" };
    static const char* sources[] { "none", "the beat on the sidechain", "the Chord Map", "MIDI", "the key" };

    juce::String side = "not connected";
    if (host.sideBus.load (rl))
        side = peak > 1.0e-5f ? "connected, " + juce::String (juce::Decibels::gainToDecibels (peak), 1) + " dB peak"
                                    + (sideDrumsOnly.load (rl) ? juce::String (", no notes (drums only?): not used for chords") : juce::String())
                              : juce::String ("connected, silent");

    juce::String r;
    r << "Siren " << JucePlugin_VersionString << " host report\n"
      << "Host: " << juce::PluginHostType().getHostDescription() << " (" << getWrapperTypeDescription (wrapperType) << ")\n"
      << "Tempo from host: " << (host.hasBpm.load (rl) ? juce::String (host.bpm.load (rl), 2) + " BPM" : juce::String ("none")) << "\n"
      << "Play position from host: " << (host.hasPpq.load (rl) ? "yes (" + juce::String (host.ppq.load (rl), 2) + " beats)" : juce::String ("none")) << "\n"
      << "Host says playing: " << (host.playing.load (rl) ? "yes" : "no") << "\n"
      << "MIDI received: " << host.midiNotes.load (rl) << " notes, " << host.midiCcs.load (rl) << " CCs\n"
      << "Sidechain: " << side << "\n"
      << "Beat Link: " << linkReport() << "\n"
      << "Sample rate: " << juce::String (host.sampleRate.load (rl), 0) << " Hz, block " << host.block.load (rl) << " samples\n"
      << "Reported latency: " << getLatencySamples() << " samples\n"
      << "Follow: " << follows[juce::jlimit (0, 4, v.follow.load (rl))]
      << ", harmony from " << sources[juce::jlimit (0, 4, v.chordSource.load (rl))]
      << (v.key.load (rl) >= 0 ? ", key " + juce::String (siren::keyName (v.key.load (rl))) : juce::String()) << "\n";
    if (host.blocks.load (rl) == 0) r << "(No audio has been processed yet: press play, then REFRESH.)\n";
    return r;
}

juce::AudioProcessorEditor* SirenProcessor::createEditor()
{
    return new SirenEditor (*this);
}

// --- Session settings ----------------------------------------------------------------------
void SirenProcessor::setMixLocked (bool locked)
{
    mixLocked.store (locked);
    apvts.state.setProperty (siren::state::kMixLock, locked, nullptr);
}

void SirenProcessor::setLiveLatency (bool live)
{
    if (liveLatencyWanted.exchange (live) == live) return;
    apvts.state.setProperty (siren::state::kLiveLatency, live, nullptr);
    // The engine switches at the next block; the host is told now. Voice latency (Live 3 ms,
    // Studio 15 ms) plus the Heat Shield lookahead.
    const int voiceLatency = juce::jmax (16, (int) std::lround (currentSampleRate * (live ? 0.003 : 0.015)));
    setLatencySamples (voiceLatency + engine.getLatencySamples() - engine.getVoices().getLatency());
}

void SirenProcessor::setLinkChannel (int channel)
{
    channel = juce::jlimit (0, siren::link::kChannels, channel);
    linkChannelWanted.store (channel);   // saved by writeSessionState (any thread may call this)
}

juce::String SirenProcessor::linkReport() const
{
    using S = siren::link::Reader::Status;
    constexpr auto rl = std::memory_order_relaxed;
    const auto& v = engine.getVisualState();
    const int ch = linkChannelWanted.load (rl);
    if (! linkMap.isOpen()) return "unavailable (the system refused the shared memory)";
    if (ch == 0) return "off";
    const juce::String on = "channel " + juce::String (ch) + ": ";
    switch ((S) v.linkStatus.load (rl))
    {
        case S::Live:
        {
            const float pk = linkReader.senderPeak();
            const juce::String level = pk > 1.0e-5f ? juce::String (juce::Decibels::gainToDecibels (pk), 1) + " dB" : juce::String ("silent");
            return on + "Siren Link connected (" + level + "), "
                   + (v.linkInUse.load (rl) ? (sideDrumsOnly.load (rl) ? "Siren follows it (the sidechain has no notes: drums only?)"
                                                                       : "Siren follows it")
                                            : "standing by: the sidechain has the beat");
        }
        case S::RateMismatch: return on + "Siren Link runs at " + juce::String ((int) linkReader.senderRate()) + " Hz, not this rate";
        case S::NoSender:     return on + "no Siren Link playing on this channel";
        case S::Off:          return "off";
        case S::Unavailable:  return "unavailable";
    }
    return on;
}

void SirenProcessor::clearChordMap()
{
    engine.requestMapClear();
}

void SirenProcessor::restoreLockedMix (float mixValue)
{
    if (! isMixLocked()) return;
    if (auto* p = apvts.getParameter (siren::pid::mix); p != nullptr && std::abs (p->getValue() - mixValue) > 1.0e-7f)
        p->setValueNotifyingHost (mixValue);
}

// --- A/B compare and morph ------------------------------------------------------------------
bool SirenProcessor::isSoundParameter (int index) const
{
    const auto& params = getParameters();
    if (! juce::isPositiveAndBelow (index, params.size()) || params[index] == bypassParam) return false;
    if (auto* withId = dynamic_cast<juce::AudioProcessorParameterWithID*> (params[index]))
    {
        if (siren::pid::isPerformance (withId->paramID) || siren::pid::isSetup (withId->paramID)) return false;
        if (isMixLocked() && withId->paramID == siren::pid::mix) return false;
    }
    return true;
}

std::vector<float> SirenProcessor::captureValues() const
{
    std::vector<float> v;
    for (auto* p : getParameters()) v.push_back (p->getValue());
    return v;
}

void SirenProcessor::applyValues (const std::vector<float>& values)
{
    const auto& params = getParameters();
    for (int i = 0; i < params.size() && i < (int) values.size(); ++i)
    {
        if (! isSoundParameter (i)) continue;   // compare never toggles bypass or the setup
        if (std::abs (params[i]->getValue() - values[(size_t) i]) > 1.0e-7f)
            params[i]->setValueNotifyingHost (values[(size_t) i]);
    }
}

void SirenProcessor::selectSlot (int slot)
{
    slot = juce::jlimit (0, 1, slot);
    const int current = activeSlot.load();
    if (slot == current) return;
    std::vector<float> recall;
    beginUndoStep();
    {
        const juce::ScopedLock sl (sessionLock);
        slots[(size_t) current] = captureValues();
        if (! slotUsed[(size_t) slot])
        {
            // First visit: start from the current sound rather than Init, so nothing is lost.
            slots[(size_t) slot] = slots[(size_t) current];
            slotUsed[(size_t) slot] = true;
        }
        recall = slots[(size_t) slot];
    }
    activeSlot.store (slot);
    {
        lowkei::SoundChangeGate::Scope change (soundGate);   // A/B switch: fade, swap, fade
        applyValues (recall);   // outside the lock: the host hears about each change
    }
    endUndoStep();
}

void SirenProcessor::copyActiveToOtherSlot()
{
    const juce::ScopedLock sl (sessionLock);
    const int current = activeSlot.load();
    slots[(size_t) current] = captureValues();
    slots[(size_t) (1 - current)] = slots[(size_t) current];
    slotUsed = { true, true };
}

void SirenProcessor::morph (float amount)
{
    // No sound-change gate: morphing is a continuous gesture. Levels and formants glide; an
    // arrangement or interval that flips at the half-way point glides to its new note.
    amount = juce::jlimit (0.0f, 1.0f, amount);
    const auto& params = getParameters();
    std::array<std::vector<float>, 2> ab;
    {
        const juce::ScopedLock sl (sessionLock);
        ab = slots;
    }
    std::vector<float> out (ab[0].size());
    for (size_t i = 0; i < out.size() && i < (size_t) params.size() && i < ab[1].size(); ++i)
    {
        const float a = ab[0][i], b = ab[1][i];
        const bool stepped = params[(int) i]->isDiscrete() || params[(int) i]->isBoolean();
        out[i] = stepped ? (amount < 0.5f ? a : b) : a + (b - a) * amount;
    }
    applyValues (out);
}

// --- Ripple ------------------------------------------------------------------------------------
void SirenProcessor::setGroupLocked (int group, bool locked) noexcept
{
    if (! juce::isPositiveAndBelow (group, (int) kNumGroups)) return;
    if (locked) lockMask.fetch_or (1 << group);
    else        lockMask.fetch_and (~(1 << group));
}

void SirenProcessor::ripple (juce::int64 seed)
{
    juce::Random rng (seed != 0 ? seed : juce::Time::currentTimeMillis());
    beginUndoStep();
    lowkei::SoundChangeGate::Scope change (soundGate);   // a new sound: fade, swap, fade
    for (int g = 0; g < kNumGroups; ++g)
    {
        if (isGroupLocked (g)) continue;
        for (const auto& rule : rulesFor (g))
        {
            auto* p = apvts.getParameter (rule.id);
            jassert (p != nullptr);
            if (p == nullptr) continue;
            float v;
            if (rule.chance > 0.0f)             v = rng.nextFloat() < rule.chance ? 1.0f : 0.0f;
            else if (! rule.steps.empty())      v = rule.steps[(size_t) rng.nextInt ((int) rule.steps.size())];
            else                                v = rule.lo + (rule.hi - rule.lo) * rng.nextFloat();
            if (p->isDiscrete() && rule.chance <= 0.0f) v = std::round (v);
            p->beginChangeGesture();
            p->setValueNotifyingHost (p->convertTo0to1 (v));
            p->endChangeGesture();
        }
    }
    if (! isGroupLocked (GMotion))   // 1.3.0: and a Pulse pattern
        setPulsePattern (siren::pulsePreset (rng.nextInt (siren::kNumPulsePresets)));
    apvts.state.setProperty (siren::state::kPresetName, "Ripple", nullptr);
    apvts.state.setProperty (siren::state::kFactoryIndex, -1, nullptr);
    updateHostDisplay (ChangeDetails().withProgramChanged (true));
    endUndoStep();
}

// --- 1.3.0 Undo / Redo --------------------------------------------------------------------------
SirenProcessor::Snapshot SirenProcessor::captureSnapshot() const { return { captureValues(), getPulsePattern() }; }

void SirenProcessor::dropStaleHistory()
{
    // A session load (any thread) replaces the sound: the old steps no longer apply.
    if (! historyStale.exchange (false)) return;
    undoStack.clear();
    redoStack.clear();
    gestureDepth = undoDepth = 0;
    ++undoGeneration;
}

void SirenProcessor::applySnapshot (const Snapshot& s)
{
    const juce::ScopedValueSetter<bool> guard (applyingUndo, true);
    const auto& params = getParameters();
    int changed = 0;
    for (int i = 0; i < params.size() && i < (int) s.values.size(); ++i)
        if (isSoundParameter (i) && std::abs (params[i]->getValue() - s.values[(size_t) i]) > 1.0e-7f) ++changed;
    if (changed > 2)
    {
        lowkei::SoundChangeGate::Scope change (soundGate);   // a big jump (a preset, Ripple): fade, swap, fade
        applyValues (s.values);
    }
    else applyValues (s.values);
    if (s.pulse != getPulsePattern()) setPulsePattern (s.pulse);
}

void SirenProcessor::commitUndo (Snapshot before)
{
    if (applyingUndo || before == captureSnapshot()) return;
    undoStack.push_back (std::move (before));
    if (undoStack.size() > kMaxUndo) undoStack.erase (undoStack.begin());
    redoStack.clear();
    ++undoGeneration;
}

void SirenProcessor::beginUndoStep()
{
    dropStaleHistory();
    if (applyingUndo) return;
    if (undoDepth++ == 0 && gestureDepth == 0) undoBefore = captureSnapshot();
}

void SirenProcessor::endUndoStep()
{
    if (applyingUndo || undoDepth == 0) return;
    if (--undoDepth == 0 && gestureDepth == 0) commitUndo (undoBefore);
}

void SirenProcessor::undo()
{
    dropStaleHistory();
    if (undoStack.empty()) return;
    auto target = undoStack.back();
    undoStack.pop_back();
    redoStack.push_back (captureSnapshot());
    applySnapshot (target);
    ++undoGeneration;
}

void SirenProcessor::redo()
{
    dropStaleHistory();
    if (redoStack.empty()) return;
    auto target = redoStack.back();
    redoStack.pop_back();
    undoStack.push_back (captureSnapshot());
    applySnapshot (target);
    ++undoGeneration;
}

// A knob, switch or menu in Siren's editor (or a host's generic editor) brackets its change with
// a gesture: one gesture (or several overlapping ones) is one step. Automation sends none.
void SirenProcessor::gestureBegan (int index)
{
    if (applyingUndo || undoDepth > 0 || ! isSoundParameter (index)) return;
    if (! juce::MessageManager::existsAndIsCurrentThread()) return;
    dropStaleHistory();
    if (gestureDepth++ == 0) undoBefore = captureSnapshot();
}

void SirenProcessor::gestureEnded (int index)
{
    if (applyingUndo || undoDepth > 0 || gestureDepth == 0 || ! isSoundParameter (index)) return;
    if (! juce::MessageManager::existsAndIsCurrentThread()) return;
    if (--gestureDepth == 0) commitUndo (undoBefore);
}

// --- Session state (MIDI map, A/B slots, locks, Mix Lock, Latency, Chord Map) ------------------
void SirenProcessor::writeSessionState (juce::ValueTree& root) const
{
    root.setProperty (siren::state::kMixLock, isMixLocked(), nullptr);
    root.setProperty (siren::state::kLiveLatency, isLiveLatency(), nullptr);
    root.setProperty (siren::state::kLinkChannel, getLinkChannel(), nullptr);
    root.setProperty (siren::state::kMultiOut, isMultiOut(), nullptr);
    writePulseToTree (root);

    auto compare = root.getOrCreateChildWithName (siren::state::kCompare, nullptr);
    compare.removeAllChildren (nullptr);
    const int active = activeSlot.load();
    compare.setProperty (siren::state::kActive, active, nullptr);

    // The active slot is the live sound (saved as parameters); store the other one if it was used.
    const int other = 1 - active;
    {
        const juce::ScopedLock sl (sessionLock);
        if (slotUsed[(size_t) other])
        {
            juce::ValueTree slot (siren::state::kSlot);
            slot.setProperty (siren::state::kIndex, other, nullptr);
            const auto& params = getParameters();
            for (int i = 0; i < params.size() && i < (int) slots[(size_t) other].size(); ++i)
                if (auto* withId = dynamic_cast<juce::AudioProcessorParameterWithID*> (params[i]))
                    slot.setProperty (withId->paramID, slots[(size_t) other][(size_t) i], nullptr);
            compare.appendChild (slot, nullptr);
        }
    }

    juce::StringArray locked;
    for (int g = 0; g < kNumGroups; ++g)
        if (isGroupLocked (g)) locked.add (groupName (g));
    auto locks = root.getOrCreateChildWithName (siren::state::kLocks, nullptr);
    locks.setProperty (siren::state::kGroups, locked.joinIntoString (","), nullptr);

    auto chordMap = root.getOrCreateChildWithName (siren::state::kChordMap, nullptr);
    chordMap.setProperty (siren::state::kData, juce::String (engine.getChordMap().serialise()), nullptr);
}

void SirenProcessor::readSessionState (const juce::ValueTree& root)
{
    mixLocked.store ((bool) root.getProperty (siren::state::kMixLock, false));
    setLiveLatency ((bool) root.getProperty (siren::state::kLiveLatency, false));
    setLinkChannel ((int) root.getProperty (siren::state::kLinkChannel, 1));   // 1.0.x sessions: channel 1
    setMultiOut ((bool) root.getProperty (siren::state::kMultiOut, false));
    readPulseFromTree (root);

    int mask = 0;
    const auto locked = juce::StringArray::fromTokens (root.getChildWithName (siren::state::kLocks).getProperty (siren::state::kGroups).toString(), ",", {});
    for (int g = 0; g < kNumGroups; ++g)
        if (locked.contains (groupName (g))) mask |= 1 << g;
    lockMask.store (mask);

    // The Chord Map: learning pauses while the map is replaced.
    {
        const auto data = root.getChildWithName (siren::state::kChordMap).getProperty (siren::state::kData).toString();
        engine.suspendLearning (true);
        engine.getChordMap().deserialise (data.toStdString());
        engine.suspendLearning (false);
    }

    const auto live = captureValues();
    const auto compare = root.getChildWithName (siren::state::kCompare);
    const bool hasOther = compare.isValid() && compare.getChildWithName (siren::state::kSlot).isValid();
    const int active = hasOther ? juce::jlimit (0, 1, (int) compare.getProperty (siren::state::kActive, 0)) : 0;

    std::vector<float> otherValues = live;   // parameters missing from an older save keep the live value
    if (hasOther)
    {
        const auto slot = compare.getChildWithName (siren::state::kSlot);
        const auto& params = getParameters();
        for (int i = 0; i < params.size(); ++i)
            if (auto* withId = dynamic_cast<juce::AudioProcessorParameterWithID*> (params[i]))
                if (slot.hasProperty (withId->paramID))
                    otherValues[(size_t) i] = juce::jlimit (0.0f, 1.0f, (float) slot.getProperty (withId->paramID));
    }

    const juce::ScopedLock sl (sessionLock);
    slots[(size_t) active] = live;
    slots[(size_t) (1 - active)] = hasOther ? otherValues : live;
    slotUsed = { true, hasOther };
    activeSlot.store (active);
}

// --- Programs ---------------------------------------------------------------------------------
int SirenProcessor::getNumPrograms()                      { return presets.numFactoryPresets(); }
int SirenProcessor::getCurrentProgram()                   { return juce::jmax (0, presets.currentFactoryIndex()); }
const juce::String SirenProcessor::getProgramName (int i) { return presets.factoryName (i); }

void SirenProcessor::setCurrentProgram (int index)
{
    loadFactoryPreset (index);
}

void SirenProcessor::loadFactoryPreset (int index)
{
    const float mix = apvts.getParameter (siren::pid::mix)->getValue();
    beginUndoStep();
    {
        lowkei::SoundChangeGate::Scope change (soundGate);
        presets.loadFactory (index);
        restoreLockedMix (mix);
    }
    endUndoStep();
    updateHostDisplay (ChangeDetails().withProgramChanged (true));
}

bool SirenProcessor::loadUserPreset (const juce::File& file)
{
    const float mix = apvts.getParameter (siren::pid::mix)->getValue();
    beginUndoStep();
    {
        lowkei::SoundChangeGate::Scope change (soundGate);
        if (! presets.loadUser (file)) { endUndoStep(); return false; }
        restoreLockedMix (mix);
    }
    endUndoStep();
    updateHostDisplay (ChangeDetails().withProgramChanged (true));
    return true;
}

// --- View mode --------------------------------------------------------------------------------
bool SirenProcessor::isProMode() const { return apvts.state.getProperty (siren::state::kUiMode).toString() == "pro"; }
void SirenProcessor::setProMode (bool pro) { apvts.state.setProperty (siren::state::kUiMode, pro ? "pro" : "easy", nullptr); }

// --- State ------------------------------------------------------------------------------------
void SirenProcessor::getStateInformation (juce::MemoryBlock& destData)
{
    // Every parameter is saved exactly: hosts and validators require state to round-trip
    // bit-for-bit (undo, session compare).
    auto tree = stateGuard.getState();   // safe on any thread (see StateGuard.h)
    midiLearn.writeState (tree);
    writeSessionState (tree);
    if (auto xml = tree.createXml())
        copyXmlToBinary (*xml, destData);
}

void SirenProcessor::setStateInformation (const void* data, int sizeInBytes)
{
    historyStale.store (true);   // 1.3.0: Undo starts over from the loaded sound
    if (auto xml = getXmlFromBinary (data, sizeInBytes))
        if (xml->hasTagName (stateGuard.stateType()))
        {
            auto tree = juce::ValueTree::fromXml (*xml);
            siren::state::migrate (tree);
            // Parameters at once; apvts.state itself on the message thread (onApplied).
            // Some hosts (Serato's own preset browser among them) load sounds this way while
            // playing, so it is a sound change like any preset.
            {
                lowkei::SoundChangeGate::Scope change (soundGate);
                stateGuard.setState (tree);
            }
            // Session data from the incoming tree, never the live one: both are thread-safe.
            midiLearn.readState (tree);
            readSessionState (tree);
            updateHostDisplay (ChangeDetails().withProgramChanged (true));
        }
}

juce::AudioProcessor* JUCE_CALLTYPE createPluginFilter()
{
    return new SirenProcessor();
}
