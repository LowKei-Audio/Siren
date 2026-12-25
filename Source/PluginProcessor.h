#pragma once
// Siren audio processor: bridges JUCE (parameters, buses, state, presets,
// MIDI, host transport) to the JUCE-free SirenEngine.
//
// Threading: parameters reach the audio thread through APVTS atomics, bound
// once into a table of plain function pointers. MIDI-learned CC values are
// applied on the message thread so hosts record them as normal automation. The
// ValueTree is only touched on the message thread (StateGuard).
//
// Sound changes (preset, program, A/B, Ripple, state load) are bracketed by a
// SoundChangeGate. The audio thread keeps playing the old settings while the
// output fades to the aligned dry vocal, takes every new value at once, snaps
// the voices, and fades the new sound in (the LowKei fade-to-dry fix).
//
// Buses: stereo or mono in/out, plus an optional stereo sidechain: the beat
// that Beat mode listens to. MIDI: held notes drive MIDI Chord and MIDI Notes
// modes (any channel); CCs feed MIDI learn.
//
// Session data (never in presets): the view mode, Mix Lock, Latency, the Beat Link
// channel, the MIDI map, A/B, Ripple locks and the Chord Map (the song's chords on the
// timeline).
//
// 1.1.0 Beat Link: where the beat comes from, in order:
//   1. the host's sidechain, while it carries sound (it stays in charge for 1 s of quiet)
//      and, 1.1.1, while that sound has notes: a sidechain with drums only (Serato's
//      drum deck) hands over to a Siren Link that is playing;
//   2. Siren Link on the chosen channel (default 1), through shared memory: the route for
//      Serato Studio, which cannot feed a plug-in's sidechain;
//   3. nothing: Beat mode follows the vocal's key, exactly as in 1.0.1.
// With no Siren Link running, the output is bit-identical to 1.0.1.

#include "Audition/AuditionPlayer.h"
#include "DSP/SirenEngine.h"
#include "Link/BeatLink.h"
#include "Presets/PresetManager.h"
#include "State/MidiLearn.h"
#include "State/SoundChangeGate.h"
#include "State/StateGuard.h"
#include "State/StateSchema.h"

#include <juce_audio_processors/juce_audio_processors.h>

#include <limits>

class SirenProcessor final : public juce::AudioProcessor,
                             private juce::Timer
{
public:
    /** Ripple randomizer groups (each can be locked). */
    enum Group : int { GHarmony = 0, GVoices, GEnsemble, GDouble, GSiren, GStack, GMotion, kNumGroups };   // GMotion: 1.3.0
    static juce::String groupName (int group);

    SirenProcessor();
    ~SirenProcessor() override;

    // Audio
    void prepareToPlay (double sampleRate, int samplesPerBlock) override;
    void releaseResources() override {}
    bool isBusesLayoutSupported (const BusesLayout& layouts) const override;
    void processBlock (juce::AudioBuffer<float>&, juce::MidiBuffer&) override;
    using AudioProcessor::processBlock;

    /** Host bypass drives the engine's soft bypass (no click). */
    juce::AudioProcessorParameter* getBypassParameter() const override { return bypassParam; }

    // Editor
    juce::AudioProcessorEditor* createEditor() override;
    bool hasEditor() const override { return true; }

    // Info
    const juce::String getName() const override { return JucePlugin_Name; }
    bool   acceptsMidi() const override  { return true; }    // MIDI Chord / MIDI Notes, MIDI learn
    bool   producesMidi() const override { return true; }   // 1.3.0: MIDI out (silent unless switched on)
    bool   isMidiEffect() const override { return false; }
    double getTailLengthSeconds() const override { return 20.0; }   // the longest Veil

    // Programs = factory presets, so hosts' own preset menus list them too.
    int  getNumPrograms() override;
    int  getCurrentProgram() override;
    void setCurrentProgram (int index) override;
    const juce::String getProgramName (int index) override;
    void changeProgramName (int, const juce::String&) override {}

    // State
    void getStateInformation (juce::MemoryBlock& destData) override;
    void setStateInformation (const void* data, int sizeInBytes) override;

    juce::AudioProcessorValueTreeState& getState() noexcept { return apvts; }
    siren::PresetManager& getPresets() noexcept            { return presets; }
    siren::MidiLearn& getMidiLearn() noexcept              { return midiLearn; }
    siren::VisualState& getVisualState() noexcept          { return engine.getVisualState(); }

    /** 1.0.1: what this host sends Siren (tempo, position, transport, MIDI, sidechain), as one
        plain-text block for Settings > Host readout and its COPY REPORT. Message thread. The
        sidechain peak is the loudest sample since the previous report. */
    juce::String hostReport();
    /** 1.1.0: one line on the Beat Link (channel, sender, in use or standing by). */
    juce::String linkReport() const;
    const siren::SirenEngine& getEngine() const noexcept   { return engine; }
    siren::SirenEngine& getEngine() noexcept               { return engine; }
    siren::AuditionPlayer& getAudition() noexcept          { return audition; }
    /** Standalone only: the beat played into the sidechain (and heard). */
    siren::AuditionPlayer& getBeatAudition() noexcept      { return beatAudition; }

    /** True when running as the standalone app (enables the audition players). */
    bool isStandalone() const noexcept { return wrapperType == wrapperType_Standalone || forceAudition; }
    void enableAuditionForTests() noexcept { forceAudition = true; }

    /** Easy/Pro is a view choice, saved with the session but not automatable. */
    bool isProMode() const;
    void setProMode (bool pro);

    /** Mix Lock: presets, A/B and Ripple leave Mix alone. A session setting, off by default. */
    bool isMixLocked() const noexcept { return mixLocked.load(); }
    void setMixLocked (bool locked);

    /** Latency: Live (3 ms, for tracking through Siren) or Studio (15 ms, best tracking).
        A session setting; the host is told about the new latency. Message thread. */
    bool isLiveLatency() const noexcept { return liveLatencyWanted.load(); }
    void setLiveLatency (bool live);

    /** Beat Link channel: 0 = off, 1..4 (default 1). A session setting. Message thread. */
    int  getLinkChannel() const noexcept { return linkChannelWanted.load(); }
    void setLinkChannel (int channel);

    /** 1.2.0 Multi-Out: the per-voice outputs the host turns on take their layer out of the
        main mix. A session setting, off by default (some hosts turn every output on). */
    bool isMultiOut() const noexcept { return multiOutWanted.load(); }
    void setMultiOut (bool on);

    /** 1.2.0 Pulse pattern: part of the sound (sessions and presets). Message thread. */
    siren::PulsePattern getPulsePattern() const noexcept;
    void setPulsePattern (const siren::PulsePattern& p);
    void setPulseStep (int lane, int step, float level);
    /** THROW button: throws the stack's last word now. */
    void throwNow() noexcept { engine.requestThrow(); }

    /** Clears the learned Chord Map (message thread). */
    void clearChordMap();

    bool loadUserPreset (const juce::File& file);
    void loadFactoryPreset (int index);

    // --- A/B compare and morph (message thread) ---
    int  getActiveSlot() const noexcept { return activeSlot.load(); }
    void selectSlot (int slot);
    void copyActiveToOtherSlot();
    /** Morphs every sound parameter between slot A (0) and slot B (1); switches flip at 0.5. */
    void morph (float amount);

    // --- Ripple randomizer (message thread) ---
    /** Randomizes every unlocked group within musical ranges. `seed` 0 = time-based. */
    void ripple (juce::int64 seed = 0);
    bool isGroupLocked (int group) const noexcept { return (lockMask.load() >> group) & 1; }
    void setGroupLocked (int group, bool locked) noexcept;

    // --- 1.3.0 Undo / Redo (message thread) ---
    // Every change you make is one step: a knob or button gesture, a preset, A/B, Ripple, a
    // Pulse pattern or step. Host automation and MIDI learn are not steps. The history is not
    // saved with the session.
    bool canUndo() const noexcept { return ! historyStale.load() && ! undoStack.empty(); }
    bool canRedo() const noexcept { return ! historyStale.load() && ! redoStack.empty(); }
    void undo();
    void redo();
    /** Groups everything until the matching endUndoStep() into one step (nests). */
    void beginUndoStep();
    void endUndoStep();
    /** Bumps on every change to the history (the editor refreshes its buttons from it). */
    int getUndoGeneration() const noexcept { return undoGeneration; }
    void clearUndoHistory() { undoStack.clear(); redoStack.clear(); ++undoGeneration; }

    /** Number of parameter -> engine bindings (tests check it matches every parameter). */
    int getNumBindings() const noexcept { return (int) bindings.size(); }

private:
    // 1.0.1 Host readout: the audio thread writes, hostReport() reads. Read-only observation;
    // nothing here changes what Siren hears or plays.
    struct HostInfo
    {
        std::atomic<double> bpm { 0.0 }, ppq { 0.0 }, sampleRate { 0.0 };
        std::atomic<bool> hasBpm { false }, hasPpq { false }, playing { false }, sideBus { false };
        std::atomic<int> block { 0 }, midiNotes { 0 }, midiCcs { 0 };
        std::atomic<float> sidePeak { 0.0f };
        std::atomic<juce::int64> blocks { 0 };
    } host;

    // 1.1.0 Beat Link. The mapping is opened once (constructor); the reader runs on the
    // audio thread. SIREN_LINK_REGION overrides the region name (tests).
    siren::link::Mapping linkMap;
    siren::link::Reader linkReader { linkMap };
    std::atomic<int> linkChannelWanted { 1 };
    // 1.3.0 Undo
    struct Snapshot { std::vector<float> values; siren::PulsePattern pulse; bool operator== (const Snapshot& o) const { return values == o.values && pulse == o.pulse; } };
    Snapshot captureSnapshot() const;
    void applySnapshot (const Snapshot& s);
    void commitUndo (Snapshot before);
    std::vector<Snapshot> undoStack, redoStack;
    Snapshot undoBefore;
    int undoDepth = 0, gestureDepth = 0, undoGeneration = 0;
    bool applyingUndo = false;
    std::atomic<bool> historyStale { false };
    void dropStaleHistory();
    static constexpr size_t kMaxUndo = 100;
    void gestureBegan (int index);
    void gestureEnded (int index);
    struct GestureListener final : juce::AudioProcessorListener
    {
        explicit GestureListener (SirenProcessor& o) : owner (o) {}
        void audioProcessorParameterChanged (juce::AudioProcessor*, int, float) override {}
        void audioProcessorChanged (juce::AudioProcessor*, const ChangeDetails&) override {}
        void audioProcessorParameterChangeGestureBegin (juce::AudioProcessor*, int i) override { owner.gestureBegan (i); }
        void audioProcessorParameterChangeGestureEnd (juce::AudioProcessor*, int i) override { owner.gestureEnded (i); }
        SirenProcessor& owner;
    } gestures { *this };
    int midiChannelSent = 1;   // audio thread: the channel the sounding notes went out on

    // 1.2.0
    std::atomic<bool> multiOutWanted { false }, holdToggleRequested { false };
    std::array<std::atomic<float>, siren::kPulseLanes * siren::kPulseSteps> pulseSteps {};
    float lastThrowNow = 0.0f;   // audio thread: rising edge of the THROW parameter
    juce::AudioBuffer<float> auxScratch;
    void writePulseToTree (juce::ValueTree& root) const;
    void readPulseFromTree (const juce::ValueTree& root);
    juce::int64 sideQuietSamples = std::numeric_limits<juce::int64>::max() / 2;   // audio thread
    siren::ChordListener sideProbe;   // 1.1.1: is the host sidechain tonal? (audio thread; display-free)
    std::atomic<bool> sideDrumsOnly { false };   // 1.1.1: the sidechain sounds but has no notes (readout)
    /** Audio thread: the beat from Siren Link when the sidechain is not in charge. */
    void pullLinkedBeat (const float*& scL, const float*& scR, bool hostSide, float hostSidePeak, int n) noexcept;

    void timerCallback() override;       // MIDI learn values
    void updateEngineParams() noexcept;
    void updateSound() noexcept;         // per block: parameters, or a fade-to-dry sound change
    siren::TransportInfo readTransport() const;
    void handleMidi (const juce::MidiBuffer& midi) noexcept;

    std::vector<float> captureValues() const;
    void applyValues (const std::vector<float>& values);
    bool isSoundParameter (int index) const;
    void writeSessionState (juce::ValueTree& root) const;
    void readSessionState (const juce::ValueTree& root);
    /** Brings Mix back to `mixValue` after a load when Mix Lock is on. */
    void restoreLockedMix (float mixValue);

    juce::AudioProcessorValueTreeState apvts;
    lowkei::StateGuard stateGuard { apvts };   // host save/load off the message thread
    lowkei::SoundChangeGate soundGate;         // before presets: they hold a pointer to it
    siren::PresetManager presets;
    siren::MidiLearn midiLearn;   // after apvts: sized from the parameter list
    siren::SirenEngine engine;
    siren::AuditionPlayer audition, beatAudition;
    juce::AudioBuffer<float> scratch;   // mono right channel, standalone beat

    /** One parameter -> engine field mapping. Built once; read lock-free per block. */
    struct Binding
    {
        std::atomic<float>* value = nullptr;
        void (*apply) (siren::EngineParams&, float, int) = nullptr;
        int index = 0;
    };
    std::vector<Binding> bindings;
    uint32_t seenSoundChange = 0;   // audio thread: soundGate counter at the last swap
    bool holdingSound = false;      // audio thread: fading to dry, waiting to take a new sound
    siren::EngineParams engineParams;
    juce::AudioProcessorParameter* bypassParam = nullptr;
    bool forceAudition = false;
    std::atomic<bool> mixLocked { false }, liveLatencyWanted { false };
    bool liveLatencyActive = false;  // audio thread
    double currentSampleRate = 48000.0;

    // Held MIDI notes (audio thread).
    std::array<bool, 128> noteOn {};

    // A/B (and Ripple locks): a host may save or load on a background thread while the
    // editor uses them, so the slot vectors sit behind sessionLock and the rest is atomic.
    mutable juce::CriticalSection sessionLock;
    std::array<std::vector<float>, 2> slots;
    std::array<bool, 2> slotUsed { true, false };
    std::atomic<int> activeSlot { 0 };
    std::atomic<int> lockMask { 0 };

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (SirenProcessor)
};
