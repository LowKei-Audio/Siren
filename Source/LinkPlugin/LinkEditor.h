#pragma once
// Siren Link's screen: one look tells you whether the beat reaches Siren.
//
//   [moon] SIREN LINK                 CHANNEL [OFF][1][2][3][4]
//   +-------------------------------------------------------------+
//   | Sending the beat on Link 1                                  |
//   | Heard by 2 Sirens                                           |
//   | BEAT [=========       ]                       HEARING  Am   |
//   +-------------------------------------------------------------+
//   Put Siren on any vocal: it hears this beat. No routing needed.
//
// Drawn on a 520 x 300 canvas, scaled 75% to 200% at a fixed aspect. Light and dark
// follow the OS (the screen stays dark, as in Siren).

#include "LinkProcessor.h"
#include "UI/SirenLookAndFeel.h"

#include <array>

class SirenLinkEditor final : public juce::AudioProcessorEditor,
                              private juce::Timer,
                              private juce::DarkModeSettingListener
{
public:
    static constexpr int kCanvasW = 520, kCanvasH = 300;

    explicit SirenLinkEditor (SirenLinkProcessor&);
    ~SirenLinkEditor() override;

    void paint (juce::Graphics&) override;
    void resized() override;

    /** The lines the screen shows now (tests read them). */
    juce::String statusLine() const;
    juce::String listenersLine() const;

    /** 0 = Off, 1..4. */
    juce::TextButton& channelButton (int channel) { return channelButtons[(size_t) juce::jlimit (0, 4, channel)]; }

private:
    void timerCallback() override;
    void darkModeSettingChanged() override;
    void updateButtons();

    SirenLinkProcessor& proc;
    siren::ui::SirenLookAndFeel lnf;
    std::array<juce::TextButton, 5> channelButtons;   // Off, 1..4
    float peakShown = 0.0f;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (SirenLinkEditor)
};
