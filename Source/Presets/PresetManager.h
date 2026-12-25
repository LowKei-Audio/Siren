#pragma once
#include <functional>
// Factory presets (built into the plugin, also exposed to the host as programs)
// and user presets (.sirenpreset XML files in Documents/Siren Presets).
// A preset is the whole sound: every parameter except the setup ones (Range,
// Sensitivity, Latency: they describe the singer and the session). The Easy/Pro
// view, Mix Lock, MIDI map, Chord Map, A/B slots and Ripple locks are never
// stored in a preset.

#include "DSP/EngineParams.h"
#include "State/SoundChangeGate.h"
#include "State/StateSchema.h"

#include <juce_audio_processors/juce_audio_processors.h>

namespace siren
{
struct FactoryPreset
{
    juce::String category, name;
    std::vector<std::pair<juce::String, float>> values; // plain (displayed) units; unlisted params = default
    int pulse = 0;   // 1.2.0: the Pulse pattern (kPulsePresets index)
};

/** The built-in library, in browser order. Index 0 is "Init". */
const std::vector<FactoryPreset>& factoryPresets();

class PresetManager
{
public:
    /** `gate` (optional) makes every load a click-free sound change (see SoundChangeGate.h). */
    explicit PresetManager (juce::AudioProcessorValueTreeState& state, lowkei::SoundChangeGate* gate = nullptr)
        : apvts (state), soundGate (gate) {}

    int          numFactoryPresets() const;
    juce::String factoryName (int index) const;      // "Category / Name"
    int          currentFactoryIndex() const;        // -1 when a user preset is loaded

    /** Resets every parameter to its default, then applies the preset. */
    void loadFactory (int index);
    /** 1.2.0: told the Pulse pattern of a factory preset (index) or a user preset (its tree). */
    std::function<void (int factoryPattern, const juce::ValueTree* userTree)> onPulse;

    juce::String currentPresetName() const;

    juce::File userPresetDirectory() const;
    void setUserPresetDirectory (const juce::File& dir) { userDirOverride = dir; } // tests / custom location
    juce::Array<juce::File> userPresets() const;
    bool saveUser (const juce::String& name);
    bool loadUser (const juce::File& file);

    static constexpr const char* kExtension = ".sirenpreset";

    // --- 1.3.0 favourites: a starred list, kept in Favourites.txt beside the user presets ---
    /** The key of a factory preset ("factory:Category/Name") or a user preset ("user:File name"). */
    static juce::String factoryKey (int index);
    static juce::String userKey (const juce::File& file) { return "user:" + file.getFileNameWithoutExtension(); }
    bool isFavourite (const juce::String& key) const;
    void setFavourite (const juce::String& key, bool on);
    juce::StringArray favourites() const;

    /** After replaceState(): snaps each parameter's own value to the saved one.
        JUCE skips parameters whose rounded value already matches, leaving the
        raw value reported to the host; this makes restored values exact. */
    static void syncParametersToState (juce::AudioProcessorValueTreeState&);

private:
    void setPresetInfo (const juce::String& name, int factoryIndex);

    juce::AudioProcessorValueTreeState& apvts;
    lowkei::SoundChangeGate* soundGate = nullptr;
    juce::File userDirOverride;
};
} // namespace siren
