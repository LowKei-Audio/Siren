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

// --- 1.2.0 -----------------------------------------------------------------------------------
inline constexpr const char* underLevel  = "under_level";     // Undertone
inline constexpr const char* underOctave = "under_octave";
inline constexpr const char* underFormant= "under_formant";
inline constexpr const char* pulseOn     = "pulse_on";        // Pulse (the steps are session/preset data)
inline constexpr const char* pulseRate   = "pulse_rate";
inline constexpr const char* pulseSwing  = "pulse_swing";
inline constexpr const char* pulseSmooth = "pulse_smooth";
inline constexpr const char* pulseDepth  = "pulse_depth";
inline constexpr const char* hold        = "hold";            // Hold (performance)
inline constexpr const char* holdLevel   = "hold_level";
inline constexpr const char* throwLevel  = "throw_level";     // Throws
inline constexpr const char* throwAuto   = "throw_auto";
inline constexpr const char* throwTime   = "throw_time";
inline constexpr const char* throwFeedback = "throw_feedback";
inline constexpr const char* throwTone   = "throw_tone";
inline constexpr const char* throwPing   = "throw_pingpong";
inline constexpr const char* throwWord   = "throw_word";
inline constexpr const char* throwNow    = "throw_now";       // THROW (performance: a rising edge throws)
/** Throw send of a Pulse lane: Voices 1-4 ("v1_throw".."v4_throw"), the Undertone and (1.3.0) the Vocoder. */
inline juce::String throwSend (int lane) { return lane < 4 ? voiceId (lane, "throw") : juce::String (lane == 4 ? "under_throw" : "voc_throw"); }

// --- 1.3.0 -----------------------------------------------------------------------------------
inline constexpr const char* autoFormant = "auto_formant";    // voices above the lead lighter, below darker
inline constexpr const char* pulseMode   = "pulse_mode";      // Gate or Arp
inline constexpr const char* arpOrder    = "arp_order";
inline constexpr const char* arpGate     = "arp_gate";        // note length within a step
inline constexpr const char* vocLevel    = "voc_level";       // Vocoder
inline constexpr const char* vocCarrier  = "voc_carrier";
inline constexpr const char* vocBands    = "voc_bands";
inline constexpr const char* vocFormant  = "voc_formant";
inline constexpr const char* vocSibilance= "voc_sibilance";
inline constexpr const char* midiOut     = "midi_out";        // MIDI out of the harmonies
inline constexpr const char* midiOutChannel = "midi_out_channel";

/** MIDI notes that play Siren instead of being sung (1.2.0): below every harmony note. */
inline constexpr int kHoldNote = 24, kThrowNote = 26;   // C0 and D0 (middle C = C4 = 60)

/** True for performance parameters that are never part of a sound: presets, A/B, morph and
    Ripple leave them alone (1.2.0: Hold and THROW). */
inline bool isPerformance (const juce::String& id) { return id == hold || id == throwNow; }

/** True for parameters that describe the setup rather than the sound (the singer's range and
    the tracker's sensitivity; 1.3.0: MIDI out and its channel): presets, A/B, morph, Ripple
    and Undo leave them alone. (Latency is a
    session setting, not a parameter: the host must be told when it changes.) */
inline bool isSetup (const juce::String& id) { return id == range || id == sensitivity || id == midiOut || id == midiOutChannel; }
} // namespace siren::pid
