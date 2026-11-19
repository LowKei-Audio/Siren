#pragma once
// Stable parameter IDs. Hosts save automation and sessions against these
// strings, so they are permanent once released: rename the display name, never
// the ID. New parameters get new IDs; old ones are never reused.

#include <juce_core/juce_core.h>

namespace siren::pid
{
// --- Global -----------------------------------------------------------------------------------
inline constexpr const char* inputGain   = "in_gain";        // level into the voices (the dry vocal is untouched)
inline constexpr const char* outputGain  = "out_gain";
inline constexpr const char* mix         = "mix";
inline constexpr const char* bypass      = "bypass";
inline constexpr const char* heatShield  = "heat_shield";
inline constexpr const char* range       = "range";          // singer's range for the pitch tracker
inline constexpr const char* sensitivity = "sensitivity";
inline constexpr const char* seed        = "variation";

// --- Harmony ----------------------------------------------------------------------------------
inline constexpr const char* follow      = "follow";
inline constexpr const char* key         = "key";
inline constexpr const char* scale       = "scale";
inline constexpr const char* arrangement = "arrangement";
inline constexpr const char* voices      = "voices";
inline constexpr const char* tightness   = "tightness";
inline constexpr const char* glide       = "glide";
inline constexpr const char* ear         = "ear";
inline constexpr const char* mapMode     = "chord_map";

// --- Voices 1..4 ------------------------------------------------------------------------------
/** Per-voice parameter IDs: "v1_interval" .. "v4_mute". */
inline juce::String voiceId (int voice, const char* what) { return "v" + juce::String (juce::jlimit (0, 3, voice) + 1) + "_" + what; }
inline juce::String interval (int v) { return voiceId (v, "interval"); }
inline juce::String shift (int v)    { return voiceId (v, "shift"); }
inline juce::String level (int v)    { return voiceId (v, "level"); }
inline juce::String pan (int v)      { return voiceId (v, "pan"); }
inline juce::String formant (int v)  { return voiceId (v, "formant"); }
inline juce::String mute (int v)     { return voiceId (v, "mute"); }

// --- Ensemble ---------------------------------------------------------------------------------
inline constexpr const char* humanize    = "humanize";
inline constexpr const char* choir       = "choir";
inline constexpr const char* character   = "character";

// --- Double -----------------------------------------------------------------------------------
inline constexpr const char* dblLevel    = "double_level";
inline constexpr const char* dblDetune   = "double_detune";
inline constexpr const char* dblDelay    = "double_delay";
inline constexpr const char* dblSpread   = "double_spread";

// --- Siren ------------------------------------------------------------------------------------
inline constexpr const char* sirenLevel  = "siren_level";
inline constexpr const char* sirenPitch  = "siren_pitch";
inline constexpr const char* sirenAir    = "siren_air";
inline constexpr const char* sirenDrift  = "siren_drift";
inline constexpr const char* sirenSpace  = "siren_space";
inline constexpr const char* sirenHaunt  = "siren_haunt";

// --- Stack bus --------------------------------------------------------------------------------
inline constexpr const char* stackLevel  = "stack_level";
inline constexpr const char* stackLowCut = "stack_low_cut";
inline constexpr const char* stackAir    = "stack_air";
inline constexpr const char* stackGlue   = "stack_glue";
inline constexpr const char* stackWidth  = "stack_width";

/** True for performance parameters that are never part of a sound. Siren has none
    (kept for the shared A/B, morph and Ripple code). */
inline bool isPerformance (const juce::String&) { return false; }

/** True for parameters that describe the setup rather than the sound (the singer's range and
    the tracker's sensitivity): presets, A/B, morph and Ripple leave them alone. (Latency is a
    session setting, not a parameter: the host must be told when it changes.) */
inline bool isSetup (const juce::String& id) { return id == range || id == sensitivity; }
} // namespace siren::pid
