#pragma once
// Standalone only: two audition strips. VOCAL plays a sung (or rapped) file
// as Siren's input; BEAT plays an instrumental into the sidechain (and the
// output), so Beat mode can be heard without a DAW or a microphone. Drop a
// file on the window: it goes to the vocal strip, or to the beat strip when
// dropped on the right half.

#include "Controls.h"
#include "Audition/AuditionPlayer.h"

namespace siren::ui
{
class AuditionStrip : public juce::Component
{
public:
    AuditionStrip (AuditionPlayer& player, const juce::String& role, juce::Colour accent);
    void paint (juce::Graphics&) override;
    void resized() override;

    /** Called by the editor (which is the drop target for the whole window). */
    void loadFile (const juce::File& file);
    void refresh();

private:
    AuditionPlayer& player;
    juce::String role;
    juce::Colour accent;
    juce::TextButton loadButton { "LOAD" }, playButton { "PLAY" }, loopButton { "LOOP" };
    std::unique_ptr<juce::FileChooser> chooser;
    juce::String message;
    juce::Rectangle<float> info, tag;
};
} // namespace siren::ui
