#include "MotionViews.h"
#include "Theme.h"
#include "PluginProcessor.h"
#include "Params/ParameterIDs.h"

namespace siren::ui
{
namespace
{
    const char* kLaneNames[kPulseLanes] = { "VOICE 1", "VOICE 2", "VOICE 3", "VOICE 4", "UNDER", "VOCODER" };

    void setParam (ParamContext& ctx, const char* id, float plain)
    {
        if (auto* p = ctx.param (id))
        {
            p->beginChangeGesture();
            p->setValueNotifyingHost (p->convertTo0to1 (plain));
            p->endChangeGesture();
        }
    }
}

// --- PulseGrid ----------------------------------------------------------------------------------
PulseGrid::PulseGrid (SirenProcessor& p, ParamContext& c) : proc (p), ctx (c)
{
    setTitle ("Pulse steps");
    setTooltip ("Pulse: click a step to open or close it, drag it up or down for its level");
    sings.fill (true);
}

juce::Rectangle<float> PulseGrid::cell (int lane, int step) const
{
    const auto area = getLocalBounds().toFloat().withTrimmedLeft ((float) kLabelW);
    const float w = area.getWidth() / (float) kPulseSteps, h = area.getHeight() / (float) kPulseLanes;
    return { area.getX() + w * (float) step, area.getY() + h * (float) lane, w, h };
}

bool PulseGrid::hit (juce::Point<float> p, int& lane, int& step) const
{
    const auto area = getLocalBounds().toFloat().withTrimmedLeft ((float) kLabelW);
    if (! area.contains (p)) return false;
    step = juce::jlimit (0, kPulseSteps - 1, (int) ((p.x - area.getX()) / (area.getWidth() / (float) kPulseSteps)));
    lane = juce::jlimit (0, kPulseLanes - 1, (int) ((p.y - area.getY()) / (area.getHeight() / (float) kPulseLanes)));
    return true;
}

void PulseGrid::paint (juce::Graphics& g)
{
    const auto& p = pal();
    const auto pattern = proc.getPulsePattern();
    const bool on = ctx.param (pid::pulseOn) != nullptr && ctx.param (pid::pulseOn)->getValue() >= 0.5f;
    Theme::get().drawScreen (g, getLocalBounds().toFloat());
    for (int l = 0; l < kPulseLanes; ++l)
    {
        const auto lane = cell (l, 0).withX (0.0f).withWidth ((float) kLabelW - 6.0f);
        g.setColour (sings[(size_t) l] ? p.screenText : p.screenText.withAlpha (0.45f));
        g.setFont (Theme::labelFont (10.5f));
        g.drawText (kLaneNames[l], lane.withTrimmedLeft (8.0f), juce::Justification::centredLeft);
        const auto accent = l < 4 ? p.teal : p.violet;
        for (int s = 0; s < kPulseSteps; ++s)
        {
            auto r = cell (l, s).reduced (2.0f, 3.0f);
            const float lvl = pattern.step[(size_t) l][(size_t) s];
            // Beats: every fourth step slightly brighter (where 1/16 steps count a beat).
            g.setColour (p.screenGrid.brighter (s % 4 == 0 ? 0.25f : 0.0f));
            g.fillRoundedRectangle (r, 3.0f);
            if (lvl > 0.0f)
            {
                const float alpha = (on ? 0.95f : 0.4f) * (sings[(size_t) l] ? 1.0f : 0.45f);
                auto fill = r.withTrimmedTop (r.getHeight() * (1.0f - lvl));
                g.setColour (accent.withAlpha (alpha * (s == heard ? 1.0f : 0.78f)));
                g.fillRoundedRectangle (fill, 3.0f);
            }
            if (on && s == heard)
            {
                g.setColour (p.screenText.withAlpha (0.85f));
                g.drawRoundedRectangle (r, 3.0f, 1.4f);
            }
        }
    }
}

void PulseGrid::mouseDown (const juce::MouseEvent& e)
{
    int l = 0, s = 0;
    if (! hit (e.position, l, s)) return;
    dragLane = l;
    dragStep = s;
    dragMoved = false;
    dragStartLevel = proc.getPulsePattern().step[(size_t) l][(size_t) s];
    proc.beginUndoStep();   // the whole click or drag is one Undo step
}

void PulseGrid::mouseDrag (const juce::MouseEvent& e)
{
    if (dragLane < 0 || std::abs (e.getDistanceFromDragStartY()) < 3) return;
    dragMoved = true;
    const float h = cell (0, 0).getHeight();
    const float lvl = juce::jlimit (0.0f, 1.0f, (dragStartLevel > 0.0f ? dragStartLevel : 1.0f) - (float) e.getDistanceFromDragStartY() / (2.5f * h));
    proc.setPulseStep (dragLane, dragStep, std::round (lvl * 10.0f) / 10.0f);
    repaint();
}

void PulseGrid::refresh (int stepNow, const std::array<bool, kPulseLanes>& singing)
{
    if (stepNow != heard || singing != sings) { heard = stepNow; sings = singing; repaint(); }
}

void PulseGrid::mouseUp (const juce::MouseEvent&)
{
    // A click without a drag opens or closes the step.
    if (dragLane >= 0 && ! dragMoved) proc.setPulseStep (dragLane, dragStep, dragStartLevel > 0.0f ? 0.0f : 1.0f);
    if (dragLane >= 0) proc.endUndoStep();
    dragLane = dragStep = -1;
    repaint();
}

// --- PulsePatterns ------------------------------------------------------------------------------
PulsePatterns::PulsePatterns (SirenProcessor& p, ParamContext& c) : proc (p), ctx (c)
{
    addItem ("Off", 1);
    for (int i = 0; i < kNumPulsePresets; ++i) addItem (kPulsePresets[(size_t) i].name, 10 + i);
    addItem ("Custom", 99);
    setItemEnabled (99, false);
    setTooltip ("Pulse pattern: chops the harmonies in time (choosing one switches Pulse on)");
    setTitle ("Pulse pattern");
    onChange = [this]
    {
        if (updating) return;
        const int id = getSelectedId();
        proc.beginUndoStep();   // the pattern and Pulse on/off are one Undo step
        if (id == 1) setParam (ctx, pid::pulseOn, 0.0f);
        else if (id >= 10 && id < 10 + kNumPulsePresets)
        {
            proc.setPulsePattern (pulsePreset (id - 10));
            setParam (ctx, pid::pulseOn, 1.0f);
        }
        proc.endUndoStep();
    };
    refresh();
}

void PulsePatterns::refresh()
{
    int id = 99;
    if (auto* on = ctx.param (pid::pulseOn); on != nullptr && on->getValue() < 0.5f) id = 1;
    else
    {
        const auto now = proc.getPulsePattern();
        for (int i = 0; i < kNumPulsePresets; ++i)
            if (pulsePreset (i) == now) { id = 10 + i; break; }
    }
    if (getSelectedId() != id)
    {
        const juce::ScopedValueSetter<bool> s (updating, true);
        setSelectedId (id, juce::dontSendNotification);
    }
}

// --- MultiOutToggle -----------------------------------------------------------------------------
MultiOutToggle::MultiOutToggle (SirenProcessor& p) : juce::ToggleButton ("MULTI-OUT"), proc (p)
{
    setTooltip ("Multi-Out: the outputs your DAW turns on (Voice 1-4, Undertone, Double, Siren) take "
                "their layer out of the main mix. Off: every output is silent and the main mix is complete.");
    onClick = [this] { proc.setMultiOut (getToggleState()); };
    refresh();
}

void MultiOutToggle::refresh() { setToggleState (proc.isMultiOut(), juce::dontSendNotification); }
} // namespace siren::ui
