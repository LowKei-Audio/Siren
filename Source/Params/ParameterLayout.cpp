#include "ParameterLayout.h"
#include "DSP/EngineParams.h"
#include "DSP/PitchDetector.h"
#include "DSP/Theory.h"

namespace siren
{
namespace
{
    using APF   = juce::AudioParameterFloat;
    using APB   = juce::AudioParameterBool;
    using APC   = juce::AudioParameterChoice;
    using API   = juce::AudioParameterInt;
    using Attrs = juce::AudioParameterFloatAttributes;
    using Group = juce::AudioProcessorParameterGroup;

    juce::ParameterID id (const juce::String& s) { return { s, kParamVersion }; }
    /** The version the parameters being added carry: 1 (1.0/1.1), 2 (1.2.0), 3 (1.3.0). */
    thread_local int addingVersion = kParamVersion;
    juce::ParameterID pidFor (const juce::String& s) { return { s, addingVersion }; }

    /** Number text. JUCE treats 0 decimal places as "default precision", so round explicitly. */
    juce::String num (float v, int decimals) { return decimals <= 0 ? juce::String (juce::roundToInt (v)) : juce::String (v, decimals); }

    /** Parses what the display shows ("1.05 kHz", "250 Hz", "85%", "-3 st") and bare numbers. */
    float parse (const juce::String& text)
    {
        const auto t = text.trim();
        const float v = t.getFloatValue();
        return t.containsIgnoreCase ("khz") ? v * 1000.0f : v;
    }

    std::unique_ptr<APF> percent (const juce::String& pidStr, const juce::String& name, float def, float hi = 100.0f, float lo = 0.0f)
    {
        return std::make_unique<APF> (pidFor (pidStr), name, juce::NormalisableRange<float> (lo, hi, 0.1f), def,
                                      Attrs().withLabel ("%")
                                          .withStringFromValueFunction ([] (float v, int) { return num (v, 0) + "%"; })
                                          .withValueFromStringFunction (parse));
    }

    std::unique_ptr<APF> decibels (const juce::String& pidStr, const juce::String& name, float lo, float hi, float def)
    {
        return std::make_unique<APF> (pidFor (pidStr), name, juce::NormalisableRange<float> (lo, hi, 0.1f), def,
                                      Attrs().withLabel ("dB")
                                          .withStringFromValueFunction ([] (float v, int) { return (v > 0.05f ? "+" : "") + num (v, 1) + " dB"; })
                                          .withValueFromStringFunction (parse));
    }

    std::unique_ptr<APB> toggle (const juce::String& pidStr, const juce::String& name, bool def, bool automatable = true)
    {
        return std::make_unique<APB> (pidFor (pidStr), name, def, juce::AudioParameterBoolAttributes().withAutomatable (automatable));
    }

    std::unique_ptr<APC> choice (const juce::String& pidStr, const juce::String& name, const juce::StringArray& items, int def,
                                 bool automatable = true)
    {
        return std::make_unique<APC> (pidFor (pidStr), name, items, def, juce::AudioParameterChoiceAttributes().withAutomatable (automatable));
    }

    std::unique_ptr<APF> ranged (const juce::String& pidStr, const juce::String& name, float lo, float hi, float def,
                                 const juce::String& unit, float skewCentre = 0.0f, int decimals = 1, float step = 0.01f)
    {
        juce::NormalisableRange<float> range (lo, hi, step);
        if (skewCentre > 0.0f) range.setSkewForCentre (skewCentre);
        return std::make_unique<APF> (pidFor (pidStr), name, range, def,
                                      Attrs().withLabel (unit)
                                          .withStringFromValueFunction (
                                              [unit, decimals] (float v, int)
                                              {
                                                  if (unit == "Hz" && std::abs (v) >= 1000.0f) return juce::String (v / 1000.0f, 2) + " kHz";
                                                  if (unit == "ms" && std::abs (v) >= 1000.0f) return juce::String (v / 1000.0f, 2) + " s";
                                                  return num (v, decimals) + " " + unit;
                                              })
                                          .withValueFromStringFunction (
                                              [unit] (const juce::String& text)
                                              {
                                                  const float v = parse (text);
                                                  // "1.2 s" typed into a millisecond parameter.
                                                  if (unit == "ms" && text.trim().endsWithIgnoreCase ("s") && ! text.containsIgnoreCase ("ms")) return v * 1000.0f;
                                                  return v;
                                              }));
    }
}

juce::StringArray pulseModeNames()   { return { "Gate", "Arp" }; }
juce::StringArray arpOrderNames()    { return { "Up", "Down", "Up-Down", "Random", "Played" }; }
juce::StringArray vocCarrierNames()  { return { "Saw", "Square", "Choir" }; }
juce::StringArray vocBandNames()     { return { "8", "16", "24", "32" }; }
juce::StringArray followNames()      { juce::StringArray s; for (auto* n : kFollowNames) s.add (n); return s; }
juce::StringArray keyNames()         { juce::StringArray s { "Auto" }; for (int k = 0; k < 12; ++k) s.add (noteName (k)); return s; }
juce::StringArray scaleNames()       { juce::StringArray s; for (const auto& d : kScales) s.add (d.name); return s; }
juce::StringArray arrangementNames() { juce::StringArray s; for (const auto& d : kArrangements) s.add (d.name); return s; }
juce::StringArray intervalNames()    { juce::StringArray s; for (const auto& d : kIntervals) s.add (d.name); return s; }
juce::StringArray sirenPitchNames()  { juce::StringArray s; for (const auto& d : kSirenPitches) s.add (d.name); return s; }
juce::StringArray rangeNames()       { juce::StringArray s; for (const auto& d : kRanges) s.add (d.name); return s; }
juce::StringArray earNames()         { return { "Fast", "Normal", "Steady" }; }
juce::StringArray mapModeNames()     { return { "Learn + Use", "Live Only", "Locked" }; }
juce::StringArray pulseRateNames()   { return { "1/8", "1/16", "1/16 T", "1/32" }; }
juce::StringArray throwTimeNames()   { return { "1/16", "1/8 T", "1/8", "1/8 D", "1/4", "1/4 D", "1/2" }; }
juce::StringArray throwWordNames()   { return { "1/16", "1/8", "1/4" }; }
juce::StringArray underOctaveNames() { return { "1 Octave Down", "2 Octaves Down" }; }

juce::AudioProcessorValueTreeState::ParameterLayout createParameterLayout()
{
    const EngineParams d;   // engine defaults = parameter defaults
    juce::AudioProcessorValueTreeState::ParameterLayout layout;

    auto semis = [] (const juce::String& pidStr, const juce::String& name, float lo, float hi, float def)
    {
        return std::make_unique<APF> (pidFor (pidStr), name, juce::NormalisableRange<float> (lo, hi, 0.1f), def,
                                      Attrs().withLabel ("st")
                                          .withStringFromValueFunction ([] (float v, int) { return (v > 0.05f ? "+" : "") + num (v, 1) + " st"; })
                                          .withValueFromStringFunction (parse));
    };

    // --- Global ---
    auto global = std::make_unique<Group> ("global", "Global", "|");
    global->addChild (decibels (pid::inputGain, "Input", -24.0f, 24.0f, d.inputGainDb));
    global->addChild (decibels (pid::outputGain, "Output", -24.0f, 12.0f, d.outputGainDb));
    global->addChild (percent (pid::mix, "Mix", d.mix * 100.0f));
    global->addChild (toggle (pid::bypass, "Bypass", false));
    global->addChild (toggle (pid::heatShield, "Heat Shield", d.heatShield));
    global->addChild (choice (pid::range, "Range", rangeNames(), d.range, false));
    global->addChild (percent (pid::sensitivity, "Sensitivity", d.sensitivity * 100.0f));
    global->addChild (std::make_unique<API> (id (pid::seed), "Variation", 1, 99, (int) d.seed,
                                             juce::AudioParameterIntAttributes().withAutomatable (false)));
    layout.add (std::move (global));

    // --- Harmony ---
    auto harmony = std::make_unique<Group> ("harmony", "Harmony", "|");
    harmony->addChild (choice (pid::follow, "Follow", followNames(), (int) d.follow));
    harmony->addChild (choice (pid::key, "Key", keyNames(), d.key));
    harmony->addChild (choice (pid::scale, "Scale", scaleNames(), d.scale));
    harmony->addChild (choice (pid::arrangement, "Arrangement", arrangementNames(), d.arrangement));
    harmony->addChild (std::make_unique<API> (id (pid::voices), "Voices", 1, kNumHarmonies, d.voices));
    harmony->addChild (percent (pid::tightness, "Tightness", d.tightness * 100.0f));
    harmony->addChild (ranged (pid::glide, "Glide", 0.0f, 300.0f, d.glideMs, "ms", 60.0f, 0, 1.0f));
    harmony->addChild (choice (pid::ear, "Ear", earNames(), d.ear));
    harmony->addChild (choice (pid::mapMode, "Chord Map", mapModeNames(), (int) d.mapMode));
    layout.add (std::move (harmony));

    // --- Voices ---
    for (int v = 0; v < kNumHarmonies; ++v)
    {
        const auto& s = d.voice[(size_t) v];
        const juce::String n = "Voice " + juce::String (v + 1) + " ";
        auto g = std::make_unique<Group> ("voice" + juce::String (v + 1), "Voice " + juce::String (v + 1), "|");
        g->addChild (choice (pid::interval (v), n + "Interval", intervalNames(), s.interval));
        g->addChild (std::make_unique<API> (id (pid::shift (v)), n + "Shift", -24, 24, s.shift,
                                            juce::AudioParameterIntAttributes().withLabel ("st")
                                                .withStringFromValueFunction ([] (int x, int) { return (x > 0 ? "+" : "") + juce::String (x) + " st"; })
                                                .withValueFromStringFunction ([] (const juce::String& t) { return t.getIntValue(); })));
        g->addChild (percent (pid::level (v), n + "Level", s.level * 100.0f));
        g->addChild (std::make_unique<APF> (id (pid::pan (v)), n + "Pan", juce::NormalisableRange<float> (-100.0f, 100.0f, 0.1f), s.pan * 100.0f,
                                            Attrs().withLabel ("%")
                                                .withStringFromValueFunction ([] (float x, int) {
                                                    if (std::abs (x) < 0.5f) return juce::String ("C");
                                                    return num (std::abs (x), 0) + (x < 0.0f ? " L" : " R"); })
                                                .withValueFromStringFunction ([] (const juce::String& t) {
                                                    const float x = t.getFloatValue();
                                                    return t.containsIgnoreCase ("l") ? -std::abs (x) : x; })));
        g->addChild (semis (pid::formant (v), n + "Formant", -12.0f, 12.0f, s.formant));
        g->addChild (toggle (pid::mute (v), n + "Mute", s.mute));
        layout.add (std::move (g));
    }

    // --- Ensemble ---
    auto ens = std::make_unique<Group> ("ensemble", "Ensemble", "|");
    ens->addChild (percent (pid::humanize, "Humanize", d.humanize * 100.0f));
    ens->addChild (percent (pid::choir, "Choir", d.choir * 100.0f));
    ens->addChild (semis (pid::character, "Character", -6.0f, 6.0f, d.characterSemis));
    layout.add (std::move (ens));

    // --- Double ---
    auto dbl = std::make_unique<Group> ("double", "Double", "|");
    dbl->addChild (percent (pid::dblLevel, "Double", d.doubleLevel * 100.0f));
    dbl->addChild (ranged (pid::dblDetune, "Double Detune", 0.0f, 30.0f, d.doubleDetuneCents, "ct", 0.0f, 1, 0.1f));
    dbl->addChild (ranged (pid::dblDelay, "Double Delay", 4.0f, 60.0f, d.doubleDelayMs, "ms", 20.0f, 1, 0.1f));
    dbl->addChild (percent (pid::dblSpread, "Double Spread", d.doubleSpread * 100.0f));
    layout.add (std::move (dbl));

    // --- Siren ---
    auto sir = std::make_unique<Group> ("siren", "Siren", "|");
    sir->addChild (percent (pid::sirenLevel, "Siren", d.sirenLevel * 100.0f));
    sir->addChild (choice (pid::sirenPitch, "Siren Pitch", sirenPitchNames(), d.sirenPitch));
    sir->addChild (percent (pid::sirenAir, "Siren Air", d.sirenAir * 100.0f));
    sir->addChild (percent (pid::sirenDrift, "Siren Drift", d.sirenDrift * 100.0f));
    sir->addChild (ranged (pid::sirenSpace, "Space", 1.0f, 20.0f, d.sirenSpaceS, "s", 5.0f, 1, 0.01f));
    sir->addChild (percent (pid::sirenHaunt, "Haunt", d.sirenHaunt * 100.0f));
    layout.add (std::move (sir));

    // --- Stack bus ---
    auto stack = std::make_unique<Group> ("stack", "Stack", "|");
    stack->addChild (percent (pid::stackLevel, "Stack", d.stackLevel * 100.0f, 150.0f));
    stack->addChild (ranged (pid::stackLowCut, "Stack Low Cut", 20.0f, 800.0f, d.stackLowCutHz, "Hz", 150.0f, 0, 1.0f));
    stack->addChild (decibels (pid::stackAir, "Stack Air", -6.0f, 9.0f, d.stackAirDb));
    stack->addChild (percent (pid::stackGlue, "Glue", d.stackGlue * 100.0f));
    stack->addChild (percent (pid::stackWidth, "Width", d.stackWidth * 100.0f, 200.0f));
    layout.add (std::move (stack));

    // --- 1.2.0 (appended; every one off by default: a 1.1 session sounds the same) ---
    addingVersion = kParamVersion12;
    auto under = std::make_unique<Group> ("undertone", "Undertone", "|");
    under->addChild (percent (pid::underLevel, "Undertone", d.underLevel * 100.0f));
    under->addChild (choice (pid::underOctave, "Undertone Octave", underOctaveNames(), d.underOctaves - 1));
    under->addChild (semis (pid::underFormant, "Undertone Formant", -12.0f, 12.0f, d.underFormant));
    under->addChild (percent (pid::throwSend (4), "Undertone Throw", d.throwSend[4] * 100.0f));
    layout.add (std::move (under));

    auto pulse = std::make_unique<Group> ("pulse", "Pulse", "|");
    pulse->addChild (toggle (pid::pulseOn, "Pulse", d.pulseOn));
    pulse->addChild (choice (pid::pulseRate, "Pulse Rate", pulseRateNames(), d.pulseRate));
    pulse->addChild (percent (pid::pulseSwing, "Pulse Swing", d.pulseSwing * 100.0f));
    pulse->addChild (ranged (pid::pulseSmooth, "Pulse Smooth", 1.0f, 60.0f, d.pulseSmoothMs, "ms", 10.0f, 1, 0.1f));
    pulse->addChild (percent (pid::pulseDepth, "Pulse Depth", d.pulseDepth * 100.0f));
    layout.add (std::move (pulse));

    auto hold = std::make_unique<Group> ("hold", "Hold", "|");
    hold->addChild (toggle (pid::hold, "Hold", d.hold));
    hold->addChild (percent (pid::holdLevel, "Hold Level", d.holdLevel * 100.0f, 150.0f));
    layout.add (std::move (hold));

    auto thr = std::make_unique<Group> ("throws", "Throws", "|");
    thr->addChild (percent (pid::throwLevel, "Throw", d.throwLevel * 100.0f));
    thr->addChild (toggle (pid::throwAuto, "Throw Auto", d.throwAuto));
    thr->addChild (choice (pid::throwTime, "Throw Time", throwTimeNames(), d.throwTime));
    thr->addChild (percent (pid::throwFeedback, "Throw Feedback", d.throwFeedback * 100.0f, 90.0f));
    thr->addChild (percent (pid::throwTone, "Throw Tone", d.throwTone * 100.0f));
    thr->addChild (toggle (pid::throwPing, "Throw Ping-Pong", d.throwPingPong));
    thr->addChild (choice (pid::throwWord, "Throw Word", throwWordNames(), d.throwWord));
    for (int v = 0; v < kNumHarmonies; ++v)
        thr->addChild (percent (pid::throwSend (v), "Voice " + juce::String (v + 1) + " Throw", d.throwSend[(size_t) v] * 100.0f));
    thr->addChild (toggle (pid::throwNow, "Throw Now", false));
    layout.add (std::move (thr));

    // --- 1.3.0 (appended; every one off by default: a 1.2 session sounds the same) ---
    addingVersion = kParamVersion13;
    auto colour = std::make_unique<Group> ("colour13", "Auto Formant", "|");
    colour->addChild (percent (pid::autoFormant, "Auto Formant", d.autoFormant * 100.0f));
    layout.add (std::move (colour));

    auto arp = std::make_unique<Group> ("arp", "Arp", "|");
    arp->addChild (choice (pid::pulseMode, "Pulse Mode", pulseModeNames(), d.pulseMode));
    arp->addChild (choice (pid::arpOrder, "Arp Order", arpOrderNames(), d.arpOrder));
    arp->addChild (percent (pid::arpGate, "Arp Gate", d.arpGate * 100.0f, 100.0f, 10.0f));
    layout.add (std::move (arp));

    auto voc = std::make_unique<Group> ("vocoder", "Vocoder", "|");
    voc->addChild (percent (pid::vocLevel, "Vocoder", d.vocLevel * 100.0f));
    voc->addChild (choice (pid::vocCarrier, "Vocoder Carrier", vocCarrierNames(), d.vocCarrier));
    voc->addChild (choice (pid::vocBands, "Vocoder Bands", vocBandNames(), d.vocBands));
    voc->addChild (semis (pid::vocFormant, "Vocoder Formant", -12.0f, 12.0f, d.vocFormant));
    voc->addChild (percent (pid::vocSibilance, "Vocoder Sibilance", d.vocSibilance * 100.0f));
    voc->addChild (percent (pid::throwSend (5), "Vocoder Throw", d.throwSend[5] * 100.0f));
    layout.add (std::move (voc));

    auto mo = std::make_unique<Group> ("midiout", "MIDI Out", "|");
    mo->addChild (toggle (pid::midiOut, "MIDI Out", d.midiOut));
    juce::StringArray ch;
    for (int c = 1; c <= 16; ++c) ch.add (juce::String (c));
    mo->addChild (choice (pid::midiOutChannel, "MIDI Out Channel", ch, d.midiOutChannel - 1));
    layout.add (std::move (mo));
    addingVersion = kParamVersion;

    return layout;
}
} // namespace siren
