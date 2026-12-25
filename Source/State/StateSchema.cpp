#include "StateSchema.h"

namespace siren::state
{
void migrate (juce::ValueTree& root)
{
    // Version 0 = no stamp (never shipped). Version 1 is the first schema.
    // Future upgrades go here, one step at a time:  if (v < 2) { ...; v = 2; }
    const int v = (int) root.getProperty (kStateVersion, 0);
    juce::ignoreUnused (v);
    root.setProperty (kStateVersion, kCurrentVersion, nullptr);
}

void stripSessionOnly (juce::ValueTree& root)
{
    root.removeProperty (kUiMode, nullptr);
    root.removeProperty (kMixLock, nullptr);
    root.removeProperty (kLiveLatency, nullptr);
    root.removeProperty (kLinkChannel, nullptr);
    root.removeProperty (kMultiOut, nullptr);
    if (auto c = root.getChildWithName (kCompare); c.isValid()) root.removeChild (c, nullptr);
    if (auto m = root.getChildWithName (kMidiMap); m.isValid()) root.removeChild (m, nullptr);
    if (auto l = root.getChildWithName (kLocks); l.isValid()) root.removeChild (l, nullptr);
    if (auto c = root.getChildWithName (kChordMap); c.isValid()) root.removeChild (c, nullptr);
}
} // namespace siren::state
