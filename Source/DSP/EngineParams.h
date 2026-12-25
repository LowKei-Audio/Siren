#pragma once
// Every setting the Siren engine reads, in engine units. Filled once per block
// by the processor from the parameter values (see PluginProcessor's bindings).

#include "HarmonyBrain.h"
#include "Motion.h"
#include "Theory.h"

#include <array>
#include <cstdint>

namespace siren
{
enum class MapMode : int { LearnUse = 0, LiveOnly, Locked };
inline constexpr int kNumMapModes = 3;

struct VoiceSlot
{
    int interval = Iv3Up;     // kIntervals index (used when Arrangement = Custom)
    int shift = 4;            // Fixed mode, semitones
    float level = 0.75f;      // 0..1
    float pan = 0.0f;         // -1..1
    float formant = 0.0f;     // semitones
    bool mute = false;
};

struct EngineParams
{
    // Global
    float inputGainDb = 0.0f, outputGainDb = 0.0f;
    float mix = 0.5f;               // 0..1, 50% = full vocal + full stack
    bool bypass = false, heatShield = true;
    bool liveLatency = false;
    int range = 1;
    float sensitivity = 0.5f;
    std::uint32_t seed = 1;

    // Harmony
    Follow follow = Follow::Beat;
    int key = 0;                    // 0 = Auto, 1..12 = C..B
    int scale = 0;
    int arrangement = 1;
    int voices = 2;
    float tightness = 0.35f;
    float glideMs = 40.0f;
    int ear = 1;
    MapMode mapMode = MapMode::LearnUse;

    std::array<VoiceSlot, kNumHarmonies> voice { VoiceSlot { Iv3Up,     4,  0.80f, -0.45f, 0.0f, false },
                                                 VoiceSlot { Iv5Up,     7,  0.70f,  0.45f, 0.0f, false },
                                                 VoiceSlot { Iv3Down,  -5,  0.65f, -0.20f, 0.0f, false },
                                                 VoiceSlot { IvOctDown, -12, 0.60f, 0.20f, 0.0f, false } };

    // Ensemble
    float humanize = 0.4f, choir = 0.0f, characterSemis = 0.0f;

    // Double
    float doubleLevel = 0.0f, doubleDetuneCents = 9.0f, doubleDelayMs = 22.0f, doubleSpread = 0.8f;

    // Siren
    float sirenLevel = 0.0f;
    int sirenPitch = 0;
    float sirenAir = 0.5f, sirenDrift = 0.3f, sirenSpaceS = 6.0f, sirenHaunt = 0.0f;

    // Stack bus
    float stackLevel = 0.8f, stackLowCutHz = 120.0f, stackAirDb = 2.0f, stackGlue = 0.3f, stackWidth = 1.0f;

    // --- 1.2.0 (every one starts off: a 1.1 session renders bit for bit) ---
    float underLevel = 0.0f;              // Undertone (0 = off)
    int underOctaves = 1;
    float underFormant = 0.0f;
    bool pulseOn = false;                 // Pulse
    int pulseRate = 1;                    // 1/8, 1/16, 1/16T, 1/32
    float pulseSwing = 0.0f, pulseSmoothMs = 4.0f, pulseDepth = 1.0f;
    PulsePattern pulse = pulsePreset (0);
    bool hold = false;                    // Hold (freeze)
    float holdLevel = 1.0f;
    float throwLevel = 0.0f;              // Throws (0 = off)
    bool throwAuto = true;
    int throwTime = 4, throwWord = 1;     // 1/4 note echoes of a 1/8 note word
    float throwFeedback = 0.45f, throwTone = 0.5f;
    bool throwPingPong = true;
    std::array<float, kPulseLanes> throwSend { 1.0f, 1.0f, 1.0f, 1.0f, 0.5f, 0.5f };

    // --- 1.3.0 (every one starts off: a 1.2 session renders bit for bit) ---
    float autoFormant = 0.0f;             // 0..1: voices above the lead lighter, below darker
    int pulseMode = 0;                    // 0 Gate, 1 Arp
    int arpOrder = 0;                     // Up, Down, Up-Down, Random, Played
    float arpGate = 0.8f;                 // note length within a step
    float vocLevel = 0.0f;                // Vocoder (0 = off)
    int vocCarrier = 0;                   // Saw, Square, Choir
    int vocBands = 1;                     // 8, 16, 24, 32
    float vocFormant = 0.0f, vocSibilance = 0.5f;
    bool midiOut = false;                 // MIDI out of the harmonies
    int midiOutChannel = 1;               // 1..16
};

/** Per-voice outputs, in bus order after the main output (1.2.0; the Vocoder in 1.3.0). */
inline constexpr int kNumAuxOuts = 8;   // Voice 1-4, Undertone, Double, Siren, Vocoder
inline constexpr int kAuxUnder = 4, kAuxDouble = 5, kAuxSiren = 6, kAuxVocoder = 7;
struct AuxOut
{
    std::array<float*, kNumAuxOuts> l {}, r {};   // nullptr: not in use (that layer stays in the main out)
};

/** The voices' intervals after the Arrangement is applied. */
inline int intervalFor (const EngineParams& p, int voice) noexcept
{
    const int a = p.arrangement;
    if (a <= 0 || a >= kNumArrangements) return p.voice[(size_t) voice].interval;
    return kArrangements[(size_t) a].intervals[(size_t) voice];
}
} // namespace siren
