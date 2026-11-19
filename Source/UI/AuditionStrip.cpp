#include "AuditionStrip.h"

namespace siren::ui
{
AuditionStrip::AuditionStrip (AuditionPlayer& p, const juce::String& r, juce::Colour a) : player (p), role (r), accent (a)
{
    for (auto* b : { &loadButton, &playButton, &loopButton }) addAndMakeVisible (b);
    loadButton.setTooltip ("Open a " + role.toLowerCase() + " file (WAV, AIFF, FLAC, OGG, MP3). You can also drop a file on the window.");
    playButton.setTooltip ("Play or stop the " + role.toLowerCase());
    loopButton.setTooltip ("Loop the " + role.toLowerCase());
    playButton.setColour (juce::TextButton::buttonOnColourId, pal().teal);
    loopButton.setColour (juce::TextButton::buttonOnColourId, pal().cyan);

    loadButton.onClick = [this]
    {
        chooser = std::make_unique<juce::FileChooser> ("Open a " + role.toLowerCase() + " file", juce::File(), AuditionPlayer::wildcard());
        juce::Component::SafePointer<AuditionStrip> safe (this);
        chooser->launchAsync (juce::FileBrowserComponent::openMode | juce::FileBrowserComponent::canSelectFiles, [safe] (const juce::FileChooser& fc)
        {
            if (safe != nullptr && fc.getResult() != juce::File()) safe->loadFile (fc.getResult());
        });
    };
    playButton.onClick = [this] { player.setPlaying (! player.isPlaying()); if (! player.hasClip()) loadButton.triggerClick(); refresh(); };
    loopButton.onClick = [this] { player.setLooping (! player.isLooping()); refresh(); };
    setTitle (role + " player");
    refresh();
}

void AuditionStrip::loadFile (const juce::File& file)
{
    message = player.load (file);
    if (message.isEmpty() && player.wasTruncated()) message = "Long file: the first 4 minutes are loaded.";
    refresh();
}

void AuditionStrip::refresh()
{
    playButton.setButtonText (player.isPlaying() ? "STOP" : "PLAY");
    playButton.setToggleState (player.isPlaying(), juce::dontSendNotification);
    loopButton.setToggleState (player.isLooping(), juce::dontSendNotification);
    repaint (info.toNearestInt().expanded (2));
}

void AuditionStrip::resized()
{
    auto r = getLocalBounds();
    tag = r.removeFromLeft (50).toFloat();
    loadButton.setBounds (r.removeFromLeft (52));
    r.removeFromLeft (4);
    playButton.setBounds (r.removeFromLeft (52));
    r.removeFromLeft (4);
    loopButton.setBounds (r.removeFromLeft (50));
    r.removeFromLeft (8);
    info = r.toFloat();
}

void AuditionStrip::paint (juce::Graphics& g)
{
    g.setColour (accent);
    g.setFont (Theme::labelFont (11.0f));
    g.drawText (role.toUpperCase(), tag, juce::Justification::centredLeft);
    Theme::get().drawScreen (g, info);
    const auto inner = info.reduced (3.0f);
    if (player.hasClip())
    {
        g.setColour (accent.withAlpha (0.35f));
        g.fillRoundedRectangle (inner.withWidth (inner.getWidth() * juce::jlimit (0.0f, 1.0f, player.getProgress())), 3.0f);
    }
    g.setColour (juce::Colour (0xfff0edff));   // inside the dark display
    g.setFont (Theme::labelFont (10.5f));
    const auto text = message.isNotEmpty() ? message
                    : player.hasClip() ? player.getClipName()
                    : role == "Beat" ? juce::String ("Drop a beat here: Siren follows its chords")
                                     : juce::String ("Drop a vocal here (no mic needed)");
    g.drawFittedText (text, inner.reduced (6.0f, 0.0f).toNearestInt(), juce::Justification::centredLeft, 1, 0.8f);
}
} // namespace siren::ui
