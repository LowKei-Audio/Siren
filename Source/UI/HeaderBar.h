#pragma once
// Header: logo, preset browser, A/B compare + morph, Ripple, Easy/Pro,
// settings, meters.
//
//   Preset: < name > ; click the name for the preset browser (search, stars,
//   user presets, Save and Open folder). 1.3.0: Undo and Redo next to it.
//   A / B : two complete sounds to compare. "Copy" copies the active slot to
//   the other one; the MORPH slider blends every parameter between A and B
//   (switches flip at the half-way point) - a one-move scene transition.
//   Ripple: randomizes every unlocked section within musical ranges; the
//   arrow next to it locks sections you want to keep.
//   Settings: Visual Intensity, Quality, Variation, Mix Lock, Heat Shield, MIDI.
//   Meters: input, output, Heat Shield reduction and stereo correlation.

#include "Controls.h"
#include "Telemetry.h"

class SirenProcessor;

namespace siren::ui
{
class HeaderBar : public juce::Component
{
public:
    HeaderBar (SirenProcessor& processor, ParamContext& ctx, const Telemetry& telemetry);

    void paint (juce::Graphics&) override;
    void resized() override;

    /** Called by the editor every frame (meters) and when the view mode changes. */
    void refresh();
    /** Product line in the Settings menu, built from the plug-in's own name, version and vendor. */
    static juce::String aboutText();

    std::function<void (bool pro)> onModeChange;
    std::function<void()> onThemeChange;

private:
    void showPresetMenu();   // 1.3.0: the preset browser (search, favourites)
    void stepPreset (int delta);
    void savePreset();
    void showSettingsMenu();
    void showSeratoGuide();    // 1.0.1
    void showHostReadout();    // 1.0.1
    void showLocksMenu();

    SirenProcessor& proc;
    ParamContext& ctx;
    const Telemetry& tm;

    juce::TextButton prevButton { "<" }, nextButton { ">" }, presetName, saveButton { "SAVE" };
    juce::TextButton slotA { "A" }, slotB { "B" }, copyButton { "COPY" };
    juce::TextButton undoButton, redoButton;   // 1.3.0
    int lastUndoGeneration = -1;
    juce::Slider morph;
    juce::TextButton rippleButton { "RIPPLE" }, locksButton { "v" };
    juce::TextButton easyButton { "EASY" }, proButton { "PRO" }, settingsButton { "SETTINGS" };
    juce::Rectangle<float> meterArea, logoArea;
    std::unique_ptr<juce::AlertWindow> saveDialog;
    juce::String lastName;
};
} // namespace siren::ui
