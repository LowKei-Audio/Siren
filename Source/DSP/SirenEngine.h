#pragma once
// Siren engine (JUCE-free, allocation-free after prepare()).
//
//   vocal in --+-------------------------- dry (delayed by the latency) -------------------------+
//              '-> Input -> mono -> VoiceEngine: 4 harmonies (x Choir), 2 doubles, Siren voice   |
//   sidechain -> ChordListener --+                     |                                          |
//   host ppq --> ChordMap -------+-> HarmonyContext ---+                                          |
//   MIDI notes ------------------+                     |                                          |
//                 harmonies + doubles -> Low Cut -> Air -> Glue -> Width -> Stack Level -+        |
//                 Siren voice -> breath HP -> direct ---------------------------------+  |        |
//                 Siren voice + Haunt (stack) -> Veil ------------------------------- +--+-> wet  |
//   dry + wet -> Mix law -> sound-change fade -> Output -> Bypass -> Heat Shield <---------------+
//
// Control (harmony context, chord map, voices, Veil, smoothers) runs on a fixed
// 32-sample grid of absolute sample time; everything else runs per sample. The
// result does not depend on the host's block size.
//
// Sound changes (preset, A/B, Ripple, state load): beginSoundChange() fades the
// output to the aligned dry vocal (30 ms). Once fully dry the owner writes the new
// parameters and calls finishSoundChange(): voices, glides and levels snap to the
// new sound (unheard) and it fades back in. This is the LowKei fade-to-dry fix
// (Vessel, Starfire 1.0.4): no static on preset changes, loops or knob jumps.

#include "ChordListener.h"
#include "ChordMap.h"
#include "EngineParams.h"
#include "HeatShield.h"
#include "TransportClock.h"
#include "Veil.h"
#include "VisualState.h"
#include "Vocoder.h"
#include "VoiceEngine.h"

#include <atomic>

namespace siren
{
class SirenEngine
{
public:
    static constexpr int kGrid = VoiceEngine::kGrid;
    static constexpr float kFadeMs = 30.0f;
    static constexpr double kMapLookaheadBeats = 0.125;   // a 32nd note: harmonies change on the chord

    void prepare (double sampleRate);
    void reset() noexcept;

    void setParams (const EngineParams& p) noexcept;
    const EngineParams& getParams() const noexcept { return params; }

    /** Held MIDI notes (any order, up to 16). */
    void setHeldNotes (const int* notes, int count) noexcept;

    // --- Sound changes (see the header comment) ---
    void beginSoundChange() noexcept { transitionWanted = true; }
    bool isFullyDry() const noexcept { return fade <= 0.0f; }
    void finishSoundChange() noexcept;

    /** `aux` (1.2.0): the per-voice outputs in use. A layer with an output leaves the main out. */
    void process (float* left, float* right, int numSamples, const TransportInfo& transport,
                  const float* sideL = nullptr, const float* sideR = nullptr, const AuxOut* aux = nullptr) noexcept;

    /** 1.2.0: throws the stack's last word now (THROW button or MIDI). Any thread. */
    void requestThrow() noexcept { throwRequested.store (true); }
    /** 1.2.0: the Pulse step being heard (-1: Pulse off), for the editor. */
    int getPulseStep() const noexcept { return pulseStepNow.load (std::memory_order_relaxed); }
    float getHoldAmount() const noexcept { return holdNow.load (std::memory_order_relaxed); }
    bool isThrowing() const noexcept { return throwNow.load (std::memory_order_relaxed); }

    /** 1.3.0 MIDI out: the notes the harmonies (and the Undertone) sing, timed to the output
        Siren plays them on (each event is delayed by the latency). Audio thread, after process():
        `f (sampleOffset, note, velocity)` for each event due in that block; velocity 0 = note off. */
    template <typename Fn>
    void takeMidi (int numSamples, Fn&& f) noexcept
    {
        const std::int64_t end = blockStartAbs + numSamples;
        while (midiTail != midiHead && midiRing[(size_t) midiTail].when < end)
        {
            const auto& e = midiRing[(size_t) midiTail];
            f ((int) std::clamp<std::int64_t> (e.when - blockStartAbs, 0, numSamples - 1), (int) e.note, (int) e.vel);
            midiTail = (midiTail + 1) % kMidiRing;
        }
    }
    /** 1.3.0: the voice the Arp is playing now (-1: none), for the editor. */
    int getArpVoice() const noexcept { return arpVoiceNow.load (std::memory_order_relaxed); }

    /** Voice latency (Live 3 ms or Studio 15 ms) + the Heat Shield lookahead. */
    int getLatencySamples() const noexcept { return voice.getLatency() + shield.getLatencySamples(); }
    /** Live (low latency) or Studio. Message thread, when the host is told (prepare / latency change). */
    void setLiveLatency (bool live) noexcept;

    // --- Chord Map (the song's chords on the timeline; session data) ---
    ChordMap& getChordMap() noexcept { return map; }
    const ChordMap& getChordMap() const noexcept { return map; }
    /** Message thread: clears the map at the next control step (audio thread). */
    void requestMapClear() noexcept { clearRequested.store (true); }
    /** Message thread: stop learning while the map is replaced from a saved session. */
    void suspendLearning (bool s) noexcept { learningSuspended.store (s); }

    VisualState& getVisualState() noexcept { return visuals; }
    const VisualState& getVisualState() const noexcept { return visuals; }

    // Diagnostics for tests.
    int getNonFiniteCount() const noexcept { return shield.getNonFiniteCount(); }
    const VoiceEngine& getVoices() const noexcept { return voice; }
    const ChordListener& getListener() const noexcept { return listener; }
    int getChordInUse() const noexcept { return chordInUse; }
    ChordSource getChordSource() const noexcept { return source; }
    int getKeyInUse() const noexcept { return keyInUse; }
    float getFade() const noexcept { return fade; }

private:
    void control (const TransportClock& clk, int indexInBlock) noexcept;
    void buildVoiceParams() noexcept;
    void publishVisuals() noexcept;

    double sampleRate = 48000.0;
    EngineParams params;
    VoiceParams vp;
    VoiceEngine voice;
    ChordListener listener;
    ChordMap map;
    Veil veil;
    HeatShield shield;
    TransportClock clock;
    VisualState visuals;
    // 1.2.0 motion
    PulseGate pulse;
    Freezer freezer;
    ThrowBus throws;
    std::atomic<bool> throwRequested { false }, throwNow { false };
    std::atomic<int> pulseStepNow { -1 };
    std::atomic<float> holdNow { 0.0f };
    // 1.3.0
    Vocoder vocoder;
    Smoother vocAmt;
    std::array<float, kGrid> voc {};
    std::atomic<int> arpVoiceNow { -1 };
    struct MidiEvent { std::int64_t when = 0; std::uint8_t note = 0, vel = 0; };
    static constexpr int kMidiRing = 512;
    std::array<MidiEvent, kMidiRing> midiRing {};
    int midiHead = 0, midiTail = 0;
    std::array<int, kNumHarmonies + 1> midiSounding { -1, -1, -1, -1, -1 };   // harmonies and the Undertone
    std::int64_t blockStartAbs = 0;
    bool midiVoiced = false;
    void pushMidi (std::int64_t when, int note, int vel) noexcept;
    void updateMidi (const std::array<float, kPulseLanes>& gates, float holdAmount, int indexInBlock) noexcept;
    void updateArpAndVocoder() noexcept;
    bool throwPending = false, wasVoiced = false;
    int throwAgo = 0;
    std::int64_t voicedRun = 0, unvoicedRun = 0;
    double ppqHeardAtGrid = 0.0, ppqPerSampleNow = 0.0;
    Smoother throwAmt, underTrim;
    std::array<DelayLine, 2 * kNumAuxOuts> auxDelay;   // the outputs wait for the Heat Shield's lookahead
    std::array<std::array<float, kGrid>, kNumGroups> grpL {}, grpR {};

    std::array<int, 16> held {};
    int heldCount = 0;
    std::atomic<bool> clearRequested { false }, learningSuspended { false };
    bool frameReady = false, transitionWanted = false;
    float fade = 1.0f, fadeStep = 0.001f;
    std::int64_t absSample = 0, learnHoldoff = 0;

    int chordInUse = 0, keyInUse = -1, liveChord = 0, mapKey = -1, mapKeyCountdown = 0;
    bool mapKeyDirty = true;
    ChordSource source = ChordSource::None;
    double ppqOut = 0.0;
    bool playing = false;

    // Dry path (stereo, delayed by the voice latency).
    DelayLine dryL, dryR;

    // Stack bus.
    Svf lowCutL, lowCutR, sirenHp;
    FirstOrderShelf airL, airR;
    float lastLowCut = -1.0f, lastAir = -100.0f;
    float glueEnv = 0.0f, glueGain = 1.0f, glueAtt = 0.01f, glueRel = 0.001f, glueMin = 1.0f;

    Smoother inGain, outGain, dryAmt, wetAmt, bypassAmt, stackAmt, widthAmt, sirenAmt, hauntAmt, glueAmt;

    // Analysis for the visuals.
    EnvelopeFollower stackEnv, veilEnv;
    float peakIn = 0.0f, peakOut = 0.0f, peakSide = 0.0f;
    bool sideConnected = false, sideSignal = false;

    std::array<float, kGrid> mono {}, stL {}, stR {}, sir {}, dry {};
};
} // namespace siren
