#include "LinkProcessor.h"
#include "LinkEditor.h"

#include <cstdlib>

SirenLinkProcessor::SirenLinkProcessor()
    : AudioProcessor (BusesProperties()
                          .withInput  ("Input",  juce::AudioChannelSet::stereo(), true)
                          .withOutput ("Output", juce::AudioChannelSet::stereo(), true))
{
    addParameter (channelParam = new juce::AudioParameterChoice (
                      juce::ParameterID { "channel", 1 }, "Link Channel", juce::StringArray { "Off", "1", "2", "3", "4" }, 1));

    // SIREN_LINK_REGION overrides the region name (tests); a failure only disables sending.
    if (const char* region = std::getenv ("SIREN_LINK_REGION")) map.open (region);
    else map.open();
    status.mapped.store (map.isOpen());
}

SirenLinkProcessor::~SirenLinkProcessor() = default;

bool SirenLinkProcessor::isBusesLayoutSupported (const BusesLayout& layouts) const
{
    const auto out = layouts.getMainOutputChannelSet();
    if (out != juce::AudioChannelSet::stereo() && out != juce::AudioChannelSet::mono()) return false;
    return layouts.getMainInputChannelSet() == out;
}

void SirenLinkProcessor::prepareToPlay (double sampleRate, int)
{
    sender.prepare (sampleRate);
    listener.prepare (sampleRate);
    status.processing.store (false);
    setLatencySamples (0);
}

void SirenLinkProcessor::releaseResources()
{
    // The host stopped running this instance: let another Siren Link take the channel at once.
    sender.release();
    status.processing.store (false);
}

void SirenLinkProcessor::setChannel (int channel)
{
    *channelParam = juce::jlimit (0, siren::link::kChannels, channel);   // tells the host
}

void SirenLinkProcessor::processBlock (juce::AudioBuffer<float>& buffer, juce::MidiBuffer&)
{
    juce::ScopedNoDenormals noDenormals;
    const int n = buffer.getNumSamples();
    const int channels = getTotalNumInputChannels();
    if (n == 0 || channels == 0) return;
    for (int c = channels; c < buffer.getNumChannels(); ++c) buffer.clear (c, 0, n);

    // The beat passes through untouched; it is only read here.
    const float* l = buffer.getReadPointer (0);
    const float* r = channels > 1 ? buffer.getReadPointer (1) : nullptr;

    siren::link::Sender::Status state = siren::link::Sender::Status::Off;
    if (const int want = getChannel(); want == 0)
        sender.release();   // Off: the channel is free for another Siren Link at once
    else
    {
        if (want != sender.getChannel()) sender.setChannel (want);
        state = sender.write (l, r, n);
    }

    // Display: the beat's level and the chord it plays (in small chunks, no allocation).
    float peak = 0.0f;
    for (int i = 0; i < n; i += 256)
    {
        float mono[256];
        const int len = std::min (256, n - i);
        for (int k = 0; k < len; ++k)
        {
            mono[k] = 0.5f * (l[i + k] + (r != nullptr ? r[i + k] : l[i + k]));
            peak = std::max (peak, std::abs (mono[k]));
        }
        listener.push (mono, len);
    }

    constexpr auto rl = std::memory_order_relaxed;
    status.state.store ((int) state, rl);
    status.listeners.store (sender.listeners(), rl);
    if (peak > status.peak.load (rl)) status.peak.store (peak, rl);
    const auto& reading = listener.reading();
    status.chord.store (reading.signal ? reading.chord : 0, rl);
    status.drumsOnly.store (reading.signal && ! reading.tonal, rl);
    status.processing.store (true, rl);
}

juce::AudioProcessorEditor* SirenLinkProcessor::createEditor()
{
    return new SirenLinkEditor (*this);
}

void SirenLinkProcessor::getStateInformation (juce::MemoryBlock& destData)
{
    juce::XmlElement xml ("SirenLink");
    xml.setAttribute ("version", JucePlugin_VersionString);
    xml.setAttribute ("channel", getChannel());
    copyXmlToBinary (xml, destData);
}

void SirenLinkProcessor::setStateInformation (const void* data, int sizeInBytes)
{
    if (auto xml = getXmlFromBinary (data, sizeInBytes))
        if (xml->hasTagName ("SirenLink"))
        {
            setChannel (xml->getIntAttribute ("channel", 1));   // 0 = Off
            // Tell the host to re-read the parameter value (CLAP: a values rescan), as Siren does.
            updateHostDisplay (ChangeDetails().withProgramChanged (true));
        }
}

#if ! defined(SIREN_LINK_NO_ENTRY)
juce::AudioProcessor* JUCE_CALLTYPE createPluginFilter()
{
    return new SirenLinkProcessor();
}
#endif
