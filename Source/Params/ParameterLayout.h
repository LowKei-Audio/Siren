#pragma once
// Builds every automatable parameter, grouped by panel for hosts that show
// groups (Global, Harmony, Voice 1-4, Ensemble, Double, Siren, Stack).

#include "ParameterIDs.h"

#include <juce_audio_processors/juce_audio_processors.h>

namespace siren
{
/** Bump only when parameter semantics change (VST3/AU version hint). */
inline constexpr int kParamVersion = 1;
inline constexpr int kParamVersion12 = 2;   // parameters added in 1.2.0
inline constexpr int kParamVersion13 = 3;   // parameters added in 1.3.0

juce::AudioProcessorValueTreeState::ParameterLayout createParameterLayout();

/** Choice labels shared by the layout and the GUI. */
juce::StringArray followNames();
juce::StringArray keyNames();
juce::StringArray scaleNames();
juce::StringArray arrangementNames();
juce::StringArray intervalNames();
juce::StringArray sirenPitchNames();
juce::StringArray rangeNames();
juce::StringArray earNames();
juce::StringArray mapModeNames();
juce::StringArray pulseRateNames();
juce::StringArray throwTimeNames();
juce::StringArray throwWordNames();
juce::StringArray underOctaveNames();
juce::StringArray pulseModeNames();
juce::StringArray arpOrderNames();
juce::StringArray vocCarrierNames();
juce::StringArray vocBandNames();
} // namespace siren
