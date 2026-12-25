#include "PluginEditor.h"
#include "Params/ParameterIDs.h"

using namespace siren::ui;
namespace P = siren::pid;

namespace
{
    constexpr int kHeaderH = 64;
    constexpr int kFooterY = 776;

    juce::StringArray followBlurbs()
    {
        return { "Hears the chords of the beat (sidechain or Siren Link) and learns them on the Chord Map.",
                 "Scale steps in a key: set it, or leave it on Auto.",
                 "Follows the chord you hold on MIDI.",
                 "Each voice sings one MIDI note you hold, exactly.",
                 "Parallel: each voice sings its own fixed shift." };
    }

    juce::StringArray arrangementBlurbs()
    {
        return { "Custom: each voice uses its own Interval (Pro view).",
                 "Thirds above, then a fifth, an octave and a third below.",
                 "Thirds below: the low, warm shadow.",
                 "A full triad around the lead, with an octave under it.",
                 "Fifths and octaves: big, open and hard.",
                 "Octaves above and below, then fifths.",
                 "Gospel spread: third and sixth above, fourth and octave below.",
                 "Open choir: wide voicings across two octaves.",
                 "Dark and low: everything under the lead.",
                 "Sky high: everything above the lead." };
    }

    const char* kEasyHelp =
        "1. Put Siren Link on your beat, or route the beat into Siren's sidechain.\n"
        "2. Choose an Arrangement and how many Voices.\n"
        "3. Sing. Siren harmonizes to the chord under every word.\n\n"
        "On the first play of a song Siren writes its chords onto the timeline (the Chord Map); "
        "after that the harmonies change exactly on the chord.";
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
    setTooltip ("Mix Lock: presets, A/B and Ripple keep your Mix (100% on a harmony bus, your blend on an insert)");
}

void SirenEditor::MixLockToggle::clicked()
{
    proc.setMixLocked (getToggleState());
}

SirenEditor::SirenEditor (SirenProcessor& p)
    : AudioProcessorEditor (p), proc (p),
      ctx { p.getState(), p.getMidiLearn() },
      header (p, ctx, telemetry),
      song (ctx, telemetry),
      follow (ctx, P::follow, followBlurbs()),
      arrangement (ctx, P::arrangement, arrangementBlurbs()),
      ribbon (telemetry),
      mapLane (telemetry, p.getEngine().getChordMap()),
      meters (telemetry),
      mixLock (p),
      pulseGrid (p, ctx),
      patterns (p, ctx),
      multiOut (p)
{
    setLookAndFeel (&lnf);
    startTime = juce::Time::getMillisecondCounterHiRes() * 0.001;

    addAndMakeVisible (canvas);
    for (juce::Component* c : std::initializer_list<juce::Component*> { &header, &song, &follow, &arrangement, &ribbon, &mapLane,
                                                                         &meters, &mixLock, &clearMap,
                                                                         &pulseGrid, &patterns, &multiOut, &voicesPage, &motionPage, &easyHelp })
        canvas.addChildComponent (c);
    // 1.2.0: the Pro view's two pages.
    for (auto* b : { &voicesPage, &motionPage })
    {
        b->setClickingTogglesState (false);
        b->setRadioGroupId (0);
    }
    voicesPage.setTooltip ("The voices: intervals, levels, pans, formants, Ensemble, Double, Siren and Stack");
    motionPage.setTooltip ("Motion: Pulse, Hold, Undertone, Throws and the per-voice outputs");
    voicesPage.onClick = [this] { motion = false; layout(); };
    easyHelp.setTooltip (juce::String ("How to use Siren:\n") + kEasyHelp);
    motionPage.onClick = [this] { motion = true; layout(); };
    clearMap.setTooltip ("Clear the Chord Map: forget the chords learned for this song");
    clearMap.onClick = [this] { proc.clearChordMap(); };

    // --- Knobs (created once, placed by the active layout) ---
    using S = Knob::Size;
    knob (P::voices, "Voices", S::Large);
    knob (P::tightness, "Tightness", S::Large);
    knob (P::glide, "Glide");
    knob (P::humanize, "Humanize", S::Medium);
    knob (P::choir, "Choir", S::Medium);
    knob (P::character, "Character", S::Medium);
    knob (P::stackLevel, "Stack", S::Large);
    knob (P::dblLevel, "Double", S::Large);
    knob (P::sirenLevel, "Siren", S::Large);
    knob (P::stackWidth, "Width", S::Medium);
    knob (P::sirenSpace, "Space", S::Medium);
    knob (P::sirenHaunt, "Haunt", S::Medium);
    knob (P::stackAir, "Air", S::Medium);
    knob (P::stackGlue, "Glue", S::Medium);
    knob (P::mix, "Mix", S::Medium);
    knob (P::dblDetune, "Detune");   knob (P::dblDelay, "Delay");      knob (P::dblSpread, "Spread");
    knob (P::sirenAir, "Air");       knob (P::sirenDrift, "Drift");
    knob (P::stackLowCut, "Low Cut");
    knob (P::sensitivity, "Sensitivity");
    knob (P::inputGain, "Input");    knob (P::outputGain, "Output");
    for (int v = 0; v < siren::kNumHarmonies; ++v)
    {
        knob (P::level (v), "Level");
        knob (P::pan (v), "Pan");
        knob (P::formant (v), "Formant");
        knob (P::shift (v), "Shift");
        knob (P::throwSend (v), "Voice " + juce::String (v + 1));
    }
    // 1.2.0 motion
    knob (P::underLevel, "Undertone", S::Medium);
    knob (P::underFormant, "Formant");
    knob (P::throwSend (4), "Throw");
    knob (P::pulseSwing, "Swing");
    knob (P::pulseSmooth, "Smooth");
    knob (P::pulseDepth, "Depth", S::Medium);
    knob (P::holdLevel, "Hold Level");
    knob (P::throwLevel, "Throw", S::Medium);
    knob (P::throwFeedback, "Feedback");
    knob (P::throwTone, "Tone");
    // 1.3.0
    knob (P::autoFormant, "Auto Formant");
    knob (P::arpGate, "Arp Gate");
    knob (P::vocLevel, "Vocoder", S::Medium);
    knob (P::vocFormant, "Formant");
    knob (P::vocSibilance, "Sibilance");
    knob (P::throwSend (5), "Throw");

    // --- Toggles and selectors ---
    auto add = [this] (auto* c) { others.emplace_back (c); canvas.addChildComponent (c); return c; };
    const auto& pl = pal();
    keySel         = add (new Selector (ctx, P::key));
    scaleSel       = add (new Selector (ctx, P::scale));
    arrangementSel = add (new Selector (ctx, P::arrangement));
    ear            = add (new Selector (ctx, P::ear));
    mapMode        = add (new Selector (ctx, P::mapMode));
    range          = add (new Selector (ctx, P::range));
    sirenPitch     = add (new Selector (ctx, P::sirenPitch));
    keySel->setTooltip ("Key: Auto hears it in the beat (or in the vocal); or set it");
    scaleSel->setTooltip ("Scale used when the Key is set by hand (with Key on Auto, Siren finds major or minor itself)");
    ear->setTooltip ("Ear: how quickly Siren accepts a new chord (Fast reacts, Steady ignores passing notes)");
    mapMode->setTooltip ("Chord Map: learn the song's chords while it plays and read them ahead (no lag)");
    range->setTooltip ("The singer's range: helps the pitch tracker (setup: presets leave it alone)");
    for (int v = 0; v < siren::kNumHarmonies; ++v)
    {
        intervalSel[(size_t) v] = add (new Selector (ctx, P::interval (v)));
        intervalSel[(size_t) v]->setTooltip ("Voice " + juce::String (v + 1) + " interval (Arrangement: Custom)");
        muteToggle[(size_t) v] = add (new LedToggle (ctx, P::mute (v), "MUTE", pl.red));
    }
    heatShield = add (new LedToggle (ctx, P::heatShield, "HEAT SHIELD", pl.fire));
    // 1.2.0 motion
    holdButton  = add (new SwitchButton (ctx, P::hold, "HOLD", pl.magenta, false));
    throwButton = add (new SwitchButton (ctx, P::throwNow, "THROW", pl.cyan, true));
    holdButton->setTooltip ("Hold: freezes the harmonies into a pad while you keep singing (MIDI note C0 toggles it)");
    throwButton->setTooltip ("Throw: echoes the stack's last word now (MIDI note D0)");
    pulseOn   = add (new LedToggle (ctx, P::pulseOn, "ON", pl.teal));
    throwAuto = add (new LedToggle (ctx, P::throwAuto, "AUTO", pl.cyan));
    throwPing = add (new LedToggle (ctx, P::throwPing, "PING-PONG", pl.cyan));
    throwAuto->setTooltip ("Auto: throws the last word whenever the vocal stops");
    pulseRate   = add (new Selector (ctx, P::pulseRate));
    underOctave = add (new Selector (ctx, P::underOctave));
    throwTime   = add (new Selector (ctx, P::throwTime));
    throwWord   = add (new Selector (ctx, P::throwWord));
    // 1.3.0
    pulseMode   = add (new Selector (ctx, P::pulseMode));
    arpOrder    = add (new Selector (ctx, P::arpOrder));
    vocCarrier  = add (new Selector (ctx, P::vocCarrier));
    vocBands    = add (new Selector (ctx, P::vocBands));
    midiChannel = add (new Selector (ctx, P::midiOutChannel));
    midiOutLed  = add (new LedToggle (ctx, P::midiOut, "MIDI OUT", pl.gold));
    pulseMode->setTooltip ("Gate: each lane chops its voice. Arp: the voices play one at a time, one per step");
    arpOrder->setTooltip ("Arp order: Up and Down by pitch, Up-Down, Random (never the same voice twice), Played (Voice 1, 2, 3, 4)");
    vocCarrier->setTooltip ("Vocoder carrier: the synth your voice shapes");
    vocBands->setTooltip ("Vocoder bands: fewer is smoother and more robotic, more is clearer");
    midiChannel->setTooltip ("MIDI out channel");
    midiOutLed->setTooltip ("MIDI out: sends the notes the harmonies and the Undertone sing, so a synth can play them too "
                            "(FL Studio: route Siren's MIDI output port to the synth)");
    pulseRate->setTooltip ("Pulse step length: 16 steps of 1/8, 1/16, 1/16 triplets or 1/32");
    underOctave->setTooltip ("Undertone: one or two octaves under the lead");
    throwTime->setTooltip ("Throw echo time");
    throwWord->setTooltip ("How much of the last word is thrown");
    footer[0] = add (new MiniSlider (ctx, P::inputGain, "Input", pl.gold));
    footer[1] = add (new MiniSlider (ctx, P::outputGain, "Output", pl.gold));
    footer[2] = add (new MiniSlider (ctx, P::mix, "Mix", pl.teal));

    if (proc.isStandalone())
    {
        vocalPlayer = std::make_unique<AuditionStrip> (proc.getAudition(), "Vocal", pl.teal);
        beatPlayer = std::make_unique<AuditionStrip> (proc.getBeatAudition(), "Beat", pl.violet);
        canvas.addChildComponent (*vocalPlayer);
        canvas.addChildComponent (*beatPlayer);
    }

    header.onModeChange = [this] (bool pro) { setProMode (pro); };
    header.onThemeChange = [this] { mixLock.setToggleState (proc.isMixLocked(), juce::dontSendNotification); applyTheme(); };

    canvas.paintExtras = [this] (juce::Graphics& g)
    {
        const auto& colours = pal();
        g.setColour (colours.textDim);
        g.setFont (Theme::labelFont (11.0f));
        for (const auto& [text, r] : labels) g.drawText (text.toUpperCase(), r, juce::Justification::centredLeft);
        if (! proMode)
        {
            g.setColour (colours.textDim);
            g.setFont (Theme::labelFont (10.5f));
            g.drawFittedText ("MIDI C0 toggles Hold, D0 throws", juce::Rectangle<int> (26, 712, 272, 40), juce::Justification::centredLeft, 2, 1.0f);
        }
        if (proMode && motion)
        {
            // Hold and Outputs: what they are doing now, and how to use them.
            g.setColour (colours.textDim);
            g.setFont (Theme::labelFont (11.0f));
            const float h = proc.getEngine().getHoldAmount();
            g.drawFittedText (h > 0.999f ? "HOLDING" : h > 0.0f ? "FADING" : "Sing, then HOLD",
                              juce::Rectangle<int> (888, 600, 160, 18), juce::Justification::centred, 1);
            g.drawFittedText ("MIDI C0 holds, D0 throws", juce::Rectangle<int> (888, 618, 160, 18), juce::Justification::centred, 1);
            g.drawFittedText (proc.isMultiOut() ? "Each output your DAW turns on takes its layer out of the main mix."
                                                : "Multi-Out off: the main output has everything.",
                              juce::Rectangle<int> (982, 716, 276, 44), juce::Justification::topLeft, 2, 1.0f);
        }
        if (vocalPlayer == nullptr)
        {
            g.setColour (colours.textDim);
            g.setFont (Theme::labelFont (10.5f));
            g.drawFittedText ("Right-click: MIDI learn  |  Double-click: reset\nSidechain or Siren Link = the beat  |  MIDI = chords or notes",
                              juce::Rectangle<int> (kCanvasW - 330, kFooterY + 4, 320, 34), juce::Justification::centredRight, 2);
        }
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

void SirenEditor::placeLabelled (juce::Component& c, const juce::String& label, juce::Rectangle<int> r)
{
    labels.push_back ({ label, r.removeFromTop (16) });
    place (c, r);
}

void SirenEditor::placeKnobRow (std::initializer_list<juce::String> ids, juce::Rectangle<int> row)
{
    const int w = row.getWidth() / (int) ids.size();
    for (const auto& id : ids)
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
    if (id.endsWith ("_throw") || id.startsWith ("throw_")) return p.cyan;   // 1.2.0
    if (id.startsWith ("pulse_") || id.startsWith ("arp_")) return p.teal;
    if (id.startsWith ("voc_")) return p.violet;   // 1.3.0
    if (id == P::autoFormant) return p.teal;
    if (id.startsWith ("under_")) return p.violet;
    if (id.startsWith ("hold")) return p.magenta;
    if (id.startsWith ("double_")) return p.cyan;
    if (id.startsWith ("siren_")) return p.magenta;
    if (id.startsWith ("stack_")) return p.fire;
    if (id.startsWith ("v") && id.containsChar ('_') && id.substring (1, 2).containsOnly ("1234")) return p.teal;
    if (id == P::voices || id == P::tightness || id == P::glide || id == P::humanize || id == P::choir || id == P::character) return p.teal;
    if (id == P::mix || id == P::inputGain || id == P::outputGain || id == P::sensitivity) return p.gold;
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
    for (auto* t : muteToggle) t->setAccent (p.red);
    heatShield->setAccent (p.fire);
    mixLock.setColour (juce::ToggleButton::tickColourId, p.teal);
    multiOut.setColour (juce::ToggleButton::tickColourId, p.gold);
    follow.setAccent (p.violet);
    arrangement.setAccent (p.teal);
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
    labels.clear();
    place (header, { 0, 0, kCanvasW, kHeaderH });

    if (proMode) layoutPro(); else layoutEasy();

    // Footer: the global strip (Easy), Mix Lock, and the players in the standalone app.
    auto f = juce::Rectangle<int> (12, kFooterY + 8, 640, 26);
    if (! proMode)
        for (auto* s : footer) place (*s, f.removeFromLeft (200).withTrimmedRight (14));
    if (vocalPlayer != nullptr)
    {
        place (*vocalPlayer, { 620, kFooterY + 8, 322, 26 });
        place (*beatPlayer, { 948, kFooterY + 8, 322, 26 });
    }
    updateContextVisibility();
    canvas.repaint();
}

void SirenEditor::layoutEasy()
{
    const auto& p = pal();

    // --- Left: Harmony ---
    auto hm = panel (12, 72, 300, 696, "Harmony", p.violet);
    follow.setColumns (3);
    follow.setShowBlurb (true);
    place (follow, { hm.getX() + 10, hm.getY() + 32, 280, 104 });
    placeLabelled (*keySel, "Key", { hm.getX() + 14, hm.getY() + 146, 130, 44 });
    placeLabelled (*scaleSel, "Scale", { hm.getX() + 154, hm.getY() + 146, 132, 44 });
    placeKnobRow ({ P::voices, P::tightness }, { hm.getX() + 10, hm.getY() + 202, 280, 132 });
    placeKnobRow ({ P::choir, P::humanize }, { hm.getX() + 10, hm.getY() + 344, 280, 104 });
    // 1.2.0: Pulse, Hold, Undertone and Throw (the old help text is now the panel's tooltip).
    placeLabelled (patterns, "Pulse", { hm.getX() + 14, hm.getY() + 456, 150, 42 });
    place (*holdButton, { hm.getX() + 176, hm.getY() + 470, 110, 30 });
    placeKnobRow ({ P::pulseDepth, P::underLevel, P::throwLevel }, { hm.getX() + 6, hm.getY() + 510, 288, 120 });
    place (easyHelp, { hm.getX(), hm.getY() - 2, hm.getWidth(), 26 });

    // --- Centre: the Siren Song, the chord ribbon, the arrangements ---
    place (song, { 320, 72, 640, 466 });
    place (ribbon, { 320, 544, 640, 60 });
    auto ar = panel (320, 612, 640, 156, "Arrangement", p.teal);
    arrangement.setColumns (5);
    arrangement.setShowBlurb (true);
    place (arrangement, { ar.getX() + 10, ar.getY() + 30, 620, 120 });

    // --- Right: the stack ---
    auto st = panel (968, 72, 300, 528, "Stack", p.fire);
    placeKnobRow ({ P::stackLevel, P::dblLevel, P::sirenLevel }, { st.getX() + 8, st.getY() + 32, 284, 128 });
    placeKnobRow ({ P::character, P::stackWidth, P::sirenSpace }, { st.getX() + 8, st.getY() + 170, 284, 104 });
    placeKnobRow ({ P::sirenHaunt, P::stackAir, P::stackGlue }, { st.getX() + 8, st.getY() + 284, 284, 104 });
    placeKnobRow ({ P::mix }, { st.getX() + 92, st.getY() + 398, 116, 112 });

    auto mt = panel (968, 608, 300, 160, "Levels", p.gold);
    place (meters, { mt.getX() + 12, mt.getY() + 30, 276, 92 });
    place (mixLock, { mt.getX() + 12, mt.getY() + 128, 120, 24 });
    place (*heatShield, { mt.getX() + 150, mt.getY() + 128, 140, 24 });
}

void SirenEditor::layoutPro()
{
    const auto& p = pal();

    // --- Row A: Harmony, the display, Singer & Output ---
    auto hm = panel (12, 72, 300, 290, "Harmony", p.violet);
    follow.setColumns (3);
    follow.setShowBlurb (false);
    place (follow, { hm.getX() + 8, hm.getY() + 28, 284, 56 });
    placeLabelled (*keySel, "Key", { hm.getX() + 12, hm.getY() + 86, 86, 40 });
    placeLabelled (*scaleSel, "Scale", { hm.getX() + 104, hm.getY() + 86, 88, 40 });
    placeLabelled (*ear, "Ear", { hm.getX() + 198, hm.getY() + 86, 90, 40 });
    placeLabelled (*arrangementSel, "Arrangement", { hm.getX() + 12, hm.getY() + 128, 136, 40 });
    placeLabelled (*mapMode, "Chord Map", { hm.getX() + 154, hm.getY() + 128, 134, 40 });
    placeKnobRow ({ P::voices, P::tightness, P::glide }, { hm.getX() + 6, hm.getY() + 172, 288, 112 });

    place (song, { 320, 72, 640, 290 });

    auto so = panel (968, 72, 300, 290, "Singer & Output", p.gold);
    placeLabelled (*range, "Range", { so.getX() + 12, so.getY() + 32, 150, 42 });
    place (*heatShield, { so.getX() + 172, so.getY() + 50, 120, 22 });
    placeKnobRow ({ P::sensitivity, P::inputGain, P::outputGain, P::mix }, { so.getX() + 6, so.getY() + 80, 288, 92 });
    place (meters, { so.getX() + 12, so.getY() + 178, 276, 76 });
    place (mixLock, { so.getX() + 12, so.getY() + 258, 120, 24 });

    // --- Row B: the chord ribbon, the page switch (1.2.0) and the Chord Map lane ---
    place (ribbon, { 12, 370, 372, 54 });
    place (voicesPage, { 392, 380, 84, 34 });
    place (motionPage, { 478, 380, 84, 34 });
    voicesPage.setToggleState (! motion, juce::dontSendNotification);
    motionPage.setToggleState (motion, juce::dontSendNotification);
    place (mapLane, { 570, 370, 628, 54 });
    place (clearMap, { 1206, 380, 62, 34 });
    if (motion) { layoutMotion(); return; }

    // --- Row C: the four voices ---
    for (int v = 0; v < siren::kNumHarmonies; ++v)
    {
        auto vp = panel (12 + v * 316, 432, 308, 212, "Voice " + juce::String (v + 1), p.teal);
        place (*intervalSel[(size_t) v], { vp.getX() + 12, vp.getY() + 32, 190, 26 });
        place (*muteToggle[(size_t) v], { vp.getX() + 214, vp.getY() + 34, 84, 22 });
        placeKnobRow ({ P::level (v), P::pan (v) }, { vp.getX() + 6, vp.getY() + 64, 296, 70 });
        placeKnobRow ({ P::formant (v), P::shift (v) }, { vp.getX() + 6, vp.getY() + 138, 296, 70 });
    }

    // --- Row D: Ensemble (1.3.0: with Auto Formant), Double, Siren, Stack ---
    auto en = panel (12, 652, 316, 116, "Ensemble", p.teal);
    placeKnobRow ({ P::humanize, P::choir, P::character, P::autoFormant }, { en.getX() + 4, en.getY() + 26, 308, 86 });

    auto db = panel (336, 652, 272, 116, "Double", p.cyan);
    placeKnobRow ({ P::dblLevel, P::dblDetune, P::dblDelay, P::dblSpread }, { db.getX() + 4, db.getY() + 26, 264, 86 });

    auto sr = panel (616, 652, 332, 116, "Siren", p.magenta);
    place (*sirenPitch, { sr.getRight() - 130, sr.getY() + 4, 120, 22 });
    placeKnobRow ({ P::sirenLevel, P::sirenAir, P::sirenDrift, P::sirenSpace, P::sirenHaunt }, { sr.getX() + 4, sr.getY() + 26, 324, 86 });

    auto sk = panel (956, 652, 312, 116, "Stack", p.fire);
    placeKnobRow ({ P::stackLevel, P::stackLowCut, P::stackAir, P::stackGlue, P::stackWidth }, { sk.getX() + 4, sk.getY() + 26, 304, 86 });
}

void SirenEditor::layoutMotion()
{
    const auto& p = pal();

    // --- Pulse: the step grid, its pattern, rate and feel ---
    auto pu = panel (12, 432, 856, 212, "Pulse", p.teal);
    place (*pulseMode, { pu.getX() + 96, pu.getY() + 3, 78, 24 });     // 1.3.0: Gate or Arp
    place (*arpOrder, { pu.getX() + 180, pu.getY() + 3, 96, 24 });
    place (*pulseOn, { pu.getX() + 370, pu.getY() + 4, 54, 22 });
    place (patterns, { pu.getX() + 432, pu.getY() + 3, 160, 24 });
    place (*pulseRate, { pu.getX() + 600, pu.getY() + 3, 96, 24 });
    place (pulseGrid, { pu.getX() + 10, pu.getY() + 32, 604, 172 });
    placeKnobRow ({ P::pulseSwing, P::pulseSmooth }, { pu.getX() + 620, pu.getY() + 30, 230, 86 });
    placeKnobRow ({ P::pulseDepth, P::arpGate }, { pu.getX() + 620, pu.getY() + 118, 230, 86 });

    // --- Hold ---
    auto ho = panel (876, 432, 180, 212, "Hold", p.magenta);
    place (*holdButton, { ho.getX() + 14, ho.getY() + 32, 152, 44 });
    placeKnobRow ({ P::holdLevel }, { ho.getX() + 30, ho.getY() + 80, 120, 84 });

    // --- Vocoder (1.3.0) ---
    auto vo = panel (1064, 432, 204, 212, "Vocoder", p.violet);
    place (*vocCarrier, { vo.getX() + 10, vo.getY() + 30, 90, 22 });
    place (*vocBands, { vo.getX() + 106, vo.getY() + 30, 88, 22 });
    placeKnobRow ({ P::vocLevel, P::vocFormant }, { vo.getX() + 4, vo.getY() + 56, 196, 76 });
    placeKnobRow ({ P::vocSibilance, P::throwSend (5) }, { vo.getX() + 4, vo.getY() + 134, 196, 76 });

    // --- Undertone ---
    auto un = panel (12, 652, 380, 116, "Undertone", p.violet);
    place (*underOctave, { un.getRight() - 150, un.getY() + 4, 140, 22 });
    placeKnobRow ({ P::underLevel, P::underFormant, P::throwSend (4) }, { un.getX() + 4, un.getY() + 26, 372, 86 });

    // --- Throws ---
    auto th = panel (400, 652, 560, 116, "Throws", p.cyan);
    place (*throwTime, { th.getX() + 104, th.getY() + 3, 78, 22 });
    place (*throwWord, { th.getX() + 186, th.getY() + 3, 72, 22 });
    place (*throwAuto, { th.getX() + 266, th.getY() + 4, 66, 22 });
    place (*throwPing, { th.getX() + 336, th.getY() + 4, 104, 22 });
    place (*throwButton, { th.getRight() - 112, th.getY() + 2, 104, 24 });
    placeKnobRow ({ P::throwLevel, P::throwFeedback, P::throwTone, P::throwSend (0), P::throwSend (1), P::throwSend (2), P::throwSend (3) },
                  { th.getX() + 4, th.getY() + 26, 552, 86 });

    // --- Outputs ---
    auto ou = panel (968, 652, 300, 116, "Outputs", p.gold);
    place (multiOut, { ou.getX() + 12, ou.getY() + 30, 130, 24 });
    place (*midiOutLed, { ou.getX() + 150, ou.getY() + 31, 84, 22 });   // 1.3.0
    place (*midiChannel, { ou.getX() + 238, ou.getY() + 30, 54, 24 });
}

bool SirenEditor::keyPressed (const juce::KeyPress& key)
{
    // 1.3.0 Undo / Redo. (Some hosts keep these keys for themselves; the header's arrows always work.)
    const auto m = key.getModifiers();
    if (m.isCommandDown() && key.getKeyCode() == 'Z') { m.isShiftDown() ? proc.redo() : proc.undo(); header.refresh(); return true; }
    if (m.isCommandDown() && key.getKeyCode() == 'Y') { proc.redo(); header.refresh(); return true; }
    return false;
}

void SirenEditor::updateContextVisibility()
{
    const auto value = [this] (const juce::String& id) { auto* p = ctx.param (id); return juce::roundToInt (p->convertFrom0to1 (p->getValue())); };
    const auto dim = [] (juce::Component* c, bool active) { c->setAlpha (active ? 1.0f : 0.38f); };
    const auto f = (siren::Follow) value (P::follow);
    const bool custom = value (P::arrangement) == 0;
    const int voices = value (P::voices);

    // Controls that only act in some modes are dimmed (still usable, still automatable).
    // 1.1.1: Scale only acts when the Key is set by hand (Auto finds major or minor itself).
    dim (scaleSel, (f == siren::Follow::Key || f == siren::Follow::Beat || f == siren::Follow::MidiChord) && value (P::key) != 0);
    dim (keySel, f != siren::Follow::Fixed && f != siren::Follow::MidiNotes);
    dim (ear, f == siren::Follow::Beat);
    dim (mapMode, f == siren::Follow::Beat);
    dim (&mapLane, f == siren::Follow::Beat);
    dim (knobs[P::tightness].get(), true);
    for (int v = 0; v < siren::kNumHarmonies; ++v)
    {
        const bool sings = v < voices;
        dim (intervalSel[(size_t) v], sings && custom && f != siren::Follow::Fixed && f != siren::Follow::MidiNotes);
        dim (knobs[P::shift (v)].get(), sings && f == siren::Follow::Fixed);
        for (auto id : { P::level (v), P::pan (v), P::formant (v) }) dim (knobs[id].get(), sings);
        dim (muteToggle[(size_t) v], sings);
    }
    const bool sirenOn = ctx.param (P::sirenLevel)->getValue() > 0.0f;
    for (auto id : { P::sirenAir, P::sirenDrift }) dim (knobs[id].get(), sirenOn);
    dim (sirenPitch, sirenOn);
    const bool doubleOn = ctx.param (P::dblLevel)->getValue() > 0.0f;
    for (auto id : { P::dblDetune, P::dblDelay, P::dblSpread }) dim (knobs[id].get(), doubleOn);
    // 1.3.0
    const bool arp = value (P::pulseMode) == 1;
    dim (arpOrder, arp);
    dim (knobs[P::arpGate].get(), arp);
    const bool vocOn = ctx.param (P::vocLevel)->getValue() > 0.0f;
    for (const juce::String id : { juce::String (P::vocFormant), juce::String (P::vocSibilance), P::throwSend (5) }) dim (knobs[id].get(), vocOn);
    dim (vocCarrier, vocOn);
    dim (vocBands, vocOn);
    dim (midiChannel, value (P::midiOut) != 0);
}

bool SirenEditor::isInterestedInFileDrag (const juce::StringArray& files)
{
    if (vocalPlayer == nullptr) return false;
    for (const auto& f : files)
        if (juce::File (f).hasFileExtension ("wav;aif;aiff;flac;ogg;mp3")) return true;
    return false;
}

void SirenEditor::filesDropped (const juce::StringArray& files, int x, int)
{
    if (vocalPlayer == nullptr) return;
    // Left half: the vocal. Right half: the beat. Two files at once: the first is the vocal.
    juce::StringArray audio;
    for (const auto& f : files)
        if (juce::File (f).hasFileExtension ("wav;aif;aiff;flac;ogg;mp3")) audio.add (f);
    if (audio.isEmpty()) return;
    if (audio.size() >= 2) { vocalPlayer->loadFile (juce::File (audio[0])); beatPlayer->loadFile (juce::File (audio[1])); return; }
    if ((float) x / juce::jmax (0.01f, scale) > kCanvasW * 0.5f) beatPlayer->loadFile (juce::File (audio[0]));
    else vocalPlayer->loadFile (juce::File (audio[0]));
}

void SirenEditor::timerCallback()
{
    const double now = juce::Time::getMillisecondCounterHiRes() * 0.001 - startTime;
    telemetry.update (proc.getVisualState(), now);

    // The headline knobs glow with what they drive.
    knobs[P::stackLevel]->setGlow (juce::jlimit (0.0f, 1.0f, telemetry.stack * 4.0f));
    knobs[P::sirenLevel]->setGlow (juce::jlimit (0.0f, 1.0f, telemetry.sirenLevel * telemetry.voiced));
    knobs[P::dblLevel]->setGlow (juce::jlimit (0.0f, 1.0f, telemetry.doubleLevel * telemetry.voiced));

    updateContextVisibility();
    header.refresh();
    // 1.2.0 motion views
    patterns.refresh();
    multiOut.refresh();
    if (pulseGrid.isVisible())
    {
        const auto v = [this] (const juce::String& id) { auto* q = ctx.param (id); return q->convertFrom0to1 (q->getValue()); };
        std::array<bool, siren::kPulseLanes> sing {};
        for (int k = 0; k < siren::kNumHarmonies; ++k) sing[(size_t) k] = k < juce::roundToInt (v (P::voices)) && v (P::mute (k)) < 0.5f;
        sing[4] = v (P::underLevel) > 0.0f;
        pulseGrid.refresh (proc.getEngine().getPulseStep(), sing);
    }
    if (proMode && motion) canvas.repaint (juce::Rectangle<int> (884, 596, 172, 44));
    if (vocalPlayer != nullptr && vocalPlayer->isVisible()) { vocalPlayer->refresh(); beatPlayer->refresh(); }
    for (juce::Component* c : std::initializer_list<juce::Component*> { &song, &ribbon, &mapLane, &meters })
        if (c->isVisible()) c->repaint();
}
