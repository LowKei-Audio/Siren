#include "ModuleViews.h"
#include "Params/ParameterIDs.h"

namespace siren::ui
{
namespace
{
    const juce::Colour kScreenText { 0xffeae6ff }, kScreenDim { 0xffb7b2d6 }, kGrid { 0xff1a1830 };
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

// --- ChordRibbon ------------------------------------------------------------------------------
void ChordRibbon::paint (juce::Graphics& g)
{
    auto r = getLocalBounds().toFloat();
    Theme::get().drawScreen (g, r);
    r = r.reduced (12.0f, 6.0f);

    static const char* sources[] = { "", "HEARD IN THE BEAT", "FROM THE CHORD MAP", "FROM MIDI", "FROM THE KEY" };
    const auto follow = (Follow) tm.follow;
    const bool chordMode = follow == Follow::Beat || follow == Follow::MidiChord;

    // Big chord name (or the mode when there is no chord to show), flashing briefly on a change.
    const float flash = juce::jlimit (0.0f, 1.0f, 1.0f - (float) (tm.time - tm.chordChangedAt) * 3.0f);
    juce::String big;
    if (follow == Follow::Fixed) big = "FIXED";
    else if (follow == Follow::MidiNotes) big = "MIDI";
    else if (follow == Follow::Key || tm.chord <= 0) big = tm.key >= 0 ? juce::String (noteName (keyRoot (tm.key))) + (keyMinor (tm.key) ? "m" : "") : "-";
    else big = chordName (tm.chord);
    auto left = r.removeFromLeft (juce::jmin (150.0f, r.getWidth() * 0.32f));
    g.setColour (kScreenText.interpolatedWith (juce::Colour (0xff59f0d2), 0.45f + 0.55f * flash));
    g.setFont (Theme::titleFont (juce::jmin (34.0f, left.getHeight() * 0.8f)));
    g.drawFittedText (big, left.toNearestInt(), juce::Justification::centredLeft, 1, 0.7f);

    // Source, key and tuning.
    auto lines = r;
    const float lh = lines.getHeight() / 2.0f;
    auto top = lines.removeFromTop (lh), bottom = lines;
    g.setFont (Theme::labelFont (11.5f));
    juce::String what;
    if (follow == Follow::Fixed) what = "PARALLEL SHIFTS (EACH VOICE'S SHIFT)";
    else if (follow == Follow::MidiNotes) what = tm.chordSource == (int) ChordSource::Midi ? "SINGING THE NOTES YOU HOLD" : "HOLD MIDI NOTES TO SING THEM";
    else if (follow == Follow::Key) what = "SCALE STEPS IN THE KEY";
    else what = juce::String (sources[juce::jlimit (0, 4, tm.chordSource)]);
    if (tm.chordSource == (int) ChordSource::Beat && tm.linkInUse) what << " (SIREN LINK " << tm.linkChannel << ")";
    g.setColour (kScreenText);
    g.drawText (what, top, juce::Justification::centredLeft);

    // 1.0.1: after 4 s of playback with nothing arriving, say what Siren is doing instead of
    // asking for something the host may never send (Serato Studio sends effects no sidechain
    // audio and no MIDI). 1.1.0: the beat can come from Siren Link instead, so say how.
    // Purely text: the sound is the same either way.
    constexpr float kQuietHint = 4.0f;
    constexpr int kLinkRateMismatch = 3;   // link::Reader::Status::RateMismatch
    const juce::String keyText = tm.key >= 0 ? " (" + juce::String (keyName (tm.key)).toUpperCase() + ")" : juce::String();
    const juce::String linkName = "Siren Link " + juce::String (tm.linkChannel);
    juce::String info;
    if (follow == Follow::Beat && tm.sideSignal && ! tm.beatTonal && tm.chordSource == (int) ChordSource::Map)
        info = "Drums only (no notes): playing the Chord Map";
    else if (follow == Follow::Beat && tm.sideSignal && ! tm.beatTonal)
        info = "Drums only (no notes): following the vocal's key" + keyText + ". Put Siren Link on the chords";
    else if (follow == Follow::Beat && ! tm.sideSignal && tm.chordSource == (int) ChordSource::Map)
        info = "Beat quiet: playing the Chord Map";
    else if (follow == Follow::Beat && ! tm.sideSignal && tm.linkStatus == kLinkRateMismatch)
        info = linkName + " runs at another sample rate: using the key meanwhile";
    else if (follow == Follow::Beat && ! tm.sideSignal && tm.linkInUse)
        info = linkName + " is connected: play the beat";
    else if (follow == Follow::Beat && ! tm.sideSignal && tm.sideConnected && tm.sideQuietSeconds >= kQuietHint)
        info = "No beat heard: following the vocal's key" + keyText + ". Put Siren Link on the beat, or set Key";
    else if (follow == Follow::Beat && ! tm.sideSignal)
        info = tm.sideConnected ? "No beat heard yet: play the beat"
                                : "Put Siren Link on the beat, or route it into the sidechain (using the key meanwhile)";
    else if ((follow == Follow::MidiChord || follow == Follow::MidiNotes) && tm.midiNotesSeen == 0 && tm.midiQuietSeconds >= kQuietHint)
        info = "No MIDI arriving (some hosts send effects none): try Follow Beat or Key";
    else if (follow == Follow::MidiChord && tm.chordSource != (int) ChordSource::Midi)
        info = "Hold a chord on MIDI (using the key meanwhile)";
    else
    {
        info = "KEY " + juce::String (keyName (tm.key)).toUpperCase();
        if (follow == Follow::Beat && std::abs (tm.tuningCents) >= 3.0f)
            info << "   |   BEAT TUNED " << (tm.tuningCents > 0.0f ? "+" : "") << juce::String (juce::roundToInt (tm.tuningCents)) << " CENTS";
        if (follow == Follow::Beat && tm.chordSource == (int) ChordSource::Map && tm.liveChord > 0 && tm.liveChord != tm.chord)
            info << "   |   HEARING " << juce::String (chordName (tm.liveChord));
        if (follow == Follow::Beat && tm.linkInUse)
            info << "   |   BEAT FROM SIREN LINK " << tm.linkChannel;
    }
    const bool noMidiHint = (follow == Follow::MidiChord || follow == Follow::MidiNotes) && tm.midiNotesSeen == 0 && tm.midiQuietSeconds >= kQuietHint;
    g.setColour ((chordMode && ! tm.sideSignal && follow == Follow::Beat) || noMidiHint ? juce::Colour (0xffffc46b) : kScreenDim);
    g.setFont (Theme::labelFont (11.0f));
    g.drawFittedText (info, bottom.toNearestInt(), juce::Justification::centredLeft, 1, 0.8f);
}

// --- ChordMapLane ------------------------------------------------------------------------------
void ChordMapLane::paint (juce::Graphics& g)
{
    auto r = getLocalBounds().toFloat();
    Theme::get().drawScreen (g, r);
    r = r.reduced (6.0f, 4.0f);
    const auto& p = pal();

    // Four bars either side of the vocal's song position (4/4 assumed for the bar lines).
    constexpr double kBeatsShown = 32.0;
    const double centre = tm.ppq;
    const double start = centre - kBeatsShown * 0.5;
    const float pxPerBeat = r.getWidth() / (float) kBeatsShown;
    auto xOf = [&] (double ppq) { return r.getX() + (float) (ppq - start) * pxPerBeat; };

    // Bar lines.
    g.setColour (kGrid.brighter (0.4f));
    for (double b = std::ceil (start / 4.0) * 4.0; b < start + kBeatsShown; b += 4.0)
        if (b >= 0.0) g.drawVerticalLine ((int) xOf (b), r.getY(), r.getBottom());

    // Learned chords: one block per run of equal slots, named at its start.
    const int s0 = juce::jmax (0, (int) std::floor (start * ChordMap::kSlotsPerBeat));
    const int s1 = (int) std::ceil ((start + kBeatsShown) * ChordMap::kSlotsPerBeat);
    int runStart = s0, runChord = map.chordAtSlot (s0);
    g.setFont (Theme::labelFont (11.0f));
    auto flush = [&] (int endSlot)
    {
        if (runChord <= 0) return;
        const float x0 = xOf ((double) runStart / ChordMap::kSlotsPerBeat), x1 = xOf ((double) endSlot / ChordMap::kSlotsPerBeat);
        auto box = juce::Rectangle<float> (x0, r.getY() + 3.0f, juce::jmax (1.0f, x1 - x0 - 1.0f), r.getHeight() - 6.0f).getIntersection (r);
        if (box.getWidth() <= 0.0f) return;
        const auto col = chordIsMinor (runChord) ? p.magenta : p.teal;
        g.setColour (col.withAlpha (0.28f));
        g.fillRoundedRectangle (box, 3.0f);
        g.setColour (col.withAlpha (0.8f));
        g.drawRoundedRectangle (box, 3.0f, 1.0f);
        if (box.getWidth() > 18.0f)
        {
            g.setColour (kScreenText);
            g.drawText (chordName (runChord), box.reduced (4.0f, 0.0f), juce::Justification::centredLeft, true);
        }
    };
    for (int s = s0 + 1; s <= s1; ++s)
    {
        const int c = map.chordAtSlot (s);
        if (c != runChord || s == s1) { flush (s); runStart = s; runChord = c; }
    }

    // Playhead.
    const float px = xOf (centre);
    g.setColour (tm.playing ? juce::Colour (0xffffc46b) : kScreenDim);
    g.fillRect (px - 1.0f, r.getY(), 2.0f, r.getHeight());

    if (tm.mapSlots == 0)
    {
        g.setColour (kScreenDim);
        g.setFont (Theme::labelFont (11.0f));
        g.drawText ((Follow) tm.follow == Follow::Beat ? "Play the song: Siren writes the chords it hears here, then reads them ahead"
                                                       : "The Chord Map is used in Beat mode",
                    r, juce::Justification::centred);
    }
}

// --- MeterStrip --------------------------------------------------------------------------------
void MeterStrip::paint (juce::Graphics& g)
{
    const auto& p = pal();
    auto r = getLocalBounds().toFloat();
    const float rowH = r.getHeight() / 5.0f;
    auto meter = [&] (const juce::String& label, float db, juce::Colour c)
    {
        auto row = r.removeFromTop (rowH).reduced (0.0f, 2.0f);
        g.setColour (p.textDim);
        g.setFont (Theme::labelFont (10.5f));
        g.drawText (label, row.removeFromLeft (46.0f), juce::Justification::centredLeft);
        Theme::get().drawScreen (g, row);
        auto bar = row.reduced (2.0f);
        g.setColour (c);
        g.fillRect (bar.withWidth (bar.getWidth() * juce::jlimit (0.0f, 1.0f, (db + 60.0f) / 66.0f)));
    };
    auto reduction = [&] (const juce::String& label, float db, juce::Colour c)
    {
        auto row = r.removeFromTop (rowH).reduced (0.0f, 2.0f);
        g.setColour (p.textDim);
        g.setFont (Theme::labelFont (10.5f));
        g.drawText (label, row.removeFromLeft (46.0f), juce::Justification::centredLeft);
        Theme::get().drawScreen (g, row);
        auto bar = row.reduced (2.0f);
        const float w = bar.getWidth() * juce::jlimit (0.0f, 1.0f, -db / 18.0f);
        g.setColour (c);
        g.fillRect (bar.withX (bar.getRight() - w).withWidth (w));
    };
    meter ("VOCAL", tm.inDb, p.teal);
    meter ("BEAT", tm.sideDb, p.violet);
    meter ("OUT", tm.outDb, p.gold);
    reduction ("GLUE", tm.glueDb, p.fire);
    reduction ("SHIELD", tm.shieldDb, p.red);
}

} // namespace siren::ui
