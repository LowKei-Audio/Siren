#pragma once
// Siren Link (1.1.0): the companion that carries the beat to Siren without sidechain
// routing. Load it on the track, deck or pads that play the beat. The audio passes
// through untouched (zero latency) and is shared with every Siren in the session on
// Link channel 1..4 (see Link/BeatLink.h). It exists because Serato Studio cannot feed
// a plug-in's sidechain; it works the same in every other host.
//
// The screen shows the channel, whether it is sending (or another Siren Link holds the
// channel), how many Sirens are listening, the beat's level and the chord it hears (a
// local ChordListener, display only: Siren does its own listening).
//
// One parameter, the Link channel: Off or 1..4 (default 1), saved with the session. Off
// stops sharing without removing the plug-in (two decks in a transition: switch the one
// going out to Off). Changing it moves no audio. It is a normal host parameter because a
// plug-in with no parameters trips a divide-by-zero bug in clap-validator 0.4.1.

#include "DSP/ChordListener.h"
#include "Link/BeatLink.h"

#include <juce_audio_processors/juce_audio_processors.h>

#include <atomic>

class SirenLinkProcessor final : public juce::AudioProcessor
{
public:
    SirenLinkProcessor();
    ~SirenLinkProcessor() override;

    void prepareToPlay (double sampleRate, int samplesPerBlock) override;
    void releaseResources() override;
    bool isBusesLayoutSupported (const BusesLayout& layouts) const override;
    void processBlock (juce::AudioBuffer<float>&, juce::MidiBuffer&) override;
    using AudioProcessor::processBlock;

    juce::AudioProcessorEditor* createEditor() override;
    bool hasEditor() const override { return true; }

    const juce::String getName() const override { return "Siren Link"; }
    bool   acceptsMidi() const override  { return false; }
    bool   producesMidi() const override { return false; }
    bool   isMidiEffect() const override { return false; }
    double getTailLengthSeconds() const override { return 0.0; }

    int  getNumPrograms() override { return 1; }
    int  getCurrentProgram() override { return 0; }
    void setCurrentProgram (int) override {}
    const juce::String getProgramName (int) override { return "Default"; }
    void changeProgramName (int, const juce::String&) override {}

    void getStateInformation (juce::MemoryBlock& destData) override;
    void setStateInformation (const void* data, int sizeInBytes) override;

    /** 0 = Off, 1..4. Message thread for setChannel; getChannel is safe anywhere (an atomic
        read). The audio thread applies a new channel at its next block. */
    int  getChannel() const noexcept { return channelParam->getIndex(); }
    void setChannel (int channel);

    /** What the screen shows (written by the audio thread). */
    struct Status
    {
        std::atomic<int> state { 0 };          // link::Sender::Status (Off when the channel is Off)
        std::atomic<int> listeners { 0 };
        std::atomic<float> peak { 0.0f };      // max-hold, taken by the editor
        std::atomic<int> chord { 0 };          // what the beat plays (Theory.h chord id)
        std::atomic<bool> drumsOnly { false }; // 1.1.1: sound, but no notes (no chords to send)
        std::atomic<bool> processing { false };// at least one block since prepare
        std::atomic<bool> mapped { false };    // the shared region is open
    } status;

private:
    siren::link::Mapping map;
    siren::link::Sender sender { map };   // after map: destroyed first (it releases the channel)
    siren::ChordListener listener;
    juce::AudioParameterChoice* channelParam = nullptr;   // owned by the processor

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (SirenLinkProcessor)
};
