#include "PresetManager.h"
#include "Params/ParameterIDs.h"

#include <optional>

namespace siren
{
int PresetManager::numFactoryPresets() const { return (int) factoryPresets().size(); }

juce::String PresetManager::factoryName (int index) const
{
    const auto& all = factoryPresets();
    if (! juce::isPositiveAndBelow (index, (int) all.size())) return {};
    const auto& p = all[(size_t) index];
    return p.category.isEmpty() ? p.name : p.category + " / " + p.name;
}

int PresetManager::currentFactoryIndex() const
{
    return (int) apvts.state.getProperty (state::kFactoryIndex, 0);
}

juce::String PresetManager::currentPresetName() const
{
    return apvts.state.getProperty (state::kPresetName, "Init").toString();
}

void PresetManager::setPresetInfo (const juce::String& name, int factoryIndex)
{
    apvts.state.setProperty (state::kPresetName, name, nullptr);
    apvts.state.setProperty (state::kFactoryIndex, factoryIndex, nullptr);
}

void PresetManager::loadFactory (int index)
{
    const auto& all = factoryPresets();
    if (! juce::isPositiveAndBelow (index, (int) all.size())) return;
    const auto& preset = all[(size_t) index];

    // Defaults first, then the preset: the audio thread waits (on the old sound, fading to
    // dry) until both are written, then takes the whole new sound at once.
    std::optional<lowkei::SoundChangeGate::Scope> change;
    if (soundGate != nullptr) change.emplace (*soundGate);

    for (auto* p : apvts.processor.getParameters())
        if (auto* rp = dynamic_cast<juce::RangedAudioParameter*> (p))
        {
            if (rp->getParameterID() == "bypass") continue;   // loading a sound never bypasses
            if (pid::isSetup (rp->getParameterID())) continue;   // the singer's range and the latency stay
            if (pid::isPerformance (rp->getParameterID())) continue;   // 1.2.0: Hold and THROW are played, not loaded
            rp->setValueNotifyingHost (rp->getDefaultValue());
        }

    for (const auto& [id, value] : preset.values)
    {
        auto* rp = apvts.getParameter (id);
        jassert (rp != nullptr); // a factory preset references an unknown parameter ID
        if (rp != nullptr) rp->setValueNotifyingHost (rp->convertTo0to1 (value));
    }
    if (onPulse) onPulse (preset.pulse, nullptr);

    setPresetInfo (factoryName (index), index);
}

juce::File PresetManager::userPresetDirectory() const
{
    if (userDirOverride != juce::File()) return userDirOverride;
    return juce::File::getSpecialLocation (juce::File::userDocumentsDirectory).getChildFile ("Siren Presets");
}

juce::Array<juce::File> PresetManager::userPresets() const
{
    auto files = userPresetDirectory().findChildFiles (juce::File::findFiles, false, juce::String ("*") + kExtension);
    files.sort();
    return files;
}

bool PresetManager::saveUser (const juce::String& rawName)
{
    const auto name = juce::File::createLegalFileName (rawName.trim());
    if (name.isEmpty()) return false;

    const auto dir = userPresetDirectory();
    if (! dir.createDirectory()) return false;

    setPresetInfo (name, -1);
    auto tree = apvts.copyState();
    state::stripSessionOnly (tree);   // view, Mix Lock, MIDI map and A/B are not part of a sound
    const auto xml = tree.createXml();
    return xml != nullptr && xml->writeTo (dir.getChildFile (name + kExtension));
}

void PresetManager::syncParametersToState (juce::AudioProcessorValueTreeState& s)
{
    for (auto* p : s.processor.getParameters())
        if (auto* rp = dynamic_cast<juce::RangedAudioParameter*> (p))
        {
            const auto child = s.state.getChildWithProperty ("id", rp->getParameterID());
            if (! child.isValid() || ! child.hasProperty ("value")) continue;
            const float target = rp->convertTo0to1 ((float) child.getProperty ("value"));
            if (std::abs (rp->getValue() - target) > 1.0e-6f)
                rp->setValue (target); // APVTS already holds this value; only the parameter object lags
        }
}

bool PresetManager::loadUser (const juce::File& file)
{
    const auto xml = juce::XmlDocument::parse (file);
    if (xml == nullptr || ! xml->hasTagName (apvts.state.getType())) return false;

    auto tree = juce::ValueTree::fromXml (*xml);
    state::migrate (tree);
    state::stripSessionOnly (tree);

    // Keep session-only parts (view, MIDI map, A/B, locks) from the current state.
    const auto current = apvts.copyState();
    tree.setProperty (state::kUiMode, current.getProperty (state::kUiMode), nullptr);
    tree.setProperty (state::kMixLock, current.getProperty (state::kMixLock, false), nullptr);
    for (const auto& id : { state::kMidiMap, state::kCompare, state::kLocks })
        if (auto child = current.getChildWithName (id); child.isValid())
            tree.appendChild (child.createCopy(), nullptr);

    // Never let a preset bypass the plugin; setup settings (range, sensitivity, latency) stay as they are.
    if (auto b = tree.getChildWithProperty ("id", "bypass"); b.isValid()) b.setProperty ("value", 0.0f, nullptr);
    for (auto* p : apvts.processor.getParameters())
        if (auto* rp = dynamic_cast<juce::RangedAudioParameter*> (p); rp != nullptr && pid::isSetup (rp->getParameterID()))
            if (auto child = tree.getChildWithProperty ("id", rp->getParameterID()); child.isValid())
                child.setProperty ("value", rp->convertFrom0to1 (rp->getValue()), nullptr);

    {
        std::optional<lowkei::SoundChangeGate::Scope> change;
        if (soundGate != nullptr) change.emplace (*soundGate);
        // Performance parameters (Hold, THROW) keep their current value.
        for (auto* p : apvts.processor.getParameters())
            if (auto* rp = dynamic_cast<juce::RangedAudioParameter*> (p); rp != nullptr && pid::isPerformance (rp->getParameterID()))
                if (auto child = tree.getChildWithProperty ("id", rp->getParameterID()); child.isValid())
                    child.setProperty ("value", rp->convertFrom0to1 (rp->getValue()), nullptr);
        apvts.replaceState (tree);
        syncParametersToState (apvts);
        if (onPulse) onPulse (-1, &tree);
    }
    setPresetInfo (file.getFileNameWithoutExtension(), -1);
    return true;
}
// --- 1.3.0 favourites ---------------------------------------------------------------------------
juce::String PresetManager::factoryKey (int index)
{
    const auto& all = factoryPresets();
    if (! juce::isPositiveAndBelow (index, (int) all.size())) return {};
    return "factory:" + all[(size_t) index].category + "/" + all[(size_t) index].name;
}

juce::StringArray PresetManager::favourites() const
{
    juce::StringArray lines;
    const auto f = userPresetDirectory().getChildFile ("Favourites.txt");
    if (f.existsAsFile()) lines.addLines (f.loadFileAsString());
    lines.trim();
    lines.removeEmptyStrings();
    lines.removeDuplicates (false);
    return lines;
}

bool PresetManager::isFavourite (const juce::String& key) const { return key.isNotEmpty() && favourites().contains (key); }

void PresetManager::setFavourite (const juce::String& key, bool on)
{
    if (key.isEmpty()) return;
    auto lines = favourites();
    if (on) lines.addIfNotAlreadyThere (key);
    else lines.removeString (key);
    const auto dir = userPresetDirectory();
    dir.createDirectory();
    dir.getChildFile ("Favourites.txt").replaceWithText (lines.joinIntoString ("\n") + "\n");
}
} // namespace siren
