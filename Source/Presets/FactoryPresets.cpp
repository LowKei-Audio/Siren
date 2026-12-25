// Siren factory library. Each preset lists only what differs from the defaults,
// in displayed units (%, dB, Hz, ms, s, st; switches as 0/1; choices as their
// index). Categories follow how producers reach for them: Hooks, Ad-Libs,
// Doubles, Siren (the haunted layer), Character, MIDI and Key.
//
// Most presets follow the beat (route it into Siren's sidechain). With no beat
// on the sidechain they fall back to the key Siren hears in the vocal. Setup
// settings (Range, Sensitivity, Latency) are never part of a preset.
//
// Mix 50% = the full vocal plus the full stack. On a send or a harmony bus, set
// Mix to 100% (stack only) and switch Mix Lock on.
//
// Choice indexes:
//   follow       0 Beat, 1 Key, 2 MIDI Chord, 3 MIDI Notes, 4 Fixed
//   key          0 Auto, 1 C, 2 C#, 3 D, 4 Eb, 5 E, 6 F, 7 F#, 8 G, 9 Ab, 10 A, 11 Bb, 12 B
//   scale        0 Major, 1 Minor, 2 Harmonic Minor, 3 Dorian, 4 Mixolydian, 5 Major Pent,
//                6 Minor Pent, 7 Blues
//   arrangement  0 Custom, 1 Thirds Up, 2 Thirds Down, 3 Triad Stack, 4 Power Fifths, 5 Octaves,
//                6 Gospel Spread, 7 Open Choir, 8 Dark Low, 9 Sky High
//   vN_interval  0 Oct+5th Down, 1 Octave Down, 2 6th Down, 3 5th Down, 4 4th Down, 5 3rd Down,
//                6 3rd Up, 7 4th Up, 8 5th Up, 9 6th Up, 10 Octave Up, 11 10th Up, 12 Oct+5th Up
//   siren_pitch  0 Octave Up, 1 Fifth Up, 2 Oct + 5th, 3 Two Octaves, 4 Octave Down
//   pulse_rate   0 1/8, 1 1/16, 2 1/16 T, 3 1/32
//   throw_time   0 1/16, 1 1/8 T, 2 1/8, 3 1/8 D, 4 1/4, 5 1/4 D, 6 1/2;  throw_word 0 1/16, 1 1/8, 2 1/4
//   pulse (last field) 0 Straight 8ths, 1 16th Stabs, 2 Offbeat Chops, 3 Trance Gate, 4 Call & Answer,
//                5 Ladder, 6 Dotted Pump, 7 Swell, 8 Every Step, 9 Accent Arp (1.3.0)
//   pulse_mode   0 Gate, 1 Arp;  arp_order 0 Up, 1 Down, 2 Up-Down, 3 Random, 4 Played
//   voc_carrier  0 Saw, 1 Square, 2 Choir;  voc_bands 0 8, 1 16, 2 24, 3 32

#include "PresetManager.h"
#include "Params/ParameterIDs.h"

namespace siren
{
namespace
{
    using Values = std::vector<std::pair<juce::String, float>>;

    /** Mutes every harmony voice (doubles-only presets). */
    Values noHarmonies (Values extra)
    {
        for (int v = 0; v < 4; ++v) extra.push_back ({ "v" + juce::String (v + 1) + "_mute", 1.0f });
        return extra;
    }
}

const std::vector<FactoryPreset>& factoryPresets()
{
    static const std::vector<FactoryPreset> presets {
        { {}, "Init", {} },

        // --- Hooks ---------------------------------------------------------------------------------
        { "Hooks", "Hook Thirds", {
            { "arrangement", 1 }, { "voices", 2 }, { "double_level", 35 }, { "choir", 20 }, { "stack_level", 85 } } },
        { "Hooks", "Triad Hook", {
            { "arrangement", 3 }, { "voices", 3 }, { "double_level", 30 }, { "humanize", 45 }, { "stack_glue", 40 } } },
        { "Hooks", "Big Chorus Stack", {
            { "arrangement", 3 }, { "voices", 4 }, { "choir", 60 }, { "double_level", 45 }, { "stack_width", 160 },
            { "stack_level", 90 }, { "stack_glue", 45 }, { "stack_air", 3.5f } } },
        { "Hooks", "Gospel Spread", {
            { "arrangement", 6 }, { "voices", 4 }, { "choir", 45 }, { "tightness", 25 }, { "glide", 70 }, { "humanize", 55 },
            { "stack_width", 140 } } },
        { "Hooks", "Anthem Octaves", {
            { "arrangement", 5 }, { "voices", 3 }, { "double_level", 40 }, { "choir", 30 }, { "stack_glue", 50 } } },
        { "Hooks", "Open Choir", {
            { "arrangement", 7 }, { "voices", 4 }, { "choir", 80 }, { "siren_haunt", 20 }, { "siren_space", 8 },
            { "stack_width", 170 }, { "humanize", 55 } } },

        // --- Ad-Libs -------------------------------------------------------------------------------
        { "Ad-Libs", "Ad-Lib Shadow", {
            { "arrangement", 2 }, { "voices", 1 }, { "character", -2 }, { "stack_low_cut", 180 }, { "stack_level", 75 } } },
        { "Ad-Libs", "Octave Down Ad-Lib", {
            { "arrangement", 0 }, { "voices", 1 }, { "v1_interval", 1 }, { "v1_pan", 0 }, { "character", -3 },
            { "tightness", 60 }, { "stack_level", 85 } } },
        { "Ad-Libs", "Hype Man", {
            { "arrangement", 4 }, { "voices", 2 }, { "double_level", 60 }, { "double_detune", 14 }, { "stack_glue", 60 },
            { "humanize", 60 } } },
        { "Ad-Libs", "Call and Response", {
            { "arrangement", 1 }, { "voices", 1 }, { "siren_level", 40 }, { "siren_haunt", 35 }, { "siren_space", 9 } } },

        // --- Doubles -------------------------------------------------------------------------------
        { "Doubles", "Natural Double", noHarmonies ({
            { "double_level", 70 }, { "double_detune", 8 }, { "double_delay", 18 }, { "double_spread", 85 } }) },
        { "Doubles", "Tape ADT", noHarmonies ({
            { "double_level", 60 }, { "double_detune", 4 }, { "double_delay", 9 }, { "double_spread", 60 }, { "humanize", 20 } }) },
        { "Doubles", "Micro Wide", noHarmonies ({
            { "double_level", 75 }, { "double_detune", 18 }, { "double_delay", 12 }, { "double_spread", 100 },
            { "humanize", 10 }, { "stack_width", 150 } }) },
        { "Doubles", "Rap Double", noHarmonies ({
            { "double_level", 80 }, { "double_detune", 6 }, { "double_delay", 26 }, { "double_spread", 90 }, { "humanize", 60 },
            { "stack_glue", 50 } }) },

        // --- Siren ---------------------------------------------------------------------------------
        { "Siren", "The Call", {
            { "siren_level", 60 }, { "siren_pitch", 0 }, { "siren_air", 60 }, { "siren_drift", 35 }, { "siren_space", 10 },
            { "siren_haunt", 15 }, { "stack_level", 60 } } },
        { "Siren", "Siren of the Deep", {
            { "siren_level", 55 }, { "siren_pitch", 4 }, { "siren_air", 10 }, { "character", -4 }, { "siren_space", 14 },
            { "siren_haunt", 30 }, { "arrangement", 8 }, { "voices", 2 } } },
        { "Siren", "Ghost Choir", {
            { "arrangement", 7 }, { "voices", 4 }, { "choir", 100 }, { "siren_level", 35 }, { "siren_haunt", 45 },
            { "siren_space", 12 }, { "stack_width", 180 }, { "humanize", 70 }, { "tightness", 10 } } },
        { "Siren", "Halo", {
            { "siren_level", 50 }, { "siren_pitch", 3 }, { "siren_air", 80 }, { "siren_drift", 20 }, { "siren_space", 7 },
            { "arrangement", 9 }, { "voices", 2 }, { "stack_level", 55 } } },
        { "Siren", "Lullaby Fifths", {
            { "siren_level", 40 }, { "siren_pitch", 1 }, { "arrangement", 4 }, { "voices", 1 }, { "siren_space", 6 },
            { "glide", 120 } } },
        { "Siren", "Haunted Hall", {
            { "arrangement", 3 }, { "voices", 3 }, { "siren_level", 25 }, { "siren_haunt", 70 }, { "siren_space", 18 },
            { "siren_drift", 60 }, { "stack_level", 70 } } },

        // --- Character -----------------------------------------------------------------------------
        { "Character", "Chipmunk Choir", {
            { "arrangement", 9 }, { "voices", 3 }, { "character", 5 }, { "choir", 50 }, { "stack_air", 4 } } },
        { "Character", "Demon Stack", {
            { "arrangement", 8 }, { "voices", 3 }, { "character", -6 }, { "stack_glue", 70 }, { "stack_low_cut", 60 },
            { "tightness", 80 } } },
        { "Character", "Robot Harmony", {
            { "arrangement", 3 }, { "voices", 3 }, { "tightness", 100 }, { "glide", 0 }, { "humanize", 0 } } },
        { "Character", "Parallel Power", {
            { "follow", 4 }, { "arrangement", 0 }, { "voices", 2 }, { "v1_shift", 7 }, { "v2_shift", -12 }, { "v2_pan", -45 },
            { "v1_pan", 45 }, { "stack_glue", 55 } } },

        // --- MIDI ----------------------------------------------------------------------------------
        { "MIDI", "MIDI Chord Stack", {
            { "follow", 2 }, { "arrangement", 3 }, { "voices", 4 }, { "choir", 40 }, { "glide", 60 } } },
        { "MIDI", "Played Harmony", {
            { "follow", 3 }, { "voices", 4 }, { "tightness", 100 }, { "humanize", 30 }, { "glide", 25 } } },
        { "MIDI", "Vocal Keys", {
            { "follow", 3 }, { "voices", 4 }, { "mix", 100 }, { "tightness", 100 }, { "humanize", 0 }, { "choir", 60 },
            { "glide", 10 }, { "stack_level", 100 } } },

        // --- Key -----------------------------------------------------------------------------------
        { "Key", "Minor Key Thirds", {
            { "follow", 1 }, { "key", 10 }, { "scale", 1 }, { "arrangement", 1 }, { "voices", 2 } } },
        { "Key", "Dorian Soul", {
            { "follow", 1 }, { "key", 3 }, { "scale", 3 }, { "arrangement", 6 }, { "voices", 3 }, { "choir", 30 } } },
        { "Key", "Blues Stack", {
            { "follow", 1 }, { "key", 5 }, { "scale", 7 }, { "arrangement", 4 }, { "voices", 2 }, { "double_level", 30 } } },

        // --- Motion (1.2.0): Pulse, Undertone, Throws. Appended so the 1.1 list keeps its order
        // (hosts recall programs by index). The last field is the Pulse pattern (Motion.h).
        { "Motion", "Trance Gate Choir", {
            { "arrangement", 7 }, { "voices", 4 }, { "choir", 50 }, { "pulse_on", 1 }, { "pulse_rate", 1 }, { "pulse_smooth", 3 },
            { "stack_width", 160 }, { "stack_level", 90 } }, 3 },
        { "Motion", "Offbeat Chops", {
            { "arrangement", 3 }, { "voices", 3 }, { "pulse_on", 1 }, { "pulse_rate", 0 }, { "pulse_swing", 18 },
            { "double_level", 30 }, { "stack_glue", 45 } }, 2 },
        { "Motion", "16th Stabs", {
            { "arrangement", 4 }, { "voices", 2 }, { "tightness", 90 }, { "pulse_on", 1 }, { "pulse_rate", 1 }, { "pulse_smooth", 2 },
            { "character", -2 }, { "stack_glue", 55 } }, 1 },
        { "Motion", "Call and Answer", {
            { "arrangement", 6 }, { "voices", 4 }, { "choir", 35 }, { "pulse_on", 1 }, { "pulse_rate", 0 }, { "pulse_smooth", 8 },
            { "humanize", 40 } }, 4 },
        { "Motion", "Swell Pad", {
            { "arrangement", 7 }, { "voices", 4 }, { "choir", 70 }, { "pulse_on", 1 }, { "pulse_rate", 0 }, { "pulse_smooth", 30 },
            { "siren_level", 25 }, { "siren_space", 10 }, { "hold_level", 90 } }, 7 },
        { "Motion", "Sub Undertone", {
            { "arrangement", 1 }, { "voices", 2 }, { "under_level", 55 }, { "under_formant", -3 }, { "stack_low_cut", 30 },
            { "stack_glue", 50 } } },
        { "Motion", "Hook Throws", {
            { "arrangement", 1 }, { "voices", 2 }, { "double_level", 35 }, { "throw_level", 45 }, { "throw_time", 4 },
            { "throw_feedback", 40 }, { "throw_pingpong", 1 } } },
        { "Motion", "Dub Echo Choir", {
            { "arrangement", 3 }, { "voices", 3 }, { "choir", 40 }, { "under_level", 35 }, { "throw_level", 60 },
            { "throw_time", 3 }, { "throw_feedback", 65 }, { "throw_tone", 30 }, { "throw_word", 2 }, { "siren_space", 9 } } },

        // --- 1.3.0: Arp, Vocoder and Auto Formant. Appended after the 39 (hosts recall programs by index).
        { "Arp", "Rising Arp", {
            { "arrangement", 3 }, { "voices", 3 }, { "pulse_on", 1 }, { "pulse_mode", 1 }, { "arp_order", 0 }, { "pulse_rate", 1 },
            { "arp_gate", 70 }, { "pulse_smooth", 3 }, { "choir", 20 }, { "stack_width", 140 } }, 8 },
        { "Arp", "Cascade Down", {
            { "arrangement", 1 }, { "voices", 4 }, { "pulse_on", 1 }, { "pulse_mode", 1 }, { "arp_order", 1 }, { "pulse_rate", 2 },
            { "arp_gate", 60 }, { "pulse_smooth", 3 }, { "throw_level", 25 }, { "throw_time", 2 }, { "auto_formant", 40 } }, 8 },
        { "Arp", "Random Sparkle", {
            { "arrangement", 9 }, { "voices", 4 }, { "pulse_on", 1 }, { "pulse_mode", 1 }, { "arp_order", 3 }, { "pulse_rate", 1 },
            { "arp_gate", 45 }, { "pulse_smooth", 2 }, { "siren_level", 20 }, { "siren_space", 8 }, { "stack_air", 4 } }, 9 },
        { "Arp", "Up-Down Bounce", {
            { "arrangement", 7 }, { "voices", 4 }, { "pulse_on", 1 }, { "pulse_mode", 1 }, { "arp_order", 2 }, { "pulse_rate", 0 },
            { "arp_gate", 85 }, { "pulse_swing", 20 }, { "pulse_smooth", 5 }, { "throw_level", 30 }, { "throw_pingpong", 1 } }, 8 },
        { "Vocoder", "Talkbox Lead", {
            { "arrangement", 1 }, { "voices", 2 }, { "voc_level", 80 }, { "voc_carrier", 1 }, { "voc_bands", 1 }, { "voc_sibilance", 60 },
            { "stack_level", 70 } } },
        { "Vocoder", "Robot Choir", {
            { "arrangement", 3 }, { "voices", 3 }, { "voc_level", 70 }, { "voc_carrier", 2 }, { "voc_bands", 0 }, { "choir", 30 },
            { "auto_formant", 50 }, { "stack_width", 150 } } },
        { "Vocoder", "Vocoder Chops", {
            { "arrangement", 4 }, { "voices", 2 }, { "voc_level", 75 }, { "voc_carrier", 0 }, { "voc_bands", 2 }, { "pulse_on", 1 },
            { "pulse_rate", 1 }, { "pulse_smooth", 3 }, { "stack_glue", 50 } }, 3 },
        { "Hooks", "Natural Stack", {
            { "arrangement", 6 }, { "voices", 4 }, { "auto_formant", 80 }, { "humanize", 55 }, { "choir", 30 }, { "double_level", 25 },
            { "stack_glue", 40 } } },
    };
    return presets;
}
} // namespace siren
