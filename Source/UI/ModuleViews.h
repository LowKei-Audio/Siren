#pragma once
// Smaller live views and controls around the Seawall:
//
//   ChoiceGrid    - a choice parameter as a grid of buttons (echo mode, character, wash
//                   style), with an optional one-line description of the current choice.
//   RhythmGrid    - the 16 Rhythm steps: click to cycle Off, Soft, On; steps past Length
//                   are dimmed; the playhead follows the repeats after each hit.
//   LevelScope    - the last four seconds of input and wet level, scrolling.
//   DynamicsMeter - echo ducking, wash ducking, the Undertow return and the Heat Shield.
//   PadRow        - Freeze, Throw, Dub and Tape Stop: hold-to-play performance pads.

#include "Controls.h"
#include "Telemetry.h"

namespace siren::ui
{
class ChoiceGrid : public juce::Component
{
public:
    /** `blurbs` (optional): one line per choice, shown under the buttons. */
    ChoiceGrid (ParamContext& ctx, const juce::String& paramId, juce::StringArray blurbs = {});
    ~ChoiceGrid() override;
    void resized() override;
    void paint (juce::Graphics&) override;
    void setColumns (int c) { columns = juce::jlimit (1, 8, c); resized(); }
    void setShowBlurb (bool b) { showBlurb = b && ! blurbs.isEmpty(); resized(); }
    void setAccent (juce::Colour c);

private:
    void update();
    ParamContext& ctx;
    juce::String paramId;
    juce::StringArray blurbs;
    std::vector<std::unique_ptr<juce::TextButton>> buttons;
    std::unique_ptr<juce::ParameterAttachment> attachment;
    juce::Colour accent { 0xff3fd8d0 };
    int columns = 4, current = 0;
    bool showBlurb = false;
};

class RhythmGrid : public juce::Component, public juce::SettableTooltipClient
{
public:
    RhythmGrid (ParamContext& ctx, const Telemetry& tm);
    ~RhythmGrid() override;
    void paint (juce::Graphics&) override;
    void mouseDown (const juce::MouseEvent&) override;
    void setRows (int r) { rows = juce::jlimit (1, 2, r); repaint(); }

private:
    int stepAt (juce::Point<float> p) const;
    juce::Rectangle<float> cell (int k) const;
    ParamContext& ctx;
    const Telemetry& tm;
    std::vector<std::unique_ptr<juce::ParameterAttachment>> attachments;
    int rows = 2;
};

class LevelScope : public juce::Component
{
public:
    explicit LevelScope (const Telemetry& t) : tm (t) {}
    void paint (juce::Graphics&) override;
private:
    const Telemetry& tm;
};

class DynamicsMeter : public juce::Component
{
public:
    explicit DynamicsMeter (const Telemetry& t) : tm (t) {}
    void paint (juce::Graphics&) override;
private:
    const Telemetry& tm;
};

class PerformancePad : public juce::Component, public juce::SettableTooltipClient
{
public:
    PerformancePad (ParamContext& ctx, const Telemetry& tm, int padIndex);
    ~PerformancePad() override;
    void paint (juce::Graphics&) override;
    void mouseDown (const juce::MouseEvent&) override;
    void mouseUp (const juce::MouseEvent&) override;
    void mouseEnter (const juce::MouseEvent&) override { hovered = true; repaint(); }
    void mouseExit (const juce::MouseEvent&) override  { hovered = false; repaint(); }

    static juce::String nameOf (int pad);
    static juce::String hintOf (int pad);
    static juce::Colour colourOf (int pad);

private:
    ParamContext& ctx;
    const Telemetry& tm;
    int index;
    std::unique_ptr<juce::ParameterAttachment> attachment;
    bool held = false, hovered = false;
};

class PadRow : public juce::Component
{
public:
    PadRow (ParamContext& ctx, const Telemetry& tm);
    void resized() override;
    void setColumns (int c) { columns = juce::jlimit (1, 4, c); resized(); }
    PerformancePad& pad (int i) { return *pads[(size_t) i]; }
private:
    std::array<std::unique_ptr<PerformancePad>, kNumPads> pads;
    int columns = 4;
};
} // namespace siren::ui
