#pragma once
// Smaller live views around the Siren Song display:
//
//   ChoiceGrid    - a choice parameter as a grid of buttons (Follow, Arrangement), with an
//                   optional one-line description of the current choice.
//   ChordRibbon   - the chord (or key) Siren is using right now, where it came from (the
//                   beat, the Chord Map, MIDI, the key), the key, the beat's tuning, and a
//                   hint when Beat mode has nothing on the sidechain.
//   ChordMapLane  - the learned Chord Map four bars either side of the vocal's position.
//   MeterStrip    - vocal, beat and output levels, Glue and Heat Shield reduction.

#include "Controls.h"
#include "Telemetry.h"
#include "DSP/ChordMap.h"

namespace siren::ui
{
class ChoiceGrid : public juce::Component
{
public:
    /** `blurbs` (optional): one line per choice, shown under the buttons. */
    ChoiceGrid (ParamContext& ctx, const juce::String& paramId, juce::StringArray blurbs = {});
    ~ChoiceGrid() override;
    void resized() override;
    void paint (juce::Graphics&) override;
    void setColumns (int c) { columns = juce::jlimit (1, 10, c); resized(); }
    void setShowBlurb (bool b) { showBlurb = b && ! blurbs.isEmpty(); resized(); }
    void setAccent (juce::Colour c);

private:
    void update();
    ParamContext& ctx;
    juce::String paramId;
    juce::StringArray blurbs;
    std::vector<std::unique_ptr<juce::TextButton>> buttons;
    std::unique_ptr<juce::ParameterAttachment> attachment;
    juce::Colour accent { 0xff3fd8d0 };
    int columns = 4, current = 0;
    bool showBlurb = false;
};

class ChordRibbon : public juce::Component
{
public:
    explicit ChordRibbon (const Telemetry& t) : tm (t) { setTitle ("Chord ribbon"); }
    void paint (juce::Graphics&) override;
private:
    const Telemetry& tm;
};

class ChordMapLane : public juce::Component
{
public:
    ChordMapLane (const Telemetry& t, const ChordMap& m) : tm (t), map (m) { setTitle ("Chord Map"); }
    void paint (juce::Graphics&) override;
private:
    const Telemetry& tm;
    const ChordMap& map;
};

class MeterStrip : public juce::Component
{
public:
    explicit MeterStrip (const Telemetry& t) : tm (t) {}
    void paint (juce::Graphics&) override;
private:
    const Telemetry& tm;
};
} // namespace siren::ui
