#include "ModuleViews.h"
#include "Params/ParameterIDs.h"

namespace siren::ui
{
namespace
{
    const juce::Colour kScreenText { 0xffd9f3f0 }, kScreenDim { 0xffa9c4c8 }, kGrid { 0xff15282f };
    const juce::Colour kFoam { 0xff7ff0d6 }, kSpray { 0xff8fd0ff }, kLantern { 0xffffb45c };
}

// --- ChoiceGrid -------------------------------------------------------------------------------
ChoiceGrid::ChoiceGrid (ParamContext& c, const juce::String& id, juce::StringArray b) : ctx (c), paramId (id), blurbs (std::move (b))
{
    auto* choice = dynamic_cast<juce::AudioParameterChoice*> (ctx.param (paramId));
    jassert (choice != nullptr);
    const int n = choice != nullptr ? choice->choices.size() : 0;
    for (int i = 0; i < n; ++i)
    {
        auto btn = std::make_unique<juce::TextButton> (choice->choices[i].toUpperCase());
        btn->setClickingTogglesState (false);
        if (i < blurbs.size()) btn->setTooltip (blurbs[i]);
        btn->onClick = [this, i]
        {
            if (auto* p = ctx.param (paramId))
            {
                p->beginChangeGesture();
                p->setValueNotifyingHost (p->convertTo0to1 ((float) i));
                p->endChangeGesture();
            }
        };
        addAndMakeVisible (*btn);
        buttons.push_back (std::move (btn));
    }
    if (auto* p = ctx.param (paramId))
        attachment = std::make_unique<juce::ParameterAttachment> (*p, [this] (float) { update(); });
    setAccent (accent);
    update();
}

ChoiceGrid::~ChoiceGrid() = default;

void ChoiceGrid::setAccent (juce::Colour c)
{
    accent = c;
    for (auto& b : buttons) b->setColour (juce::TextButton::buttonOnColourId, accent);
    repaint();
}

void ChoiceGrid::update()
{
    auto* p = ctx.param (paramId);
    current = juce::roundToInt (p->convertFrom0to1 (p->getValue()));
    for (int i = 0; i < (int) buttons.size(); ++i) buttons[(size_t) i]->setToggleState (i == current, juce::dontSendNotification);
    repaint();
}

void ChoiceGrid::resized()
{
    auto r = getLocalBounds();
    if (showBlurb) r.removeFromBottom (32);
    const int n = (int) buttons.size();
    const int rows = (n + columns - 1) / columns;
    const float h = (float) r.getHeight() / (float) std::max (1, rows);
    for (int i = 0; i < n; ++i)
    {
        const int row = i / columns;
        // The last row centres its buttons when it is not full.
        const int inRow = std::min (columns, n - row * columns);
        const float w = (float) r.getWidth() / (float) columns;
        const float offset = (float) (columns - inRow) * w * 0.5f;
        buttons[(size_t) i]->setBounds (juce::Rectangle<float> ((float) r.getX() + offset + (float) (i % columns) * w, (float) r.getY() + (float) row * h, w, h)
                                            .reduced (2.0f).toNearestInt());
    }
}

void ChoiceGrid::paint (juce::Graphics& g)
{
    if (! showBlurb || ! juce::isPositiveAndBelow (current, blurbs.size())) return;
    auto r = getLocalBounds().removeFromBottom (30).reduced (4, 0);
    g.setColour (pal().textDim);
    g.setFont (Theme::labelFont (11.0f));
    g.drawFittedText (blurbs[current], r, juce::Justification::centred, 2);
}

// --- RhythmGrid -------------------------------------------------------------------------------
RhythmGrid::RhythmGrid (ParamContext& c, const Telemetry& t) : ctx (c), tm (t)
{
    for (int k = 0; k < kMaxSteps; ++k)
        if (auto* p = ctx.param (pid::step (k)))
            attachments.push_back (std::make_unique<juce::ParameterAttachment> (*p, [this] (float) { repaint(); }));
    if (auto* p = ctx.param (pid::length))
        attachments.push_back (std::make_unique<juce::ParameterAttachment> (*p, [this] (float) { repaint(); }));
    setTitle ("Rhythm steps");
    setDescription ("Sixteen echo steps. Click a step to cycle Off, Soft and On.");
    setTooltip ("Click: Off > Soft > On  |  Right-click: MIDI learn  |  Steps play in Rhythm mode");
}

RhythmGrid::~RhythmGrid() = default;

juce::Rectangle<float> RhythmGrid::cell (int k) const
{
    const int perRow = kMaxSteps / rows;
    const auto r = getLocalBounds().toFloat();
    const float w = r.getWidth() / (float) perRow, h = r.getHeight() / (float) rows;
    return juce::Rectangle<float> (r.getX() + (float) (k % perRow) * w, r.getY() + (float) (k / perRow) * h, w, h).reduced (2.5f);
}

int RhythmGrid::stepAt (juce::Point<float> p) const
{
    for (int k = 0; k < kMaxSteps; ++k) if (cell (k).expanded (2.5f).contains (p)) return k;
    return -1;
}

void RhythmGrid::mouseDown (const juce::MouseEvent& e)
{
    const int k = stepAt (e.position);
    if (k < 0) return;
    if (e.mods.isPopupMenu()) { paramMenu (ctx, pid::step (k), this); return; }
    auto* p = ctx.param (pid::step (k));
    const int now = juce::roundToInt (p->convertFrom0to1 (p->getValue()));
    p->beginChangeGesture();
    p->setValueNotifyingHost (p->convertTo0to1 ((float) ((now + 1) % 3)));
    p->endChangeGesture();
}

void RhythmGrid::paint (juce::Graphics& g)
{
    const auto& p = pal();
    auto* lenP = ctx.param (pid::length);
    const int len = juce::roundToInt (lenP->convertFrom0to1 (lenP->getValue()));
    const int playing = tm.step >= 0.0f && tm.echo > 1.0e-3f ? (int) tm.step : -1;
    const int learning = ctx.midi.learningParam();
    for (int k = 0; k < kMaxSteps; ++k)
    {
        auto* sp = ctx.param (pid::step (k));
        const int state = juce::roundToInt (sp->convertFrom0to1 (sp->getValue()));
        const auto c = cell (k);
        const bool active = k < len;
        g.setColour (p.screen);
        g.fillRoundedRectangle (c, 4.0f);
        if (state > 0)
        {
            const float a = (state == 2 ? 0.95f : 0.45f) * (active ? 1.0f : 0.25f);
            g.setColour (p.teal.withAlpha (a));
            g.fillRoundedRectangle (state == 2 ? c.reduced (2.0f) : c.reduced (2.0f).withTrimmedTop (c.getHeight() * 0.45f), 3.0f);
        }
        g.setColour (k == playing && active ? kLantern : (active ? p.panelEdge : p.panelEdge.withAlpha (0.4f)));
        g.drawRoundedRectangle (c, 4.0f, k == playing && active ? 2.0f : 1.0f);
        if (learning >= 0 && learning == ctx.indexOf (pid::step (k)))
        {
            g.setColour (p.gold);
            g.drawRoundedRectangle (c.reduced (1.0f), 4.0f, 2.0f);
        }
        g.setColour (state == 2 && active ? juce::Colour (0xff061014) : kScreenDim.withAlpha (active ? 1.0f : 0.5f));
        g.setFont (Theme::labelFont (9.5f));
        g.drawText (juce::String (k + 1), c.reduced (2.0f, 1.0f), juce::Justification::topLeft);
    }
}

// --- LevelScope --------------------------------------------------------------------------------
void LevelScope::paint (juce::Graphics& g)
{
    Theme::get().drawScreen (g, getLocalBounds().toFloat());
    auto pr = getLocalBounds().toFloat().reduced (6.0f, 6.0f);
    auto yFor = [&] (float db) { return pr.getBottom() - pr.getHeight() * juce::jlimit (0.0f, 1.0f, (db + 66.0f) / 66.0f); };
    g.setColour (kGrid);
    for (float db : { -12.0f, -24.0f, -36.0f, -48.0f }) g.drawHorizontalLine ((int) yFor (db), pr.getX(), pr.getRight());

    auto trace = [&] (const std::array<float, Telemetry::kHistory>& h, juce::Colour c, bool fill)
    {
        juce::Path path;
        for (int i = 0; i < Telemetry::kHistory; ++i)
        {
            const float x = pr.getX() + pr.getWidth() * (float) i / (float) (Telemetry::kHistory - 1);
            if (i == 0) path.startNewSubPath (x, yFor (h[(size_t) i])); else path.lineTo (x, yFor (h[(size_t) i]));
        }
        if (fill)
        {
            juce::Path f (path);
            f.lineTo (pr.getRight(), pr.getBottom());
            f.lineTo (pr.getX(), pr.getBottom());
            f.closeSubPath();
            g.setColour (c.withAlpha (0.18f));
            g.fillPath (f);
        }
        g.setColour (c);
        g.strokePath (path, juce::PathStrokeType (1.4f));
    };
    trace (tm.inHistory, kLantern.withAlpha (0.8f), false);
    trace (tm.history, kFoam, true);
    g.setColour (kScreenDim);
    g.setFont (Theme::labelFont (9.5f));
    auto top = pr.reduced (4.0f, 1.0f).removeFromTop (12.0f);
    g.drawText ("INPUT", top, juce::Justification::topLeft);
    g.setColour (kFoam);
    g.drawText ("ECHO + WASH  (LAST 4 S)", top, juce::Justification::topRight);
}

// --- DynamicsMeter ------------------------------------------------------------------------------
void DynamicsMeter::paint (juce::Graphics& g)
{
    Theme::get().drawScreen (g, getLocalBounds().toFloat());
    auto r = getLocalBounds().toFloat().reduced (8.0f, 6.0f);
    g.setFont (Theme::labelFont (9.5f));
    const float rowH = r.getHeight() / 4.0f;   // four equal rows
    auto row = [&] (const juce::String& name, float amount, juce::Colour c, const juce::String& value)
    {
        auto line = r.removeFromTop (rowH).reduced (0.0f, 3.0f);
        g.setColour (kScreenText);
        g.drawText (name, line.removeFromLeft (72.0f), juce::Justification::centredLeft);
        auto val = line.removeFromRight (52.0f);
        g.setColour (kGrid);
        g.fillRect (line);
        g.setColour (c);
        g.fillRect (line.withWidth (line.getWidth() * juce::jlimit (0.0f, 1.0f, amount)));
        g.setColour (kScreenDim);
        g.drawText (value, val, juce::Justification::centredRight);
    };
    auto dbText = [] (float db) { return db > -0.05f ? juce::String ("0 dB") : juce::String (db, 1) + " dB"; };
    // Whole decibels (juce::String (x, 0) means "default precision", not zero decimals).
    row ("ECHO DUCK", -tm.duckEchoDb / 24.0f, kFoam, dbText (tm.duckEchoDb));
    row ("WASH DUCK", -tm.duckWashDb / 24.0f, kSpray, dbText (tm.duckWashDb));
    const float ut = 20.0f * std::log10 (std::max (1.0e-5f, tm.undertow));
    row ("UNDERTOW", (ut + 60.0f) / 60.0f, kSpray, tm.undertow > 1.0e-5f ? juce::String (juce::roundToInt (ut)) + " dB" : juce::String ("off"));
    row ("HEAT SHIELD", -tm.shieldDb / 12.0f, kLantern, dbText (tm.shieldDb));
}

// --- Pads ----------------------------------------------------------------------------------------
juce::String PerformancePad::nameOf (int pad)
{
    static const juce::StringArray names { "FREEZE", "THROW", "DUB", "TAPE STOP" };
    return names[juce::jlimit (0, 3, pad)];
}

juce::String PerformancePad::hintOf (int pad)
{
    static const juce::StringArray hints { "Hold echo and wash", "Send burst", "Feedback takes off", "Slow the tape" };
    return hints[juce::jlimit (0, 3, pad)];
}

juce::Colour PerformancePad::colourOf (int pad)
{
    switch (pad)
    {
        case PadFreeze: return juce::Colour (0xffd8f4ff);
        case PadThrow:  return kLantern;
        case PadDub:    return kFoam;
        default:        return kSpray;
    }
}

PerformancePad::PerformancePad (ParamContext& c, const Telemetry& t, int padIndex) : ctx (c), tm (t), index (padIndex)
{
    if (auto* p = ctx.param (pid::pad (index)))
        attachment = std::make_unique<juce::ParameterAttachment> (*p, [this] (float) { repaint(); });
    setTitle (nameOf (index) + " pad");
    setDescription ("Hold to engage. " + hintOf (index) + ". MIDI note " + juce::String (36 + index) + ".");
    setTooltip ("Hold: " + hintOf (index) + "  |  MIDI note " + juce::String (36 + index) + "  |  Right-click: MIDI learn");
}

PerformancePad::~PerformancePad() = default;

void PerformancePad::paint (juce::Graphics& g)
{
    const auto& p = pal();
    const auto r = getLocalBounds().toFloat().reduced (3.0f);
    const auto col = colourOf (index);
    const float level = juce::jmax (tm.pads[(size_t) index], held ? 1.0f : 0.0f);

    g.setColour (p.screen);
    g.fillRoundedRectangle (r, 8.0f);
    if (level > 0.01f)
    {
        g.setGradientFill (juce::ColourGradient (col.withAlpha (0.85f * level), r.getCentreX(), r.getCentreY(),
                                                 col.withAlpha (0.15f * level), r.getX(), r.getY(), true));
        g.fillRoundedRectangle (r, 8.0f);
    }
    g.setColour (level > 0.01f ? col : (hovered ? col.withAlpha (0.8f) : p.panelEdge));
    g.drawRoundedRectangle (r, 8.0f, level > 0.01f ? 2.0f : 1.2f);

    const int learning = ctx.midi.learningParam();
    if (learning >= 0 && learning == ctx.indexOf (pid::pad (index)))
    {
        g.setColour (p.gold);
        g.drawRoundedRectangle (r.reduced (3.0f), 6.0f, 2.0f);
    }

    // Labels sit on the dark pad: light text when idle, dark text on a bright lit pad.
    const bool lit = level > 0.55f;
    const auto text = lit ? juce::Colour (0xff061014) : juce::Colour (0xffeefcfb);
    auto t = r.reduced (6.0f, 4.0f);
    g.setColour (text);
    g.setFont (Theme::titleFont (juce::jmin (15.0f, r.getHeight() * 0.26f)));
    g.drawFittedText (nameOf (index), t.removeFromTop (t.getHeight() * 0.55f).toNearestInt(), juce::Justification::centredBottom, 1);
    g.setColour (text.withAlpha (0.85f));
    g.setFont (Theme::labelFont (juce::jmin (10.5f, r.getHeight() * 0.18f)));
    g.drawFittedText (hintOf (index), t.toNearestInt(), juce::Justification::centredTop, 1);
}

void PerformancePad::mouseDown (const juce::MouseEvent& e)
{
    if (e.mods.isPopupMenu()) { paramMenu (ctx, pid::pad (index), this); return; }
    held = true;
    if (attachment != nullptr) { attachment->beginGesture(); attachment->setValueAsPartOfGesture (1.0f); }
    repaint();
}

void PerformancePad::mouseUp (const juce::MouseEvent& e)
{
    if (e.mods.isPopupMenu() || ! held) return;
    held = false;
    if (attachment != nullptr) { attachment->setValueAsPartOfGesture (0.0f); attachment->endGesture(); }
    repaint();
}

PadRow::PadRow (ParamContext& ctx, const Telemetry& tm)
{
    for (int i = 0; i < kNumPads; ++i)
    {
        pads[(size_t) i] = std::make_unique<PerformancePad> (ctx, tm, i);
        addAndMakeVisible (*pads[(size_t) i]);
    }
}

void PadRow::resized()
{
    const int rows = (kNumPads + columns - 1) / columns;
    const float w = (float) getWidth() / (float) columns, h = (float) getHeight() / (float) rows;
    for (int i = 0; i < kNumPads; ++i)
        pads[(size_t) i]->setBounds (juce::Rectangle<float> ((float) (i % columns) * w, (float) (i / columns) * h, w, h).toNearestInt());
}
} // namespace siren::ui
