#pragma once
// Non-parameter state stored in the APVTS tree, saved with sessions:
//
//   <Siren stateVersion="1" uiMode="pro" mixLock="0" liveLatency="0" linkChannel="1" presetName=... factoryIndex=...>
//     <PARAM id=... value=.../>                      (APVTS parameters)
//     <MidiMap><Map cc="21" param="decay"/></MidiMap>
//     <Locks groups="Space,Tone"/>                    (Ripple randomizer locks)
//     <Compare active="0"><Slot index="1"><PARAM .../></Slot></Compare>
//     <ChordMap data="slot:chord:votes:length;..."/>  (the song's chords: session, not sound)
//   </Siren>
//
// Everything is keyed by stable strings (parameter IDs), so later versions can
// add parameters without breaking old sessions. Readers are tolerant: unknown
// or missing entries fall back to defaults.

#include <juce_data_structures/juce_data_structures.h>

namespace siren::state
{
inline constexpr int kCurrentVersion = 1;

inline const juce::Identifier kRootType     ("Siren");
inline const juce::Identifier kStateVersion ("stateVersion");
inline const juce::Identifier kUiMode       ("uiMode");        // "easy" | "pro": a view choice, not part of a sound
inline const juce::Identifier kMixLock      ("mixLock");       // presets leave Mix alone: a session choice
inline const juce::Identifier kLiveLatency  ("liveLatency");   // Live (3 ms) or Studio (15 ms): a session choice
inline const juce::Identifier kLinkChannel  ("linkChannel");   // 1.1.0 Beat Link: 0 = off, 1..4 (missing = 1)
inline const juce::Identifier kMultiOut     ("multiOut");      // 1.2.0 per-voice outputs in use: a session choice
inline const juce::Identifier kPulse        ("Pulse");         // 1.2.0 Pulse steps: part of the sound
inline const juce::Identifier kPresetName   ("presetName");
inline const juce::Identifier kFactoryIndex ("factoryIndex");

inline const juce::Identifier kMidiMap      ("MidiMap");
inline const juce::Identifier kMap          ("Map");
inline const juce::Identifier kCc           ("cc");
inline const juce::Identifier kParam        ("param");

inline const juce::Identifier kCompare      ("Compare");
inline const juce::Identifier kActive       ("active");
inline const juce::Identifier kSlot         ("Slot");
inline const juce::Identifier kIndex        ("index");

inline const juce::Identifier kChordMap     ("ChordMap");
inline const juce::Identifier kData         ("data");

inline const juce::Identifier kLocks        ("Locks");
inline const juce::Identifier kGroups       ("groups");

/** Upgrades a tree saved by an older version in place and stamps the current version. */
void migrate (juce::ValueTree& root);

/** Children that describe the session rather than the sound (presets strip them). */
void stripSessionOnly (juce::ValueTree& root);
} // namespace siren::state
