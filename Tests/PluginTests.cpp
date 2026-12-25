// Siren plugin-layer tests: the real processor and editor, no host.
// Covers parameters and bindings, text round trips, buses (incl. the beat
// sidechain), latency (reported to the host, Live and Studio), processing at
// awkward block sizes, mono, MIDI Notes and MIDI Chord, host bypass, state and
// preset round trips (the Chord Map and Latency are session data), factory presets
// (every one contained and audible, setup left alone), seamless sound changes
// (fade to dry: no click), Mix Lock, A/B compare and morph, MIDI learn, Ripple
// with locks, the standalone vocal and beat players, and the editor: both
// layouts, both themes, resize, and clicking a voice light on the Siren Song.
// 1.1.0: Siren Link (pass-through, zero latency, state, its screen, a second Link on
// the same channel) and Siren hearing it (the Serato case, priority with a routed
// sidechain, channels, session data, linked == routed bit for bit).
// 1.1.2: no crackle while cycling presets or adding and removing MIDI notes, on a sung
// melody and on synth chords.
// 1.1.1: a drums-only sidechain (Serato's drum deck) hands over to Siren Link and
// gives no chords on its own; Scale dimmed while Key is Auto.
//
// Run: SirenPluginTests             -> exits non-zero on any failure.
//      SIREN_SNAPSHOT_DIR=/path SirenPluginTests
//                                     -> also writes editor screenshots there.
//      SIREN_DUMP=/path [SIREN_DUMP_VIA_LINK=1] SirenPluginTests
//                                     -> renders every preset (the beat routed, or sent
//                                        through Siren Link) for bit-exact comparisons.

#include "PluginProcessor.h"
#include "PluginEditor.h"
#include "UI/PresetBrowser.h"
#include "LinkPlugin/LinkEditor.h"
#include "LinkPlugin/LinkProcessor.h"
#include "Params/ParameterIDs.h"
#include "Params/ParameterLayout.h"
#include "UI/Telemetry.h"

#include <algorithm>
#include <array>
#include <cstdio>
#include <functional>
#include <cstdlib>
#include <random>

#if ! defined(_WIN32)
  #include <unistd.h>
#endif

namespace
{
int failures = 0, checks = 0;

inline void reportFailure (const char* file, int line)
{
    if (std::getenv ("GITHUB_ACTIONS") != nullptr) std::printf ("::error file=%s,line=%d::", file, line);
    else                                           std::printf ("  FAIL (%s:%d): ", file, line);
}

#define CHECK(cond, ...)                                                                        \
    do {                                                                                        \
        ++checks;                                                                               \
        if (! (cond)) { ++failures; reportFailure (__FILE__, __LINE__); std::printf (__VA_ARGS__); \
                        std::printf ("\n"); }                                                   \
    } while (0)

void section (const char* name) { std::printf ("%s\n", name); }

namespace P = siren::pid;

float plain (SirenProcessor& p, const juce::String& id) { return p.getState().getRawParameterValue (id)->load(); }

void setPlain (SirenProcessor& p, const juce::String& id, float v)
{
    auto* rp = p.getState().getParameter (id);
    rp->setValueNotifyingHost (rp->convertTo0to1 (v));
}

juce::AudioProcessor::BusesLayout layout (juce::AudioChannelSet set, juce::AudioChannelSet side = juce::AudioChannelSet::disabled())
{
    juce::AudioProcessor::BusesLayout l;
    l.inputBuses.add (set);
    l.inputBuses.add (side);
    l.outputBuses.add (set);
    for (int k = 0; k < siren::kNumAuxOuts; ++k) l.outputBuses.add (juce::AudioChannelSet::disabled());   // per-voice outputs (off)
    return l;
}

/** Mix at 0: the processor should be a pure (latency) delay. */
void makeClean (SirenProcessor& p)
{
    setPlain (p, P::mix, 0.0f);
}

void fillSine (juce::AudioBuffer<float>& b, int channels, int t0, double sr)
{
    for (int c = 0; c < channels; ++c)
        for (int i = 0; i < b.getNumSamples(); ++i)
            b.setSample (c, i, 0.4f * (float) std::sin (2.0 * juce::MathConstants<double>::pi * (220.0 + 110.0 * c) * (t0 + i) / sr));
}

/** Streams a sine through the processor in blocks of `block`; returns the worst error vs. the delayed input. */
float nullTest (SirenProcessor& p, int channels, int block, double sr, int totalSamples = 48000)
{
    const int L = p.getLatencySamples();
    std::vector<std::vector<float>> in ((size_t) channels), out ((size_t) channels);
    juce::MidiBuffer midi;
    const int busChannels = p.getTotalNumInputChannels();   // includes an enabled sidechain
    for (int pos = 0; pos < totalSamples; pos += block)
    {
        const int n = std::min (block, totalSamples - pos);
        juce::AudioBuffer<float> buf (juce::jmax (channels, busChannels), n);
        buf.clear();
        fillSine (buf, channels, pos, sr);
        for (int c = 0; c < channels; ++c)
            in[(size_t) c].insert (in[(size_t) c].end(), buf.getReadPointer (c), buf.getReadPointer (c) + n);
        p.processBlock (buf, midi);
        for (int c = 0; c < channels; ++c)
            out[(size_t) c].insert (out[(size_t) c].end(), buf.getReadPointer (c), buf.getReadPointer (c) + n);
    }
    float err = 0.0f;
    for (int c = 0; c < channels; ++c)
        for (size_t i = (size_t) L + 2400; i < out[(size_t) c].size(); ++i)
            err = std::max (err, std::abs (out[(size_t) c][i] - in[(size_t) c][i - (size_t) L]));
    return err;
}

std::unique_ptr<SirenProcessor> prepared (double sr = 48000.0, int block = 512)
{
    auto p = std::make_unique<SirenProcessor>();
    p->setPlayConfigDetails (2, 2, sr, block);
    p->prepareToPlay (sr, block);
    return p;
}

void pumpMessages (int ms = 50)
{
    juce::MessageManager::getInstance()->runDispatchLoopUntil (ms);
}

/** Feeds `blocks` of noise (decaying bursts) and returns the peak output. */
float feedNoise (SirenProcessor& p, int blocks, juce::Random& r, juce::MidiBuffer* firstMidi = nullptr)
{
    float peak = 0.0f;
    for (int b = 0; b < blocks; ++b)
    {
        juce::AudioBuffer<float> buf (2, 512);
        for (int c = 0; c < 2; ++c)
            for (int s = 0; s < 512; ++s)
                buf.setSample (c, s, (r.nextFloat() * 2.0f - 1.0f) * (((b / 8) % 2 == 0) ? 0.7f * std::exp (-(float) ((b % 8) * 512 + s) / 2000.0f) : 0.1f));
        juce::MidiBuffer midi;
        if (b == 0 && firstMidi != nullptr) midi = *firstMidi;
        p.processBlock (buf, midi);
        peak = std::max (peak, buf.getMagnitude (0, 512));
    }
    return peak;
}

/** A sung vowel at `midi` (harmonics shaped by three formants): pitched, so Siren harmonizes it. */
struct Vowel
{
    double phase = 0.0, sr = 48000.0, midi = 57.0;
    float next()
    {
        const double f0 = 440.0 * std::pow (2.0, (midi - 69.0) / 12.0);
        phase += f0 / sr;
        if (phase > 1.0e6) phase -= 1.0e6;
        double y = 0.0;
        for (int h = 1; h <= 24; ++h)
        {
            const double f = f0 * h;
            const double env = std::exp (-std::pow ((f - 700.0) / 300.0, 2.0)) + 0.6 * std::exp (-std::pow ((f - 1200.0) / 350.0, 2.0))
                             + 0.3 * std::exp (-std::pow ((f - 2600.0) / 500.0, 2.0)) + 0.05;
            y += env / h * std::sin (2.0 * juce::MathConstants<double>::pi * phase * h);
        }
        return (float) (0.35 * y);
    }
};

/** Sings `blocks` of a vowel through the processor; returns the peak output. Optional MIDI on
    the first block and an optional beat on the sidechain (needs the sidechain bus enabled). */
float feedVowel (SirenProcessor& p, int blocks, Vowel& v, juce::MidiBuffer* firstMidi = nullptr, std::vector<float>* capture = nullptr)
{
    float peak = 0.0f;
    const int channels = juce::jmax (2, p.getTotalNumInputChannels());
    for (int b = 0; b < blocks; ++b)
    {
        juce::AudioBuffer<float> buf (channels, 512);
        buf.clear();
        for (int s = 0; s < 512; ++s) { const float x = v.next(); buf.setSample (0, s, x); buf.setSample (1, s, x); }
        juce::MidiBuffer midi;
        if (b == 0 && firstMidi != nullptr) midi = *firstMidi;
        p.processBlock (buf, midi);
        peak = std::max (peak, buf.getMagnitude (0, 512));
        if (capture != nullptr) capture->insert (capture->end(), buf.getReadPointer (0), buf.getReadPointer (0) + 512);
    }
    return peak;
}

// --- Tests -------------------------------------------------------------------------------------
void testParameters()
{
    section ("Parameters and bindings");
    SirenProcessor p;
    const int n = p.getParameters().size();
    CHECK (n == 94, "parameter count %d (59 in 1.1, 23 appended in 1.2.0, 12 in 1.3.0)", n);
    CHECK (p.getNumBindings() == n, "every parameter is bound to the engine (%d of %d)", p.getNumBindings(), n);

    juce::StringArray ids;
    for (auto* param : p.getParameters())
        if (auto* rp = dynamic_cast<juce::RangedAudioParameter*> (param)) ids.add (rp->getParameterID());
    juce::StringArray unique (ids);
    unique.removeDuplicates (false);
    CHECK (ids.size() == n && unique.size() == ids.size(), "all parameters have unique IDs");
    CHECK (ids.contains ("follow") && ids.contains ("v4_formant") && ids.contains ("siren_haunt") && ids.contains ("chord_map")
           && ids.contains ("stack_glue") && ids.contains ("double_detune"), "expected ID scheme");

    CHECK ((int) plain (p, P::follow) == (int) siren::Follow::Beat && (int) plain (p, P::arrangement) == 1
           && (int) plain (p, P::voices) == 2 && std::abs (plain (p, P::mix) - 50.0f) < 1.0e-3f,
           "Init: Beat, Thirds Up, two voices, Mix 50%%");
    CHECK ((int) plain (p, P::key) == 0, "Key on Auto by default");
    CHECK (plain (p, P::heatShield) == 1.0f, "safety on by default");
    CHECK (p.getBypassParameter() != nullptr && p.getBypassParameter() == p.getState().getParameter (P::bypass),
           "host bypass maps to the soft bypass parameter");
    CHECK (! p.getState().getParameter (P::range)->isAutomatable() && ! p.getState().getParameter (P::seed)->isAutomatable(),
           "Range and Variation are settings, not automation");
    CHECK (p.getState().getParameter (P::follow)->isAutomatable() && p.getState().getParameter (P::interval (2))->isAutomatable(),
           "Follow and intervals are automatable");
}

void testTextRoundTrip()
{
    section ("Parameter text round trip");
    SirenProcessor p;
    int bad = 0;
    for (auto* param : p.getParameters())
        for (float v : { 0.0f, 0.1f, 0.26f, 0.5f, 0.5263158f, 0.77f, 1.0f })
        {
            const auto text  = param->getText (v, 64);
            const auto back  = param->getValueForText (text);
            const auto again = param->getText (back, 64);
            if (text != again && bad++ < 6)
                std::printf ("  %s: %.4f -> '%s' -> %.4f -> '%s'\n", param->getName (64).toRawUTF8(), v,
                             text.toRawUTF8(), back, again.toRawUTF8());
        }
    CHECK (bad == 0, "every parameter's display text parses back to the same text (%d failures)", bad);
}

void testBuses()
{
    section ("Buses");
    SirenProcessor p;
    CHECK (p.checkBusesLayoutSupported (layout (juce::AudioChannelSet::stereo())), "stereo");
    CHECK (p.checkBusesLayoutSupported (layout (juce::AudioChannelSet::mono())), "mono");
    CHECK (p.checkBusesLayoutSupported (layout (juce::AudioChannelSet::stereo(), juce::AudioChannelSet::stereo())), "stereo + stereo beat");
    CHECK (p.checkBusesLayoutSupported (layout (juce::AudioChannelSet::mono(), juce::AudioChannelSet::mono())), "mono + mono beat");
    CHECK (! p.checkBusesLayoutSupported (layout (juce::AudioChannelSet::create5point1())), "5.1 rejected");
    auto mismatch = layout (juce::AudioChannelSet::stereo());
    mismatch.outputBuses.getReference (0) = juce::AudioChannelSet::mono();
    CHECK (! p.checkBusesLayoutSupported (mismatch), "mismatched in/out rejected");
    CHECK (p.getBusCount (true) == 2 && ! p.getBus (true, 1)->isEnabled(), "beat sidechain exists, disabled by default");
}

void testLatencyAndProcessing()
{
    section ("Latency and processing");
    for (double sr : { 44100.0, 48000.0, 96000.0, 192000.0 })
    {
        auto p = prepared (sr);
        CHECK (p->getLatencySamples() == p->getEngine().getLatencySamples() && p->getLatencySamples() >= (int) (0.015 * sr),
               "Studio latency reported at %.0f Hz: %d", sr, p->getLatencySamples());
    }

    for (int block : { 1, 13, 64, 512, 4096 })   // 4096 > the announced 512
    {
        auto p = prepared (48000.0, 512);
        makeClean (*p);
        const float err = nullTest (*p, 2, block, 48000.0);
        CHECK (err < 1.0e-5f, "dry path is exact at block size %d (err %g)", block, err);
    }

    {
        // Live latency: the host is told, the dry path stays exact.
        auto p = prepared();
        const int studio = p->getLatencySamples();
        p->setLiveLatency (true);
        CHECK (p->getLatencySamples() < studio && p->getLatencySamples() < 300, "Live latency %d < Studio %d", p->getLatencySamples(), studio);
        makeClean (*p);
        nullTest (*p, 2, 512, 48000.0, 4800);   // the engine switches at the next block
        CHECK (nullTest (*p, 2, 512, 48000.0) < 1.0e-5f, "Live: dry path exact at the new latency");
        CHECK (p->getLatencySamples() == p->getEngine().getLatencySamples(), "reported = engine");
        p->setLiveLatency (false);
        CHECK (p->getLatencySamples() == studio, "back to Studio");
    }

    {
        SirenProcessor p;
        CHECK (p.setBusesLayout (layout (juce::AudioChannelSet::mono())), "switch to mono");
        p.setRateAndBufferSizeDetails (48000.0, 256);
        p.prepareToPlay (48000.0, 256);
        makeClean (p);
        CHECK (nullTest (p, 1, 256, 48000.0) < 1.0e-5f, "dry mono path is exact");
        setPlain (p, P::mix, 100.0f);
        Vowel v;
        juce::AudioBuffer<float> buf (1, 256);
        float peak = 0.0f;
        juce::MidiBuffer midi;
        for (int b = 0; b < 200; ++b)
        {
            for (int s = 0; s < 256; ++s) buf.setSample (0, s, v.next());
            p.processBlock (buf, midi);
            peak = std::max (peak, buf.getMagnitude (0, 256));
        }
        CHECK (std::isfinite (peak) && peak > 0.05f && peak <= 0.97f, "mono: the stack sings (peak %.3f)", peak);
    }

    {
        SirenProcessor p;
        CHECK (p.setBusesLayout (layout (juce::AudioChannelSet::stereo(), juce::AudioChannelSet::stereo())), "enable the beat sidechain");
        p.setRateAndBufferSizeDetails (48000.0, 512);
        p.prepareToPlay (48000.0, 512);
        makeClean (p);
        CHECK (nullTest (p, 2, 512, 48000.0) < 1.0e-5f, "dry path with the sidechain bus is exact");
    }

    {
        // The default sound harmonizes a sung vowel, safely.
        auto p = prepared();
        Vowel v;
        setPlain (*p, P::mix, 100.0f);
        const float peak = feedVowel (*p, 200, v);
        CHECK (std::isfinite (peak) && peak <= 0.97f && peak > 0.05f, "default stack sings and is safe (peak %.3f)", peak);
        CHECK (p->getVisualState().harmNote[0].load() >= 0, "voice 1 has a note (%d)", p->getVisualState().harmNote[0].load());
        juce::Random r (6);
        const float noisePeak = feedNoise (*p, 100, r);
        CHECK (std::isfinite (noisePeak) && noisePeak <= 0.97f, "noise in: contained (peak %.3f)", noisePeak);
    }
}

void testMidi()
{
    section ("MIDI: MIDI Notes and MIDI Chord");
    auto p = prepared();
    setPlain (*p, P::follow, (float) siren::Follow::MidiNotes);
    setPlain (*p, P::voices, 4.0f);
    Vowel v;
    juce::MidiBuffer on;
    on.addEvent (juce::MidiMessage::noteOn (1, 52, (juce::uint8) 100), 0);
    on.addEvent (juce::MidiMessage::noteOn (3, 64, (juce::uint8) 100), 0);
    feedVowel (*p, 60, v, &on);
    const auto& vs = p->getVisualState();
    CHECK (vs.harmNote[0].load() == 52 && vs.harmNote[1].load() == 64 && vs.harmNote[2].load() == -1,
           "held notes sung, lowest first, any channel (%d %d %d)", vs.harmNote[0].load(), vs.harmNote[1].load(), vs.harmNote[2].load());
    juce::MidiBuffer panic;
    panic.addEvent (juce::MidiMessage::allNotesOff (1), 0);
    feedVowel (*p, 40, v, &panic);
    CHECK (vs.harmNote[0].load() == -1, "All Notes Off silences them");

    setPlain (*p, P::follow, (float) siren::Follow::MidiChord);
    setPlain (*p, P::voices, 1.0f);
    setPlain (*p, P::arrangement, 1.0f);   // Thirds Up: voice 1 a third above
    juce::MidiBuffer chord;
    for (int note : { 45, 48, 52 }) chord.addEvent (juce::MidiMessage::noteOn (1, note, (juce::uint8) 90), 0);   // A minor
    v.midi = 64.0;   // E
    feedVowel (*p, 60, v, &chord);
    CHECK (p->getEngine().getChordInUse() == siren::chordId (9, 1), "the held chord is named Am (%d)", p->getEngine().getChordInUse());
    CHECK (vs.harmNote[0].load() == 69, "E over a held Am: a third above is the chord tone A (%d)", vs.harmNote[0].load());
}

void testHostBypass()
{
    section ("Host bypass through the parameter");
    auto p = prepared();
    setPlain (*p, P::outputGain, 12.0f);
    setPlain (*p, P::mix, 100.0f);
    setPlain (*p, P::sirenLevel, 80.0f);
    setPlain (*p, P::bypass, 1.0f);
    nullTest (*p, 2, 512, 48000.0, 4800);   // let the bypass ramp settle
    CHECK (nullTest (*p, 2, 512, 48000.0) < 1.0e-6f, "bypassed: exact, latency-aligned; gain, mix and the Siren ignored");
}

void testState()
{
    section ("State round trip");
    auto a = prepared();
    setPlain (*a, P::follow, (float) siren::Follow::Key);
    setPlain (*a, P::key, 10.0f);
    setPlain (*a, P::scale, 3.0f);
    setPlain (*a, P::formant (2), -4.5f);
    setPlain (*a, P::pan (1), -63.0f);
    setPlain (*a, P::shift (3), -7.0f);
    setPlain (*a, P::range, 3.0f);
    a->setProMode (true);
    a->setMixLocked (true);
    a->setLiveLatency (true);
    a->setGroupLocked (SirenProcessor::GSiren, true);
    a->setGroupLocked (SirenProcessor::GStack, true);
    a->getMidiLearn().startLearning (a->getState().getParameter (P::tightness)->getParameterIndex());
    a->getMidiLearn().handleCc (21, 64);
    for (double b = 0.0; b < 8.0; b += 0.25) a->getEngine().getChordMap().learn (16.0 + b, b < 4.0 ? siren::chordId (0, 0) : siren::chordId (9, 1));
    a->selectSlot (1);
    setPlain (*a, P::choir, 77.0f);

    juce::MemoryBlock blob;
    a->getStateInformation (blob);

    auto b = prepared();
    b->setStateInformation (blob.getData(), (int) blob.getSize());
    CHECK (std::abs (plain (*b, P::choir) - 77.0f) < 0.05f, "parameters restored");
    CHECK ((int) plain (*b, P::follow) == (int) siren::Follow::Key && (int) plain (*b, P::key) == 10 && (int) plain (*b, P::scale) == 3,
           "follow, key and scale restored");
    CHECK (std::abs (plain (*b, P::formant (2)) + 4.5f) < 0.06f && std::abs (plain (*b, P::pan (1)) + 63.0f) < 0.06f
           && (int) plain (*b, P::shift (3)) == -7, "voice settings restored (negative values too)");
    CHECK ((int) plain (*b, P::range) == 3, "range restored");
    CHECK (b->isProMode() && b->isMixLocked() && b->isLiveLatency(), "view mode, Mix Lock and Live latency restored");
    CHECK (b->getLatencySamples() < 300, "the restored latency is reported (%d)", b->getLatencySamples());
    CHECK (b->isGroupLocked (SirenProcessor::GSiren) && b->isGroupLocked (SirenProcessor::GStack)
           && ! b->isGroupLocked (SirenProcessor::GHarmony), "Ripple locks restored");
    CHECK (b->getMidiLearn().ccForParam (b->getState().getParameter (P::tightness)->getParameterIndex()) == 21, "MIDI map restored");
    CHECK (b->getEngine().getChordMap().filledSlots() == 32 && b->getEngine().getChordMap().lookup (21.0) == siren::chordId (9, 1),
           "Chord Map restored (%d slots)", b->getEngine().getChordMap().filledSlots());
    CHECK (b->getActiveSlot() == 1, "active compare slot restored");
    b->selectSlot (0);
    CHECK (plain (*b, P::choir) < 0.05f, "slot A restored from the session (%.1f)", plain (*b, P::choir));

    const char junk[] = "not a state";
    b->setStateInformation (junk, (int) sizeof (junk));
    CHECK (plain (*b, P::choir) < 0.05f, "junk state ignored");
}

void testPresets()
{
    section ("Factory and user presets");
    auto p = prepared();
    const auto& all = siren::factoryPresets();
    CHECK (all.size() >= 30, "factory library size %d", (int) all.size());
    CHECK (p->getNumPrograms() == (int) all.size(), "presets exposed as host programs");

    int unknownIds = 0;
    for (const auto& fp : all)
        for (const auto& [id, v] : fp.values)
            if (p->getState().getParameter (id) == nullptr) { ++unknownIds; std::printf ("  unknown id '%s' in %s\n", id.toRawUTF8(), fp.name.toRawUTF8()); }
    CHECK (unknownIds == 0, "factory presets reference only real parameters");

    setPlain (*p, P::range, 2.0f);
    setPlain (*p, P::sensitivity, 80.0f);
    for (int i = 0; i < p->getNumPrograms(); ++i)
    {
        p->setCurrentProgram (i);
        bool ok = true;
        for (const auto& [id, v] : all[(size_t) i].values)
        {
            auto* rp = p->getState().getParameter (id);
            const float expected = rp->convertFrom0to1 (rp->convertTo0to1 (v));
            ok &= std::abs (plain (*p, id) - expected) < 0.06f;
        }
        CHECK (ok, "preset %d (%s) applied its values", i, all[(size_t) i].name.toRawUTF8());
        CHECK ((int) plain (*p, P::range) == 2 && std::abs (plain (*p, P::sensitivity) - 80.0f) < 0.1f,
               "preset %s leaves the singer's setup alone", all[(size_t) i].name.toRawUTF8());
        // Sung through it (a held MIDI chord for the MIDI presets).
        Vowel v;
        juce::MidiBuffer chord;
        for (int note : { 48, 52, 55, 60 }) chord.addEvent (juce::MidiMessage::noteOn (1, note, (juce::uint8) 90), 0);
        const float peak = feedVowel (*p, 120, v, &chord);
        CHECK (peak <= 0.97f && peak > 0.05f && std::isfinite (peak), "preset %s is contained and audible (peak %.3f)", all[(size_t) i].name.toRawUTF8(), peak);
        juce::MidiBuffer off;
        off.addEvent (juce::MidiMessage::allNotesOff (1), 0);
        feedVowel (*p, 1, v, &off);
    }
    CHECK (plain (*p, P::bypass) == 0.0f, "presets never bypass");

    auto dir = juce::File::getSpecialLocation (juce::File::tempDirectory).getChildFile ("siren-preset-test");
    dir.deleteRecursively();
    p->getPresets().setUserPresetDirectory (dir);
    setPlain (*p, P::choir, 42.0f);
    p->setProMode (true);
    p->setGroupLocked (SirenProcessor::GDouble, true);
    p->getEngine().getChordMap().learn (4.0, siren::chordId (2, 1));
    CHECK (p->getPresets().saveUser ("My Hook"), "user preset saved");
    const auto files = p->getPresets().userPresets();
    CHECK (files.size() == 1 && files[0].hasFileExtension (".sirenpreset"), "user preset listed");
    const auto text = files[0].loadFileAsString();
    CHECK (! text.contains ("uiMode") && ! text.contains ("MidiMap") && ! text.contains ("Locks") && ! text.contains ("mixLock")
           && ! text.contains ("ChordMap") && ! text.contains ("liveLatency"),
           "view, Mix Lock, Latency, MIDI map, locks and the Chord Map are not part of a preset");
    setPlain (*p, P::choir, 0.0f);
    setPlain (*p, P::range, 4.0f);
    p->setProMode (false);
    CHECK (p->loadUserPreset (files[0]), "user preset loads");
    CHECK (std::abs (plain (*p, P::choir) - 42.0f) < 0.06f && ! p->isProMode(), "user preset restores the sound, not the view");
    CHECK ((int) plain (*p, P::range) == 4, "user preset leaves the singer's range alone");
    CHECK (p->getEngine().getChordMap().lookup (4.0) == siren::chordId (2, 1), "and the Chord Map");
    dir.deleteRecursively();
}

void testMixLock()
{
    section ("Mix Lock: presets, A/B and Ripple keep the Mix");
    auto p = prepared();
    setPlain (*p, P::mix, 100.0f);
    p->setMixLocked (true);
    for (int i : { 1, 9, 20, 26 }) p->setCurrentProgram (i);
    CHECK (std::abs (plain (*p, P::mix) - 100.0f) < 0.01f, "factory presets keep Mix at 100%% (%.1f)", plain (*p, P::mix));
    p->ripple (3);
    CHECK (std::abs (plain (*p, P::mix) - 100.0f) < 0.01f, "Ripple keeps Mix");
    p->copyActiveToOtherSlot();
    p->selectSlot (1);
    setPlain (*p, P::mix, 40.0f);   // the user moves it by hand: allowed
    p->selectSlot (0);
    CHECK (std::abs (plain (*p, P::mix) - 40.0f) < 0.01f, "A/B leaves the locked Mix where the user put it (%.1f)", plain (*p, P::mix));
    p->setMixLocked (false);
    p->setCurrentProgram (1);
    CHECK (std::abs (plain (*p, P::mix) - 40.0f) > 1.0f, "unlocked: presets set their own Mix");
}

// Every sound change (host program, factory preset, A/B, Ripple, follow and arrangement
// changes) fades to the dry vocal, swaps and fades back in: no click, no static.
void testSoundChangesAreSeamless()
{
    section ("Sound changes: fade to dry, swap, fade in, no click");
    auto p = prepared();
    const int block = 512, segment = 32 * block;   // ~0.34 s per sound
    std::vector<float> l;
    std::vector<int> switches;
    std::vector<juce::String> names;
    Vowel v;
    v.midi = 59.0;
    auto play = [&] (int samples) { feedVowel (*p, samples / block, v, nullptr, &l); };
    auto change = [&] (const juce::String& name, const std::function<void()>& f)
    {
        switches.push_back ((int) l.size());
        names.push_back (name);
        f();
        play (8 * block);   // ~85 ms
        CHECK (p->getEngine().getFade() > 0.5f, "%s: the new sound is fading in within 85 ms", name.toRawUTF8());
        CHECK (p->getEngine().getParams().arrangement == (int) plain (*p, P::arrangement)
               && std::abs (p->getEngine().getParams().mix * 100.0f - plain (*p, P::mix)) < 0.01f,
               "%s: the engine has the new settings", name.toRawUTF8());
        play (segment - 8 * block);
    };

    play (segment);
    for (int i = 0; i < p->getNumPrograms(); ++i)
        change ("program " + p->getProgramName (i), [&] { p->setCurrentProgram (i); });
    for (int s = 1; s <= 6; ++s)
        change ("Ripple " + juce::String (s), [&] { p->ripple (s); });
    p->copyActiveToOtherSlot();
    change ("Ripple into B", [&] { p->selectSlot (1); p->ripple (77); });
    change ("A/B to A", [&] { p->selectSlot (0); });
    change ("A/B to B", [&] { p->selectSlot (1); });

    // No click: the sharpest second difference around each change stays near the sharpest of the
    // steady sound on either side.
    std::vector<float> d (l.size(), 0.0f);
    for (size_t i = 2; i < l.size(); ++i) d[i] = std::abs (l[i] - 2 * l[i - 1] + l[i - 2]);
    auto sharpest = [&] (int a, int b) { return *std::max_element (d.begin() + a, d.begin() + b); };
    float worst = 0.0f;
    for (size_t k = 0; k < switches.size(); ++k)
    {
        const int at = switches[k];
        const float ref = std::max (sharpest (at - segment + 8 * block, at - block), sharpest (at + 8 * block, at + segment - block)) + 1.0e-6f;
        float m = 0.0f;
        for (int i = at - 16; i < at + 8 * block; ++i) m = std::max (m, d[(size_t) i]);
        worst = std::max (worst, m / ref);
        CHECK (m / ref < 1.35f, "%s: no click (%.2f)", names[k].toRawUTF8(), m / ref);
        if (std::getenv ("SIREN_VERBOSE") != nullptr) std::printf ("    %-50s %.2f\n", names[k].toRawUTF8(), m / ref);
    }
    std::printf ("  worst switch %.2f over %d changes\n", worst, (int) switches.size());
}

void testCompareAndMorph()
{
    section ("A/B compare and morph");
    auto p = prepared();
    setPlain (*p, P::choir, 10.0f);
    setPlain (*p, P::mute (1), 0.0f);
    setPlain (*p, P::range, 1.0f);
    p->copyActiveToOtherSlot();
    p->selectSlot (1);
    setPlain (*p, P::choir, 90.0f);
    setPlain (*p, P::mute (1), 1.0f);
    setPlain (*p, P::range, 3.0f);
    p->selectSlot (0);
    CHECK (std::abs (plain (*p, P::choir) - 10.0f) < 0.05f, "slot A recalled");
    CHECK ((int) plain (*p, P::range) == 3, "compare never touches the singer's range");
    p->selectSlot (1);
    CHECK (std::abs (plain (*p, P::choir) - 90.0f) < 0.05f, "slot B recalled");
    p->morph (0.25f);
    CHECK (std::abs (plain (*p, P::choir) - 30.0f) < 0.1f, "morph interpolates continuous values (%.1f)", plain (*p, P::choir));
    CHECK (plain (*p, P::mute (1)) == 0.0f, "switches stay on A below half way");
    p->morph (0.75f);
    CHECK (plain (*p, P::mute (1)) == 1.0f, "switches flip past half way");
}

void testMidiLearn()
{
    section ("MIDI learn");
    auto p = prepared();
    auto& ml = p->getMidiLearn();
    const int idx = p->getState().getParameter (P::sirenLevel)->getParameterIndex();
    ml.startLearning (idx);
    juce::AudioBuffer<float> buf (2, 64);
    buf.clear();
    juce::MidiBuffer midi;
    midi.addEvent (juce::MidiMessage::controllerEvent (1, 74, 127), 0);
    p->processBlock (buf, midi);
    CHECK (ml.ccForParam (idx) == 74, "CC 74 learned");
    pumpMessages (80);
    CHECK (std::abs (plain (*p, P::sirenLevel) - 100.0f) < 0.1f, "CC value applied to the parameter (%.1f)", plain (*p, P::sirenLevel));

    const int idx2 = p->getState().getParameter (P::choir)->getParameterIndex();
    ml.startLearning (idx2);
    midi.clear();
    midi.addEvent (juce::MidiMessage::controllerEvent (1, 74, 0), 0);
    p->processBlock (buf, midi);
    CHECK (ml.ccForParam (idx2) == 74 && ml.ccForParam (idx) == -1, "CC 74 moved: one CC drives one parameter");
    ml.clearParam (idx2);
    CHECK (ml.ccForParam (idx2) == -1, "mapping cleared");
}

void testRipple()
{
    section ("Ripple randomizer");
    auto p = prepared();
    p->setGroupLocked (SirenProcessor::GSiren, true);
    setPlain (*p, P::sirenLevel, 33.0f);
    setPlain (*p, P::sirenPitch, 3.0f);
    const float before = plain (*p, P::stackWidth);
    Vowel v;
    int changed = 0;
    for (int s = 1; s <= 12; ++s)
    {
        p->ripple (s);
        changed += std::abs (plain (*p, P::stackWidth) - before) > 0.5f ? 1 : 0;
        CHECK (std::abs (plain (*p, P::sirenLevel) - 33.0f) < 0.05f && (int) plain (*p, P::sirenPitch) == 3,
               "seed %d: the locked Siren group is untouched", s);
        CHECK (plain (*p, P::stackLevel) <= 95.05f && plain (*p, P::tightness) <= 70.05f && plain (*p, P::dblLevel) <= 60.05f,
               "seed %d: results stay in musical ranges", s);
        const float peak = feedVowel (*p, 60, v);
        CHECK (std::isfinite (peak) && peak <= 0.97f, "seed %d: safe (peak %.3f)", s, peak);
    }
    CHECK (changed >= 10, "unlocked groups really change (%d of 12)", changed);
    CHECK (p->getPresets().currentPresetName() == "Ripple", "preset name shows Ripple");
    p->ripple (5);
    const float a = plain (*p, P::glide);
    p->ripple (5);
    CHECK (std::abs (plain (*p, P::glide) - a) < 1.0e-4f, "same seed, same sound");
}

juce::File writeWav (const juce::String& name, const std::function<float (int)>& gen, int length, double sr = 44100.0)
{
    auto file = juce::File::getSpecialLocation (juce::File::tempDirectory).getChildFile (name);
    file.deleteFile();
    juce::WavAudioFormat wav;
    std::unique_ptr<juce::OutputStream> stream (file.createOutputStream());
    auto writer = wav.createWriterFor (stream, juce::AudioFormatWriterOptions{}.withSampleRate (sr).withNumChannels (2).withBitsPerSample (16));
    if (writer != nullptr)
    {
        juce::AudioBuffer<float> b (2, length);
        for (int i = 0; i < length; ++i) { const float x = gen (i); b.setSample (0, i, x); b.setSample (1, i, x); }
        writer->writeFromAudioSampleBuffer (b, 0, length);
    }
    return file;
}

void testAudition()
{
    section ("Standalone vocal and beat players");
    Vowel vv;
    vv.sr = 44100.0;
    const auto vocal = writeWav ("siren-vocal-test.wav", [&] (int) { return vv.next(); }, 44100);
    const auto beat = writeWav ("siren-beat-test.wav", [] (int i) {
        float y = 0.0f;
        for (int n : { 57, 60, 64 })   // A minor
            for (int h = 1; h <= 4; ++h)
                y += 0.06f / (float) h * (float) std::sin (2.0 * juce::MathConstants<double>::pi * 440.0 * std::pow (2.0, (n - 69) / 12.0) * h * i / 44100.0);
        return y; }, 88200);

    auto p = prepared();
    p->enableAuditionForTests();
    makeClean (*p);
    auto& player = p->getAudition();
    CHECK (player.load (vocal).isEmpty(), "vocal loaded");
    CHECK (player.hasClip() && player.isPlaying() && std::abs (player.getLengthSeconds() - 1.0) < 0.01, "playing a 1 s vocal");
    CHECK (player.load (juce::File ("/definitely/not/here.wav")).isNotEmpty(), "a bad file gives a message");
    CHECK (p->getBeatAudition().load (beat).isEmpty(), "beat loaded");

    setPlain (*p, P::mix, 50.0f);
    float peak = 0.0f;
    juce::MidiBuffer midi;
    for (int b = 0; b < 300; ++b)
    {
        juce::AudioBuffer<float> buf (2, 512);
        buf.clear();
        p->processBlock (buf, midi);
        peak = std::max (peak, buf.getMagnitude (0, 512));
    }
    CHECK (peak > 0.1f && peak < 0.97f, "vocal, stack and beat play (peak %.3f)", peak);
    CHECK (p->getVisualState().sideSignal.load(), "the beat reaches the listener (sidechain)");
    CHECK (p->getEngine().getListener().reading().chord == siren::chordId (9, 1), "Siren hears the beat's Am (%s)",
           siren::chordName (p->getEngine().getListener().reading().chord).c_str());

    player.setPlaying (false);
    p->getBeatAudition().setPlaying (false);
    makeClean (*p);
    CHECK (nullTest (*p, 2, 512, 48000.0) < 1.0e-5f, "stopped: the real input passes again");
    player.clear();
    p->getBeatAudition().clear();
    vocal.deleteFile();
    beat.deleteFile();
}

juce::Component* findByTitle (juce::Component& root, const juce::String& title)
{
    for (auto* c : root.getChildren())
    {
        if (c->getTitle() == title) return c;
        if (auto* deeper = findByTitle (*c, title)) return deeper;
    }
    return nullptr;
}

juce::MouseEvent mouse (juce::Component& c, juce::Point<float> pos, bool right = false)
{
    auto src = juce::Desktop::getInstance().getMainMouseSource();
    const auto mods = right ? juce::ModifierKeys (juce::ModifierKeys::rightButtonModifier) : juce::ModifierKeys (juce::ModifierKeys::leftButtonModifier);
    return juce::MouseEvent (src, pos, mods, 1.0f, 0.0f, 0.0f, 0.0f, 0.0f, &c, &c, juce::Time::getCurrentTime(), pos,
                             juce::Time::getCurrentTime(), 1, false);
}

// The product names its own build: guards against identity copied from a sibling
// LowKei plug-in (Nuclear Fission 1.0.0 shipped another product's name in its About line).
void testIdentity()
{
    section ("Identity: name, vendor, version");
    auto p = prepared();
    CHECK (p->getName() == "Siren", "processor name is %s", p->getName().toRawUTF8());
    const auto about = siren::ui::HeaderBar::aboutText();
    CHECK (about == "Siren " + juce::String (JucePlugin_VersionString) + "  by LowKei Audio",
           "About line is '%s'", about.toRawUTF8());
}

void testEditor()
{
    section ("Editor: layouts, themes, resize, gestures");
    auto p = prepared();
    std::unique_ptr<juce::AudioProcessorEditor> ed (p->createEditor());
    auto* editor = dynamic_cast<SirenEditor*> (ed.get());
    CHECK (editor != nullptr, "editor created");
    if (editor == nullptr) return;

    Vowel v;
    const auto snapDir = juce::SystemStats::getEnvironmentVariable ("SIREN_SNAPSHOT_DIR", {});
    for (bool pro : { false, true })
        for (bool dark : { true, false })
        {
            editor->setProMode (pro);
            editor->setDarkTheme (dark);
            setPlain (*p, P::voices, pro ? 4.0f : 3.0f);
            setPlain (*p, P::arrangement, pro ? 7.0f : 3.0f);
            setPlain (*p, P::follow, (float) siren::Follow::Key);
            setPlain (*p, P::dblLevel, 40.0f);
            setPlain (*p, P::sirenLevel, pro ? 40.0f : 25.0f);
            setPlain (*p, P::sirenHaunt, 30.0f);
            for (double b = 0.0; b < 64.0; b += 0.25)
                p->getEngine().getChordMap().learn (b, siren::chordId ((int) (b / 8.0) % 2 == 0 ? 0 : 9, (int) (b / 8.0) % 2));
            for (int k = 0; k < 30; ++k) { v.midi = 57.0 + (k / 10) * 2; feedVowel (*p, 4, v); pumpMessages (17); }
            const auto img = editor->getCanvas().createComponentSnapshot (editor->getCanvas().getLocalBounds(), true, 1.0f);
            CHECK (img.getWidth() == SirenEditor::kCanvasW, "snapshot rendered (%s, %s)", pro ? "pro" : "easy", dark ? "dark" : "light");
            if (snapDir.isNotEmpty())
            {
                const auto out = juce::File (snapDir).getChildFile (juce::String ("siren_") + (pro ? "pro" : "easy") + (dark ? "_dark" : "_light") + ".png");
                out.deleteFile();
                juce::FileOutputStream os (out);
                juce::PNGImageFormat().writeImageToStream (img, os);
            }
            if (pro)   // 1.2.0: the MOTION page, with Pulse, Undertone and Throws in use
            {
                setPlain (*p, P::pulseOn, 1.0f);
                setPlain (*p, P::underLevel, 55.0f);
                setPlain (*p, P::throwLevel, 40.0f);
                p->setPulsePattern (siren::pulsePreset (1));
                p->setPulseStep (4, 2, 0.6f);
                p->setMultiOut (true);
                editor->setMotionPage (true);
                for (int k = 0; k < 10; ++k) { feedVowel (*p, 4, v); pumpMessages (17); }
                const auto m = editor->getCanvas().createComponentSnapshot (editor->getCanvas().getLocalBounds(), true, 1.0f);
                CHECK (m.getWidth() == SirenEditor::kCanvasW, "MOTION snapshot rendered (%s)", dark ? "dark" : "light");
                if (snapDir.isNotEmpty())
                {
                    const auto out = juce::File (snapDir).getChildFile (juce::String ("siren_motion") + (dark ? "_dark" : "_light") + ".png");
                    out.deleteFile();
                    juce::FileOutputStream os (out);
                    juce::PNGImageFormat().writeImageToStream (m, os);
                }
                editor->setMotionPage (false);
                setPlain (*p, P::pulseOn, 0.0f);
                setPlain (*p, P::underLevel, 0.0f);
                setPlain (*p, P::throwLevel, 0.0f);
                p->setMultiOut (false);
            }
        }

    for (bool pro : { false, true })
    {
        editor->setProMode (pro);
        auto& canvas = editor->getCanvas();
        for (auto* t : { "Siren Song", "Chord ribbon" })
        {
            auto* c = findByTitle (canvas, t);
            CHECK (c != nullptr && c->isVisible() && ! c->getBounds().isEmpty(), "%s: %s is placed and visible", pro ? "pro" : "easy", t);
        }
        auto* lane = findByTitle (canvas, "Chord Map");
        CHECK (lane != nullptr && lane->isVisible() == pro, "%s: the Chord Map lane is %s", pro ? "pro" : "easy", pro ? "shown" : "hidden");
    }

    // Gesture: click a harmony light on the Siren Song to mute that voice, click again to unmute.
    editor->setProMode (false);
    setPlain (*p, P::follow, (float) siren::Follow::Key);
    setPlain (*p, P::mute (0), 0.0f);
    v.midi = 60.0;
    for (int k = 0; k < 30; ++k) { feedVowel (*p, 4, v); pumpMessages (17); }
    if (auto* song = dynamic_cast<siren::ui::SirenSongView*> (findByTitle (editor->getCanvas(), "Siren Song")))
    {
        juce::Point<float> hit;
        bool found = false;
        for (int y = 0; y < song->getHeight() && ! found; y += 2)
            for (int x = 0; x < song->getWidth() && ! found; x += 2)
                if (song->voiceAt ({ (float) x, (float) y }) == 0) { hit = { (float) x, (float) y }; found = true; }
        CHECK (found, "voice 1's light is on the display");
        if (found)
        {
            song->mouseDown (mouse (*song, hit));
            CHECK (plain (*p, P::mute (0)) == 1.0f, "clicking the light mutes voice 1");
            song->mouseDown (mouse (*song, hit));
            CHECK (plain (*p, P::mute (0)) == 0.0f, "clicking again unmutes it");
        }
    }

    for (int w : { 640, 1280, 2560 })
    {
        editor->setSize (w, w * SirenEditor::kCanvasH / SirenEditor::kCanvasW);
        CHECK (editor->getWidth() == w, "resized to %d", w);
    }
    ed.reset();
    CHECK (true, "editor destroyed cleanly");
}
} // namespace

// --- Preset render dump (SIREN_DUMP=<folder>) ----------------------------------------------------
/** Renders every factory preset as FL Studio would drive it: the beat routed into the sidechain,
    a playing transport, and a block size that changes from block to block (FL varies it). Writes
    raw float output, one file per preset, so two builds can be compared bit for bit. Not a test. */
struct DumpHead : juce::AudioPlayHead
{
    double bpm = 90.0, ppq = 0.0; bool playing = true;
    juce::Optional<PositionInfo> getPosition() const override
    {
        PositionInfo p; p.setBpm (bpm); p.setPpqPosition (ppq); p.setIsPlaying (playing); return p;
    }
};

void testHostReportAndHints()
{
    section ("Host readout and the quiet-sidechain / no-MIDI hints (1.0.1)");
    SirenProcessor p;
    CHECK (p.setBusesLayout (layout (juce::AudioChannelSet::stereo(), juce::AudioChannelSet::stereo())), "sidechain enabled");
    p.prepareToPlay (48000.0, 512);
    CHECK (p.hostReport().contains ("No audio has been processed yet"), "says when nothing has played");

    DumpHead head;
    p.setPlayHead (&head);
    auto run = [&] (int blocks, float sideLevel, bool withNote)
    {
        Vowel v;
        for (int b = 0; b < blocks; ++b)
        {
            juce::AudioBuffer<float> buf (4, 512);
            for (int s = 0; s < 512; ++s)
            {
                const float x = v.next();
                buf.setSample (0, s, x); buf.setSample (1, s, x);
                const float beat = sideLevel * (float) std::sin (0.05 * (b * 512 + s));
                buf.setSample (2, s, beat); buf.setSample (3, s, beat);
            }
            juce::MidiBuffer midi;
            if (withNote && b == 0) midi.addEvent (juce::MidiMessage::noteOn (1, 60, (juce::uint8) 100), 0);
            p.processBlock (buf, midi);
            head.ppq += 512 * head.bpm / 60.0 / 48000.0;
        }
    };
    run (20, 0.0f, false);   // Serato: connected, silent
    auto r = p.hostReport();
    std::printf ("%s", r.toRawUTF8());
    CHECK (r.contains ("Tempo from host: 90.00 BPM") && r.contains ("Play position from host: yes") && r.contains ("Host says playing: yes"),
           "the host's tempo, position and transport");
    CHECK (r.contains ("Sidechain: connected, silent") && r.contains ("MIDI received: 0 notes"), "a silent sidechain and no MIDI");
    run (20, 0.5f, true);    // FL Studio: a routed beat and a MIDI note
    r = p.hostReport();
    CHECK (r.contains ("Sidechain: connected, -6.0 dB peak") && r.contains ("MIDI received: 1 notes"), "a routed beat's level and the MIDI note");
    CHECK (p.hostReport().contains ("connected, silent"), "the peak is since the previous report");
    p.setPlayHead (nullptr);

    // Hints wait 4 s of playback with nothing arriving, and reset when something does.
    siren::VisualState vs;
    siren::ui::Telemetry tm;
    vs.playing.store (true); vs.sideConnected.store (true); vs.sideSignal.store (false);
    double now = 0.0;
    for (int f = 0; f < 200; ++f) tm.update (vs, now += 1.0 / 60.0);   // 3.3 s
    CHECK (tm.sideQuietSeconds > 3.0f && tm.sideQuietSeconds < 4.0f, "not yet after 3.3 s (%.2f)", (double) tm.sideQuietSeconds);
    for (int f = 0; f < 60; ++f) tm.update (vs, now += 1.0 / 60.0);
    CHECK (tm.sideQuietSeconds >= 4.0f && tm.midiQuietSeconds >= 4.0f, "shown after 4 s of playback");
    vs.sideSignal.store (true); vs.midiNotesSeen.store (1);
    tm.update (vs, now += 1.0 / 60.0);
    CHECK (tm.sideQuietSeconds == 0.0f && tm.midiQuietSeconds == 0.0f, "cleared as soon as a beat or a note arrives");
    vs.sideSignal.store (false); vs.playing.store (false);
    for (int f = 0; f < 600; ++f) tm.update (vs, now += 1.0 / 60.0);
    CHECK (tm.sideQuietSeconds == 0.0f, "a stopped host never counts");

    // Optional picture of the hint (SIREN_SNAPSHOT_DIR): Beat mode, Serato-style silent sidechain.
    const auto snapDir = juce::SystemStats::getEnvironmentVariable ("SIREN_SNAPSHOT_DIR", {});
    if (snapDir.isNotEmpty())
    {
        SirenProcessor q;
        q.setBusesLayout (layout (juce::AudioChannelSet::stereo(), juce::AudioChannelSet::stereo()));
        q.prepareToPlay (48000.0, 512);
        DumpHead h2;
        q.setPlayHead (&h2);
        std::unique_ptr<juce::AudioProcessorEditor> ed (q.createEditor());
        auto* editor = dynamic_cast<SirenEditor*> (ed.get());
        Vowel v;
        for (int k = 0; k < 300; ++k)
        {
            juce::AudioBuffer<float> buf (4, 512);
            buf.clear();
            for (int s = 0; s < 512; ++s) { const float x = v.next(); buf.setSample (0, s, x); buf.setSample (1, s, x); }
            juce::MidiBuffer midi;
            q.processBlock (buf, midi);
            h2.ppq += 512 * h2.bpm / 60.0 / 48000.0;
            pumpMessages (17);
        }
        for (bool pro : { false, true })
        {
            editor->setProMode (pro);
            pumpMessages (100);
            const auto img = editor->getCanvas().createComponentSnapshot (editor->getCanvas().getLocalBounds(), true, 1.0f);
            const auto out = juce::File (snapDir).getChildFile (juce::String ("siren_hint_") + (pro ? "pro" : "easy") + ".png");
            out.deleteFile();
            juce::FileOutputStream os (out);
            juce::PNGImageFormat().writeImageToStream (img, os);
        }
        q.setPlayHead (nullptr);
    }
}

// --- 1.1.0 Beat Link -----------------------------------------------------------------------------
/** A beat (C then Am, a kick) at time `sec`: chords Siren can follow. */
float linkBeatSample (double sec)
{
    const bool am = std::fmod (sec, 8.0) >= 4.0;
    const int root = am ? 9 : 0, third = am ? 3 : 4;
    float y = 0.0f;
    for (int k : { 0, third, 7 })
    {
        const double f = 440.0 * std::pow (2.0, (60 + root + k - 69) / 12.0);
        for (int h = 1; h <= 4; ++h) y += (float) (0.05 / h * std::sin (2.0 * juce::MathConstants<double>::pi * f * h * sec));
    }
    const double fb = 440.0 * std::pow (2.0, (36 + root - 69) / 12.0);
    y += (float) (0.15 * std::sin (2.0 * juce::MathConstants<double>::pi * fb * sec));
    const double ph = std::fmod (sec, 0.5);
    if (ph < 0.08) y += (float) (0.5 * std::exp (-ph * 40.0) * std::sin (2.0 * juce::MathConstants<double>::pi * 55.0 * ph));
    return y;
}

/** One session: Siren Link on the beat, Siren on the vocal (and optionally the beat on Siren's
    own sidechain too). Runs `seconds`; the beat's track is processed first, as hosts often do. */
struct LinkSession
{
    SirenLinkProcessor link;
    SirenProcessor siren;
    DumpHead head;
    Vowel vowel;
    double t = 0.0;
    bool linkRunning = true;

    explicit LinkSession (bool sidechainBus)
    {
        siren.setBusesLayout (layout (juce::AudioChannelSet::stereo(), sidechainBus ? juce::AudioChannelSet::stereo() : juce::AudioChannelSet::disabled()));
        siren.prepareToPlay (48000.0, 512);
        link.prepareToPlay (48000.0, 512);
        siren.setPlayHead (&head);
        vowel.midi = 64.0;   // E4: a third up is G over C, A over Am
    }
    ~LinkSession() { siren.setPlayHead (nullptr); }

    /** `sideBeat`: the beat also on Siren's sidechain (0 = silent sidechain, Serato style). */
    void run (double seconds, float sideBeat)
    {
        const int blocks = (int) (seconds * 48000.0 / 512.0);
        for (int b = 0; b < blocks; ++b)
        {
            juce::AudioBuffer<float> beat (2, 512), voc (juce::jmax (2, siren.getTotalNumInputChannels()), 512);
            voc.clear();
            for (int s = 0; s < 512; ++s)
            {
                const float x = linkBeatSample (t + s / 48000.0);
                beat.setSample (0, s, x); beat.setSample (1, s, x);
                const float v = vowel.next();
                voc.setSample (0, s, v); voc.setSample (1, s, v);
                if (voc.getNumChannels() >= 4) { voc.setSample (2, s, sideBeat * x); voc.setSample (3, s, sideBeat * x); }
            }
            juce::MidiBuffer midi;
            if (linkRunning) link.processBlock (beat, midi);
            siren.processBlock (voc, midi);
            head.ppq += 512 * head.bpm / 60.0 / 48000.0;
            t += 512 / 48000.0;
        }
    }
};

void testSirenLinkPlugin()
{
    section ("Siren Link: pass-through, zero latency, state, its screen, one sender per channel (1.1.0)");
    SirenLinkProcessor link;
    CHECK (link.getName() == "Siren Link", "name");
    CHECK (! link.acceptsMidi() && ! link.producesMidi(), "no MIDI");
    CHECK (link.getParameters().size() == 1 && link.getParameters()[0]->getName (32) == "Link Channel",
           "one parameter: Link Channel");
    auto oneBus = [] (juce::AudioChannelSet set)   // Siren Link has no sidechain bus
    {
        juce::AudioProcessor::BusesLayout l;
        l.inputBuses.add (set);
        l.outputBuses.add (set);
        return l;
    };
    CHECK (link.setBusesLayout (oneBus (juce::AudioChannelSet::mono())), "mono in/out supported");
    CHECK (! link.setBusesLayout (oneBus (juce::AudioChannelSet::create5point1())), "surround refused");
    CHECK (link.setBusesLayout (oneBus (juce::AudioChannelSet::stereo())), "stereo in/out supported");
    link.prepareToPlay (48000.0, 512);
    CHECK (link.getLatencySamples() == 0, "zero latency");

    // The beat passes through bit for bit, at any block size.
    juce::Random rng (5);
    bool exact = true;
    for (int n : { 512, 97, 1024, 1, 441 })
    {
        juce::AudioBuffer<float> buf (2, n), ref (2, n);
        for (int c = 0; c < 2; ++c) for (int s = 0; s < n; ++s) buf.setSample (c, s, rng.nextFloat() * 2.0f - 1.0f);
        ref.makeCopyOf (buf);
        juce::MidiBuffer midi;
        link.processBlock (buf, midi);
        for (int c = 0; c < 2; ++c) for (int s = 0; s < n; ++s) exact = exact && buf.getSample (c, s) == ref.getSample (c, s);
    }
    CHECK (exact, "audio passes through untouched");
    CHECK ((siren::link::Sender::Status) link.status.state.load() == siren::link::Sender::Status::Sending, "sending on channel 1");

    // State: the channel.
    link.setChannel (3);
    juce::MemoryBlock mb;
    link.getStateInformation (mb);
    SirenLinkProcessor other;
    other.setStateInformation (mb.getData(), (int) mb.getSize());
    CHECK (other.getChannel() == 3, "channel saved and restored");
    link.setChannel (0);
    link.getStateInformation (mb);
    other.setStateInformation (mb.getData(), (int) mb.getSize());
    CHECK (other.getChannel() == 0, "Off saved and restored (%d)", other.getChannel());
    link.setChannel (9);
    CHECK (link.getChannel() == 4, "channel clamped to Off..4");
    link.setChannel (1);
    CHECK (link.getChannel() == 1 && link.getParameters()[0]->getCurrentValueAsText() == "1", "the parameter shows the channel");

    // A second Siren Link on the same channel is refused (two beats would mix into nonsense).
    other.setChannel (1);
    other.prepareToPlay (48000.0, 512);
    {
        juce::AudioBuffer<float> buf (2, 512);
        buf.clear();
        juce::MidiBuffer midi;
        link.processBlock (buf, midi);
        other.processBlock (buf, midi);
    }
    CHECK ((siren::link::Sender::Status) other.status.state.load() == siren::link::Sender::Status::Busy, "second sender on channel 1 is busy");

    // Off: the first stops sharing (a deck going out of a transition) and the second takes over at once.
    link.setChannel (0);
    {
        juce::AudioBuffer<float> buf (2, 512);
        buf.clear();
        juce::MidiBuffer midi;
        link.processBlock (buf, midi);
        other.processBlock (buf, midi);
    }
    CHECK ((siren::link::Sender::Status) link.status.state.load() == siren::link::Sender::Status::Off, "Off: not sending");
    CHECK ((siren::link::Sender::Status) other.status.state.load() == siren::link::Sender::Status::Sending, "Off frees the channel at once");
    {
        SirenLinkEditor offEd (link);
        CHECK (offEd.statusLine().startsWith ("Off"), "Off screen: %s", offEd.statusLine().toRawUTF8());
    }
    link.setChannel (1);
    {
        juce::AudioBuffer<float> buf (2, 512);
        buf.clear();
        juce::MidiBuffer midi;
        other.processBlock (buf, midi);
        link.processBlock (buf, midi);
    }
    other.setChannel (0);
    {
        juce::AudioBuffer<float> buf (2, 512);
        buf.clear();
        juce::MidiBuffer midi;
        other.processBlock (buf, midi);
        link.processBlock (buf, midi);
    }
    CHECK ((siren::link::Sender::Status) link.status.state.load() == siren::link::Sender::Status::Sending, "back on channel 1 once the other is Off");
    other.setChannel (1);
    {
        juce::AudioBuffer<float> buf (2, 512);
        buf.clear();
        juce::MidiBuffer midi;
        link.processBlock (buf, midi);
        other.processBlock (buf, midi);   // link holds channel 1, so this one is busy again
    }

    // Its screen.
    {
        SirenLinkEditor ed (link);
        CHECK (ed.statusLine().contains ("Sending the beat on Link 1"), "screen: %s", ed.statusLine().toRawUTF8());
        CHECK (ed.listenersLine().contains ("No Siren listening"), "screen: %s", ed.listenersLine().toRawUTF8());
        SirenLinkEditor ed2 (other);
        CHECK (ed2.statusLine().contains ("used by another Siren Link"), "busy screen: %s", ed2.statusLine().toRawUTF8());
        ed.channelButton (2).triggerClick();
        pumpMessages (30);
        CHECK (link.getChannel() == 2, "clicking a channel button switches the channel");
        for (float scale : { 0.75f, 2.0f })
        {
            ed.setSize ((int) (SirenLinkEditor::kCanvasW * scale), (int) (SirenLinkEditor::kCanvasH * scale));
            const auto img = ed.createComponentSnapshot (ed.getLocalBounds());
            CHECK (img.isValid(), "paints at %.0f%%", scale * 100.0);
        }
        const auto snapDir = juce::SystemStats::getEnvironmentVariable ("SIREN_SNAPSHOT_DIR", {});
        if (snapDir.isNotEmpty())
        {
            link.setChannel (1);
            ed.setSize (SirenLinkEditor::kCanvasW, SirenLinkEditor::kCanvasH);
            pumpMessages (100);
            const auto out = juce::File (snapDir).getChildFile ("siren_link.png");
            out.deleteFile();
            juce::FileOutputStream os (out);
            juce::PNGImageFormat().writeImageToStream (ed.createComponentSnapshot (ed.getLocalBounds()), os);
        }
    }
}

void testSirenHearsLink()
{
    section ("Siren hears Siren Link: the Serato case, priority, channels, session data (1.1.0)");
    using S = siren::link::Reader::Status;

    // Serato Studio: the sidechain bus is there but silent. Siren Link carries the beat.
    {
        LinkSession ses (true);
        ses.run (7.0, 0.0f);
        auto& v = ses.siren.getVisualState();
        CHECK (v.linkInUse.load() && v.linkStatus.load() == (int) S::Live, "Siren follows Siren Link");
        CHECK (v.chordSource.load() == (int) siren::ChordSource::Beat || v.chordSource.load() == (int) siren::ChordSource::Map,
               "the harmony comes from the beat (source %d)", v.chordSource.load());
        CHECK (v.chord.load() == siren::chordId (9, 1), "the chord in use is the beat's (Am at 7 s: %s)", siren::chordName (v.chord.load()).c_str());
        CHECK (ses.siren.getEngine().getChordMap().filledSlots() > 20, "the Chord Map learns from the linked beat");
        CHECK (ses.link.status.listeners.load() == 1, "Siren Link counts one Siren (%d)", ses.link.status.listeners.load());
        CHECK (ses.siren.hostReport().contains ("Siren Link connected") && ses.siren.hostReport().contains ("Siren follows it"),
               "the Host readout says so:\n%s", ses.siren.hostReport().toRawUTF8());

        // Siren Link removed (the host releases it): Siren falls back exactly as 1.0.1 did.
        // (A crashed Siren Link times out after 250 ms of wall-clock time: DSP tests.)
        ses.linkRunning = false;
        ses.link.releaseResources();
        ses.run (0.5, 0.0f);
        CHECK (! v.linkInUse.load() && v.linkStatus.load() == (int) S::NoSender, "no Siren Link: back to the vocal's key path");
    }

    // FL Studio: a routed sidechain that carries the beat stays in charge; Siren Link stands by.
    {
        LinkSession ses (true);
        ses.run (3.0, 1.0f);
        auto& v = ses.siren.getVisualState();
        CHECK (! v.linkInUse.load() && v.linkStatus.load() == (int) S::Live, "the routed sidechain wins (Link standing by)");
        CHECK (ses.siren.hostReport().contains ("standing by"), "the Host readout says standing by");
        ses.run (0.5, 0.0f);
        CHECK (! v.linkInUse.load(), "a short quiet sidechain (a breakdown) keeps charge");
        ses.run (1.0, 0.0f);
        CHECK (v.linkInUse.load(), "after 1 s of quiet sidechain, Siren Link takes over");
        ses.run (0.1, 1.0f);
        CHECK (! v.linkInUse.load(), "the sidechain takes charge again the moment it sounds");
    }

    // Channels: Siren on 2 hears nothing from Link 1; Off ignores Link.
    {
        LinkSession ses (false);
        ses.siren.setLinkChannel (2);
        ses.run (1.0, 0.0f);
        CHECK (! ses.siren.getVisualState().linkInUse.load() && ses.siren.getVisualState().linkStatus.load() == (int) S::NoSender, "Link 2 hears nothing from Link 1");
        ses.link.setChannel (2);
        ses.run (0.5, 0.0f);
        CHECK (ses.siren.getVisualState().linkInUse.load(), "both on Link 2: connected");
        ses.siren.setLinkChannel (0);
        ses.run (0.5, 0.0f);
        CHECK (! ses.siren.getVisualState().linkInUse.load() && ses.siren.getVisualState().linkStatus.load() == (int) S::Off, "Off ignores Siren Link");
        CHECK (ses.siren.hostReport().contains ("Beat Link: off"), "readout: off");
    }

    // Session data: saved with the session, 1.0.x sessions get channel 1, presets never touch it.
    {
        SirenProcessor p;
        CHECK (p.getLinkChannel() == 1, "default channel 1");
        p.setLinkChannel (3);
        juce::MemoryBlock mb;
        p.getStateInformation (mb);
        SirenProcessor q;
        q.setStateInformation (mb.getData(), (int) mb.getSize());
        pumpMessages (30);
        CHECK (q.getLinkChannel() == 3, "channel restored from the session");
        auto xml = juce::AudioProcessor::getXmlFromBinary (mb.getData(), (int) mb.getSize());
        xml->removeAttribute ("linkChannel");   // what a 1.0.x session looks like
        juce::MemoryBlock old;
        juce::AudioProcessor::copyXmlToBinary (*xml, old);
        q.setStateInformation (old.getData(), (int) old.getSize());
        pumpMessages (30);
        CHECK (q.getLinkChannel() == 1, "a 1.0.x session listens on channel 1");
        q.setLinkChannel (4);
        q.loadFactoryPreset (3);
        pumpMessages (60);
        CHECK (q.getLinkChannel() == 4, "presets leave the channel alone");
    }

    // Linked == routed, bit for bit, through the whole plug-in.
    {
        SirenLinkProcessor link;
        SirenProcessor routed, linked;
        routed.setBusesLayout (layout (juce::AudioChannelSet::stereo(), juce::AudioChannelSet::stereo()));
        linked.setBusesLayout (layout (juce::AudioChannelSet::stereo()));
        for (auto* p : { &routed, &linked }) p->prepareToPlay (48000.0, 512);
        link.prepareToPlay (48000.0, 512);
        DumpHead h1, h2;
        routed.setPlayHead (&h1);
        linked.setPlayHead (&h2);
        Vowel v1, v2;
        v1.midi = v2.midi = 64.0;
        float maxDiff = 0.0f;
        double t = 0.0;
        for (int b = 0; b < 600; ++b)
        {
            juce::AudioBuffer<float> a (4, 512), beat (2, 512), c (2, 512);
            for (int s = 0; s < 512; ++s)
            {
                const float x = linkBeatSample (t + s / 48000.0), y = 0.7f * linkBeatSample (t + 0.001 + s / 48000.0);
                const float va = v1.next(), vb = v2.next();
                a.setSample (0, s, va); a.setSample (1, s, va); a.setSample (2, s, x); a.setSample (3, s, y);
                beat.setSample (0, s, x); beat.setSample (1, s, y);
                c.setSample (0, s, vb); c.setSample (1, s, vb);
            }
            juce::MidiBuffer midi;
            routed.processBlock (a, midi);
            link.processBlock (beat, midi);
            linked.processBlock (c, midi);
            for (int ch = 0; ch < 2; ++ch)
                for (int s = 0; s < 512; ++s) maxDiff = std::max (maxDiff, std::abs (a.getSample (ch, s) - c.getSample (ch, s)));
            h1.ppq += 512 * h1.bpm / 60.0 / 48000.0;
            h2.ppq = h1.ppq;
            t += 512 / 48000.0;
        }
        CHECK (maxDiff == 0.0f, "Siren with the beat via Siren Link == Siren with it routed (max diff %g)", (double) maxDiff);
        routed.setPlayHead (nullptr);
        linked.setPlayHead (nullptr);
    }
}

// --- 1.1.1 -------------------------------------------------------------------------------------------
/** Drums with tonal bodies off the A440 grid (Serato's drum deck on the sidechain). */
float drumKitSample (double sec)
{
    static thread_local std::mt19937 rng (3);
    std::normal_distribution<float> nd (0.0f, 1.0f);
    float y = 0.0f;
    const double bar = std::fmod (sec, 2.0);
    auto hit = [&] (double at, double len) { const double p = bar - at; return (p >= 0.0 && p < len) ? p : -1.0; };
    const double tp = 2.0 * juce::MathConstants<double>::pi;
    for (double at : { 0.0, 0.75, 1.25 })
        if (const double p = hit (at, 0.9); p >= 0.0) y += (float) (0.7 * std::exp (-p * 3.5) * std::sin (tp * (52.0 * p + 98.0 / 30.0 * (1.0 - std::exp (-p * 30.0)))));
    for (double at : { 0.5, 1.5 })
        if (const double p = hit (at, 0.25); p >= 0.0)
            y += (float) (std::exp (-p * 18.0) * (0.25 * std::sin (tp * 190.0 * p) + 0.12 * std::sin (tp * 318.0 * p)) + 0.35 * std::exp (-p * 25.0) * nd (rng));
    if (const double p = hit (1.75, 0.3); p >= 0.0) y += (float) (0.3 * std::exp (-p * 9.0) * std::sin (tp * 135.0 * p));
    return y;
}

void testDrumSidechainWithLink()
{
    section ("Serato: the drum deck on the sidechain, Siren Link on the chords (1.1.1)");
    // Siren's sidechain carries only drums; Siren Link carries the beat's chords. 1.1.0 let the
    // sounding sidechain outrank Siren Link (and read chords from the drums).
    LinkSession ses (true);
    const int blocks = (int) (6.0 * 48000.0 / 512.0);
    for (int b = 0; b < blocks; ++b)
    {
        juce::AudioBuffer<float> beat (2, 512), voc (4, 512);
        for (int s = 0; s < 512; ++s)
        {
            const double sec = ses.t + s / 48000.0;
            const float x = linkBeatSample (sec), d = drumKitSample (sec), v = ses.vowel.next();
            beat.setSample (0, s, x); beat.setSample (1, s, x);
            voc.setSample (0, s, v); voc.setSample (1, s, v); voc.setSample (2, s, d); voc.setSample (3, s, d);
        }
        juce::MidiBuffer midi;
        ses.link.processBlock (beat, midi);
        ses.siren.processBlock (voc, midi);
        ses.head.ppq += 512 * ses.head.bpm / 60.0 / 48000.0;
        ses.t += 512 / 48000.0;
    }
    auto& v = ses.siren.getVisualState();
    CHECK (v.linkInUse.load(), "Siren Link wins over a drums-only sidechain");
    CHECK (v.beatTonal.load() && v.chord.load() == siren::chordId (9, 1), "Siren follows the chords from Siren Link (Am at 6 s: %s)",
           siren::chordName (v.chord.load()).c_str());
    const auto rep = ses.siren.hostReport();
    CHECK (rep.contains ("no notes (drums only?)") && rep.contains ("Siren follows it (the sidechain has no notes"),
           "the Host readout says why:\n%s", rep.toRawUTF8());

    // Without Siren Link: drums alone give no chord (the vocal's key instead) and the screen says so.
    LinkSession alone (true);
    alone.linkRunning = false;
    for (int b = 0; b < blocks; ++b)
    {
        juce::AudioBuffer<float> voc (4, 512);
        for (int s = 0; s < 512; ++s)
        {
            const float d = drumKitSample (alone.t + s / 48000.0), x = alone.vowel.next();
            voc.setSample (0, s, x); voc.setSample (1, s, x); voc.setSample (2, s, d); voc.setSample (3, s, d);
        }
        juce::MidiBuffer midi;
        alone.siren.processBlock (voc, midi);
        alone.head.ppq += 512 * alone.head.bpm / 60.0 / 48000.0;
        alone.t += 512 / 48000.0;
    }
    auto& w = alone.siren.getVisualState();
    CHECK (w.sideSignal.load() && ! w.beatTonal.load(), "drums alone: heard, but no notes");
    CHECK (w.chord.load() == 0 && w.chordSource.load() == (int) siren::ChordSource::Key, "no chord from the drums: the key is used (source %d)",
           w.chordSource.load());
    CHECK (std::abs (w.tuningCents.load()) == 0.0f, "no tuning from the drums");
    {
        SirenEditor ed (alone.siren);
        pumpMessages (60);
        const auto snapDir = juce::SystemStats::getEnvironmentVariable ("SIREN_SNAPSHOT_DIR", {});
        if (snapDir.isNotEmpty())
        {
            const auto out = juce::File (snapDir).getChildFile ("siren_drums_only.png");
            out.deleteFile();
            juce::FileOutputStream os (out);
            juce::PNGImageFormat().writeImageToStream (ed.createComponentSnapshot (ed.getLocalBounds()), os);
        }
    }
}

void testScaleSelector()
{
    section ("The Scale selector (1.1.1)");
    // Scale is dimmed while Key is Auto (it only acts on a key set by hand).
    SirenProcessor r;
    SirenEditor ed (r);
    pumpMessages (30);
    CHECK (ed.getScaleSelector()->getAlpha() < 0.5f, "Key Auto: Scale dimmed");
    auto* key = r.getState().getParameter ("key");
    key->setValueNotifyingHost (key->convertTo0to1 (1.0f));   // C
    pumpMessages (30);
    CHECK (ed.getScaleSelector()->getAlpha() == 1.0f, "Key set by hand: Scale active");
}


// ------------------------------------------------------------------------------------ 1.1.2
/** Band-limited test material (everything under 5.5 kHz): kind 0 a sung legato melody, kind 1
    synth chords whose notes are added and removed (Siren on an instrument or a sample). */
struct CrackleSource
{
    int kind = 0;
    double t = 0.0;
    std::array<double, 8> ph {}, env {};
    float next()
    {
        constexpr double sr = 48000.0, twoPi = 2.0 * juce::MathConstants<double>::pi;
        auto hz = [] (double m) { return 440.0 * std::pow (2.0, (m - 69.0) / 12.0); };
        double y = 0.0;
        if (kind == 0)
        {
            const int mel[] = { 62, 64, 66, 67, 69, 67, 66, 64 };
            const double f0 = hz (mel[(int) (t / 0.45) % 8] + 0.25 * std::sin (twoPi * 5.5 * t));
            ph[0] += f0 / sr;
            ph[0] -= std::floor (ph[0]);
            for (int h = 1; h * f0 < 5500.0; ++h)
            {
                const double f = h * f0;
                const double a = std::exp (-std::pow ((f - 700.0) / 300.0, 2.0)) + 0.6 * std::exp (-std::pow ((f - 1200.0) / 350.0, 2.0)) + 0.05;
                y += 0.3 * a / h * std::sin (twoPi * ph[0] * h);
            }
        }
        else
        {
            struct N { double on, off; int note; };
            static const N notes[] { { 0, 1.6, 62 }, { 0.4, 2.4, 66 }, { 0.8, 3.2, 69 }, { 2.0, 4.4, 74 },
                                     { 3.6, 6.0, 60 }, { 4.0, 7.0, 64 }, { 4.8, 7.5, 67 }, { 5.6, 8.0, 71 } };
            const double tt = std::fmod (t, 8.0);
            for (size_t k = 0; k < 8; ++k)
            {
                const bool held = tt >= notes[k].on && tt < notes[k].off;
                env[k] += ((held ? 1.0 : 0.0) - env[k]) * (held ? 0.004 : 0.0015);
                const double f = hz (notes[k].note);
                ph[k] += f / sr;
                ph[k] -= std::floor (ph[k]);
                for (int h = 1; h * f < 5500.0; ++h) y += 0.12 * env[k] * std::sin (twoPi * h * ph[k]) / h;
            }
        }
        t += 1.0 / sr;
        return (float) y;
    }
};

/** Energy above 12 kHz relative to the whole signal (dB): clicks and cut grains are broadband. */
double highBandDb (const std::vector<float>& x, size_t from)
{
    siren::Svf f[4];
    for (auto& q : f) { q.prepare (48000.0); q.set (12000.0f, 0.7071f); }
    double hi = 0.0, all = 0.0;
    for (size_t i = 0; i < x.size(); ++i)
    {
        float y = x[i];
        for (auto& q : f) y = q.process (y).high;
        if (i < from) continue;
        hi += (double) y * y;
        all += (double) x[i] * x[i];
    }
    return 10.0 * std::log10 (hi / (all + 1.0e-20) + 1.0e-20);
}

void testNoCrackle()
{
    section ("1.1.2: no crackle while cycling presets or adding and removing MIDI notes");
    constexpr int block = 256, blocks = 48000 * 12 / block;
    for (int kind : { 0, 1 })
    {
        const char* what = kind == 0 ? "sung melody" : "synth chords";
        // Every factory preset in turn, one every 250 ms.
        {
            auto p = prepared (48000.0, block);
            CrackleSource src;
            src.kind = kind;
            std::vector<float> in, out;
            int program = 0;
            for (int b = 0; b < blocks; ++b)
            {
                if (b % 47 == 0) p->setCurrentProgram (program++ % p->getNumPrograms());
                juce::AudioBuffer<float> buf (2, block);
                for (int s = 0; s < block; ++s) { const float x = src.next(); buf.setSample (0, s, x); buf.setSample (1, s, x); in.push_back (x); }
                juce::MidiBuffer midi;
                p->processBlock (buf, midi);
                out.insert (out.end(), buf.getReadPointer (0), buf.getReadPointer (0) + block);
            }
            const double hiIn = highBandDb (in, 24000), hiOut = highBandDb (out, 24000);
            // 1.1.1: -65.0 dB (melody) and -75.8 dB (chords). Some presets sing an octave or two up,
            // so a little real high band remains.
            if (std::getenv ("SIREN_VERBOSE")) std::printf ("    %s presets %.1f / %.1f\n", what, hiOut, hiIn);
            CHECK (hiOut < (kind == 0 ? -66.5 : -79.0), "%s, presets cycling: no crackle (high band %.1f dB, input %.1f dB)", what, hiOut, hiIn);
        }
        // MIDI Chord and MIDI Notes: notes added and removed every 300 ms.
        for (int follow : { 2, 3 })
        {
            auto p = prepared (48000.0, block);
            setPlain (*p, P::follow, (float) follow);
            setPlain (*p, P::voices, 3.0f);
            pumpMessages (30);
            CrackleSource src;
            src.kind = kind;
            std::vector<float> in, out;
            const std::vector<std::vector<int>> sets { { 65 }, { 65, 69 }, { 65, 69, 72 }, { 69, 72 }, { 57, 65 }, {},
                                                       { 60, 64, 67, 71 }, { 64 }, {}, { 55, 59, 62 } };
            std::vector<int> held;
            for (int b = 0; b < blocks; ++b)
            {
                juce::MidiBuffer midi;
                if (b % 56 == 0)
                {
                    const auto& next = sets[(size_t) ((b / 56) % (int) sets.size())];
                    for (int nn : held) midi.addEvent (juce::MidiMessage::noteOff (1, nn), 17);
                    for (int nn : next) midi.addEvent (juce::MidiMessage::noteOn (1, nn, 0.8f), 17);
                    held = next;
                }
                juce::AudioBuffer<float> buf (2, block);
                for (int s = 0; s < block; ++s) { const float x = src.next(); buf.setSample (0, s, x); buf.setSample (1, s, x); in.push_back (x); }
                p->processBlock (buf, midi);
                out.insert (out.end(), buf.getReadPointer (0), buf.getReadPointer (0) + block);
            }
            const double hiIn = highBandDb (in, 24000), hiOut = highBandDb (out, 24000);
            // 1.1.1 over chords: -69 dB against a -93 dB input.
            if (std::getenv ("SIREN_VERBOSE")) std::printf ("    %s midi%d %.1f / %.1f\n", what, follow, hiOut, hiIn);
            CHECK (hiOut < hiIn + 6.0, "%s, %s, notes added and removed: no crackle (high band %.1f dB, input %.1f dB)",
                   what, follow == 2 ? "MIDI Chord" : "MIDI Notes", hiOut, hiIn);
        }
    }
}

void dumpPresets (const juce::File& folder)
{
    folder.createDirectory();
    const auto& all = siren::factoryPresets();
    const int blockSizes[] = { 512, 384, 1024, 97, 256, 441, 128, 700 };
    int followedBeat = 0;
    // 1.1.0: SIREN_DUMP_VIA_LINK sends the beat through Siren Link instead of the sidechain
    // (Siren's sidechain bus disabled, as in Serato Studio). It must render exactly as routed.
    const bool viaLink = std::getenv ("SIREN_DUMP_VIA_LINK") != nullptr;
    for (int i = 0; i < (int) all.size(); ++i)
    {
        auto p = std::make_unique<SirenProcessor>();
        p->setBusesLayout (layout (juce::AudioChannelSet::stereo(), viaLink ? juce::AudioChannelSet::disabled() : juce::AudioChannelSet::stereo()));
        p->prepareToPlay (48000.0, 1024);
        SirenLinkProcessor link;
        link.prepareToPlay (48000.0, 1024);
        DumpHead head;
        p->setPlayHead (&head);
        p->loadFactoryPreset (i);
        pumpMessages (30);
        Vowel v; v.sr = 48000.0;
        juce::MemoryOutputStream out;
        int64_t t = 0;
        for (int b = 0; t < (int64_t) (48000 * 12); ++b)
        {
            const int n = blockSizes[b % 8];
            // The vocal walks a C major melody; the beat plays C, Am, F, G (one bar each at 90 BPM)
            // with a kick, then 3 s of silence on the sidechain (a breakdown), then the beat again.
            juce::AudioBuffer<float> buf (4, n);
            for (int s = 0; s < n; ++s)
            {
                const double sec = (double) (t + s) / 48000.0;
                const int mel[] = { 60, 62, 64, 65, 67, 69, 71, 72 };
                v.midi = mel[(int) (sec * 3.0) % 8];
                const float x = v.next();
                buf.setSample (0, s, x); buf.setSample (1, s, x);
                const int roots[] = { 0, 9, 5, 7 };
                const bool minor = ((int) (sec / (60.0 / 90.0 * 4.0)) % 4) == 1;
                const int root = roots[(int) (sec / (60.0 / 90.0 * 4.0)) % 4];
                float beat = 0.0f;
                if (! (sec >= 6.0 && sec < 9.0))
                {
                    const int tones[] = { 0, minor ? 3 : 4, 7 };
                    for (int k : tones)
                    {
                        const double f = 440.0 * std::pow (2.0, (60 + root + k - 69) / 12.0);
                        for (int h = 1; h <= 4; ++h) beat += (float) (0.04 / h * std::sin (2.0 * juce::MathConstants<double>::pi * f * h * sec));
                    }
                    const double ph = std::fmod (sec, 60.0 / 90.0);
                    if (ph < 0.08) beat += (float) (0.5 * std::exp (-ph * 40.0) * std::sin (2.0 * juce::MathConstants<double>::pi * 55.0 * ph));
                }
                buf.setSample (2, s, beat); buf.setSample (3, s, beat);
            }
            juce::MidiBuffer midi;
            if (viaLink)
            {
                juce::AudioBuffer<float> beat (2, n);
                beat.copyFrom (0, 0, buf, 2, 0, n);
                beat.copyFrom (1, 0, buf, 3, 0, n);
                link.processBlock (beat, midi);   // the beat's track first, then the vocal's
                juce::AudioBuffer<float> vocal (buf.getArrayOfWritePointers(), 2, n);
                p->processBlock (vocal, midi);
            }
            else
                p->processBlock (buf, midi);
            head.ppq += n * head.bpm / 60.0 / 48000.0;
            out.write (buf.getReadPointer (0), (size_t) n * sizeof (float));
            out.write (buf.getReadPointer (1), (size_t) n * sizeof (float));
            t += n;
        }
        p->setPlayHead (nullptr);
        if (p->getVisualState().chordSource.load() == 1 || p->getVisualState().chordSource.load() == 2) ++followedBeat;
        folder.getChildFile (juce::String (i).paddedLeft ('0', 3) + ".f32").replaceWithData (out.getData(), out.getDataSize());
    }
    std::printf ("dumped %d presets to %s (%d ended on a chord from the sidechain beat or the Chord Map)\n", (int) all.size(), folder.getFullPathName().toRawUTF8(), followedBeat);
}

// --- 1.2.0: Motion (Pulse, Hold, Throws, Undertone) and the per-voice outputs ------------------
/** Sings through a processor whose buffer carries every enabled output channel; returns the
    energy of each channel (sum of squares) after `skip` blocks. */
std::vector<double> singMulti (SirenProcessor& p, int blocks, Vowel& v, int skip = 40)
{
    const int channels = juce::jmax (p.getTotalNumInputChannels(), p.getTotalNumOutputChannels());
    std::vector<double> e ((size_t) channels, 0.0);
    for (int b = 0; b < blocks; ++b)
    {
        juce::AudioBuffer<float> buf (channels, 512);
        buf.clear();
        for (int s = 0; s < 512; ++s) { const float x = v.next(); buf.setSample (0, s, x); buf.setSample (1, s, x); }
        juce::MidiBuffer midi;
        p.processBlock (buf, midi);
        if (b >= skip)
            for (int c = 0; c < channels; ++c)
                for (int s = 0; s < 512; ++s) e[(size_t) c] += (double) buf.getSample (c, s) * buf.getSample (c, s);
    }
    return e;
}

void testMotion()
{
    section ("1.2.0: per-voice outputs");
    {
        SirenProcessor q;
        auto l = layout (juce::AudioChannelSet::stereo());
        l.outputBuses.getReference (1) = juce::AudioChannelSet::stereo();
        l.outputBuses.getReference (5) = juce::AudioChannelSet::mono();
        CHECK (q.checkBusesLayoutSupported (l), "stereo Voice 1 + mono Undertone outputs accepted");
        CHECK (q.getBusCount (false) == 9, "9 output buses: main + Voice 1-4, Undertone, Double, Siren, Vocoder (%d)", q.getBusCount (false));
        for (int b = 1; b < q.getBusCount (false); ++b)
            CHECK (! q.getBus (false, b)->isEnabled(), "extra output %d is off by default", b);
        l.outputBuses.getReference (2) = juce::AudioChannelSet::create5point1();
        CHECK (! q.checkBusesLayoutSupported (l), "a 5.1 extra output is refused");
    }
    auto run = [] (bool multi, std::vector<double>& e)
    {
        auto p = std::make_unique<SirenProcessor>();
        auto l = layout (juce::AudioChannelSet::stereo());
        l.outputBuses.getReference (1) = juce::AudioChannelSet::stereo();   // Voice 1
        const bool ok = p->setBusesLayout (l);
        p->prepareToPlay (48000.0, 512);
        setPlain (*p, P::follow, (float) siren::Follow::Key);
        setPlain (*p, P::voices, 2.0f);
        setPlain (*p, P::mix, 100.0f);
        p->setMultiOut (multi);
        Vowel v;
        e = singMulti (*p, 160, v);
        return ok && p->getTotalNumOutputChannels() == 4;
    };
    std::vector<double> off, on;
    CHECK (run (false, off) && run (true, on), "the host can enable the Voice 1 output");
    CHECK (off[2] + off[3] == 0.0, "Multi-Out off: the extra output stays silent (%.3g)", off[2] + off[3]);
    CHECK (on[2] + on[3] > 1.0, "Multi-Out on: Voice 1 comes out of its own output (%.3g)", on[2] + on[3]);
    CHECK (on[0] < off[0] * 0.95, "and leaves the main mix (main %.3g vs %.3g)", on[0], off[0]);
    {
        auto a = prepared();
        a->setMultiOut (true);
        juce::MemoryBlock blob;
        a->getStateInformation (blob);
        auto b = prepared();
        b->setStateInformation (blob.getData(), (int) blob.getSize());
        CHECK (b->isMultiOut(), "Multi-Out is saved with the session");
        auto dir = juce::File::getSpecialLocation (juce::File::tempDirectory).getChildFile ("siren-multiout-test");
        dir.deleteRecursively();
        a->getPresets().setUserPresetDirectory (dir);
        CHECK (a->getPresets().saveUser ("Routed"), "preset saved with Multi-Out on");
        const auto files = a->getPresets().userPresets();
        CHECK (files.size() == 1 && ! files[0].loadFileAsString().contains ("multiOut"), "Multi-Out is routing, not part of a preset");
        dir.deleteRecursively();
    }

    section ("1.2.0: MIDI C0 (Hold) and D0 (Throw)");
    {
        auto p = prepared();
        setPlain (*p, P::follow, (float) siren::Follow::MidiNotes);
        setPlain (*p, P::voices, 4.0f);
        setPlain (*p, P::throwLevel, 60.0f);
        Vowel v;
        juce::MidiBuffer m;
        for (int note : { siren::pid::kHoldNote, siren::pid::kThrowNote, 60 }) m.addEvent (juce::MidiMessage::noteOn (1, note, (juce::uint8) 100), 0);
        feedVowel (*p, 40, v, &m);
        const auto& vs = p->getVisualState();
        CHECK (vs.harmNote[0].load() == 60 && vs.harmNote[1].load() == -1, "C0 and D0 are not sung (%d %d)", vs.harmNote[0].load(), vs.harmNote[1].load());
        CHECK (p->getEngine().isThrowing(), "D0 throws the last word");
        pumpMessages (120);
        CHECK (plain (*p, P::hold) >= 0.5f, "C0 latches Hold on");
        juce::MidiBuffer again;
        again.addEvent (juce::MidiMessage::noteOff (1, siren::pid::kHoldNote), 0);
        feedVowel (*p, 4, v, &again);
        pumpMessages (120);
        CHECK (plain (*p, P::hold) >= 0.5f, "releasing C0 keeps it latched");
        juce::MidiBuffer third;
        third.addEvent (juce::MidiMessage::noteOn (1, siren::pid::kHoldNote, (juce::uint8) 100), 0);
        feedVowel (*p, 4, v, &third);
        pumpMessages (120);
        CHECK (plain (*p, P::hold) < 0.5f, "C0 again lets go");
    }

    section ("1.2.0: Pulse pattern in sessions and presets; presets leave Hold alone");
    {
        auto a = prepared();
        auto pat = siren::pulsePreset (3);
        pat.step[2][5] = 0.4f;
        a->setPulsePattern (pat);
        juce::MemoryBlock blob;
        a->getStateInformation (blob);
        auto b = prepared();
        b->setStateInformation (blob.getData(), (int) blob.getSize());
        float worst = 0.0f;
        const auto got = b->getPulsePattern();
        for (int l = 0; l < siren::kPulseLanes; ++l)
            for (int s = 0; s < siren::kPulseSteps; ++s) worst = std::max (worst, std::abs (got.step[(size_t) l][(size_t) s] - pat.step[(size_t) l][(size_t) s]));
        CHECK (worst < 1.0e-3f, "the Pulse pattern is saved with the session (worst %.4f)", worst);

        auto dir = juce::File::getSpecialLocation (juce::File::tempDirectory).getChildFile ("siren-pulse-test");
        dir.deleteRecursively();
        b->getPresets().setUserPresetDirectory (dir);
        CHECK (b->getPresets().saveUser ("Gated"), "user preset with a custom pattern saved");
        b->setPulsePattern (siren::pulsePreset (0));
        CHECK (b->loadUserPreset (b->getPresets().userPresets()[0]) && std::abs (b->getPulsePattern().step[2][5] - 0.4f) < 1.0e-3f,
               "loading it brings the pattern back");
        dir.deleteRecursively();

        setPlain (*b, P::hold, 1.0f);
        bool patternsOk = true;
        const auto& all = siren::factoryPresets();
        for (int i = 0; i < b->getNumPrograms(); ++i)
        {
            b->setCurrentProgram (i);
            patternsOk &= b->getPulsePattern() == siren::pulsePreset (all[(size_t) i].pulse);
        }
        CHECK (plain (*b, P::hold) >= 0.5f, "stepping through every factory preset leaves Hold alone");
        CHECK (patternsOk, "each factory preset brings its own Pulse pattern");
        setPlain (*b, P::hold, 0.0f);
    }

    section ("1.2.0: off by default (an old session sounds as it did)");
    {
        auto p = prepared();
        CHECK (plain (*p, P::pulseOn) < 0.5f && plain (*p, P::hold) < 0.5f && plain (*p, P::underLevel) == 0.0f
               && plain (*p, P::throwLevel) == 0.0f && ! p->isMultiOut(), "Pulse, Hold, Undertone, Throws and Multi-Out start off");
    }
}

// --- 1.3.0: MIDI out, the Vocoder output, Undo/Redo, Ripple's Motion lock, favourites ----------
/** Sings `blocks` of a vowel and collects the MIDI Siren sends (note, velocity; 0 = off). */
std::vector<juce::MidiMessage> singForMidi (SirenProcessor& p, int blocks, Vowel& v)
{
    std::vector<juce::MidiMessage> out;
    for (int b = 0; b < blocks; ++b)
    {
        juce::AudioBuffer<float> buf (2, 512);
        for (int s = 0; s < 512; ++s) { const float x = v.next(); buf.setSample (0, s, x); buf.setSample (1, s, x); }
        juce::MidiBuffer midi;
        if (b == 0) midi.addEvent (juce::MidiMessage::controllerEvent (1, 74, 10), 0);   // input that must not come back out
        p.processBlock (buf, midi);
        for (const auto m : midi) out.push_back (m.getMessage());
    }
    return out;
}

void test13()
{
    section ("1.3.0: MIDI out");
    {
        SirenProcessor q;
        CHECK (q.producesMidi() && q.acceptsMidi(), "Siren takes and sends MIDI");
    }
    {
        auto p = prepared();
        setPlain (*p, P::follow, (float) siren::Follow::Key);
        setPlain (*p, P::voices, 2.0f);
        Vowel v;
        const auto off = singForMidi (*p, 60, v);
        CHECK (off.empty(), "off: nothing goes out, not even the MIDI that came in (%d)", (int) off.size());
        setPlain (*p, P::midiOut, 1.0f);
        setPlain (*p, P::midiOutChannel, 4.0f);   // a choice: index 4 is channel 5
        const auto on = singForMidi (*p, 60, v);
        int ons = 0, wrongChannel = 0, ccs = 0;
        for (const auto& m : on)
        {
            if (m.isNoteOn()) { ++ons; wrongChannel += m.getChannel() != 5; }
            if (m.isController()) ++ccs;
        }
        CHECK (ons == 2 && wrongChannel == 0 && ccs == 0, "on: the two harmony notes, on channel 5 (%d notes, %d elsewhere)", ons, wrongChannel);
        setPlain (*p, P::midiOutChannel, 8.0f);
        const auto moved = singForMidi (*p, 20, v);
        bool offOn5 = false;
        for (const auto& m : moved) offOn5 |= m.isNoteOff() && m.getChannel() == 5;
        setPlain (*p, P::midiOut, 0.0f);
        const auto stop = singForMidi (*p, 20, v);
        int offs = 0;
        for (const auto& m : stop) offs += m.isNoteOff();
        CHECK (offOn5 || offs >= 2, "notes end on the channel they started on");
        int sounding = 0;
        for (const auto* list : { &on, &moved, &stop })
            for (const auto& m : *list) sounding += m.isNoteOn() ? 1 : m.isNoteOff() ? -1 : 0;
        CHECK (sounding == 0, "switching it off ends every note (%d left)", sounding);
        juce::MemoryBlock blob;
        setPlain (*p, P::midiOut, 1.0f);
        auto dir = juce::File::getSpecialLocation (juce::File::tempDirectory).getChildFile ("siren-midiout-test");
        dir.deleteRecursively();
        p->getPresets().setUserPresetDirectory (dir);
        p->getPresets().saveUser ("Routed");
        setPlain (*p, P::midiOut, 0.0f);
        p->loadUserPreset (p->getPresets().userPresets()[0]);
        CHECK (plain (*p, P::midiOut) < 0.5f, "MIDI out is routing: a preset never switches it");
        dir.deleteRecursively();
    }

    section ("1.3.0: the Vocoder output");
    {
        auto run = [] (bool bus, std::vector<double>& e)
        {
            auto p = std::make_unique<SirenProcessor>();
            auto l = layout (juce::AudioChannelSet::stereo());
            if (bus) l.outputBuses.getReference (8) = juce::AudioChannelSet::stereo();   // Vocoder
            const bool ok = p->setBusesLayout (l);
            p->prepareToPlay (48000.0, 512);
            setPlain (*p, P::follow, (float) siren::Follow::Key);
            setPlain (*p, P::voices, 1.0f);
            setPlain (*p, P::level (0), 0.0f);   // the Vocoder alone (it plays the lead's note)
            setPlain (*p, P::mix, 100.0f);
            setPlain (*p, P::vocLevel, 100.0f);
            p->setMultiOut (bus);
            Vowel v;
            e = singMulti (*p, 160, v);
            return ok;
        };
        std::vector<double> main, routed;
        CHECK (run (false, main) && run (true, routed), "the host can enable the Vocoder output");
        CHECK (main[0] > 1.0, "the Vocoder sings in the main mix (%.3g)", main[0]);
        CHECK (routed.size() >= 4 && routed[2] > 1.0 && routed[0] < 0.1 * main[0], "routed: on its own output (%.3g), out of the main (%.3g)",
               routed.size() >= 4 ? routed[2] : 0.0, routed[0]);
    }

    section ("1.3.0: a 1.2 Pulse pattern gets a Vocoder lane");
    {
        auto p = prepared();
        juce::ValueTree t ("Root");
        juce::StringArray lanes;
        for (int l = 0; l < 5; ++l) lanes.add (l == 0 ? "1,0,1,0,1,0,1,0,1,0,1,0,1,0,1,0" : "1,1,1,1,1,1,1,1,1,1,1,1,1,1,1,1");
        juce::MemoryBlock blob;
        p->getStateInformation (blob);
        auto xml = juce::AudioProcessor::getXmlFromBinary (blob.getData(), (int) blob.getSize());
        auto tree = juce::ValueTree::fromXml (*xml);
        tree.getOrCreateChildWithName (siren::state::kPulse, nullptr).setProperty (siren::state::kData, lanes.joinIntoString (";"), nullptr);
        juce::MemoryBlock old;
        juce::AudioProcessor::copyXmlToBinary (*tree.createXml(), old);
        auto q = prepared();
        q->setStateInformation (old.getData(), (int) old.getSize());
        const auto pat = q->getPulsePattern();
        CHECK (pat.step[5] == pat.step[0] && pat.step[0][1] == 0.0f, "the Vocoder lane follows Voice 1");
    }

    section ("1.3.0: Undo and Redo");
    {
        auto p = prepared();
        auto* lvl = p->getState().getParameter (P::level (0));
        const float before = lvl->getValue();
        CHECK (! p->canUndo(), "a new Siren has nothing to undo");
        lvl->beginChangeGesture(); lvl->setValueNotifyingHost (0.2f); lvl->setValueNotifyingHost (0.3f); lvl->endChangeGesture();
        CHECK (p->canUndo(), "a knob move is a step");
        p->undo();
        CHECK (std::abs (lvl->getValue() - before) < 1.0e-6f && p->canRedo(), "Undo puts it back");
        p->redo();
        CHECK (std::abs (lvl->getValue() - 0.3f) < 1.0e-6f, "Redo does it again");
        lvl->setValueNotifyingHost (0.9f);   // automation: no gesture
        p->undo();
        CHECK (std::abs (lvl->getValue() - before) < 1.0e-6f, "automation is not a step (Undo goes back past the knob move)");

        p->redo();
        const auto snapBefore = plain (*p, P::arrangement);
        p->setCurrentProgram (3);
        const auto afterPreset = plain (*p, P::arrangement);
        p->undo();
        pumpMessages (60);
        CHECK (plain (*p, P::arrangement) == snapBefore, "a preset is one step (arrangement %.0f -> %.0f -> %.0f)", snapBefore, afterPreset, plain (*p, P::arrangement));
        p->ripple (1234);
        p->undo();
        pumpMessages (60);
        CHECK (plain (*p, P::arrangement) == snapBefore, "Ripple is one step");
        const auto pat = p->getPulsePattern();
        p->setPulseStep (2, 3, 0.0f);
        p->undo();
        CHECK (p->getPulsePattern() == pat, "a Pulse step is one step");
        setPlain (*p, P::range, 2.0f);
        p->beginUndoStep(); setPlain (*p, P::range, 0.0f); p->endUndoStep();
        CHECK (! p->canRedo(), "a setup change is not a step");
        juce::MemoryBlock blob;
        p->getStateInformation (blob);
        p->setStateInformation (blob.getData(), (int) blob.getSize());
        CHECK (! p->canUndo() && ! p->canRedo(), "loading a session starts the history over");
        for (int i = 0; i < 130; ++i) { lvl->beginChangeGesture(); lvl->setValueNotifyingHost ((float) (i % 10) / 10.0f + 0.05f); lvl->endChangeGesture(); }
        int depth = 0;
        while (p->canUndo() && depth < 1000) { p->undo(); ++depth; }
        CHECK (depth == 100, "the history keeps the last 100 steps (%d)", depth);
    }

    section ("1.3.0: Ripple's Motion section");
    {
        auto p = prepared();
        p->setGroupLocked (SirenProcessor::GMotion, true);
        const auto pat = p->getPulsePattern();
        std::vector<float> motion;
        auto grab = [&] { std::vector<float> m; for (auto id : { P::pulseOn, P::underLevel, P::throwLevel, P::vocLevel, P::autoFormant, P::pulseMode }) m.push_back (plain (*p, id)); return m; };
        motion = grab();
        for (int i = 0; i < 12; ++i) p->ripple (100 + i);
        CHECK (grab() == motion && p->getPulsePattern() == pat, "locked: Ripple leaves Motion alone");
        p->setGroupLocked (SirenProcessor::GMotion, false);
        bool moved = false;
        for (int i = 0; i < 12 && ! moved; ++i) { p->ripple (200 + i); moved = grab() != motion; }
        CHECK (moved, "unlocked: Ripple rolls it");
        CHECK (SirenProcessor::groupName (SirenProcessor::GMotion) == "Motion", "the lock is called Motion");
        float worst = 0.0f;
        for (int i = 0; i < 20; ++i) { p->ripple (300 + i); worst = std::max (worst, plain (*p, P::vocLevel)); }
        CHECK (worst <= 40.0f, "and keeps the Vocoder modest (at most %.0f%%)", worst);
    }

    section ("1.3.0: the preset browser and favourites");
    {
        auto p = prepared();
        auto dir = juce::File::getSpecialLocation (juce::File::tempDirectory).getChildFile ("siren-fav-test");
        dir.deleteRecursively();
        p->getPresets().setUserPresetDirectory (dir);
        p->getPresets().saveUser ("My Hook");
        siren::ui::PresetBrowser b (*p);
        CHECK (b.getNumShown() == p->getNumPrograms() + 1, "every preset is listed, user presets too (%d)", b.getNumShown());
        b.setSearch ("trance");
        CHECK (b.getNumShown() == 1 && b.shownName (0) == "Trance Gate Choir", "search filters as you type (%d: %s)", b.getNumShown(), b.shownName (0).toRawUTF8());
        b.setSearch ("motion");
        const int motion = b.getNumShown();
        CHECK (motion == 8, "a category name finds its presets (%d)", motion);
        b.toggleStar (0);
        b.toggleStar (1);
        b.setSearch ("");
        b.setStarredOnly (true);
        CHECK (b.getNumShown() == 2, "STARRED shows the two starred presets (%d)", b.getNumShown());
        CHECK (dir.getChildFile ("Favourites.txt").loadFileAsString().contains ("factory:Motion/"), "stars are kept beside the user presets");
        siren::ui::PresetBrowser again (*p);
        again.setStarredOnly (true);
        CHECK (again.getNumShown() == 2, "and come back next time");
        again.loadShown (0);
        CHECK (p->getPresets().currentPresetName().endsWith (again.shownName (0)), "clicking one loads it (%s)", p->getPresets().currentPresetName().toRawUTF8());
        again.toggleStar (0);
        CHECK (again.getNumShown() == 1, "a star can be taken away");
        b.setStarredOnly (false);
        b.setSearch ("my hook");
        b.loadShown (0);
        CHECK (p->getPresets().currentPresetName() == "My Hook", "a user preset loads from the browser");
        dir.deleteRecursively();
    }
}

int main()
{
    juce::ScopedJuceInitialiser_GUI gui;

    // 1.1.0: a private Beat Link region for this run (never a real Siren Link's).
#if defined(_WIN32)
    const auto region = "Local\\SirenPluginTests-" + juce::String::toHexString (juce::Random::getSystemRandom().nextInt64());
    _putenv_s ("SIREN_LINK_REGION", region.toRawUTF8());
#else
    const auto region = "/siren-plugintests-" + juce::String ((int) getpid());
    setenv ("SIREN_LINK_REGION", region.toRawUTF8(), 1);
#endif
    struct Cleanup { juce::String name; ~Cleanup() { siren::link::Mapping::unlink (name.toStdString()); } } cleanup { region };

    if (const char* dir = std::getenv ("SIREN_DUMP")) { dumpPresets (juce::File (dir)); return 0; }

    // SIREN_ONLY=sound runs only the sound-change test (debugging).
    if (const char* only = std::getenv ("SIREN_ONLY"); only != nullptr && juce::String (only) == "sound")
    {
        testSoundChangesAreSeamless();
        std::printf ("\n%d checks, %d failures\n", checks, failures);
        return failures == 0 ? 0 : 1;
    }

    testParameters();
    testTextRoundTrip();
    testBuses();
    testLatencyAndProcessing();
    testMidi();
    testHostBypass();
    testState();
    testPresets();
    testMixLock();
    testSoundChangesAreSeamless();
    testNoCrackle();
    testCompareAndMorph();
    testMidiLearn();
    testRipple();
    testAudition();
    testEditor();
    testIdentity();
    testHostReportAndHints();
    testSirenLinkPlugin();
    testSirenHearsLink();
    testDrumSidechainWithLink();
    testScaleSelector();
    testMotion();
    test13();

    std::printf ("\n%d checks, %d failures\n", checks, failures);
    return failures == 0 ? 0 : 1;
}
