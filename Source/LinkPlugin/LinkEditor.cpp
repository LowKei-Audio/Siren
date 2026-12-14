#include "LinkEditor.h"
#include "DSP/Theory.h"

using siren::ui::Theme;
using siren::link::Sender;

SirenLinkEditor::SirenLinkEditor (SirenLinkProcessor& p)
    : AudioProcessorEditor (p), proc (p)
{
    Theme::get().setDark (juce::Desktop::getInstance().isDarkModeActive());
    lnf.refreshColours();
    setLookAndFeel (&lnf);

    for (int c = 0; c <= 4; ++c)
    {
        auto& b = channelButtons[(size_t) c];
        b.setButtonText (c == 0 ? juce::String ("OFF") : juce::String (c));
        b.setClickingTogglesState (false);
        b.setTooltip (c == 0 ? juce::String ("Stop sharing this beat (Siren Link stays loaded)")
                             : "Send the beat on Link " + juce::String (c) + " (Siren: Settings > Beat Link > Channel " + juce::String (c) + ")");
        b.onClick = [this, c] { proc.setChannel (c); updateButtons(); };
        addAndMakeVisible (b);
    }
    updateButtons();

    setResizable (true, true);
    setResizeLimits (kCanvasW * 3 / 4, kCanvasH * 3 / 4, kCanvasW * 2, kCanvasH * 2);
    getConstrainer()->setFixedAspectRatio ((double) kCanvasW / (double) kCanvasH);
    setSize (kCanvasW, kCanvasH);
    juce::Desktop::getInstance().addDarkModeSettingListener (this);
    startTimerHz (15);
}

SirenLinkEditor::~SirenLinkEditor()
{
    stopTimer();
    juce::Desktop::getInstance().removeDarkModeSettingListener (this);
    setLookAndFeel (nullptr);
}

void SirenLinkEditor::updateButtons()
{
    const auto& pal = siren::ui::pal();
    for (int c = 0; c <= 4; ++c)
    {
        auto& b = channelButtons[(size_t) c];
        b.setToggleState (proc.getChannel() == c, juce::dontSendNotification);
        b.setColour (juce::TextButton::buttonOnColourId, pal.violet);
    }
}

void SirenLinkEditor::darkModeSettingChanged()
{
    Theme::get().setDark (juce::Desktop::getInstance().isDarkModeActive());
    lnf.refreshColours();
    updateButtons();
    repaint();
}

void SirenLinkEditor::timerCallback()
{
    // Peak: max-hold from the audio thread, falling ~20 dB per second on screen.
    const float pk = proc.status.peak.exchange (0.0f, std::memory_order_relaxed);
    peakShown = juce::jmax (pk, peakShown * 0.86f);
    updateButtons();
    repaint();
}

juce::String SirenLinkEditor::statusLine() const
{
    const int ch = proc.getChannel();
    if (! proc.status.mapped.load()) return "Shared memory unavailable: Siren Link cannot send";
    if (ch == 0) return "Off: not sharing this beat";
    if (! proc.status.processing.load()) return "Ready on Link " + juce::String (ch) + ": play the beat";
    switch ((Sender::Status) proc.status.state.load())
    {
        case Sender::Status::Sending:     return "Sending the beat on Link " + juce::String (ch);
        case Sender::Status::Busy:        return "Link " + juce::String (ch) + " is used by another Siren Link: pick another channel";
        case Sender::Status::Off:         return "Off: not sharing this beat";
        case Sender::Status::Unavailable: break;
    }
    return "Shared memory unavailable: Siren Link cannot send";
}

juce::String SirenLinkEditor::listenersLine() const
{
    const int ch = proc.getChannel();
    if (ch == 0) return "Pick a channel to share the beat with Siren again";
    if (! proc.status.processing.load() || (Sender::Status) proc.status.state.load() != Sender::Status::Sending)
        return "Siren on any vocal hears the beat on its Beat Link channel (default 1)";
    const int n = proc.status.listeners.load();
    if (proc.status.drumsOnly.load()) return "This part has no notes: put Siren Link on a part that plays the chords";
    if (n == 0) return "No Siren listening yet (in Siren: Settings > Beat Link > Channel " + juce::String (ch) + ")";
    return "Heard by " + juce::String (n) + (n == 1 ? " Siren" : " Sirens");
}

void SirenLinkEditor::resized()
{
    const float s = (float) getWidth() / (float) kCanvasW;
    for (int c = 0; c <= 4; ++c)
        channelButtons[(size_t) c].setBounds (juce::Rectangle<float> (c == 0 ? 268.0f : 284.0f + 45.0f * (float) c, 28.0f, c == 0 ? 52.0f : 40.0f, 34.0f)
                                                      .transformedBy (juce::AffineTransform::scale (s)).toNearestInt());
}

void SirenLinkEditor::paint (juce::Graphics& g)
{
    const auto& pal = siren::ui::pal();
    g.fillAll (pal.background);
    g.addTransform (juce::AffineTransform::scale ((float) getWidth() / (float) kCanvasW));

    // Header: the Siren mark, the name, the channel selector's label.
    Theme::drawLogoMark (g, { 18.0f, 20.0f, 44.0f, 44.0f }, pal.magenta, pal.violet);
    g.setColour (pal.title);
    g.setFont (Theme::titleFont (24.0f));
    g.drawText ("SIREN LINK", juce::Rectangle<float> (72.0f, 18.0f, 190.0f, 28.0f), juce::Justification::centredLeft);
    g.setColour (pal.textDim);
    g.setFont (Theme::labelFont (12.0f));
    g.drawText ("LOWKEI AUDIO  |  FOR SIREN", juce::Rectangle<float> (72.0f, 44.0f, 190.0f, 18.0f), juce::Justification::centredLeft);
    g.drawText ("CHANNEL", juce::Rectangle<float> (268.0f, 8.0f, 200.0f, 16.0f), juce::Justification::centredLeft);

    // The screen.
    const juce::Rectangle<float> screen (18.0f, 80.0f, 484.0f, 160.0f);
    Theme::get().drawScreen (g, screen);
    auto r = screen.reduced (18.0f, 14.0f);

    const auto state = (Sender::Status) proc.status.state.load();
    const bool sending = proc.status.mapped.load() && proc.status.processing.load() && state == Sender::Status::Sending;
    const bool off = proc.getChannel() == 0;
    const bool problem = ! off && (! proc.status.mapped.load() || (proc.status.processing.load() && state != Sender::Status::Sending));
    g.setColour (problem ? juce::Colour (0xffffc46b) : sending ? juce::Colour (0xff59f0d2) : juce::Colour (0xffeae6ff));
    g.setFont (Theme::titleFont (18.0f));
    g.drawFittedText (statusLine(), r.removeFromTop (30.0f).toNearestInt(), juce::Justification::centredLeft, 1, 0.75f);

    g.setColour (juce::Colour (0xffd8d4f0));
    g.setFont (Theme::labelFont (13.0f));
    g.drawFittedText (listenersLine(), r.removeFromTop (26.0f).toNearestInt(), juce::Justification::centredLeft, 1, 0.8f);

    r.removeFromTop (16.0f);
    auto row = r.removeFromTop (40.0f);

    // Beat level (dBFS from -60 to 0).
    g.setColour (juce::Colour (0xffd8d4f0));
    g.setFont (Theme::labelFont (12.0f));
    g.drawText ("BEAT", row.removeFromLeft (44.0f), juce::Justification::centredLeft);
    auto meter = row.removeFromLeft (230.0f).withSizeKeepingCentre (230.0f, 12.0f);
    g.setColour (juce::Colour (0xff1a1830));
    g.fillRoundedRectangle (meter, 4.0f);
    const float db = juce::Decibels::gainToDecibels (peakShown, -60.0f);
    const float fill = juce::jlimit (0.0f, 1.0f, (db + 60.0f) / 60.0f);
    g.setColour (juce::Colour (0xffa99cff));
    g.fillRoundedRectangle (meter.withWidth (meter.getWidth() * fill), 4.0f);

    // The chord the beat plays.
    const int chord = proc.status.chord.load();
    g.setColour (juce::Colour (0xffd8d4f0));
    g.setFont (Theme::labelFont (12.0f));
    auto chordArea = row.reduced (12.0f, 0.0f);
    g.drawText ("HEARING", chordArea.removeFromLeft (70.0f), juce::Justification::centredRight);
    g.setColour (juce::Colour (0xff59f0d2));
    g.setFont (Theme::titleFont (26.0f));
    const bool drums = proc.status.drumsOnly.load();
    if (drums) { g.setColour (juce::Colour (0xffffc46b)); g.setFont (Theme::titleFont (15.0f)); }
    g.drawText (chord > 0 ? juce::String (siren::chordName (chord)) : drums ? juce::String ("DRUMS ONLY") : juce::String ("-"),
                chordArea.withTrimmedLeft (10.0f), juce::Justification::centredLeft);

    // Footer.
    g.setColour (pal.textDim);
    g.setFont (Theme::labelFont (12.5f));
    g.drawFittedText ("Siren on any vocal hears this beat's chords: no sidechain routing needed.\n"
                      "The beat passes through untouched.",
                      juce::Rectangle<int> (18, 248, 484, 44), juce::Justification::centredLeft, 2, 0.8f);
}
