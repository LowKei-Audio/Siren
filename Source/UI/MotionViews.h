#pragma once
// 1.2.0 motion views:
//
//   PulseGrid     - the Pulse pattern: 6 lanes (Voices 1-4, Undertone, 1.3.0 Vocoder) x 16 steps. Click a
//                   step to open or close it; drag it up or down for its level. The step being
//                   heard lights up; lanes whose voice does not sing are dimmed.
//   PulsePatterns - the pattern menu: Off, the pattern presets, and "Custom" when the steps
//                   were edited. Choosing a pattern also switches Pulse on.
//   MultiOutToggle- Settings > Multi-Out, as a switch on the Pro MOTION page.

#include "Controls.h"
#include "DSP/Motion.h"

class SirenProcessor;

namespace siren::ui
{
class PulseGrid : public juce::Component, public juce::SettableTooltipClient
{
public:
    PulseGrid (SirenProcessor& p, ParamContext& ctx);
    void paint (juce::Graphics&) override;
    void mouseDown (const juce::MouseEvent&) override;
    void mouseDrag (const juce::MouseEvent&) override;
    void mouseUp (const juce::MouseEvent&) override;
    /** Called by the editor's timer: the step heard now, and which lanes sing. */
    void refresh (int stepNow, const std::array<bool, kPulseLanes>& singing);

private:
    juce::Rectangle<float> cell (int lane, int step) const;
    bool hit (juce::Point<float> p, int& lane, int& step) const;

    SirenProcessor& proc;
    ParamContext& ctx;
    int heard = -1, dragLane = -1, dragStep = -1;
    float dragStartLevel = 0.0f;
    bool dragMoved = false;
    std::array<bool, kPulseLanes> sings {};
    static constexpr int kLabelW = 72;
};

class PulsePatterns : public juce::ComboBox
{
public:
    PulsePatterns (SirenProcessor& p, ParamContext& ctx);
    /** Shows the pattern in use (Off, a preset, or Custom). */
    void refresh();

private:
    SirenProcessor& proc;
    ParamContext& ctx;
    bool updating = false;
};

class MultiOutToggle : public juce::ToggleButton
{
public:
    explicit MultiOutToggle (SirenProcessor& p);
    void refresh();

private:
    SirenProcessor& proc;
};
} // namespace siren::ui
