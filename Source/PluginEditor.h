#pragma once
// Siren editor.
//
// The whole UI is laid out on a fixed 1280 x 820 canvas and scaled to the
// window (fixed aspect, resizable 50%..200%), so it looks identical at every
// size and on every DPI. Two layouts share the same components:
//   Easy - Echo (mode, character, Time, Feedback, tone, level), the Seawall (drag
//          it: Time and Feedback), the routing sends, the pads, and the Wash
//          (style, Size, Decay, level) with the mix tools.
//   Pro  - every control in its own panel: Echo, Heads & FX, Tape & Tone, Rhythm,
//          Routing, Dynamics, Pads, the Seawall, the level scope, Output and the Wash.
//
// The theme follows the OS light/dark setting live. A 60 Hz timer samples the
// engine telemetry and repaints only the animated views. In the standalone app
// the footer carries the audition player and the window accepts dropped files.

#include "PluginProcessor.h"
#include "UI/AuditionStrip.h"
#include "UI/SirenLookAndFeel.h"
#include "UI/Controls.h"
#include "UI/HeaderBar.h"
#include "UI/ModuleViews.h"
#include "UI/SeawallView.h"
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

    // Standalone: drop a file anywhere to audition it.
    bool isInterestedInFileDrag (const juce::StringArray& files) override;
    void filesDropped (const juce::StringArray& files, int, int) override;

    /** For tests and screenshots: switch layout and theme without the OS. */
    void setProMode (bool pro);
    void setDarkTheme (bool dark);
    juce::Component& getCanvas() noexcept { return canvas; }

private:
    void timerCallback() override;
    void darkModeSettingChanged() override;
    void applyTheme();
    void layout();
    void layoutEasy();
    void layoutPro();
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
    void placeKnobRow (std::initializer_list<const char*> ids, juce::Rectangle<int> row);
    juce::Rectangle<int> panel (int x, int y, int w, int h, const juce::String& title, juce::Colour accent);
    juce::Colour accentFor (const juce::String& id) const;

    SirenProcessor& proc;
    siren::ui::SirenLookAndFeel lnf;
    siren::ui::ParamContext ctx;
    siren::ui::Telemetry telemetry;

    Canvas canvas;
    siren::ui::HeaderBar header;
    siren::ui::SeawallView seawall;
    siren::ui::ChoiceGrid modes, characters, styles;
    siren::ui::RhythmGrid rhythm;
    siren::ui::LevelScope scope;
    siren::ui::DynamicsMeter dynMeter;
    siren::ui::PadRow pads;
    MixLockToggle mixLock;
    std::unique_ptr<siren::ui::AuditionStrip> audition;   // standalone only

    std::map<juce::String, std::unique_ptr<siren::ui::Knob>> knobs;
    std::vector<std::unique_ptr<juce::Component>> others;   // toggles, selectors, sliders
    siren::ui::Selector *div = nullptr, *heads = nullptr, *pitch = nullptr, *preDiv = nullptr, *shimPitch = nullptr,
                     *duckKey = nullptr, *quality = nullptr;
    siren::ui::LedToggle *echoOn = nullptr, *washOn = nullptr, *sync = nullptr, *preSync = nullptr, *reverse = nullptr, *heatShield = nullptr;
    siren::ui::SwitchButton *echoFreeze = nullptr, *washFreeze = nullptr;
    std::array<siren::ui::MiniSlider*, 4> footer {};

    juce::TooltipWindow tooltips { this, 600 };
    bool proMode = false;
    float scale = 1.0f;
    double startTime = 0.0;
    bool themeOverridden = false;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (SirenEditor)
};
