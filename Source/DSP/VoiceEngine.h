#pragma once
// Siren's voice engine: one sung input becomes a stack.
//
//   input --> PitchDetector --> pitch track (time-stamped) --> lead note (hysteresis)
//         \-> ring buffer --> pitch marks (one per glottal pulse)
//                                   |
//   HarmonyBrain (at control rate) -+-> TD-PSOLA voices, each with its own shift,
//                                       formant, delay, pan and level:
//                                         4 harmonies x Choir (1..3 copies)
//                                         2 doubles (early/late, sharp/flat)
//                                         1 Siren voice (octave or fifth above, airy)
//                                         1 Undertone (1.2.0: the chord root, 1-2 octaves down)
//
// TD-PSOLA works period by period: two-period Hann grains are cut around each
// analysis mark and re-spaced at the new period. The grain's shape is kept, so
// the voice's formants stay put; reading a grain faster or slower moves them on
// purpose (Formant, Character, Siren Air). Ported from LowKei Lodestone 1.0.1.
//
// Timing: the output is the input delayed by the latency (Live 3 ms, Studio
// 15 ms). Every decision (lead note, each harmony's interval, the singer's own
// deviation from the note) is written to a short history in 32-sample buckets,
// and a voice reads the decision made for the moment its grain was cut from. A
// voice delayed by Humanize therefore changes note with its own (late) audio,
// never early.
//
// Determinism: control() runs on a fixed 32-sample grid of absolute sample
// time, and input and synthesis run sample by sample, so the output does not
// depend on the host's block size. Drifts are seeded hashes.

#include "HarmonyBrain.h"
#include "PitchDetector.h"

#include <array>
#include <vector>

namespace siren
{
inline constexpr int kChoirCopies = 3;

struct VoiceParams
{
    std::array<VoiceRequest, kNumHarmonies> request {};
    std::array<float, kNumHarmonies> level { 0.8f, 0.7f, 0.6f, 0.6f };
    std::array<float, kNumHarmonies> pan { -0.5f, 0.5f, -0.25f, 0.25f };
    std::array<float, kNumHarmonies> formantSemis {};
    float characterSemis = 0.0f;     // added to every harmony and double
    float tightness = 0.35f;         // 0 = keep the singer's own drift, 1 = exactly on the note
    float glideMs = 40.0f;
    float humanize = 0.4f;           // timing, pitch and level drift
    float choir = 0.0f;              // 0..1: one to three copies of each harmony

    float doubleLevel = 0.0f;
    float doubleDetuneCents = 9.0f;
    float doubleDelayMs = 22.0f;
    float doubleSpread = 0.8f;

    float sirenSemis = 12.0f;
    float sirenAirSemis = 3.0f;      // formant lift of the Siren voice
    float sirenDrift = 0.3f;
    bool  sirenOn = false;           // the Siren voice sings (level, Haunt and Veil are the engine's)
    // 1.2.0
    float underLevel = 0.0f;         // Undertone: 0 = off (the voice does not exist, bit for bit)
    int   underOctaves = 1;          // 1 or 2 octaves under the lead
    float underFormantSemis = 0.0f;
    // 1.3.0
    float autoFormant = 0.0f;   // 0..1: a voice's formant follows a quarter of its interval at 1
    /** Auto Formant: the formant shift (semitones) for a voice `intervalSemis` from the lead. */
    float autoFormantFor (float intervalSemis) const noexcept
    {
        return autoFormant <= 0.0f ? 0.0f : std::clamp (autoFormant * kAutoFormantPerSemi * intervalSemis, -6.0f, 6.0f);
    }
    static constexpr float kAutoFormantPerSemi = 0.25f;   // an octave up: 3 semitones lighter at 100%

    int range = 1;
    float sensitivity = 0.5f;
    std::uint32_t seed = 1;
};

/** What the UI shows (copied once per control step). */
struct VoiceView
{
    bool voiced = false;
    float inputPitch = 0.0f;        // MIDI, on the beat's tuning grid
    int leadNote = -1;
    float clarity = 0.0f;
    std::array<float, kNumHarmonies> harmPitch {};
    std::array<float, kNumHarmonies> harmLevel {};
    std::array<int, kNumHarmonies> harmNote {};
    float sirenPitch = 0.0f;
    float voicedEnv = 0.0f;
    // 1.2.0
    float underPitch = 0.0f;
    float underLevel = 0.0f;
    int underNote = -1;
};

/** 1.2.0: the stack split by voice, for Pulse, Hold, Throws and the per-voice outputs. Each
    group carries the same grains as the stack (already panned): the four harmonies with
    their Choir copies, the Undertone and the two doubles. */
inline constexpr int kNumGroups = kNumHarmonies + 2;
inline constexpr int kGroupUnder = kNumHarmonies, kGroupDouble = kNumHarmonies + 1;
struct GroupOut
{
    std::array<float*, kNumGroups> l {}, r {};
};

class VoiceEngine
{
public:
    static constexpr int kGrid = 32;

    void prepare (double sampleRate);
    void reset() noexcept;

    /** After a sound change (the output is fully dry at that moment, so nothing here is
        heard): the next control step jumps every glide, level and formant to its target. */
    void snapToTargets() noexcept { snapPending = true; }

    /** Restarts the seeded drifts (transport start: playback equals bounce). */
    void restartDrifts() noexcept;

    void setLowLatency (bool live) noexcept;
    int getLatency() const noexcept { return latency; }

    void setParams (const VoiceParams& p) noexcept;
    /** Harmony context for the next control step, plus the beat's tuning (semitones). */
    void setContext (const HarmonyContext& c, float tuningSemitones) noexcept { ctx = c; tuneSemis = tuningSemitones; }

    /** Runs the control step for the next kGrid samples. Call exactly when the absolute sample
        count is a multiple of kGrid, before process() of the samples that follow. */
    void control() noexcept;

    /** Processes `count` samples (any count; control() is called by the owner on the grid).
        Writes the harmonies + doubles (stereo), the Siren voice (mono) and the dry input
        delayed by the latency. */
    void process (const float* input, float* stackL, float* stackR, float* siren, float* dryOut, int count,
                  const GroupOut* groups = nullptr) noexcept;

    const VoiceView& getView() const noexcept { return view; }
    /** Pitch-class histogram of the sung notes (key detection without a beat). */
    const std::array<float, 12>& getVocalChroma() const noexcept { return vocalChroma; }
    void clearVocalChroma() noexcept { vocalChroma.fill (0.0f); }
    std::int64_t samplesProcessed() const noexcept { return n; }

private:
    // --- pitch track ---
    struct TrackEntry { bool voiced = false; float period = 0.0f, pitch = 0.0f, clarity = 0.0f; };
    static constexpr int kTrackSize = 1024;
    void writeTrack (const PitchReading& r) noexcept;
    const TrackEntry& trackAt (std::int64_t time) const noexcept;

    // --- marks ---
    struct Mark { std::int64_t pos = 0; float period = 0.0f; };
    static constexpr int kMarks = 512;
    void placeMarks() noexcept;
    const Mark* pickMark (double time) const noexcept;

    // --- decisions, per 32-sample bucket ---
    struct Decision { float corr = 0.0f; std::array<float, kNumHarmonies> offset {}; float sirenCorr = 0.0f; float under = 0.0f; };
    static constexpr int kHist = 2048;   // ~1.4 s at 48 kHz: far more than any voice delay
    const Decision& decisionAt (double time) const noexcept;

    // --- voices ---
    enum Kind { HarmonyKind, DoubleKind, SirenKind, UnderKind };
    // kNumVoices is the 1.1 voice count: it also numbers the drifts, so it never changes.
    // The Undertone (1.2.0) comes after every 1.1 voice and has the next free drift.
    static constexpr int kNumVoices = kNumHarmonies * kChoirCopies + 2 + 1;
    static constexpr int kDoubleA = kNumHarmonies * kChoirCopies, kSirenVoice = kDoubleA + 2;
    static constexpr int kUnderVoice = kNumVoices, kAllVoices = kNumVoices + 1;
    static constexpr int kUnderDrift = kNumVoices + kNumHarmonies;
    struct Voice
    {
        Kind kind = HarmonyKind;
        int harmony = 0;            // HarmonyKind: which harmony
        double next = 0.0;          // next synthesis mark (output timeline)
        bool active = false;
        float extra = 0.0f;         // semitones on top of the decision (detune, drift)
        float formant = 1.0f;       // grain read rate (smoothed)
        float formantTarget = 1.0f;
        float level = 0.0f, targetLevel = 0.0f;
        float panL = 0.7071f, panR = 0.7071f;
        float delay = 0.0f;         // samples
        float unvoiced = 0.0f;      // share of the unvoiced (breath, consonant) signal it keeps
    };
    void emitGrains (Voice& v, std::int64_t t) noexcept;
    void writeGrain (const Mark& m, const Voice& v, float hOut, float gain, std::int64_t t) noexcept;
    float sampleAt (double pos) const noexcept;
    static void setPan (Voice& v, float pan) noexcept;

    struct Drift { float value = 0.0f, target = 0.0f, timer = 0.0f; std::uint32_t count = 0; };
    float advanceDrift (int i, float dt, float rate = 1.0f) noexcept;

    double fs = 48000.0;
    VoiceParams params;
    HarmonyContext ctx;
    float tuneSemis = 0.0f;
    PitchDetector detector;
    int latency = 720;
    bool lowLatency = false;
    std::int64_t mask = 0, n = 0;
    std::vector<float> in, energyRing, accL, accR, accS;
    std::array<std::vector<float>, kNumGroups> accGL, accGR;   // 1.2.0: the stack by voice

    std::array<TrackEntry, kTrackSize> track {};
    std::int64_t lastTrackK = -1;
    float lastVoicedPeriod = 240.0f, lastVoicedPitch = 0.0f, lastVoicedLevel = 0.0f;
    std::int64_t lastVoicedAt = -1, bridgeSamples = 1440;
    static constexpr float kBridgeMs = 50.0f;
    static constexpr float kMinRiseMs = 1.5f;
    float minRise = 72.0f;

    std::array<Mark, kMarks> marks {};
    int markCount = 0;
    double nextMark = 0.0;
    bool lastMarkVoiced = false;
    float energy = 0.0f, energyCoeff = 0.98f;

    std::array<Decision, kHist> hist {};
    std::int64_t lastBucket = -1;

    std::array<Voice, kAllVoices> voices {};
    std::array<Drift, kNumVoices + kNumHarmonies + 1> drift {};
    std::array<int, kNumHarmonies> target {};
    std::array<float, kNumHarmonies> offset {}, gate {};
    float underOffset = 0.0f, underGate = 0.0f;
    int underTarget = -1;
    int leadNote = -1;
    float corr = 0.0f, sirenPhase = 0.0f;
    float voicedEnv = 0.0f, envAttack = 0.02f, envRelease = 0.006f, levelSmooth = 0.002f;
    std::array<float, 12> vocalChroma {};
    bool snapPending = false;
    VoiceView view;
};
} // namespace siren
