#pragma once
// Siren editor.
//
// The whole UI is laid out on a fixed 1280 x 820 canvas and scaled to the
// window (fixed aspect, resizable 50%..200%), so it looks identical at every
// size and on every DPI. Two layouts share the same components:
//   Easy - Harmony (Follow, Key, Scale, Voices, Tightness, Choir, Humanize), the
//          Siren Song display, the chord ribbon, the Arrangement grid, and the stack
//          (Stack, Double, Siren, Character, Width, Space, Haunt, Air, Glue) with meters.
//   Pro  - every control in its own panel: Harmony, the display, Singer & Output,
//          the chord ribbon and the Chord Map lane, the four voice strips, Ensemble,
//          Double, Siren and Stack.
//
// The theme follows the OS light/dark setting live. A 60 Hz timer samples the
// engine telemetry and repaints only the animated views. In the standalone app
// the footer carries the vocal and beat players and the window accepts dropped files.

#include "PluginProcessor.h"
#include "UI/AuditionStrip.h"
#include "UI/SirenLookAndFeel.h"
#include "UI/Controls.h"
#include "UI/HeaderBar.h"
#include "UI/ModuleViews.h"
#include "UI/MotionViews.h"
#include "UI/SirenSongView.h"
#include "UI/Telemetry.h"

#include <juce_audio_processors/juce_audio_processors.h>

class SirenEditor final : public juce::AudioProcessorEditor,
                          public juce::FileDragAndDropTarget,
                          private juce::Timer,
                          private juce::DarkModeSettingListener
{
public:
    static constexpr int kCanvasW = 1280, kCanvasH = 820;

    explicit SirenEditor (SirenProcessor&);
    ~SirenEditor() override;

    void paint (juce::Graphics&) override;
    void resized() override;

    // Standalone: drop a vocal (left half) or a beat (right half) anywhere.
    bool isInterestedInFileDrag (const juce::StringArray& files) override;
    void filesDropped (const juce::StringArray& files, int x, int y) override;

    /** For tests and screenshots: switch layout and theme without the OS. */
    void setProMode (bool pro);
    void setDarkTheme (bool dark);
    /** 1.2.0, tests and screenshots: the Pro view's MOTION page. */
    void setMotionPage (bool m) { motion = m; layout(); }
    juce::Component& getCanvas() noexcept { return canvas; }
    /** Tests: the Scale selector (dimmed when it has no effect). */
    juce::Component* getScaleSelector() noexcept { return scaleSel; }

private:
    void timerCallback() override;
    void darkModeSettingChanged() override;
    void applyTheme();
    void layout();
    void layoutEasy();
    void layoutPro();
    void layoutMotion();   // 1.2.0: the Pro view's MOTION page
    void updateContextVisibility();

    /** Canvas: hosts every control and paints the panel plates. */
    struct Canvas : public juce::Component
    {
        struct Panel { juce::Rectangle<float> r; juce::String title; juce::Colour accent; };
        std::vector<Panel> panels;
        std::function<void (juce::Graphics&)> paintExtras;
        void paint (juce::Graphics&) override;
    };

    /** Mix Lock toggle (a session setting of the processor, not a parameter). */
    struct MixLockToggle : public juce::ToggleButton
    {
        explicit MixLockToggle (SirenProcessor& p);
        using juce::ToggleButton::clicked;
        void clicked() override;
        SirenProcessor& proc;
    };

    siren::ui::Knob& knob (const juce::String& id, const juce::String& label, siren::ui::Knob::Size size = siren::ui::Knob::Size::Small);
    void place (juce::Component& c, juce::Rectangle<int> r);
    void placeKnobRow (std::initializer_list<juce::String> ids, juce::Rectangle<int> row);
    void placeLabelled (juce::Component& c, const juce::String& label, juce::Rectangle<int> r);
    juce::Rectangle<int> panel (int x, int y, int w, int h, const juce::String& title, juce::Colour accent);
    juce::Colour accentFor (const juce::String& id) const;

    SirenProcessor& proc;
    siren::ui::SirenLookAndFeel lnf;
    siren::ui::ParamContext ctx;
    siren::ui::Telemetry telemetry;

    Canvas canvas;
    siren::ui::HeaderBar header;
    siren::ui::SirenSongView song;
    siren::ui::ChoiceGrid follow, arrangement;
    siren::ui::ChordRibbon ribbon;
    siren::ui::ChordMapLane mapLane;
    siren::ui::MeterStrip meters;
    MixLockToggle mixLock;
    juce::TextButton clearMap { "CLEAR" };
    std::unique_ptr<siren::ui::AuditionStrip> vocalPlayer, beatPlayer;   // standalone only

    std::map<juce::String, std::unique_ptr<siren::ui::Knob>> knobs;
    std::vector<std::unique_ptr<juce::Component>> others;   // toggles, selectors, sliders
    std::vector<std::pair<juce::String, juce::Rectangle<int>>> labels;   // captions over selectors
    siren::ui::Selector *keySel = nullptr, *scaleSel = nullptr, *arrangementSel = nullptr, *ear = nullptr, *mapMode = nullptr,
                        *range = nullptr, *sirenPitch = nullptr;
    std::array<siren::ui::Selector*, siren::kNumHarmonies> intervalSel {};
    std::array<siren::ui::LedToggle*, siren::kNumHarmonies> muteToggle {};
    siren::ui::LedToggle* heatShield = nullptr;
    // 1.2.0 motion
    siren::ui::PulseGrid pulseGrid;
    siren::ui::PulsePatterns patterns;
    siren::ui::MultiOutToggle multiOut;
    siren::ui::SwitchButton *holdButton = nullptr, *throwButton = nullptr;
    siren::ui::LedToggle *pulseOn = nullptr, *throwAuto = nullptr, *throwPing = nullptr;
    siren::ui::Selector *pulseRate = nullptr, *underOctave = nullptr, *throwTime = nullptr, *throwWord = nullptr;
    // 1.3.0
    siren::ui::Selector *pulseMode = nullptr, *arpOrder = nullptr, *vocCarrier = nullptr, *vocBands = nullptr, *midiChannel = nullptr;
    siren::ui::LedToggle* midiOutLed = nullptr;
    bool keyPressed (const juce::KeyPress&) override;   // Ctrl+Z / Ctrl+Shift+Z / Ctrl+Y
    juce::TextButton voicesPage { "VOICES" }, motionPage { "MOTION" };
    /** The Easy view's how-to, as a tooltip over the Harmony panel's title (1.2.0). */
    struct HelpSpot : public juce::Component, public juce::SettableTooltipClient {} easyHelp;
    bool motion = false;   // the Pro view shows MOTION (a view choice, not saved)
    std::array<siren::ui::MiniSlider*, 3> footer {};

    juce::TooltipWindow tooltips { this, 600 };
    bool proMode = false;
    float scale = 1.0f;
    double startTime = 0.0;
    bool themeOverridden = false;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (SirenEditor)
};
