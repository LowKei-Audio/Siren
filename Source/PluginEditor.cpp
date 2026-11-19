#include "PluginEditor.h"
#include "DSP/Styles.h"
#include "Params/ParameterIDs.h"

using namespace siren::ui;
namespace P = siren::pid;

namespace
{
    constexpr int kHeaderH = 64;
    constexpr int kFooterY = 776;

    juce::StringArray modeBlurbs()
    {
        return { "One echo per side: the classic delay.",
                 "Two echoes: the right one runs at Time x (1 + Spread).",
                 "Repeats bounce left, right, left. Swing delays every second bounce.",
                 "Three tape heads at T, 2T and 3T, in seven combinations, like a Space Echo.",
                 "Up to 16 steps of one division each: Off, Soft or On. The pattern repeats." };
    }

    juce::StringArray characterBlurbs()
    {
        return { "Clean digital repeats: exact and bright.",
                 "Tape: wow and flutter, warm saturation, head bump, wear with Age.",
                 "Bucket-brigade: darker the longer the time, soft asymmetric drive.",
                 "Lo-Fi: bit and rate reduction, band-limited. Drive crushes, Age slows the rate.",
                 "Cosmos: diffused, swaying repeats that melt into the wash." };
    }

    juce::StringArray styleBlurbs()
    {
        juce::StringArray b;
        for (int i = 0; i < siren::kNumStyles; ++i) b.add (siren::styleDef ((siren::Style) i).blurb);
        return b;
    }
}

void SirenEditor::Canvas::paint (juce::Graphics& g)
{
    g.fillAll (pal().background);
    for (const auto& p : panels) Theme::get().drawPanel (g, p.r, p.title, p.accent);
    if (paintExtras) paintExtras (g);
}

SirenEditor::MixLockToggle::MixLockToggle (SirenProcessor& p) : juce::ToggleButton ("MIX LOCK"), proc (p)
{
    setToggleState (proc.isMixLocked(), juce::dontSendNotification);
    setTooltip ("Mix Lock: presets, A/B and Ripple keep your Mix (100% on a send, your blend on an insert)");
}

void SirenEditor::MixLockToggle::clicked()
{
    proc.setMixLocked (getToggleState());
}

SirenEditor::SirenEditor (SirenProcessor& p)
    : AudioProcessorEditor (p), proc (p),
      ctx { p.getState(), p.getMidiLearn() },
      header (p, ctx, telemetry),
      seawall (ctx, telemetry),
      modes (ctx, P::mode, modeBlurbs()),
      characters (ctx, P::character, characterBlurbs()),
      styles (ctx, P::style, styleBlurbs()),
      rhythm (ctx, telemetry),
      scope (telemetry),
      dynMeter (telemetry),
      pads (ctx, telemetry),
      mixLock (p)
{
    setLookAndFeel (&lnf);
    startTime = juce::Time::getMillisecondCounterHiRes() * 0.001;

    addAndMakeVisible (canvas);
    for (juce::Component* c : std::initializer_list<juce::Component*> { &header, &seawall, &modes, &characters, &styles, &rhythm,
                                                                         &scope, &dynMeter, &pads, &mixLock })
        canvas.addChildComponent (c);

    // --- Knobs (created once, placed by the active layout) ---
    knob (P::time, "Time", Knob::Size::Large);
    knob (P::feedback, "Feedback", Knob::Size::Large);
    knob (P::echoLevel, "Echo");       knob (P::spread, "Spread");       knob (P::swing, "Swing");
    knob (P::feel, "Feel");            knob (P::echoLowCut, "Low Cut");  knob (P::echoHighCut, "High Cut");
    knob (P::drive, "Drive");          knob (P::wow, "Wow");             knob (P::age, "Age");
    knob (P::diffuse, "Diffuse");      knob (P::echoWidth, "Width");     knob (P::length, "Length");
    knob (P::size, "Size", Knob::Size::Large);
    knob (P::decay, "Decay", Knob::Size::Large);
    knob (P::predelay, "Pre-delay");   knob (P::lowMult, "Low Decay");   knob (P::highMult, "High Decay");
    knob (P::diffusion, "Diffusion");  knob (P::modDepth, "Mod Depth");  knob (P::modRate, "Mod Rate");
    knob (P::shimAmount, "Shimmer");   knob (P::washLowCut, "Low Cut");  knob (P::washHighCut, "High Cut");
    knob (P::washLevel, "Wash");
    knob (P::echoToWash, "Echo > Wash"); knob (P::dryToWash, "Dry > Wash"); knob (P::undertow, "Undertow");
    knob (P::echoDuck, "Echo Duck");   knob (P::washDuck, "Wash Duck");  knob (P::duckRelease, "Release");

    // --- Toggles and selectors ---
    auto add = [this] (auto* c) { others.emplace_back (c); canvas.addChildComponent (c); return c; };
    const auto& pl = pal();
    div        = add (new Selector (ctx, P::div));
    heads      = add (new Selector (ctx, P::heads));
    pitch      = add (new Selector (ctx, P::pitch));
    preDiv     = add (new Selector (ctx, P::preDiv));
    shimPitch  = add (new Selector (ctx, P::shimPitch));
    duckKey    = add (new Selector (ctx, P::duckSource));
    quality    = add (new Selector (ctx, P::quality));
    echoOn     = add (new LedToggle (ctx, P::echoOn, "ON", pl.teal));
    washOn     = add (new LedToggle (ctx, P::washOn, "ON", pl.cyan));
    sync       = add (new LedToggle (ctx, P::sync, "SYNC", pl.teal));
    preSync    = add (new LedToggle (ctx, P::preSync, "SYNC", pl.cyan));
    reverse    = add (new LedToggle (ctx, P::reverse, "REVERSE", pl.teal));
    heatShield = add (new LedToggle (ctx, P::heatShield, "HEAT SHIELD", pl.fire));
    echoFreeze = add (new SwitchButton (ctx, P::echoFreeze, "FREEZE ECHO", juce::Colour (0xffd8f4ff), false));
    washFreeze = add (new SwitchButton (ctx, P::washFreeze, "FREEZE WASH", juce::Colour (0xffd8f4ff), false));
    heads->setTooltip ("Space heads: 1 = T, 2 = 2T, 3 = 3T");
    pitch->setTooltip ("Pitch inside the loop: every repeat shifts again");
    footer[0] = add (new MiniSlider (ctx, P::inputGain, "Input", pl.fire));
    footer[1] = add (new MiniSlider (ctx, P::outputGain, "Output", pl.fire));
    footer[2] = add (new MiniSlider (ctx, P::mix, "Mix", pl.teal));
    footer[3] = add (new MiniSlider (ctx, P::width, "Width", pl.cyan));

    if (proc.isStandalone())
    {
        audition = std::make_unique<AuditionStrip> (proc.getAudition());
        canvas.addChildComponent (*audition);
    }

    header.onModeChange = [this] (bool pro) { setProMode (pro); };
    header.onThemeChange = [this] { mixLock.setToggleState (proc.isMixLocked(), juce::dontSendNotification); applyTheme(); };

    canvas.paintExtras = [this] (juce::Graphics& g)
    {
        const auto& colours = pal();
        g.setColour (colours.textDim);
        g.setFont (Theme::labelFont (10.5f));
        if (audition == nullptr)
            g.drawFittedText ("Right-click: MIDI learn  |  Double-click: reset\nMIDI notes 36-39 play the pads",
                              juce::Rectangle<int> (kCanvasW - 300, kFooterY + 4, 290, 34), juce::Justification::centredRight, 2);
    };

    juce::Desktop::getInstance().addDarkModeSettingListener (this);
    proMode = proc.isProMode();
    applyTheme();

    setResizable (true, true);
    setResizeLimits (kCanvasW / 2, kCanvasH / 2, kCanvasW * 2, kCanvasH * 2);
    getConstrainer()->setFixedAspectRatio ((double) kCanvasW / (double) kCanvasH);
    setSize (1120, (int) std::round (1120.0 * kCanvasH / kCanvasW));
    startTimerHz (60);
}

SirenEditor::~SirenEditor()
{
    stopTimer();
    juce::Desktop::getInstance().removeDarkModeSettingListener (this);
    setLookAndFeel (nullptr);
}

Knob& SirenEditor::knob (const juce::String& id, const juce::String& label, Knob::Size size)
{
    auto k = std::make_unique<Knob> (ctx, id, label, accentFor (id), size);
    canvas.addChildComponent (*k);
    auto& ref = *k;
    knobs[id] = std::move (k);
    return ref;
}

void SirenEditor::place (juce::Component& c, juce::Rectangle<int> r)
{
    c.setBounds (r);
    c.setVisible (true);
}

void SirenEditor::placeKnobRow (std::initializer_list<const char*> ids, juce::Rectangle<int> row)
{
    const int w = row.getWidth() / (int) ids.size();
    for (auto* id : ids)
    {
        auto it = knobs.find (id);
        jassert (it != knobs.end());
        if (it != knobs.end()) place (*it->second, row.removeFromLeft (w).reduced (2, 0));
    }
}

juce::Rectangle<int> SirenEditor::panel (int x, int y, int w, int h, const juce::String& title, juce::Colour accent)
{
    canvas.panels.push_back ({ juce::Rectangle<float> ((float) x, (float) y, (float) w, (float) h), title, accent });
    return { x, y, w, h };
}

juce::Colour SirenEditor::accentFor (const juce::String& id) const
{
    const auto& p = pal();
    if (id.startsWith ("route_")) return p.fire;
    if (id.endsWith ("_duck") || id == P::duckRelease) return p.gold;
    if (id.startsWith ("echo_") || id.startsWith ("rhythm_")) return p.teal;
    if (id.startsWith ("wash_")) return p.cyan;
    return p.textDim;
}

void SirenEditor::setProMode (bool pro)
{
    proMode = pro;
    proc.setProMode (pro);
    layout();
    header.refresh();
}

void SirenEditor::setDarkTheme (bool dark)
{
    themeOverridden = true;
    Theme::get().setDark (dark);
    applyTheme();
}

void SirenEditor::darkModeSettingChanged()
{
    if (themeOverridden) return;
    Theme::get().setDark (juce::Desktop::getInstance().isDarkModeActive());
    applyTheme();
}

void SirenEditor::applyTheme()
{
    lnf.refreshColours();
    const auto& p = pal();
    for (auto& [id, k] : knobs) k->setAccent (accentFor (id));
    for (auto* t : { echoOn, sync, reverse }) t->setAccent (p.teal);
    for (auto* t : { washOn, preSync }) t->setAccent (p.cyan);
    heatShield->setAccent (p.fire);
    mixLock.setColour (juce::ToggleButton::tickColourId, p.teal);
    modes.setAccent (p.teal);
    characters.setAccent (p.teal);
    styles.setAccent (p.cyan);
    sendLookAndFeelChange();
    layout();
    repaint();
    canvas.repaint();
}

void SirenEditor::resized()
{
    scale = juce::jmin ((float) getWidth() / (float) kCanvasW, (float) getHeight() / (float) kCanvasH);
    canvas.setBounds (0, 0, kCanvasW, kCanvasH);
    canvas.setTransform (juce::AffineTransform::scale (scale));
}

void SirenEditor::paint (juce::Graphics& g)
{
    g.fillAll (pal().background);
}

void SirenEditor::layout()
{
    for (auto* c : canvas.getChildren()) c->setVisible (false);
    canvas.panels.clear();
    place (header, { 0, 0, kCanvasW, kHeaderH });

    if (proMode) layoutPro(); else layoutEasy();

    // Footer: global strip (+ the audition player in the standalone app).
    auto f = juce::Rectangle<int> (12, kFooterY + 8, 950, 26);
    for (auto* s : footer) place (*s, f.removeFromLeft (230).withTrimmedRight (16));
    if (audition != nullptr) place (*audition, { 966, kFooterY + 8, 302, 26 });

    updateContextVisibility();
    canvas.repaint();
}

void SirenEditor::layoutEasy()
{
    const auto& p = pal();

    // --- Left: the echo ---
    auto ec = panel (10, 72, 300, 698, "Echo", p.teal);
    place (*echoOn, { ec.getRight() - 64, ec.getY() + 5, 54, 20 });
    modes.setColumns (3);
    modes.setShowBlurb (false);
    place (modes, { ec.getX() + 8, ec.getY() + 30, 284, 62 });
    characters.setColumns (3);
    characters.setShowBlurb (true);
    place (characters, { ec.getX() + 8, ec.getY() + 98, 284, 94 });
    placeKnobRow ({ P::time, P::feedback }, { ec.getX() + 8, ec.getY() + 200, 284, 140 });
    place (*div, knobs[P::time]->getBounds().withSizeKeepingCentre (110, 26));
    place (*sync, { ec.getX() + 46, ec.getY() + 344, 64, 20 });
    placeKnobRow ({ P::echoHighCut, P::wow, P::echoLevel }, { ec.getX() + 8, ec.getY() + 374, 284, 96 });
    placeKnobRow ({ P::drive, P::age, P::swing }, { ec.getX() + 8, ec.getY() + 478, 284, 96 });
    place (*echoFreeze, { ec.getX() + 16, ec.getY() + 592, 124, 44 });
    place (*reverse, { ec.getX() + 156, ec.getY() + 586, 128, 22 });
    place (*pitch, { ec.getX() + 156, ec.getY() + 614, 128, 26 });
    place (*heads, { ec.getX() + 156, ec.getY() + 648, 128, 26 });

    // --- Centre: the seawall, the routing, the pads ---
    auto sw = panel (318, 72, 644, 474, "Seawall", p.teal);
    seawall.setCompact (false);
    place (seawall, { sw.getX() + 10, sw.getY() + 30, 624, 436 });

    auto rt = panel (318, 554, 644, 110, "Routing", p.fire);
    placeKnobRow ({ P::echoToWash, P::dryToWash, P::undertow }, { rt.getX() + 40, rt.getY() + 24, 564, 82 });

    auto pp = panel (318, 672, 644, 98, "Pads", p.magenta);
    pads.setColumns (4);
    place (pads, { pp.getX() + 8, pp.getY() + 26, 628, 68 });

    // --- Right: the wash and the mix tools ---
    auto wa = panel (970, 72, 300, 536, "Wash", p.cyan);
    place (*washOn, { wa.getRight() - 64, wa.getY() + 5, 54, 20 });
    styles.setColumns (2);
    styles.setShowBlurb (true);
    place (styles, { wa.getX() + 8, wa.getY() + 30, 284, 156 });
    placeKnobRow ({ P::size, P::decay }, { wa.getX() + 8, wa.getY() + 192, 284, 136 });
    placeKnobRow ({ P::predelay, P::shimAmount, P::washLevel }, { wa.getX() + 8, wa.getY() + 334, 284, 96 });
    place (*preDiv, knobs[P::predelay]->getBounds().withSizeKeepingCentre (84, 24));
    place (*preSync, { wa.getX() + 20, wa.getY() + 434, 64, 20 });
    place (*washFreeze, { wa.getX() + 16, wa.getY() + 470, 124, 44 });
    place (*shimPitch, { wa.getX() + 156, wa.getY() + 478, 128, 26 });

    auto mt = panel (970, 616, 300, 154, "Mix Tools", p.gold);
    placeKnobRow ({ P::echoDuck, P::washDuck }, { mt.getX() + 8, mt.getY() + 26, 190, 92 });
    place (mixLock, { mt.getX() + 200, mt.getY() + 56, 92, 24 });
    place (*duckKey, { mt.getX() + 16, mt.getY() + 120, 180, 26 });
}

void SirenEditor::layoutPro()
{
    const auto& p = pal();

    // --- Column A: Echo, Heads & FX, Tape & Tone ---
    auto ec = panel (8, 72, 312, 360, "Echo", p.teal);
    place (*echoOn, { ec.getRight() - 64, ec.getY() + 5, 54, 20 });
    modes.setColumns (3);
    modes.setShowBlurb (false);
    place (modes, { ec.getX() + 8, ec.getY() + 30, 296, 56 });
    characters.setColumns (3);
    characters.setShowBlurb (false);
    place (characters, { ec.getX() + 8, ec.getY() + 90, 296, 56 });
    placeKnobRow ({ P::time, P::feedback, P::echoLevel }, { ec.getX() + 6, ec.getY() + 152, 300, 92 });
    place (*div, knobs[P::time]->getBounds().withSizeKeepingCentre (92, 24));
    place (*sync, { ec.getX() + 20, ec.getY() + 246, 64, 20 });
    placeKnobRow ({ P::spread, P::swing, P::feel }, { ec.getX() + 6, ec.getY() + 268, 300, 86 });

    auto hf = panel (8, 440, 312, 128, "Heads & FX", p.teal);
    place (*heads, { hf.getX() + 14, hf.getY() + 32, 124, 26 });
    place (*pitch, { hf.getX() + 14, hf.getY() + 64, 124, 26 });
    place (*reverse, { hf.getX() + 14, hf.getY() + 96, 124, 22 });
    place (*echoFreeze, { hf.getX() + 146, hf.getY() + 42, 82, 44 });
    placeKnobRow ({ P::echoWidth }, { hf.getX() + 232, hf.getY() + 26, 74, 96 });

    auto tt = panel (8, 576, 312, 194, "Tape & Tone", p.teal);
    placeKnobRow ({ P::echoLowCut, P::echoHighCut, P::drive }, { tt.getX() + 6, tt.getY() + 26, 300, 80 });
    placeKnobRow ({ P::wow, P::age, P::diffuse }, { tt.getX() + 6, tt.getY() + 108, 300, 80 });

    // --- Column B: Rhythm, Routing, Dynamics, Pads ---
    auto rh = panel (328, 72, 312, 160, "Rhythm", p.teal);
    rhythm.setRows (2);
    place (rhythm, { rh.getX() + 8, rh.getY() + 30, 226, 122 });
    placeKnobRow ({ P::length }, { rh.getX() + 236, rh.getY() + 34, 70, 110 });

    auto rt = panel (328, 240, 312, 122, "Routing", p.fire);
    placeKnobRow ({ P::echoToWash, P::dryToWash, P::undertow }, { rt.getX() + 6, rt.getY() + 30, 300, 86 });

    auto dy = panel (328, 370, 312, 250, "Dynamics", p.gold);
    placeKnobRow ({ P::echoDuck, P::washDuck, P::duckRelease }, { dy.getX() + 6, dy.getY() + 28, 300, 84 });
    place (*duckKey, { dy.getX() + 14, dy.getY() + 116, 150, 26 });
    place (dynMeter, { dy.getX() + 8, dy.getY() + 148, 296, 94 });

    auto pp = panel (328, 628, 312, 142, "Pads", p.magenta);
    pads.setColumns (2);   // 2 x 2: room for "TAPE STOP" and the hints
    place (pads, { pp.getX() + 6, pp.getY() + 28, 300, 108 });

    // --- Column C: the seawall, the levels, output ---
    auto sw = panel (648, 72, 322, 380, "Seawall", p.teal);
    seawall.setCompact (true);
    place (seawall, { sw.getX() + 8, sw.getY() + 28, 306, 344 });

    auto lv = panel (648, 460, 322, 150, "Levels", p.teal);
    place (scope, { lv.getX() + 8, lv.getY() + 28, 306, 114 });

    auto out = panel (648, 618, 322, 152, "Output", p.fire);
    place (*quality, { out.getX() + 14, out.getY() + 34, 294, 26 });
    place (*heatShield, { out.getX() + 14, out.getY() + 74, 140, 22 });
    place (mixLock, { out.getX() + 168, out.getY() + 74, 140, 22 });

    // --- Column D: the wash ---
    auto wa = panel (978, 72, 294, 698, "Wash", p.cyan);
    place (*washOn, { wa.getRight() - 64, wa.getY() + 5, 54, 20 });
    styles.setColumns (2);
    styles.setShowBlurb (true);
    place (styles, { wa.getX() + 8, wa.getY() + 30, 278, 150 });
    placeKnobRow ({ P::size, P::decay, P::predelay }, { wa.getX() + 6, wa.getY() + 188, 282, 86 });
    place (*preDiv, knobs[P::predelay]->getBounds().withSizeKeepingCentre (84, 24));
    place (*preSync, { wa.getX() + 200, wa.getY() + 276, 70, 20 });
    placeKnobRow ({ P::lowMult, P::highMult, P::diffusion }, { wa.getX() + 6, wa.getY() + 300, 282, 86 });
    placeKnobRow ({ P::modDepth, P::modRate, P::shimAmount }, { wa.getX() + 6, wa.getY() + 392, 282, 86 });
    placeKnobRow ({ P::washLowCut, P::washHighCut, P::washLevel }, { wa.getX() + 6, wa.getY() + 484, 282, 86 });
    place (*shimPitch, { wa.getX() + 14, wa.getY() + 590, 130, 26 });
    place (*washFreeze, { wa.getX() + 156, wa.getY() + 582, 124, 44 });
}

void SirenEditor::updateContextVisibility()
{
    // Synced: the division selector replaces the free knob in the same spot.
    auto swap = [this] (const char* syncId, const char* knobId, juce::Component* divSel)
    {
        auto& k = *knobs[knobId];
        const bool placed = k.isVisible() || divSel->isVisible();
        if (! placed || divSel->getBounds().isEmpty()) return;
        const bool synced = ctx.param (syncId)->getValue() >= 0.5f;
        k.setVisible (! synced);
        divSel->setVisible (synced);
    };
    swap (P::sync, P::time, div);
    swap (P::preSync, P::predelay, preDiv);

    // Controls that only act in some modes are dimmed (still usable, still automatable).
    const int m = juce::roundToInt (ctx.param (P::mode)->convertFrom0to1 (ctx.param (P::mode)->getValue()));
    const auto dim = [] (juce::Component* c, bool active) { c->setAlpha (active ? 1.0f : 0.38f); };
    dim (knobs[P::spread].get(), m == (int) siren::EchoMode::Dual);
    dim (knobs[P::swing].get(), m == (int) siren::EchoMode::PingPong || m == (int) siren::EchoMode::Rhythm);
    dim (heads, m == (int) siren::EchoMode::Space);
    dim (&rhythm, m == (int) siren::EchoMode::Rhythm);
    dim (knobs[P::length].get(), m == (int) siren::EchoMode::Rhythm);
}

bool SirenEditor::isInterestedInFileDrag (const juce::StringArray& files)
{
    if (audition == nullptr) return false;
    for (const auto& f : files)
        if (juce::File (f).hasFileExtension ("wav;aif;aiff;flac;ogg;mp3")) return true;
    return false;
}

void SirenEditor::filesDropped (const juce::StringArray& files, int, int)
{
    if (audition == nullptr) return;
    for (const auto& f : files)
        if (juce::File (f).hasFileExtension ("wav;aif;aiff;flac;ogg;mp3")) { audition->loadFile (juce::File (f)); break; }
}

void SirenEditor::timerCallback()
{
    const double now = juce::Time::getMillisecondCounterHiRes() * 0.001 - startTime;
    telemetry.update (proc.getVisualState(), now);

    // The headline knobs glow with what they drive.
    knobs[P::feedback]->setGlow (juce::jlimit (0.0f, 1.0f, telemetry.echo * 3.0f));
    knobs[P::decay]->setGlow (juce::jlimit (0.0f, 1.0f, telemetry.wash * 3.0f));
    knobs[P::undertow]->setGlow (juce::jlimit (0.0f, 1.0f, telemetry.undertow * 8.0f));

    updateContextVisibility();
    header.refresh();
    if (audition != nullptr && audition->isVisible()) audition->refresh();
    for (juce::Component* c : std::initializer_list<juce::Component*> { &seawall, &scope, &dynMeter, &rhythm })
        if (c->isVisible()) c->repaint();
    for (int i = 0; i < siren::kNumPads; ++i) pads.pad (i).repaint();
}
