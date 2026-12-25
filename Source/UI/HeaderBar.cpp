#include "HeaderBar.h"
#include "PluginProcessor.h"
#include "Params/ParameterIDs.h"
#include "PresetBrowser.h"

namespace siren::ui
{
juce::String HeaderBar::aboutText()
{
    return juce::String (JucePlugin_Name) + " " + JucePlugin_VersionString + "  by " + JucePlugin_Manufacturer;
}

HeaderBar::HeaderBar (SirenProcessor& p, ParamContext& c, const Telemetry& t) : proc (p), ctx (c), tm (t)
{
    for (auto* b : { &prevButton, &nextButton, &presetName, &saveButton, &slotA, &slotB, &copyButton,
                     &rippleButton, &locksButton, &easyButton, &proButton, &settingsButton, &undoButton, &redoButton })
        addAndMakeVisible (b);

    // 1.3.0 Undo / Redo (Ctrl+Z, Ctrl+Shift+Z or Ctrl+Y in the editor).
    undoButton.setButtonText (juce::String::fromUTF8 ("\xe2\x86\xb6"));   // anticlockwise arrow
    redoButton.setButtonText (juce::String::fromUTF8 ("\xe2\x86\xb7"));   // clockwise arrow
    undoButton.setTitle ("Undo");
    redoButton.setTitle ("Redo");
    undoButton.setTooltip ("Undo (Ctrl+Z)");
    redoButton.setTooltip ("Redo (Ctrl+Shift+Z)");
    undoButton.onClick = [this] { proc.undo(); refresh(); };
    redoButton.onClick = [this] { proc.redo(); refresh(); };

    rippleButton.setTooltip ("Ripple: a new sound from every unlocked section, within musical ranges");
    locksButton.setTooltip ("Lock sections so Ripple leaves them alone");
    rippleButton.setColour (juce::TextButton::buttonOnColourId, pal().magenta);
    rippleButton.onClick = [this] { proc.ripple(); refresh(); };
    locksButton.onClick = [this] { showLocksMenu(); };

    prevButton.setTooltip ("Previous preset");
    nextButton.setTooltip ("Next preset");
    presetName.setTooltip ("Browse presets");
    saveButton.setTooltip ("Save the current sound as a user preset");
    prevButton.onClick = [this] { stepPreset (-1); };
    nextButton.onClick = [this] { stepPreset (1); };
    presetName.onClick = [this] { showPresetMenu(); };
    saveButton.onClick = [this] { savePreset(); };

    const auto accent = pal().cyan;
    for (auto* b : { &slotA, &slotB, &easyButton, &proButton })
    {
        b->setClickingTogglesState (false);
        b->setColour (juce::TextButton::buttonOnColourId, accent);
    }
    slotA.setTooltip ("Compare: sound A");
    slotB.setTooltip ("Compare: sound B");
    copyButton.setTooltip ("Copy the active sound to the other slot");
    slotA.onClick = [this] { proc.selectSlot (0); morph.setValue (0.0, juce::dontSendNotification); refresh(); };
    slotB.onClick = [this] { proc.selectSlot (1); morph.setValue (1.0, juce::dontSendNotification); refresh(); };
    copyButton.onClick = [this] { proc.copyActiveToOtherSlot(); };

    morph.setSliderStyle (juce::Slider::LinearHorizontal);
    morph.setTextBoxStyle (juce::Slider::NoTextBox, false, 0, 0);
    morph.setRange (0.0, 1.0, 0.0);
    morph.setColour (juce::Slider::trackColourId, pal().cyan);
    morph.setTooltip ("Morph between sound A and sound B");
    morph.setTitle ("Morph A to B");
    morph.onValueChange = [this] { proc.morph ((float) morph.getValue()); };
    morph.onDragStart = [this] { proc.beginUndoStep(); };   // 1.3.0: one morph move is one Undo step
    morph.onDragEnd = [this] { proc.endUndoStep(); };
    addAndMakeVisible (morph);

    easyButton.setTooltip ("Easy view: the essential controls");
    proButton.setTooltip ("Pro view: every module");
    easyButton.onClick = [this] { if (onModeChange) onModeChange (false); };
    proButton.onClick  = [this] { if (onModeChange) onModeChange (true); };
    settingsButton.onClick = [this] { showSettingsMenu(); };
    settingsButton.setTooltip ("Visual intensity, latency, variation, Mix Lock, Heat Shield, Chord Map and MIDI");

    refresh();
}

void HeaderBar::refresh()
{
    const auto name = proc.getPresets().currentPresetName();
    if (name != lastName) { presetName.setButtonText (name); lastName = name; }
    slotA.setToggleState (proc.getActiveSlot() == 0, juce::dontSendNotification);
    slotB.setToggleState (proc.getActiveSlot() == 1, juce::dontSendNotification);
    easyButton.setToggleState (! proc.isProMode(), juce::dontSendNotification);
    int locked = 0;
    for (int g = 0; g < SirenProcessor::kNumGroups; ++g) locked += proc.isGroupLocked (g) ? 1 : 0;
    locksButton.setButtonText (locked > 0 ? juce::String (locked) : juce::String::fromUTF8 ("\xe2\x96\xbe"));   // count of locks, or a down triangle
    proButton.setToggleState (proc.isProMode(), juce::dontSendNotification);
    if (proc.getUndoGeneration() != lastUndoGeneration || undoButton.isEnabled() != proc.canUndo())
    {
        lastUndoGeneration = proc.getUndoGeneration();
        undoButton.setEnabled (proc.canUndo());
        redoButton.setEnabled (proc.canRedo());
    }
    repaint (meterArea.toNearestInt().expanded (2));
}

void HeaderBar::resized()
{
    auto r = getLocalBounds().reduced (10, 11);
    logoArea = r.removeFromLeft (238).toFloat();   // room for SIREN and its subtitle

    meterArea = r.removeFromRight (160).toFloat();
    r.removeFromRight (12);
    settingsButton.setBounds (r.removeFromRight (84));
    r.removeFromRight (8);
    proButton.setBounds (r.removeFromRight (48));
    easyButton.setBounds (r.removeFromRight (50));
    r.removeFromRight (12);
    locksButton.setBounds (r.removeFromRight (22));
    rippleButton.setBounds (r.removeFromRight (80));
    r.removeFromRight (12);

    copyButton.setBounds (r.removeFromRight (52));
    r.removeFromRight (4);
    morph.setBounds (r.removeFromRight (76));
    r.removeFromRight (4);
    slotB.setBounds (r.removeFromRight (28));
    slotA.setBounds (r.removeFromRight (28));
    r.removeFromRight (10);
    redoButton.setBounds (r.removeFromRight (28));
    undoButton.setBounds (r.removeFromRight (28));
    r.removeFromRight (10);

    prevButton.setBounds (r.removeFromLeft (28));
    saveButton.setBounds (r.removeFromRight (56));
    r.removeFromRight (6);
    nextButton.setBounds (r.removeFromRight (28));
    r.reduce (4, 0);
    presetName.setBounds (r);
}

void HeaderBar::paint (juce::Graphics& g)
{
    const auto& p = pal();
    auto r = getLocalBounds().toFloat();
    g.setGradientFill (juce::ColourGradient (p.panelHighlight, 0.0f, 0.0f, p.panel, 0.0f, r.getBottom(), false));
    g.fillRect (r);
    auto line = r.removeFromBottom (3.0f);
    // A thin horizon: sea teal to the Siren's violet, with the moon's light in the middle.
    g.setGradientFill (juce::ColourGradient (p.teal, line.getX(), 0.0f, p.magenta, line.getRight(), 0.0f, false));
    g.fillRect (line);
    g.setGradientFill (juce::ColourGradient (juce::Colour (0xfffff2cf), line.getCentreX() - 200.0f, 0.0f, juce::Colour (0x00fff2cf), line.getCentreX() + 200.0f, 0.0f, true));
    g.fillRect (line);

    // Logo.
    auto logo = logoArea;
    Theme::drawLogoMark (g, logo.removeFromLeft (logo.getHeight()).reduced (2.0f), p.dark ? juce::Colour (0xfffff2cf) : juce::Colour (0xffb8860b), p.teal);
    logo.removeFromLeft (10.0f);
    g.setColour (p.title);
    g.setFont (Theme::titleFont (22.0f));
    g.drawText ("SIREN", logo.removeFromTop (logo.getHeight() * 0.66f), juce::Justification::bottomLeft);
    g.setColour (p.textDim);
    g.setFont (Theme::labelFont (10.5f));
    g.drawText ("LOWKEI AUDIO  |  HEARS THE BEAT", logo, juce::Justification::topLeft);

    // Meters: IN (vocal), OUT, BEAT (sidechain) and the Heat Shield.
    auto m = meterArea;
    g.setFont (Theme::labelFont (10.0f));
    auto drawMeter = [&] (juce::Rectangle<float> row, const juce::String& label, float db)
    {
        g.setColour (p.textDim);
        g.drawText (label, row.removeFromLeft (32.0f), juce::Justification::centredLeft);
        Theme::get().drawScreen (g, row);
        const float n = juce::jlimit (0.0f, 1.0f, (db + 60.0f) / 66.0f);
        auto bar = row.reduced (2.0f);
        g.setGradientFill (juce::ColourGradient (juce::Colour (0xff3fd8d0), bar.getX(), 0.0f, juce::Colour (0xffff5f56), bar.getRight(), 0.0f, false));
        g.fillRect (bar.withWidth (bar.getWidth() * n));
    };
    drawMeter (m.removeFromTop (9.0f), "IN", tm.inDb);
    m.removeFromTop (2.0f);
    drawMeter (m.removeFromTop (9.0f), "OUT", tm.outDb);
    m.removeFromTop (2.0f);

    drawMeter (m.removeFromTop (9.0f), "BEAT", tm.sideDb);
    m.removeFromTop (2.0f);

    const bool limiting = tm.shieldDb < -0.1f;
    g.setColour (limiting ? p.gold : p.textDim);
    bool shieldOn = true;
    if (auto* hs = ctx.param (pid::heatShield)) shieldOn = hs->getValue() >= 0.5f;
    g.drawText (! shieldOn ? "HEAT SHIELD OFF" : limiting ? "HEAT SHIELD " + juce::String (tm.shieldDb, 1) + " dB" : "HEAT SHIELD OK",
                m, juce::Justification::centredLeft);
}

void HeaderBar::stepPreset (int delta)
{
    auto& presets = proc.getPresets();
    const int n = presets.numFactoryPresets();
    const int current = juce::jmax (0, presets.currentFactoryIndex());
    proc.setCurrentProgram ((current + delta + n) % n);
    refresh();
}

void HeaderBar::showPresetMenu()
{
    auto browser = std::make_unique<PresetBrowser> (proc);
    juce::Component::SafePointer<HeaderBar> safe (this);
    browser->onLoaded = [safe] { if (safe != nullptr) safe->refresh(); };
    browser->onSave = [safe] { if (safe != nullptr) safe->savePreset(); };
    auto* top = getTopLevelComponent();
    juce::CallOutBox::launchAsynchronously (std::move (browser), top->getLocalArea (&presetName, presetName.getLocalBounds()), top);
}

void HeaderBar::savePreset()
{
    saveDialog = std::make_unique<juce::AlertWindow> ("Save preset", "Name your sound:", juce::MessageBoxIconType::NoIcon, this);
    saveDialog->addTextEditor ("name", proc.getPresets().currentPresetName());
    saveDialog->addButton ("Save", 1, juce::KeyPress (juce::KeyPress::returnKey));
    saveDialog->addButton ("Cancel", 0, juce::KeyPress (juce::KeyPress::escapeKey));
    juce::Component::SafePointer<HeaderBar> safe (this);
    saveDialog->enterModalState (true, juce::ModalCallbackFunction::create ([safe] (int result)
    {
        if (safe == nullptr) return;
        if (result == 1)
            safe->proc.getPresets().saveUser (safe->saveDialog->getTextEditorContents ("name"));
        safe->saveDialog.reset();
        safe->refresh();
    }), false);
}

void HeaderBar::showLocksMenu()
{
    juce::PopupMenu menu;
    menu.addSectionHeader ("Ripple leaves locked sections alone");
    for (int g = 0; g < SirenProcessor::kNumGroups; ++g)
        menu.addItem (1 + g, SirenProcessor::groupName (g), true, proc.isGroupLocked (g));
    menu.addSeparator();
    menu.addItem (100, "Lock all");
    menu.addItem (101, "Unlock all");
    juce::Component::SafePointer<HeaderBar> safe (this);
    menu.showMenuAsync (juce::PopupMenu::Options().withTargetComponent (&locksButton), [safe] (int r)
    {
        if (safe == nullptr || r == 0) return;
        auto& pr = safe->proc;
        if (r == 100 || r == 101)
            for (int g = 0; g < SirenProcessor::kNumGroups; ++g) pr.setGroupLocked (g, r == 100);
        else
            pr.setGroupLocked (r - 1, ! pr.isGroupLocked (r - 1));
        safe->refresh();
    });
}

void HeaderBar::showSettingsMenu()
{
    auto& theme = Theme::get();
    juce::PopupMenu menu;

    juce::PopupMenu intensity;
    const float now = theme.intensity();
    intensity.addItem (1, "Calm (default)", true, now < 0.4f);
    intensity.addItem (2, "Lively", true, now >= 0.4f && now < 0.8f);
    intensity.addItem (3, "Full (more spray and foam)", true, now >= 0.8f);
    menu.addSubMenu ("Visual intensity", intensity);

    juce::PopupMenu latencyMenu;
    latencyMenu.addItem (10, "Studio (15 ms): the most accurate tracking", true, ! proc.isLiveLatency());
    latencyMenu.addItem (11, "Live (3 ms): for singing through Siren while recording", true, proc.isLiveLatency());
    menu.addSubMenu ("Latency", latencyMenu);
    menu.addItem (28, "Multi-Out (each voice and layer on its own output)", true, proc.isMultiOut());
    {
        auto* mo = proc.getState().getParameter (pid::midiOut);
        menu.addItem (29, "MIDI Out (the harmonies as MIDI notes)", true, mo != nullptr && mo->getValue() > 0.5f);   // 1.3.0
    }

    auto* variation = ctx.param (pid::seed);
    const int currentVariation = juce::roundToInt (variation->convertFrom0to1 (variation->getValue()));
    juce::PopupMenu variationMenu;
    for (int v = 1; v <= 12; ++v) variationMenu.addItem (100 + v, "Variation " + juce::String (v), true, currentVariation == v);
    menu.addSubMenu ("Variation (another take of the same humanize and drift)", variationMenu);

    menu.addSeparator();
    menu.addItem (27, "Mix Lock (presets keep the Mix)", true, proc.isMixLocked());
    auto* shield = ctx.param (pid::heatShield);
    menu.addItem (25, "Heat Shield (output limiter)", true, shield->getValue() >= 0.5f);

    menu.addSeparator();
    juce::PopupMenu linkMenu;
    const int link = proc.getLinkChannel();
    for (int c = 1; c <= 4; ++c)
        linkMenu.addItem (50 + c, "Channel " + juce::String (c) + (c == 1 ? " (default)" : ""), true, link == c);
    linkMenu.addItem (50, "Off (sidechain only)", true, link == 0);
    menu.addSubMenu ("Beat Link (hear the beat from Siren Link)", linkMenu);
    menu.addItem (33, "Clear the Chord Map (the chords learned for this song)");
    menu.addSeparator();
    menu.addItem (32, "MIDI notes drive MIDI Chord and MIDI Notes modes", false);
    menu.addItem (30, "Clear all MIDI assignments");
    menu.addItem (31, "Cancel MIDI learn", ctx.midi.learningParam() >= 0);
    menu.addSeparator();
    menu.addItem (34, "Using Siren in Serato Studio...");
    menu.addItem (35, "Host readout (what this host sends Siren)...");
    menu.addSeparator();
    menu.addItem (40, aboutText(), false);

    juce::Component::SafePointer<HeaderBar> safe (this);
    menu.showMenuAsync (juce::PopupMenu::Options().withTargetComponent (&settingsButton), [safe] (int r)
    {
        if (safe == nullptr || r == 0) return;
        auto& self = *safe;
        auto setValue = [&self] (const char* id, float plain)
        {
            auto* p = self.ctx.param (id);
            p->beginChangeGesture();
            p->setValueNotifyingHost (p->convertTo0to1 (plain));
            p->endChangeGesture();
        };
        if (r == 1) Theme::get().setIntensity (0.25f);
        else if (r == 2) Theme::get().setIntensity (0.6f);
        else if (r == 3) Theme::get().setIntensity (1.0f);
        else if (r == 10 || r == 11) self.proc.setLiveLatency (r == 11);
        else if (r == 33) self.proc.clearChordMap();
        else if (r >= 50 && r <= 54) self.proc.setLinkChannel (r - 50);
        else if (r >= 101 && r <= 112) setValue (pid::seed, (float) (r - 100));
        else if (r == 25)
        {
            auto* p = self.ctx.param (pid::heatShield);
            p->beginChangeGesture();
            p->setValueNotifyingHost (p->getValue() >= 0.5f ? 0.0f : 1.0f);
            p->endChangeGesture();
        }
        else if (r == 27) self.proc.setMixLocked (! self.proc.isMixLocked());
        else if (r == 28) self.proc.setMultiOut (! self.proc.isMultiOut());
        else if (r == 29)
            if (auto* mo = self.proc.getState().getParameter (pid::midiOut))
            {
                mo->beginChangeGesture();
                mo->setValueNotifyingHost (mo->getValue() > 0.5f ? 0.0f : 1.0f);
                mo->endChangeGesture();
            }
        else if (r == 30) self.ctx.midi.clearAll();
        else if (r == 31) self.ctx.midi.cancelLearning();
        else if (r == 34) self.showSeratoGuide();
        else if (r == 35) self.showHostReadout();
        if (self.onThemeChange) self.onThemeChange();
    });
}
void HeaderBar::showSeratoGuide()
{
    juce::AlertWindow::showMessageBoxAsync (juce::MessageBoxIconType::NoIcon, "Using Siren in Serato Studio",
        "1. Put Siren in an FX slot of what you want harmonized: the vocal's Audio Track, or an "
        "Instrument, Sample or Plugin Deck (Follow: Beat).\n"
        "2. Give Siren the chords: put Siren Link in an FX slot of the deck or Audio Track that plays "
        "them (keys, a chord sample, the full beat). Use one Siren Link per channel.\n"
        "3. Play. The chord screen says BEAT FROM SIREN LINK 1.\n\n"
        "Do not put Siren Link on the Master track: it would hear the vocal and Siren's own harmonies.\n\n"
        "If you route a deck into Siren's sidechain instead, pick the one that plays the chords. Drums alone "
        "have no notes: Siren then follows the key it hears in the vocal, and the chord screen says "
        "Drums only. A sidechain with drums only never outranks Siren Link.\n\n"
        "Both plug-ins use Link channel 1 unless you change it (Siren: Settings > Beat Link; Siren Link: its "
        "channel buttons). For an exact key from the first note, set Key in the Harmony panel.\n\n"
        "Serato Studio sends no MIDI to effects, so MIDI Chord and MIDI Notes have nothing to follow there: "
        "use Beat or Key.",
        "OK", this);
}

void HeaderBar::showHostReadout()
{
    // COPY REPORT copies the report as it stands now; REFRESH reads it again.
    const auto report = proc.hostReport();
    auto* w = new juce::AlertWindow ("Host readout", report, juce::MessageBoxIconType::NoIcon, this);
    w->addButton ("COPY REPORT", 1);
    w->addButton ("REFRESH", 2);
    w->addButton ("CLOSE", 0, juce::KeyPress (juce::KeyPress::escapeKey));
    juce::Component::SafePointer<HeaderBar> safe (this);
    w->enterModalState (true, juce::ModalCallbackFunction::create ([safe, report] (int r)
    {
        if (safe == nullptr) return;
        if (r == 1) juce::SystemClipboard::copyTextToClipboard (report);
        else if (r == 2) safe->showHostReadout();
    }), true);
}
} // namespace siren::ui
