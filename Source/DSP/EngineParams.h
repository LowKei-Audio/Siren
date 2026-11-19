#pragma once
// Every setting the Siren engine reads, in engine units. Filled once per block
// by the processor from the parameter values (see PluginProcessor's bindings).

#include "HarmonyBrain.h"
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
};

/** The voices' intervals after the Arrangement is applied. */
inline int intervalFor (const EngineParams& p, int voice) noexcept
{
    const int a = p.arrangement;
    if (a <= 0 || a >= kNumArrangements) return p.voice[(size_t) voice].interval;
    return kArrangements[(size_t) a].intervals[(size_t) voice];
}
} // namespace siren
