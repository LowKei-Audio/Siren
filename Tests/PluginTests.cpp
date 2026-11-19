// Siren plugin-layer tests: the real processor and editor, no host.
// Covers parameters and bindings, text round trips, buses (incl. sidechain),
// latency (reported to the host), processing at awkward block sizes, mono,
// MIDI-played pads, host bypass, state and preset round trips, factory presets
// (every one contained and audible), seamless sound changes (no click, the old
// repeats and tail keep ringing), Mix Lock, A/B compare and morph, MIDI learn,
// Ripple with locks, the standalone audition player, and the editor: both layouts,
// both themes, resize, and real mouse gestures on the seawall, the rhythm steps and
// the pads.
//
// Run: SirenPluginTests             -> exits non-zero on any failure.
//      SIREN_SNAPSHOT_DIR=/path SirenPluginTests
//                                     -> also writes editor screenshots there.

#include "PluginProcessor.h"
#include "PluginEditor.h"
#include "Params/ParameterIDs.h"
#include "Params/ParameterLayout.h"

#include <algorithm>
#include <cstdio>
#include <functional>
#include <cstdlib>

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

// --- Tests -------------------------------------------------------------------------------------
void testParameters()
{
    section ("Parameters and bindings");
    SirenProcessor p;
    const int n = p.getParameters().size();
    CHECK (n == 76, "parameter count %d", n);
    CHECK (p.getNumBindings() == n, "every parameter is bound to the engine (%d of %d)", p.getNumBindings(), n);

    juce::StringArray ids;
    for (auto* param : p.getParameters())
        if (auto* rp = dynamic_cast<juce::RangedAudioParameter*> (param)) ids.add (rp->getParameterID());
    juce::StringArray unique (ids);
    unique.removeDuplicates (false);
    CHECK (ids.size() == n && unique.size() == ids.size(), "all parameters have unique IDs");
    CHECK (ids.contains ("echo_time") && ids.contains ("pad_tape_stop") && ids.contains ("wash_shimmer") && ids.contains ("rhythm_step_16")
           && ids.contains ("route_undertow"), "expected ID scheme");

    const siren::EngineParams d;
    CHECK (std::abs (plain (p, P::decay) - d.decayS) < 1.0e-3f && std::abs (plain (p, P::mix) - 35.0f) < 1.0e-3f
           && std::abs (plain (p, P::feedback) - 40.0f) < 1.0e-3f, "Init: tape ping-pong into a plate at 35%%");
    CHECK ((int) plain (p, P::style) == (int) siren::Style::Plate && (int) plain (p, P::mode) == (int) siren::EchoMode::PingPong
           && (int) plain (p, P::character) == (int) siren::Character::Tape, "default: Ping-Pong, Tape, Plate");
    for (int k = 0; k < siren::kMaxSteps; ++k)
        CHECK ((int) plain (p, P::step (k)) == siren::kDefaultSteps[(size_t) k], "default rhythm step %d", k + 1);
    CHECK (plain (p, P::heatShield) == 1.0f, "safety on by default");

    CHECK (p.getBypassParameter() != nullptr && p.getBypassParameter() == p.getState().getParameter (P::bypass),
           "host bypass maps to the soft bypass parameter");
    CHECK (! p.getState().getParameter (P::quality)->isAutomatable() && ! p.getState().getParameter (P::seed)->isAutomatable(),
           "Quality and Variation are settings, not automation");
    CHECK (p.getState().getParameter (P::padFreeze)->isAutomatable() && p.getState().getParameter (P::style)->isAutomatable()
           && p.getState().getParameter (P::mode)->isAutomatable() && p.getState().getParameter (P::step (7))->isAutomatable(),
           "pads, style, mode and steps are automatable");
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
    CHECK (p.checkBusesLayoutSupported (layout (juce::AudioChannelSet::stereo(), juce::AudioChannelSet::stereo())), "stereo + stereo sidechain");
    CHECK (p.checkBusesLayoutSupported (layout (juce::AudioChannelSet::stereo(), juce::AudioChannelSet::mono())), "stereo + mono sidechain");
    CHECK (! p.checkBusesLayoutSupported (layout (juce::AudioChannelSet::create5point1())), "5.1 rejected");
    auto mismatch = layout (juce::AudioChannelSet::stereo());
    mismatch.outputBuses.getReference (0) = juce::AudioChannelSet::mono();
    CHECK (! p.checkBusesLayoutSupported (mismatch), "mismatched in/out rejected");
    CHECK (p.getBusCount (true) == 2 && ! p.getBus (true, 1)->isEnabled(), "sidechain exists, disabled by default");
}

void testLatencyAndProcessing()
{
    section ("Latency and processing");
    for (double sr : { 44100.0, 48000.0, 96000.0, 192000.0 })
    {
        auto p = prepared (sr);
        CHECK (p->getLatencySamples() == p->getEngine().getLatencySamples() && p->getLatencySamples() > 0,
               "latency reported at %.0f Hz: %d", sr, p->getLatencySamples());
    }

    for (int block : { 1, 13, 64, 512, 4096 })   // 4096 > the announced 512
    {
        auto p = prepared (48000.0, 512);
        makeClean (*p);
        const float err = nullTest (*p, 2, block, 48000.0);
        CHECK (err < 1.0e-5f, "dry path is exact at block size %d (err %g)", block, err);
    }

    {
        SirenProcessor p;
        CHECK (p.setBusesLayout (layout (juce::AudioChannelSet::mono())), "switch to mono");
        p.setRateAndBufferSizeDetails (48000.0, 256);
        p.prepareToPlay (48000.0, 256);
        makeClean (p);
        CHECK (nullTest (p, 1, 256, 48000.0) < 1.0e-5f, "dry mono path is exact");
        setPlain (p, P::mix, 50.0f);
        juce::Random r (8);
        const float peak = feedNoise (p, 100, r);
        CHECK (std::isfinite (peak) && peak > 0.05f && peak <= 0.97f, "mono echo and wash work (peak %.3f)", peak);
    }

    {
        SirenProcessor p;
        CHECK (p.setBusesLayout (layout (juce::AudioChannelSet::stereo(), juce::AudioChannelSet::stereo())), "enable the sidechain");
        p.setRateAndBufferSizeDetails (48000.0, 512);
        p.prepareToPlay (48000.0, 512);
        makeClean (p);
        setPlain (p, P::duckSource, 1.0f);
        CHECK (nullTest (p, 2, 512, 48000.0) < 1.0e-5f, "dry path with the sidechain bus is exact");
    }

    {
        // MIDI notes play the pads: note 36 = Freeze, 37 = Throw, 38 = Dub, 39 = Tape Stop.
        auto p = prepared();
        juce::Random r (5);
        juce::MidiBuffer on;
        on.addEvent (juce::MidiMessage::noteOn (1, SirenProcessor::kPadBaseNote, (juce::uint8) 100), 0);
        const float peak = feedNoise (*p, 40, r, &on);
        CHECK (p->getVisualState().pad[siren::PadFreeze].load() > 0.5f && p->getEngine().getEchoFreezeAmount() > 0.9f
               && p->getEngine().getWashFreezeAmount() > 0.9f, "MIDI note 36 holds Freeze (echo and wash)");
        CHECK (peak <= 0.97f, "and stays contained (peak %.3f)", peak);
        juce::MidiBuffer off;
        off.addEvent (juce::MidiMessage::noteOff (1, SirenProcessor::kPadBaseNote), 0);
        feedNoise (*p, 20, r, &off);
        CHECK (p->getEngine().getEchoFreezeAmount() < 0.05f, "note off releases it");

        juce::MidiBuffer two;
        two.addEvent (juce::MidiMessage::noteOn (2, SirenProcessor::kPadBaseNote + siren::PadThrow, (juce::uint8) 90), 0);
        feedNoise (*p, 10, r, &two);
        CHECK (p->getVisualState().pad[siren::PadThrow].load() > 0.9f, "note 37 holds Throw (any channel)");
        juce::MidiBuffer panic;
        panic.addEvent (juce::MidiMessage::allNotesOff (2), 0);
        feedNoise (*p, 10, r, &panic);
        CHECK (p->getVisualState().pad[siren::PadThrow].load() < 0.05f, "All Notes Off releases every pad");
    }

    {
        auto p = prepared();
        juce::Random r (6);
        const float peak = feedNoise (*p, 300, r);
        CHECK (std::isfinite (peak) && peak <= 0.97f && peak > 0.05f, "default sound is safe and audible (peak %.3f)", peak);
    }
}

void testHostBypass()
{
    section ("Host bypass through the parameter");
    auto p = prepared();
    setPlain (*p, P::outputGain, 12.0f);
    setPlain (*p, P::mix, 100.0f);
    setPlain (*p, P::padThrow, 1.0f);
    setPlain (*p, P::bypass, 1.0f);
    nullTest (*p, 2, 512, 48000.0, 4800);   // let the bypass ramp settle
    CHECK (nullTest (*p, 2, 512, 48000.0) < 1.0e-6f, "bypassed: exact; gain, mix and a held pad ignored");
}

void testState()
{
    section ("State round trip");
    auto a = prepared();
    setPlain (*a, P::decay, 7.3f);
    setPlain (*a, P::style, (float) siren::Style::Cloud);
    setPlain (*a, P::mode, (float) siren::EchoMode::Rhythm);
    setPlain (*a, P::feel, -12.5f);
    setPlain (*a, P::time, 750.0f);
    setPlain (*a, P::step (2), 2.0f);
    setPlain (*a, P::padDub, 1.0f);   // state round-trips exactly, pads included (CLAP/VST3 requirement)
    a->setProMode (true);
    a->setMixLocked (true);
    a->setGroupLocked (SirenProcessor::GFx, true);
    a->setGroupLocked (SirenProcessor::GRhythm, true);
    a->getMidiLearn().startLearning (a->getState().getParameter (P::decay)->getParameterIndex());
    a->getMidiLearn().handleCc (21, 64);
    a->selectSlot (1);
    setPlain (*a, P::shimAmount, 77.0f);

    juce::MemoryBlock blob;
    a->getStateInformation (blob);

    auto b = prepared();
    b->setStateInformation (blob.getData(), (int) blob.getSize());
    CHECK (std::abs (plain (*b, P::shimAmount) - 77.0f) < 0.05f, "parameters restored");
    CHECK (std::abs (plain (*b, P::decay) - 7.3f) < 0.02f, "slot B started as a copy of A (%.2f)", plain (*b, P::decay));
    CHECK ((int) plain (*b, P::style) == (int) siren::Style::Cloud && (int) plain (*b, P::mode) == (int) siren::EchoMode::Rhythm, "style and mode restored");
    CHECK (std::abs (plain (*b, P::feel) + 12.5f) < 0.06f, "negative Feel restored (%.2f)", plain (*b, P::feel));
    CHECK (std::abs (plain (*b, P::time) - 750.0f) < 0.2f, "time restored (%.1f)", plain (*b, P::time));
    CHECK ((int) plain (*b, P::step (2)) == 2, "rhythm step restored");
    CHECK (plain (*b, P::padDub) == 1.0f, "pad state round-trips exactly (host state reproducibility)");
    CHECK (b->isProMode() && b->isMixLocked(), "view mode and Mix Lock restored");
    CHECK (b->isGroupLocked (SirenProcessor::GFx) && b->isGroupLocked (SirenProcessor::GRhythm)
           && ! b->isGroupLocked (SirenProcessor::GEcho), "Ripple locks restored");
    CHECK (b->getMidiLearn().ccForParam (b->getState().getParameter (P::decay)->getParameterIndex()) == 21, "MIDI map restored");
    CHECK (b->getActiveSlot() == 1, "active compare slot restored");
    b->selectSlot (0);
    CHECK (std::abs (plain (*b, P::shimAmount) - 0.0f) < 0.05f, "slot A restored from the session (%.1f)", plain (*b, P::shimAmount));

    const char junk[] = "not a state";
    b->setStateInformation (junk, (int) sizeof (junk));
    CHECK (std::abs (plain (*b, P::shimAmount)) < 0.05f, "junk state ignored");
}

void testPresets()
{
    section ("Factory and user presets");
    auto p = prepared();
    const auto& all = siren::factoryPresets();
    CHECK (all.size() >= 45, "factory library size %d", (int) all.size());
    CHECK (p->getNumPrograms() == (int) all.size(), "presets exposed as host programs");

    int unknownIds = 0;
    for (const auto& fp : all)
        for (const auto& [id, v] : fp.values)
            if (p->getState().getParameter (id) == nullptr) { ++unknownIds; std::printf ("  unknown id '%s' in %s\n", id.toRawUTF8(), fp.name.toRawUTF8()); }
    CHECK (unknownIds == 0, "factory presets reference only real parameters");

    juce::Random r (9);
    for (int i = 0; i < p->getNumPrograms(); ++i)
    {
        setPlain (*p, P::padThrow, 1.0f);   // a held pad survives loading a sound
        p->setCurrentProgram (i);
        bool ok = true;
        for (const auto& [id, v] : all[(size_t) i].values)
        {
            auto* rp = p->getState().getParameter (id);
            const float expected = rp->convertFrom0to1 (rp->convertTo0to1 (v));
            ok &= std::abs (plain (*p, id) - expected) < 0.06f;
        }
        CHECK (ok, "preset %d (%s) applied its values", i, all[(size_t) i].name.toRawUTF8());
        CHECK (plain (*p, P::padThrow) == 1.0f, "preset %s leaves the performance pads alone", all[(size_t) i].name.toRawUTF8());
        setPlain (*p, P::padThrow, 0.0f);
        const float peak = feedNoise (*p, 80, r);
        CHECK (peak <= 0.97f && peak > 0.02f && std::isfinite (peak), "preset %s is contained and audible (peak %.3f)", all[(size_t) i].name.toRawUTF8(), peak);
    }
    CHECK (plain (*p, P::bypass) == 0.0f, "presets never bypass");

    auto dir = juce::File::getSpecialLocation (juce::File::tempDirectory).getChildFile ("bw-preset-test");
    dir.deleteRecursively();
    p->getPresets().setUserPresetDirectory (dir);
    setPlain (*p, P::decay, 4.2f);
    p->setProMode (true);
    p->setGroupLocked (SirenProcessor::GWash, true);
    CHECK (p->getPresets().saveUser ("My Harbour"), "user preset saved");
    const auto files = p->getPresets().userPresets();
    CHECK (files.size() == 1 && files[0].hasFileExtension (".bwpreset"), "user preset listed");
    const auto text = files[0].loadFileAsString();
    CHECK (! text.contains ("uiMode") && ! text.contains ("MidiMap") && ! text.contains ("Locks") && ! text.contains ("mixLock"),
           "view, Mix Lock, MIDI map and locks are not part of a preset");
    setPlain (*p, P::decay, 1.0f);
    p->setProMode (false);
    CHECK (p->loadUserPreset (files[0]), "user preset loads");
    CHECK (std::abs (plain (*p, P::decay) - 4.2f) < 0.02f && ! p->isProMode(), "user preset restores the sound, not the view");
    dir.deleteRecursively();
}

void testMixLock()
{
    section ("Mix Lock: presets, A/B and Ripple keep the Mix");
    auto p = prepared();
    setPlain (*p, P::mix, 100.0f);
    p->setMixLocked (true);
    for (int i : { 1, 9, 20, 35 }) p->setCurrentProgram (i);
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

// Every sound change (host program, factory preset, A/B, Ripple, mode, character and style
// changes) switches voices seamlessly: no click, the dry signal never dips, and the old
// repeats and tail keep ringing.
void testSoundChangesAreSeamless()
{
    section ("Sound changes: no click, no dry dropout, the old repeats and tail ring on");
    auto p = prepared();
    const int block = 512, segment = 32 * block;   // ~0.34 s per sound
    std::vector<float> l, r;
    std::vector<int> switches;
    std::vector<juce::String> names;
    double ph = 0.0;
    auto play = [&] (int samples)
    {
        juce::MidiBuffer midi;
        for (int done = 0; done < samples; done += block)
        {
            juce::AudioBuffer<float> buf (2, block);
            for (int i = 0; i < block; ++i)
            {
                const float v = 0.35f * (float) (std::sin (ph) + 0.4 * std::sin (2 * ph) + 0.2 * std::sin (3 * ph))
                              * (float) std::min (1.0, (double) (l.size() + (size_t) i) / 240.0);
                ph += 2.0 * juce::MathConstants<double>::pi * 233.08 / 48000.0;
                buf.setSample (0, i, v); buf.setSample (1, i, v);
            }
            p->processBlock (buf, midi);
            l.insert (l.end(), buf.getReadPointer (0), buf.getReadPointer (0) + block);
            r.insert (r.end(), buf.getReadPointer (1), buf.getReadPointer (1) + block);
        }
    };
    std::vector<juce::String> snapshots;
    auto describe = [&]
    {
        juce::String out;
        for (const char* id : { P::mode, P::character, P::time, P::sync, P::div, P::feedback, P::reverse, P::pitch, P::drive,
                                P::wow, P::age, P::diffuse, P::style, P::decay, P::echoToWash, P::dryToWash, P::undertow, P::shimAmount, P::mix })
            out << id << "=" << juce::String (plain (*p, id), 2) << " ";
        return out;
    };
    auto change = [&] (const juce::String& name, const std::function<void()>& f)
    {
        switches.push_back ((int) l.size());
        names.push_back (name);
        const auto before = describe();
        const auto swapsBefore = p->getEngine().getSwapCount();
        f();
        snapshots.push_back ("from: " + before + "\n      to:   " + describe());
        play (8 * block);   // ~85 ms
        CHECK (p->getEngine().getSwapCount() > swapsBefore, "%s: a new voice within 85 ms", name.toRawUTF8());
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
    // Step through every value of each structural choice (always to a different value).
    auto stepChoice = [&] (const char* id, int count, const char* label)
    {
        for (int s = 0; s < count; ++s)
            change (juce::String (label) + " " + juce::String (s), [&] {
                setPlain (*p, id, (float) (((int) plain (*p, id) + 1) % count)); });
    };
    stepChoice (P::style, siren::kNumStyles, "style");
    stepChoice (P::mode, siren::kNumEchoModes, "mode");
    stepChoice (P::character, siren::kNumCharacters, "character");

    std::vector<float> d (l.size(), 0.0f);
    for (size_t i = 2; i < l.size(); ++i)
        d[i] = std::max (std::abs (l[i] - 2 * l[i - 1] + l[i - 2]), std::abs (r[i] - 2 * r[i - 1] + r[i - 2]));
    auto sharpest = [&] (int a, int b) { return *std::max_element (d.begin() + a, d.begin() + b); };
    float worst = 0.0f;
    for (size_t k = 0; k < switches.size(); ++k)
    {
        const int at = switches[k];
        const float ref = std::max (sharpest (at - segment + 8 * block, at - block), sharpest (at + 8 * block, at + segment - block)) + 1.0e-6f;
        float m = 0.0f;
        int where = at;
        for (int i = at - 16; i < at + 8 * block; ++i) if (d[(size_t) i] > m) { m = d[(size_t) i]; where = i; }
        worst = std::max (worst, m / ref);
        CHECK (m / ref < 1.25f, "%s: no click (%.2f, %d samples after the change)", names[k].toRawUTF8(), m / ref, where - at);
        if (m / ref >= 1.25f && std::getenv ("SIREN_VERBOSE") != nullptr)
        {
            std::printf ("      %s\n", snapshots[k].toRawUTF8());
            // SIREN_VERBOSE also dumps the audio around the switch (float32: left then right) for analysis.
            const auto dump = juce::File::getSpecialLocation (juce::File::tempDirectory).getChildFile ("bw_click_" + juce::String ((int) k) + ".raw");
            if (auto* f = std::fopen (dump.getFullPathName().toRawUTF8(), "wb"))
            {
                std::fwrite (l.data() + (at - segment), sizeof (float), (size_t) (2 * segment), f);   // segment before, segment after
                std::fwrite (r.data() + (at - segment), sizeof (float), (size_t) (2 * segment), f);
                std::fclose (f);
            }
        }
        if (std::getenv ("SIREN_VERBOSE") != nullptr) std::printf ("    %-50s %.2f\n", names[k].toRawUTF8(), m / ref);
    }
    std::printf ("  worst switch %.2f over %d changes\n", worst, (int) switches.size());

    // The tail survives a preset change: stop the input, change preset, the old tail still rings.
    auto q = prepared();
    setPlain (*q, P::mix, 100.0f);
    setPlain (*q, P::decay, 6.0f);
    juce::Random rn (2);
    feedNoise (*q, 40, rn);
    auto tailLevel = [&] (int blocks)
    {
        float s = 0.0f;
        juce::MidiBuffer midi;
        for (int b = 0; b < blocks; ++b)
        {
            juce::AudioBuffer<float> buf (2, 512);
            buf.clear();
            q->processBlock (buf, midi);
            s = std::max (s, buf.getMagnitude (0, 512));
        }
        return s;
    };
    const float before = tailLevel (4);
    q->setCurrentProgram (5);   // Ad-Lib Chamber Throw: a short chamber
    const float after = tailLevel (8);
    CHECK (after > before * 0.35f, "old repeats and tail still ringing after the change (%.3f -> %.3f)", before, after);
}

void testCompareAndMorph()
{
    section ("A/B compare and morph");
    auto p = prepared();
    setPlain (*p, P::shimAmount, 10.0f);
    setPlain (*p, P::reverse, 0.0f);
    p->copyActiveToOtherSlot();
    p->selectSlot (1);
    setPlain (*p, P::shimAmount, 90.0f);
    setPlain (*p, P::reverse, 1.0f);
    setPlain (*p, P::padDub, 1.0f);
    p->selectSlot (0);
    CHECK (std::abs (plain (*p, P::shimAmount) - 10.0f) < 0.05f, "slot A recalled");
    CHECK (plain (*p, P::padDub) == 1.0f, "compare never touches a held pad");
    setPlain (*p, P::padDub, 0.0f);
    p->selectSlot (1);
    CHECK (std::abs (plain (*p, P::shimAmount) - 90.0f) < 0.05f, "slot B recalled");
    p->morph (0.25f);
    CHECK (std::abs (plain (*p, P::shimAmount) - 30.0f) < 0.1f, "morph interpolates continuous values (%.1f)", plain (*p, P::shimAmount));
    CHECK (plain (*p, P::reverse) == 0.0f, "switches stay on A below half way");
    p->morph (0.75f);
    CHECK (plain (*p, P::reverse) == 1.0f, "switches flip past half way");
}

void testMidiLearn()
{
    section ("MIDI learn");
    auto p = prepared();
    auto& ml = p->getMidiLearn();
    const int idx = p->getState().getParameter (P::size)->getParameterIndex();
    ml.startLearning (idx);
    juce::AudioBuffer<float> buf (2, 64);
    buf.clear();
    juce::MidiBuffer midi;
    midi.addEvent (juce::MidiMessage::controllerEvent (1, 74, 127), 0);
    p->processBlock (buf, midi);
    CHECK (ml.ccForParam (idx) == 74, "CC 74 learned");
    pumpMessages (80);
    CHECK (std::abs (plain (*p, P::size) - 100.0f) < 0.1f, "CC value applied to the parameter (%.1f)", plain (*p, P::size));

    const int idx2 = p->getState().getParameter (P::shimAmount)->getParameterIndex();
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
    p->setGroupLocked (SirenProcessor::GFx, true);
    setPlain (*p, P::shimAmount, 33.0f);
    setPlain (*p, P::shimPitch, 7.0f);
    const float sizeBefore = plain (*p, P::size);
    juce::Random r (4);
    int changed = 0;
    for (int s = 1; s <= 12; ++s)
    {
        p->ripple (s);
        changed += std::abs (plain (*p, P::size) - sizeBefore) > 0.5f ? 1 : 0;
        CHECK (std::abs (plain (*p, P::shimAmount) - 33.0f) < 0.05f && (int) plain (*p, P::shimPitch) == 7,
               "seed %d: the locked FX group is untouched", s);
        CHECK (plain (*p, P::decay) <= 7.05f && plain (*p, P::feedback) <= 75.05f && plain (*p, P::echoFreeze) == 0.0f
               && plain (*p, P::washFreeze) == 0.0f, "seed %d: results stay in musical ranges", s);
        const float peak = feedNoise (*p, 40, r);
        CHECK (std::isfinite (peak) && peak <= 0.97f, "seed %d: safe (peak %.3f)", s, peak);
    }
    CHECK (changed >= 10, "unlocked groups really change (%d of 12)", changed);
    CHECK (p->getPresets().currentPresetName() == "Ripple", "preset name shows Ripple");
    p->ripple (5);
    const float a = plain (*p, P::modRate);
    p->ripple (5);
    CHECK (std::abs (plain (*p, P::modRate) - a) < 1.0e-4f, "same seed, same sound");
}

void testAudition()
{
    section ("Standalone audition player");
    auto file = juce::File::getSpecialLocation (juce::File::tempDirectory).getChildFile ("bw-audition-test.wav");
    file.deleteFile();
    {
        juce::WavAudioFormat wav;
        std::unique_ptr<juce::OutputStream> stream (file.createOutputStream());
        auto writer = wav.createWriterFor (stream, juce::AudioFormatWriterOptions{}.withSampleRate (44100.0)
                                                                                 .withNumChannels (2)
                                                                                 .withBitsPerSample (16));
        if (writer != nullptr)
        {
            juce::AudioBuffer<float> b (2, 22050);
            for (int i = 0; i < b.getNumSamples(); ++i)
                b.setSample (0, i, 0.5f * (float) std::sin (2.0 * juce::MathConstants<double>::pi * 330.0 * i / 44100.0)),
                b.setSample (1, i, 0.5f * (float) std::sin (2.0 * juce::MathConstants<double>::pi * 440.0 * i / 44100.0));
            writer->writeFromAudioSampleBuffer (b, 0, b.getNumSamples());
        }
    }

    auto p = prepared();
    p->enableAuditionForTests();
    makeClean (*p);
    auto& player = p->getAudition();
    CHECK (player.load (file).isEmpty(), "loop loaded");
    CHECK (player.hasClip() && player.isPlaying() && std::abs (player.getLengthSeconds() - 0.5) < 0.01, "playing a 0.5 s clip");
    CHECK (player.load (juce::File ("/definitely/not/here.wav")).isNotEmpty(), "a bad file gives a message");

    float peak = 0.0f;
    juce::MidiBuffer midi;
    for (int b = 0; b < 100; ++b)
    {
        juce::AudioBuffer<float> buf (2, 512);
        buf.clear();
        p->processBlock (buf, midi);
        peak = std::max (peak, buf.getMagnitude (0, 512));
    }
    CHECK (peak > 0.4f && peak < 0.55f, "the loop plays through the effect (peak %.3f)", peak);
    CHECK (player.getProgress() > 0.0f && player.getProgress() <= 1.0f, "progress reported");

    player.setPlaying (false);
    makeClean (*p);
    CHECK (nullTest (*p, 2, 512, 48000.0) < 1.0e-5f, "stopped: the real input passes again");
    player.clear();
    file.deleteFile();
}

juce::MouseEvent mouse (juce::Component& c, juce::Point<float> pos, juce::Point<float> downPos, bool dragged, bool right = false)
{
    auto src = juce::Desktop::getInstance().getMainMouseSource();
    const auto mods = right ? juce::ModifierKeys (juce::ModifierKeys::rightButtonModifier) : juce::ModifierKeys (juce::ModifierKeys::leftButtonModifier);
    return juce::MouseEvent (src, pos, mods, 1.0f, 0.0f, 0.0f, 0.0f, 0.0f, &c, &c, juce::Time::getCurrentTime(), downPos,
                             juce::Time::getCurrentTime(), 1, dragged);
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

    juce::Random r (3);
    const auto snapDir = juce::SystemStats::getEnvironmentVariable ("SIREN_SNAPSHOT_DIR", {});
    for (bool pro : { false, true })
        for (bool dark : { true, false })
        {
            editor->setProMode (pro);
            editor->setDarkTheme (dark);
            setPlain (*p, P::style, pro ? (float) siren::Style::Cloud : (float) siren::Style::Spring);
            setPlain (*p, P::mode, pro ? (float) siren::EchoMode::Rhythm : (float) siren::EchoMode::PingPong);
            setPlain (*p, P::shimAmount, pro ? 35.0f : 20.0f);
            setPlain (*p, P::undertow, 20.0f);
            setPlain (*p, P::mix, 50.0f);
            feedNoise (*p, 120, r);
            for (int k = 0; k < 20; ++k) { editor->getCanvas().repaint(); pumpMessages (17); }
            const auto img = editor->getCanvas().createComponentSnapshot (editor->getCanvas().getLocalBounds(), true, 1.0f);
            CHECK (img.getWidth() == SirenEditor::kCanvasW, "snapshot rendered (%s, %s)", pro ? "pro" : "easy", dark ? "dark" : "light");
            if (snapDir.isNotEmpty())
            {
                const auto out = juce::File (snapDir).getChildFile (juce::String ("bw_") + (pro ? "pro" : "easy") + (dark ? "_dark" : "_light") + ".png");
                out.deleteFile();
                juce::FileOutputStream os (out);
                juce::PNGImageFormat().writeImageToStream (img, os);
            }
        }

    for (bool pro : { false, true })
    {
        editor->setProMode (pro);
        auto& canvas = editor->getCanvas();
        for (auto* t : { "Seawall", "FREEZE pad", "THROW pad", "DUB pad", "TAPE STOP pad" })
        {
            auto* c = findByTitle (canvas, t);
            CHECK (c != nullptr && c->isVisible() && ! c->getBounds().isEmpty(), "%s: %s is placed and visible", pro ? "pro" : "easy", t);
        }
        auto* steps = findByTitle (canvas, "Rhythm steps");
        CHECK (steps != nullptr && steps->isVisible() == pro, "%s: the rhythm grid is %s", pro ? "pro" : "easy", pro ? "shown" : "hidden");
    }

    auto& canvas = editor->getCanvas();
    editor->setProMode (false);
    // Gesture: drag the seawall up and right -> longer time, more feedback.
    if (auto* wall = findByTitle (canvas, "Seawall"))
    {
        setPlain (*p, P::sync, 0.0f);
        const auto b = wall->getLocalBounds().toFloat();
        const auto start = b.getCentre(), end = b.getCentre().translated (b.getWidth() * 0.3f, -b.getHeight() * 0.3f);
        wall->mouseDown (mouse (*wall, start, start, false));
        const float t0 = plain (*p, P::time), f0 = plain (*p, P::feedback);
        wall->mouseDrag (mouse (*wall, end, start, true));
        wall->mouseUp (mouse (*wall, end, start, true));
        CHECK (plain (*p, P::time) > t0 * 1.5f && plain (*p, P::feedback) > f0 + 20.0f, "dragging the seawall: time %.0f -> %.0f ms, feedback %.0f -> %.0f%%",
               t0, plain (*p, P::time), f0, plain (*p, P::feedback));
        // With Sync on, the same drag moves the division.
        setPlain (*p, P::sync, 1.0f);
        setPlain (*p, P::div, 2.0f);
        wall->mouseDown (mouse (*wall, start, start, false));
        wall->mouseUp (mouse (*wall, start, start, false));
        CHECK ((int) plain (*p, P::div) > 6, "synced drag sets the division (%d)", (int) plain (*p, P::div));
        setPlain (*p, P::sync, 0.0f);
    }

    // Gesture: clicking a rhythm step cycles Off > Soft > On > Off.
    editor->setProMode (true);
    if (auto* steps = findByTitle (canvas, "Rhythm steps"))
    {
        setPlain (*p, P::step (1), 0.0f);
        const auto b = steps->getLocalBounds().toFloat();
        const juce::Point<float> at (b.getWidth() * 1.5f / 8.0f, b.getHeight() * 0.25f);   // step 2 (top row)
        int seen[3] {};
        for (int k = 0; k < 3; ++k)
        {
            steps->mouseDown (mouse (*steps, at, at, false));
            seen[k] = (int) plain (*p, P::step (1));
        }
        CHECK (seen[0] == 1 && seen[1] == 2 && seen[2] == 0, "step cycles: %d %d %d", seen[0], seen[1], seen[2]);
    }

    // Gesture: pads are momentary.
    if (auto* pad = findByTitle (canvas, "THROW pad"))
    {
        const auto c = pad->getLocalBounds().getCentre().toFloat();
        pad->mouseDown (mouse (*pad, c, c, false));
        CHECK (plain (*p, P::padThrow) == 1.0f, "pad held");
        pad->mouseUp (mouse (*pad, c, c, false));
        CHECK (plain (*p, P::padThrow) == 0.0f, "pad released");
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

int main()
{
    juce::ScopedJuceInitialiser_GUI gui;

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
    testHostBypass();
    testState();
    testPresets();
    testMixLock();
    testSoundChangesAreSeamless();
    testCompareAndMorph();
    testMidiLearn();
    testRipple();
    testAudition();
    testEditor();
    testIdentity();

    std::printf ("\n%d checks, %d failures\n", checks, failures);
    return failures == 0 ? 0 : 1;
}
