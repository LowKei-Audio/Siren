// Siren DSP tests (no JUCE). Run: SirenTests -> non-zero exit on failure.
//
// Covers: theory tables, HarmonyBrain (Key, Beat/chord, passing notes, MIDI, Fixed,
// octaves, no unisons), the ChordListener on synthetic beats (clean, with drums and
// noise, off A440, with a melody on top, silence), the key estimate, the Chord Map
// (votes, lookup, persistence), the voice engine (harmony pitch, Tightness, formant
// preservation, MIDI Notes, the Siren voice, doubles), the whole engine (latency and dry
// alignment, bypass, Beat mode end to end, the Chord Map removing the detection lag,
// the fade-to-dry sound change, block-size independence, non-finite input, a stability
// fuzz with the Heat Shield off, Glue and Width) and every sample rate.
// 1.1.1 tonality gate: drums alone (with tonal bodies at off-grid pitches, as in a
// Serato Studio drum kit) give no chord, no key and no tuning, and an in-tune lead
// stays in tune; chords, chords with drums, detuned chords, supersaw, vibrato, lo-fi
// wow and a staccato line all stay tonal; vibrato no longer fakes a tuning.
// 1.1.0 Beat Link: the shared-memory link (exact samples, the mono rule, channels,
// ownership, timeouts, rates, listener counts, jitter and wrap-around, a second
// process), and a linked beat driving the engine exactly like a routed one.

#include "DSP/SirenEngine.h"
#include "Link/BeatLink.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <functional>
#include <limits>
#include <memory>
#include <random>
#include <set>
#include <tuple>
#include <vector>

#if ! defined(_WIN32)
  #include <sys/wait.h>
  #include <unistd.h>
#endif

using namespace siren;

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
        else if (std::getenv ("SIREN_VERBOSE")) { std::printf ("  ok: "); std::printf (__VA_ARGS__); std::printf ("\n"); } \
    } while (0)

void section (const char* name) { std::printf ("%s\n", name); }

constexpr double kSr = 48000.0;
double midiHz (double m) { return 440.0 * std::pow (2.0, (m - 69.0) / 12.0); }

// ------------------------------------------------------------------------------------ signals
/** A sung vowel: a glottal pulse train (slight vibrato) through three formant resonators.
    `notes` gives the MIDI note over time (seconds -> note). */
struct Singer
{
    double fs = kSr, phase = 0.0, t = 0.0, cents = 0.0, vibrato = 0.0;
    std::function<double (double)> note;
    std::array<Svf, 3> formants;
    explicit Singer (std::function<double (double)> n, double sampleRate = kSr, double detuneCents = 0.0, double vib = 0.0)
        : fs (sampleRate), cents (detuneCents), vibrato (vib), note (std::move (n))
    {
        const float fc[3] = { 700.0f, 1200.0f, 2600.0f };
        for (int k = 0; k < 3; ++k) { formants[(size_t) k].prepare (fs); formants[(size_t) k].set (fc[k], 6.0f); }
    }
    float next()
    {
        const double m = note (t);
        t += 1.0 / fs;
        if (m < 0.0) { phase = 0.0; return 0.0f; }   // a rest
        const double f = midiHz (m + cents * 0.01 + vibrato * std::sin (kTwoPiD * 5.5 * t));
        phase += f / fs;
        float pulse = 0.0f;
        if (phase >= 1.0) { phase -= 1.0; pulse = 1.0f; }
        float y = 0.0f;
        const float g[3] = { 1.0f, 0.6f, 0.3f };
        for (int k = 0; k < 3; ++k) y += g[k] * formants[(size_t) k].process (pulse).band;
        return 0.5f * y;
    }
};

/** A beat: chords as sawtooth-ish notes, a bass note, optional kick, hats and noise. */
struct Beat
{
    struct Chord { double start; int root; std::vector<int> tones; };
    std::vector<Chord> chords;
    double fs = kSr, t = 0.0, detune = 0.0;
    bool drums = false;
    std::mt19937 rng { 7 };
    std::normal_distribution<float> nd { 0.0f, 1.0f };

    float next()
    {
        const Chord* c = nullptr;
        for (const auto& ch : chords) if (t >= ch.start) c = &ch;
        float y = 0.0f;
        if (c != nullptr)
        {
            for (int iv : c->tones)
            {
                int n = 60 + c->root + iv;
                if (n > 67) n -= 12;
                const double f = midiHz (n + detune * 0.01);
                for (int h = 1; h <= 6; ++h) y += (float) (0.05 / h * std::sin (kTwoPiD * f * h * t));
            }
            const double fb = midiHz (36 + c->root + detune * 0.01);
            y += (float) (0.15 * std::sin (kTwoPiD * fb * t) + 0.05 * std::sin (2.0 * kTwoPiD * fb * t));
        }
        if (drums)
        {
            const double ph = std::fmod (t, 0.5);
            if (ph < 0.08) y += (float) (0.6 * std::exp (-ph * 40.0) * std::sin (kTwoPiD * 55.0 * ph * (1.0 - ph * 5.0)));
            const double ph2 = std::fmod (t + 0.25, 0.5);
            if (ph2 < 0.05) y += 0.3f * nd (rng) * (float) std::exp (-ph2 * 60.0);
            y += 0.02f * nd (rng);
        }
        t += 1.0 / fs;
        return y;
    }
};

/** Fundamental of a mono segment: normalised autocorrelation, first strong peak, parabolic refine. */
double pitchHz (const std::vector<float>& x, size_t from, size_t len, double fs = kSr)
{
    const int minLag = (int) (fs / 1200.0), maxLag = (int) (fs / 60.0);
    std::vector<double> r ((size_t) maxLag + 2, 0.0);
    for (int lag = minLag - 1; lag <= maxLag + 1; ++lag)
    {
        double s = 0.0, e1 = 0.0, e2 = 0.0;
        for (size_t i = from; i + (size_t) lag < from + len; ++i)
        {
            s += (double) x[i] * x[i + (size_t) lag];
            e1 += (double) x[i] * x[i];
            e2 += (double) x[i + (size_t) lag] * x[i + (size_t) lag];
        }
        r[(size_t) lag] = s / std::sqrt (e1 * e2 + 1.0e-20);
    }
    double best = -1.0;
    for (int lag = minLag; lag <= maxLag; ++lag) best = std::max (best, r[(size_t) lag]);
    for (int lag = minLag; lag <= maxLag; ++lag)
        if (r[(size_t) lag] > 0.9 * best && r[(size_t) lag] >= r[(size_t) lag - 1] && r[(size_t) lag] >= r[(size_t) lag + 1])
        {
            const double a = r[(size_t) lag - 1], b = r[(size_t) lag], c = r[(size_t) lag + 1];
            const double den = a - 2.0 * b + c;
            const double d = std::abs (den) > 1.0e-12 ? 0.5 * (a - c) / den : 0.0;
            return fs / ((double) lag + d);
        }
    return 0.0;
}

double centsBetween (double hz, double midi) { return hz > 0.0 ? 1200.0 * std::log2 (hz / midiHz (midi)) : 1.0e9; }

double rms (const std::vector<float>& x, size_t from, size_t len)
{
    double e = 0.0;
    for (size_t i = from; i < from + len && i < x.size(); ++i) e += (double) x[i] * x[i];
    return std::sqrt (e / (double) std::max<size_t> (1, len));
}

/** Spectral centroid (Hz) of a segment by direct DFT on a coarse grid (formant location). */
double centroid (const std::vector<float>& x, size_t from, size_t len, double fs = kSr)
{
    double num = 0.0, den = 0.0;
    for (double f = 100.0; f < 5000.0; f += 25.0)
    {
        double re = 0.0, im = 0.0;
        for (size_t i = 0; i < len; ++i)
        {
            const double w = 0.5 - 0.5 * std::cos (kTwoPiD * (double) i / (double) len);
            re += w * x[from + i] * std::cos (kTwoPiD * f * (double) i / fs);
            im += w * x[from + i] * std::sin (kTwoPiD * f * (double) i / fs);
        }
        const double m = std::sqrt (re * re + im * im);
        num += f * m;
        den += m;
    }
    return den > 0.0 ? num / den : 0.0;
}

struct Out { std::vector<float> l, r; };

/** Runs the engine: vocal from `vocal`, beat (sidechain) from `beat` (may be null). */
Out runEngine (SirenEngine& e, int n, const std::function<float()>& vocal, const std::function<float()>& beat = nullptr,
               int block = 256, TransportInfo t = {}, const std::function<void (SirenEngine&, int)>& each = nullptr,
               double fs = kSr)
{
    Out o { std::vector<float> ((size_t) n), std::vector<float> ((size_t) n) };
    std::vector<float> side ((size_t) n);
    for (int i = 0; i < n; ++i)
    {
        o.l[(size_t) i] = o.r[(size_t) i] = vocal ? vocal() : 0.0f;
        side[(size_t) i] = beat ? beat() : 0.0f;
    }
    for (int i = 0; i < n; i += block)
    {
        const int m = std::min (block, n - i);
        if (each) each (e, i);
        e.process (o.l.data() + i, o.r.data() + i, m, t, beat ? side.data() + i : nullptr, beat ? side.data() + i : nullptr);
        if (t.isPlaying) t.ppqAtBlockStart += m * t.bpm / 60.0 / fs;
    }
    return o;
}

std::unique_ptr<SirenEngine> engineFor (EngineParams p, double sr = kSr)
{
    auto e = std::make_unique<SirenEngine>();
    e->setParams (p);
    e->prepare (sr);
    return e;
}

/** One harmony voice only, nothing else, stack only (Mix 100%), dry stack bus. */
EngineParams oneVoice (int interval)
{
    EngineParams p;
    p.mix = 1.0f;
    p.heatShield = false;
    p.arrangement = 0;
    p.voices = 1;
    p.voice[0].interval = interval;
    p.voice[0].level = 1.0f;
    p.voice[0].pan = 0.0f;
    p.humanize = 0.0f;
    p.tightness = 1.0f;
    p.stackGlue = 0.0f;
    p.stackAirDb = 0.0f;
    p.stackLowCutHz = 20.0f;
    p.stackLevel = 1.0f;
    return p;
}

std::vector<float> mono (const Out& o)
{
    std::vector<float> m (o.l.size());
    for (size_t i = 0; i < m.size(); ++i) m[i] = 0.5f * (o.l[i] + o.r[i]);
    return m;
}

// ------------------------------------------------------------------------------------ tests
void testTheory()
{
    section ("Theory tables");
    CHECK (scaleMask (0, 0) == 0b101010110101, "C major mask");
    CHECK (hasPc (scaleMask (9, 1), 0) && hasPc (scaleMask (9, 1), 7) && ! hasPc (scaleMask (9, 1), 1), "A minor contains C and G, not C#");
    for (int root = 0; root < 12; ++root)
        for (int t = 0; t < kNumChordTypes; ++t)
        {
            const int id = chordId (root, t);
            CHECK (chordRoot (id) == root && chordType (id) == t, "chord id round trip %d/%d", root, t);
        }
    CHECK (chordName (chordId (9, 4)) == "Am7", "Am7 name: %s", chordName (chordId (9, 4)).c_str());
    CHECK (chordMask (chordId (7, 2)) == (Mask) ((1 << 7) | (1 << 11) | (1 << 2) | (1 << 5)), "G7 = G B D F");
    CHECK (keyName (12 + 9) == "A minor", "key name");
    for (int a = 1; a < kNumArrangements; ++a)
        for (int iv : kArrangements[(size_t) a].intervals)
            CHECK (iv >= 0 && iv < kNumIntervals, "arrangement %d has a valid interval", a);
}

void testHarmonyBrain()
{
    section ("HarmonyBrain: note choice");
    std::array<VoiceRequest, 4> req {};
    std::array<int, 4> out {};
    auto one = [&] (int interval) { req = {}; req[0] = { true, interval, 0 }; };

    // Key mode, C major: diatonic thirds.
    HarmonyContext key;
    key.follow = Follow::Key;
    key.keyPcs = scaleMask (0, 0);
    const int lead[] = { 64, 71, 65, 60, 69 }, third[] = { 67, 74, 69, 64, 72 };
    for (int k = 0; k < 5; ++k)
    {
        one (Iv3Up);
        HarmonyBrain::choose (lead[k], key, req, out);
        CHECK (out[0] == third[k], "C major: third above %d is %d (got %d)", lead[k], third[k], out[0]);
    }
    one (Iv3Down);
    HarmonyBrain::choose (64, key, req, out);
    CHECK (out[0] == 60, "C major: third below E is C (got %d)", out[0]);
    one (Iv5Up);
    HarmonyBrain::choose (71, key, req, out);
    CHECK (out[0] == 77, "C major: fifth above B is F (diatonic, got %d)", out[0]);
    one (Iv3Up);
    HarmonyBrain::choose (61, key, req, out);   // C# is outside C major: snapped to C first
    CHECK (out[0] == 64, "out-of-scale lead snaps first (got %d)", out[0]);
    one (IvOctDown);
    HarmonyBrain::choose (61, key, req, out);
    CHECK (out[0] == 49, "octaves are exact octaves, even off the scale (got %d)", out[0]);

    // Beat mode, C major chord: chord tones.
    HarmonyContext beat;
    beat.follow = Follow::Beat;
    beat.chord = chordId (0, 0);
    beat.chordPcs = chordMask (beat.chord);
    beat.keyPcs = scaleMask (0, 0);
    one (Iv3Up);
    HarmonyBrain::choose (64, beat, req, out);
    CHECK (out[0] == 67, "C chord: third above E is G (got %d)", out[0]);
    HarmonyBrain::choose (67, beat, req, out);
    CHECK (out[0] == 72, "C chord: next chord tone above G is C (got %d)", out[0]);
    HarmonyBrain::choose (62, beat, req, out);   // D: a passing note -> the key
    CHECK (out[0] == 65, "C chord, passing D: diatonic third F (got %d)", out[0]);

    // The same lead over Am: the harmony moves with the chord.
    beat.chord = chordId (9, 1);
    beat.chordPcs = chordMask (beat.chord);
    HarmonyBrain::choose (64, beat, req, out);
    CHECK (out[0] == 69, "Am chord: chord tone above E is A (got %d)", out[0]);
    one (Iv3Down);
    HarmonyBrain::choose (64, beat, req, out);
    CHECK (out[0] == 60, "Am chord: chord tone below E is C (got %d)", out[0]);

    // No unisons: two voices asking for the same note.
    req = {};
    req[0] = { true, Iv3Up, 0 };
    req[1] = { true, Iv3Up, 0 };
    beat.chord = chordId (0, 0);
    beat.chordPcs = chordMask (beat.chord);
    HarmonyBrain::choose (64, beat, req, out);
    CHECK (out[0] == 67 && out[1] == 72, "duplicates move one chord tone further (%d, %d)", out[0], out[1]);

    // MIDI Notes: held notes, lowest first; voices beyond are silent.
    HarmonyContext midi;
    midi.follow = Follow::MidiNotes;
    midi.held = { 55, 59, 62 };
    midi.heldCount = 3;
    req = {};
    for (int v = 0; v < 4; ++v) req[(size_t) v] = { true, Iv3Up, 0 };
    HarmonyBrain::choose (64, midi, req, out);
    CHECK (out[0] == 55 && out[1] == 59 && out[2] == 62 && out[3] == -1, "MIDI Notes assignment (%d %d %d %d)", out[0], out[1], out[2], out[3]);

    // Fixed: parallel shifts.
    HarmonyContext fixed;
    fixed.follow = Follow::Fixed;
    req = {};
    req[0] = { true, Iv3Up, 7 };
    req[1] = { true, Iv3Up, -12 };
    HarmonyBrain::choose (61, fixed, req, out);
    CHECK (out[0] == 68 && out[1] == 49, "Fixed shifts (%d, %d)", out[0], out[1]);

    // Inactive voices are silent.
    req = {};
    HarmonyBrain::choose (64, key, req, out);
    CHECK (out[0] == -1 && out[3] == -1, "inactive voices sing nothing");
}

std::vector<Beat::Chord> progression (double secPer)
{
    return { { 0.0, 0, { 0, 4, 7 } }, { secPer, 9, { 0, 3, 7 } }, { 2 * secPer, 5, { 0, 4, 7 } },
             { 3 * secPer, 7, { 0, 4, 7, 10 } }, { 4 * secPer, 2, { 0, 3, 7, 10 } }, { 5 * secPer, 7, { 0, 5, 7 } } };
}

void testChordListener()
{
    section ("ChordListener: chords from a beat");
    const char* names[] = { "C", "Am", "F", "G7", "Dm7", "Gsus4" };
    struct Case { const char* label; double detune; bool drums; float minShare; };
    for (const auto& c : { Case { "clean", 0.0, false, 0.75f }, Case { "drums + noise", 0.0, true, 0.75f },
                           Case { "+35 cents", 35.0, false, 0.75f }, Case { "-25 cents + drums", -25.0, true, 0.7f } })
    {
        ChordListener L;
        L.prepare (kSr);
        L.setEar (1);
        Beat b;
        b.chords = progression (2.0);
        b.detune = c.detune;
        b.drums = c.drums;
        std::vector<float> buf (512);
        for (int k = 0; k < 6; ++k)
        {
            int correct = 0, frames = 0;
            for (int s = 0; s < (int) (2.0 * kSr); s += 512)
            {
                for (auto& v : buf) v = b.next();
                if (L.push (buf.data(), 512))
                {
                    ++frames;
                    if (chordName (L.reading().chord) == names[k]) ++correct;
                }
            }
            CHECK (chordName (L.reading().chord) == names[k], "%s: %s heard as %s", c.label, names[k], chordName (L.reading().chord).c_str());
            CHECK ((float) correct / (float) frames >= c.minShare, "%s: %s right in %d of %d frames", c.label, names[k], correct, frames);
        }
        CHECK (std::abs (L.reading().tuningCents - (float) c.detune) < 6.0f, "%s: tuning %.1f cents", c.label, L.reading().tuningCents);
        CHECK (keyRoot (L.reading().key) == 0 || keyRoot (L.reading().key) == 9, "%s: key C major / A minor (got %s)", c.label,
               keyName (L.reading().key).c_str());
        CHECK (L.lagSamples() > 0 && L.lagSamples() < (int) (0.5 * kSr), "lag is under half a second");
    }

    // A sung melody on top of the chords (a full mix in the sidechain) still reads the chord.
    {
        ChordListener L;
        L.prepare (kSr);
        Beat b;
        b.chords = { { 0.0, 9, { 0, 3, 7 } } };
        Singer s ([] (double t) { const int mel[] = { 72, 74, 76, 74 }; return (double) mel[(int) (t * 2.0) % 4]; });
        std::vector<float> buf (512);
        for (int i = 0; i < (int) (3.0 * kSr); i += 512)
        {
            for (auto& v : buf) v = b.next() + 0.4f * s.next();
            L.push (buf.data(), 512);
        }
        CHECK (chordName (L.reading().chord) == "Am", "Am under a melody heard as %s", chordName (L.reading().chord).c_str());
    }

    // Silence: the chord is held ~2 s, then let go.
    {
        ChordListener L;
        L.prepare (kSr);
        Beat b;
        b.chords = { { 0.0, 0, { 0, 4, 7 } } };
        std::vector<float> buf (512);
        for (int i = 0; i < (int) (2.0 * kSr); i += 512) { for (auto& v : buf) v = b.next(); L.push (buf.data(), 512); }
        std::fill (buf.begin(), buf.end(), 0.0f);
        for (int i = 0; i < (int) (1.0 * kSr); i += 512) L.push (buf.data(), 512);
        CHECK (L.reading().chord == chordId (0, 0) && ! L.reading().signal, "a short break keeps the chord");
        for (int i = 0; i < (int) (2.0 * kSr); i += 512) L.push (buf.data(), 512);
        CHECK (L.reading().chord == 0, "a long silence clears it");
    }

    // Key estimate from a chroma.
    float score = 0.0f;
    std::array<float, 12> cMajor {};
    for (int p : { 0, 2, 4, 5, 7, 9, 11 }) cMajor[(size_t) p] = 1.0f;
    cMajor[0] = 2.0f; cMajor[7] = 1.6f; cMajor[4] = 1.4f;
    CHECK (estimateKey (cMajor, score) == 0 && score > 0.6f, "C major chroma -> C major (r = %.2f)", score);
    std::array<float, 12> empty {};
    CHECK (estimateKey (empty, score) == -1, "empty chroma -> unknown key");
}

void testChordMap()
{
    section ("Chord Map: votes, lookup, persistence");
    ChordMap m;
    const int C = chordId (0, 0), Am = chordId (9, 1);
    CHECK (m.lookup (4.0) == 0, "empty map");
    m.learn (4.1, C);
    CHECK (m.lookup (4.0) == C && m.lookup (4.24) == C && m.lookup (4.25) == 0, "one 16th slot per beat quarter");
    m.learn (4.1, C);
    m.learn (4.1, C);
    m.learn (4.1, Am);   // one wrong reading does not replace a confirmed chord
    CHECK (m.lookup (4.1) == C, "votes protect a confirmed chord");
    for (int k = 0; k < 3; ++k) m.learn (4.1, Am);
    CHECK (m.lookup (4.1) == Am, "enough votes against it replace it");
    CHECK (m.lookup (-1.0) == 0 && m.lookup (1.0e9) == 0, "out of range positions are empty");

    for (double b = 0.0; b < 16.0; b += 0.25) m.learn (100.0 + b, b < 8.0 ? C : Am);
    const auto text = m.serialise();
    ChordMap copy;
    copy.deserialise (text);
    bool same = true;
    for (int s = 0; s < ChordMap::kSlots; s += 7) same = same && copy.chordAtSlot (s) == m.chordAtSlot (s);
    CHECK (same && copy.filledSlots() == m.filledSlots(), "serialise round trip (%d slots)", copy.filledSlots());
    copy.deserialise ("garbage;1:2;5:999:1:3;-4:1:1:1;");
    CHECK (copy.filledSlots() == 0, "malformed runs are skipped");
    m.clear();
    CHECK (m.filledSlots() == 0 && m.lookup (104.0) == 0, "clear");
}

void testVoicePitch()
{
    section ("Voices: harmony pitch, Tightness, formants, MIDI Notes, Siren, doubles");
    // A sung E4 then G4 in C major: third above = G4 then B4.
    {
        auto p = oneVoice (Iv3Up);
        p.follow = Follow::Key;
        p.key = 1;   // C
        auto e = engineFor (p);
        Singer s ([] (double t) { return t < 1.0 ? 64.0 : 67.0; });
        const auto out = mono (runEngine (*e, (int) (2.0 * kSr), [&] { return s.next(); }));
        const double h1 = pitchHz (out, (size_t) (0.6 * kSr), 4096), h2 = pitchHz (out, (size_t) (1.6 * kSr), 4096);
        CHECK (std::abs (centsBetween (h1, 67)) < 12.0, "E4 -> G4 harmony (%.1f Hz, %.1f cents)", h1, centsBetween (h1, 67));
        CHECK (std::abs (centsBetween (h2, 71)) < 12.0, "G4 -> B4 harmony (%.1f Hz, %.1f cents)", h2, centsBetween (h2, 71));
    }
    // Tightness 100%: a singer 30 cents flat still gets a harmony right on the note.
    // Tightness 0: the harmony keeps the singer's own offset.
    for (float tight : { 1.0f, 0.0f })
    {
        auto p = oneVoice (Iv5Up);
        p.follow = Follow::Key;
        p.key = 1;
        p.tightness = tight;
        auto e = engineFor (p);
        Singer s ([] (double) { return 60.0; }, kSr, -30.0);
        const auto out = mono (runEngine (*e, (int) (1.2 * kSr), [&] { return s.next(); }));
        const double hz = pitchHz (out, (size_t) (0.7 * kSr), 4096);
        const double want = tight > 0.5f ? 0.0 : -30.0;
        CHECK (std::abs (centsBetween (hz, 67) - want) < 10.0, "Tightness %.0f%%: %.1f cents from G4 (want %.0f)", tight * 100.0f,
               centsBetween (hz, 67), want);
    }
    // Formants stay put on a fifth up; Formant +12 st moves them up.
    {
        auto p = oneVoice (Iv5Up);
        p.follow = Follow::Fixed;
        p.voice[0].shift = 7;
        auto e = engineFor (p);
        Singer s ([] (double) { return 57.0; });
        std::vector<float> in;
        const auto out = mono (runEngine (*e, (int) kSr, [&] { const float v = s.next(); in.push_back (v); return v; }));
        const double cIn = centroid (in, (size_t) (0.5 * kSr), 4096), cOut = centroid (out, (size_t) (0.5 * kSr), 4096);
        CHECK (std::abs (cOut / cIn - 1.0) < 0.15, "formants preserved on a fifth up (centroid %.0f -> %.0f Hz)", cIn, cOut);

        // Formant +12 st reads every grain twice as fast (formants up), -12 st half as fast.
        double c[2] = { 0.0, 0.0 };
        for (int k = 0; k < 2; ++k)
        {
            p.voice[0].formant = k == 0 ? 12.0f : -12.0f;
            auto e2 = engineFor (p);
            Singer s2 ([] (double) { return 57.0; });
            const auto out2 = mono (runEngine (*e2, (int) kSr, [&] { return s2.next(); }));
            c[k] = centroid (out2, (size_t) (0.5 * kSr), 4096);
        }
        CHECK (c[0] > cOut * 1.1 && c[1] < cOut * 0.85, "Formant moves the formants (-12: %.0f, 0: %.0f, +12: %.0f Hz)", c[1], cOut, c[0]);
    }
    // MIDI Notes: the held note is sung exactly.
    {
        auto p = oneVoice (Iv3Up);
        p.follow = Follow::MidiNotes;
        auto e = engineFor (p);
        const int notes[] = { 52 };
        e->setHeldNotes (notes, 1);
        Singer s ([] (double) { return 57.0; }, kSr, 20.0);
        const auto out = mono (runEngine (*e, (int) kSr, [&] { return s.next(); }));
        const double hz = pitchHz (out, (size_t) (0.5 * kSr), 4096);
        CHECK (std::abs (centsBetween (hz, 52)) < 10.0, "MIDI note 52 sung (%.1f Hz)", hz);
    }
    // The Siren voice: an octave above the lead (Siren only: harmonies muted, no Veil).
    {
        auto p = oneVoice (Iv3Up);
        p.voice[0].mute = true;
        p.sirenLevel = 1.0f;
        p.sirenPitch = 0;
        p.sirenDrift = 0.0f;
        p.sirenSpaceS = 1.0f;
        auto e = engineFor (p);
        Singer s ([] (double) { return 55.0; });
        const auto out = mono (runEngine (*e, (int) (1.2 * kSr), [&] { return s.next(); }));
        const double hz = pitchHz (out, (size_t) (0.6 * kSr), 4096);
        CHECK (std::abs (std::remainder (centsBetween (hz, 67), 1200.0)) < 25.0 && hz > midiHz (61), "Siren octave up (%.1f Hz)", hz);
        CHECK (rms (out, (size_t) (0.6 * kSr), 4800) > 0.005, "Siren is heard");
        // The Veil rings after the singer stops.
        Singer stop ([] (double t) { return t < 0.8 ? 55.0 : -1.0; });
        auto e2 = engineFor ([&] { auto q = p; q.sirenSpaceS = 8.0f; return q; }());
        const auto tail = mono (runEngine (*e2, (int) (2.5 * kSr), [&] { return stop.next(); }));
        CHECK (rms (tail, (size_t) (1.2 * kSr), 9600) > 1.0e-4, "the Veil rings on after the vocal stops");
    }
    // Doubles: heard, and they keep some of the consonants (noise passes).
    {
        auto p = oneVoice (Iv3Up);
        p.voice[0].mute = true;
        p.doubleLevel = 1.0f;
        auto e = engineFor (p);
        Singer s ([] (double) { return 60.0; });
        const auto out = runEngine (*e, (int) kSr, [&] { return s.next(); });
        CHECK (rms (out.l, (size_t) (0.5 * kSr), 4800) > 0.01 && rms (out.r, (size_t) (0.5 * kSr), 4800) > 0.01, "doubles on both sides");
        const double hz = pitchHz (mono (out), (size_t) (0.5 * kSr), 4096);
        CHECK (std::abs (std::remainder (centsBetween (hz, 60), 1200.0)) < 20.0, "doubles at the lead's pitch (%.1f Hz)", hz);
    }
}

void testLatencyAndDry()
{
    section ("Latency, dry alignment, bypass");
    for (bool live : { false, true })
    {
        EngineParams p;
        p.mix = 0.0f;   // dry only
        p.heatShield = true;
        p.liveLatency = live;
        auto e = engineFor (p);
        std::mt19937 rng (3);
        std::uniform_real_distribution<float> u (-0.3f, 0.3f);
        std::vector<float> in;
        const auto out = runEngine (*e, 24000, [&] { const float v = u (rng); in.push_back (v); return v; }, nullptr, 333);
        const int lat = e->getLatencySamples();
        double err = 0.0;
        for (size_t i = (size_t) lat + 2000; i < out.l.size(); ++i) err = std::max (err, (double) std::abs (out.l[i] - in[i - (size_t) lat]));
        CHECK (err < 1.0e-5, "%s: Mix 0 = the input delayed by exactly the reported latency (%d, err %.2g)", live ? "Live" : "Studio", lat, err);
        CHECK (live ? lat < (int) (0.006 * kSr) : lat >= (int) (0.015 * kSr), "%s latency %d samples", live ? "Live" : "Studio", lat);
    }
    {
        auto p = oneVoice (Iv3Up);
        p.bypass = true;
        auto e = engineFor (p);
        Singer s ([] (double) { return 60.0; });
        std::vector<float> in;
        const auto out = runEngine (*e, 24000, [&] { const float v = s.next(); in.push_back (v); return v; });
        const int lat = e->getLatencySamples();
        double err = 0.0;
        for (size_t i = 12000; i < out.l.size(); ++i) err = std::max (err, (double) std::abs (out.l[i] - in[i - (size_t) lat]));
        CHECK (err < 1.0e-5, "Bypass = latency-aligned dry (err %.2g)", err);
    }
}

void testBeatMode()
{
    section ("Beat mode end to end (sidechain chords drive the harmony)");
    auto p = oneVoice (Iv3Up);
    p.follow = Follow::Beat;
    p.mapMode = MapMode::LiveOnly;
    auto e = engineFor (p);
    Beat b;
    b.chords = { { 0.0, 0, { 0, 4, 7 } }, { 2.0, 9, { 0, 3, 7 } } };
    b.drums = true;
    Singer s ([] (double) { return 64.0; });   // the singer holds E4 over C, then over Am
    const auto out = mono (runEngine (*e, (int) (4.0 * kSr), [&] { return s.next(); }, [&] { return b.next(); }));
    const double h1 = pitchHz (out, (size_t) (1.4 * kSr), 4096), h2 = pitchHz (out, (size_t) (3.4 * kSr), 4096);
    CHECK (std::abs (centsBetween (h1, 67)) < 15.0, "E over C: harmony G4 (%.1f Hz)", h1);
    CHECK (std::abs (centsBetween (h2, 69)) < 15.0, "E over Am: harmony A4 (%.1f Hz)", h2);
    CHECK (e->getChordSource() == ChordSource::Beat && e->getChordInUse() == chordId (9, 1), "the chord in use came from the beat");

    // No beat: Beat mode falls back to the key heard in the vocal (here: nothing yet, it still sings).
    auto e2 = engineFor (p);
    Singer s2 ([] (double t) { const int mel[] = { 60, 62, 64, 65, 67, 69, 71, 72 }; return (double) mel[(int) (t * 4.0) % 8]; });
    const auto out2 = mono (runEngine (*e2, (int) (4.0 * kSr), [&] { return s2.next(); }));
    CHECK (rms (out2, (size_t) (3.0 * kSr), 9600) > 0.005, "with no beat the harmony still sings");
    CHECK (e2->getKeyInUse() == 0 || e2->getKeyInUse() == 21, "the key comes from the vocal (%s)", keyName (e2->getKeyInUse()).c_str());
}

void testSilentSidechain()
{
    section ("Beat mode, sidechain connected but silent (Serato Studio, 1.0.1): follows the vocal's key");
    // Serato Studio connects the sidechain bus but never sends audio to it. Beat mode must then
    // sing exactly what Follow = Key (Auto) sings, and the same as no sidechain at all.
    auto melody = [] (double t) { const int mel[] = { 60, 62, 64, 65, 67, 69, 71, 72 }; return (double) mel[(int) (t * 4.0) % 8]; };
    auto p = oneVoice (Iv3Up);
    p.mapMode = MapMode::LiveOnly;
    const int n = (int) (8.0 * kSr);
    TransportInfo t; t.isPlaying = true; t.hasPpq = true; t.bpm = 90.0;
    auto render = [&] (Follow f, bool silentSide, SirenEngine** keep = nullptr)
    {
        auto q = p; q.follow = f;
        static std::unique_ptr<SirenEngine> last;
        last = engineFor (q);
        Singer s (melody);
        std::function<float()> side = nullptr;
        if (silentSide) side = [] { return 0.0f; };
        auto o = mono (runEngine (*last, n, [&] { return s.next(); }, side, 256, t));
        if (keep != nullptr) *keep = last.get();
        return o;
    };
    SirenEngine* e = nullptr;
    const auto beatSilent = render (Follow::Beat, true, &e);
    const bool keyIsC = e->getKeyInUse() == 0;
    const auto src = e->getChordSource();
    const auto beatNone = render (Follow::Beat, false), key = render (Follow::Key, true);
    float d1 = 0.0f, d2 = 0.0f;
    for (int i = 0; i < n; ++i) { d1 = std::max (d1, std::abs (beatSilent[(size_t) i] - beatNone[(size_t) i])); d2 = std::max (d2, std::abs (beatSilent[(size_t) i] - key[(size_t) i])); }
    CHECK (d1 == 0.0f, "silent sidechain = no sidechain (max diff %g)", (double) d1);
    CHECK (d2 == 0.0f, "silent sidechain = Follow Key, Auto (max diff %g)", (double) d2);
    CHECK (keyIsC && src == ChordSource::Key, "the key in use is the vocal's (C major), from the key");
    const double h1 = pitchHz (beatSilent, (size_t) (4.1 * kSr), 4096), h2 = pitchHz (beatSilent, (size_t) (5.1 * kSr), 4096);
    CHECK (std::abs (centsBetween (h1, 64)) < 15.0 && std::abs (centsBetween (h2, 71)) < 15.0,
           "diatonic thirds in C: C sings E (%.1f Hz), G sings B (%.1f Hz)", h1, h2);
}

void testChordMapRemovesLag()
{
    section ("Chord Map: the second pass changes on the chord");
    // 120 bpm, 2 bars of C then 2 bars of Am, looped. The singer holds E4.
    auto p = oneVoice (Iv3Up);
    p.follow = Follow::Beat;
    p.glideMs = 0.0f;
    auto e = engineFor (p);
    const double bpm = 120.0, loopBeats = 16.0, loopSec = loopBeats * 60.0 / bpm;
    TransportInfo t;
    t.bpm = bpm;
    t.isPlaying = true;
    t.hasPpq = true;
    const int n = (int) (loopSec * kSr);
    // The change to Am is at beat 8 (4.0 s).
    auto pass = [&] (std::vector<float>& vox)
    {
        Beat b;
        b.chords = { { 0.0, 0, { 0, 4, 7 } }, { 4.0, 9, { 0, 3, 7 } } };
        Singer s ([] (double) { return 64.0; });
        t.ppqAtBlockStart = 0.0;
        e->setParams (p);
        const auto o = runEngine (*e, n, [&] { return s.next(); }, [&] { return b.next(); }, 256, t);
        vox = mono (o);
    };
    std::vector<float> first, second;
    pass (first);
    CHECK (e->getChordMap().filledSlots() > 40, "the first pass wrote the chords (%d slots)", e->getChordMap().filledSlots());
    pass (second);
    // 60 ms after the change (plus the latency): the first pass still sings the old note, the
    // second (reading the map ahead) already sings the new one.
    const size_t at = (size_t) ((4.0 + 0.06) * kSr) + (size_t) e->getLatencySamples();
    const double hFirst = pitchHz (first, at, 2400), hSecond = pitchHz (second, at, 2400);
    CHECK (std::abs (centsBetween (hFirst, 67)) < 30.0, "live listening is late (still G4: %.1f Hz)", hFirst);
    CHECK (std::abs (centsBetween (hSecond, 69)) < 30.0, "the map is on time (A4: %.1f Hz)", hSecond);

    // Locked: the map is used but never changed; Live Only ignores it.
    const int before = e->getChordMap().filledSlots();
    p.mapMode = MapMode::Locked;
    std::vector<float> third;
    pass (third);
    CHECK (e->getChordMap().filledSlots() == before, "Locked does not learn");
    e->requestMapClear();
    std::vector<float> fourth;
    p.mapMode = MapMode::LiveOnly;
    pass (fourth);
    CHECK (e->getChordMap().filledSlots() == 0, "Clear empties the map, Live Only does not refill it");
}

void testSoundChange()
{
    section ("Sound change: fade to dry, swap, fade in (no clicks)");
    auto p = oneVoice (Iv5Up);
    p.mix = 0.5f;
    p.follow = Follow::Key;
    p.key = 1;
    p.voices = 2;
    p.doubleLevel = 0.5f;
    auto e = engineFor (p);
    Singer s ([] (double) { return 62.0; });
    std::vector<float> in;
    int swapAt = -1, changeAt = 0;
    bool begun = false;
    const auto out = runEngine (*e, (int) (2.0 * kSr), [&] { const float v = s.next(); in.push_back (v); return v; }, nullptr, 256, {},
        [&] (SirenEngine& eng, int i) {
            if (i >= 48000 && ! begun) { eng.beginSoundChange(); begun = true; changeAt = i; }
            if (begun && i > changeAt && swapAt < 0 && eng.isFullyDry())
            {
                swapAt = i;
                auto q = p;
                q.arrangement = 5;   // octaves: a different sound
                q.voices = 3;
                q.voice[0].formant = 4.0f;
                eng.setParams (q);
                eng.finishSoundChange();
            }
        });
    CHECK (swapAt > changeAt && swapAt < changeAt + (int) (0.05 * kSr), "fully dry within ~30 ms (%d samples)", swapAt - changeAt);
    // While fully dry, the output is the aligned dry vocal.
    const int lat = e->getLatencySamples();
    double err = 0.0;
    for (int i = swapAt - 200; i < swapAt; ++i) err = std::max (err, (double) std::abs (out.l[(size_t) i] - in[(size_t) (i - lat)]));
    CHECK (err < 0.02, "the dry vocal plays during the swap (err %.3f)", err);
    // No click: the largest sample step around the change stays near the signal's own steps.
    double steady = 0.0, around = 0.0;
    for (int i = 20000; i < 44000; ++i) steady = std::max (steady, (double) std::abs (out.l[(size_t) i] - out.l[(size_t) i - 1]));
    for (int i = 47000; i < swapAt + 6000; ++i) around = std::max (around, (double) std::abs (out.l[(size_t) i] - out.l[(size_t) i - 1]));
    CHECK (around < steady * 1.6 + 0.01, "no click (max step %.3f vs %.3f steady)", around, steady);
}

void testBlockSizeIndependence()
{
    section ("Repeatability: the output does not depend on the block size");
    EngineParams p;
    p.follow = Follow::Beat;
    p.voices = 3;
    p.arrangement = 3;
    p.choir = 0.6f;
    p.doubleLevel = 0.4f;
    p.sirenLevel = 0.3f;
    p.sirenHaunt = 0.3f;
    p.humanize = 0.7f;
    std::vector<std::vector<float>> outs;
    for (int block : { 256, 333, 32, 1000 })
    {
        auto e = engineFor (p);
        Beat b;
        b.chords = progression (1.0);
        b.drums = true;
        Singer s ([] (double t) { const int mel[] = { 64, 67, 69, 67, 64, 62 }; return (double) mel[(int) (t * 3.0) % 6]; }, kSr, 0.0, 0.3);
        TransportInfo t;
        t.isPlaying = true;
        t.hasPpq = true;
        outs.push_back (runEngine (*e, (int) (3.0 * kSr), [&] { return s.next(); }, [&] { return b.next(); }, block, t).l);
    }
    for (size_t k = 1; k < outs.size(); ++k)
    {
        size_t diff = 0;
        for (size_t i = 0; i < outs[0].size(); ++i) if (outs[k][i] != outs[0][i]) ++diff;
        CHECK (diff == 0, "block size %zu: %zu samples differ", k, diff);
    }
}

void testRobustness()
{
    section ("Robustness: non-finite input, stability fuzz, Glue, Width");
    {
        EngineParams p;
        p.voices = 4;
        p.sirenLevel = 0.5f;
        auto e = engineFor (p);
        int i = 0;
        const auto out = runEngine (*e, (int) kSr, [&] {
            ++i;
            if (i % 997 == 0) return std::numeric_limits<float>::quiet_NaN();
            if (i % 1499 == 0) return std::numeric_limits<float>::infinity();
            return 0.2f * std::sin (0.03f * (float) i);
        });
        bool finite = true;
        for (float v : out.l) finite = finite && std::isfinite (v);
        CHECK (finite, "NaN and inf in: finite out");
        Singer s ([] (double) { return 60.0; });
        const auto after = runEngine (*e, (int) kSr, [&] { return s.next(); });
        bool ok = true;
        for (float v : after.l) ok = ok && std::isfinite (v) && std::abs (v) < 4.0f;
        CHECK (ok, "recovers afterwards");
    }
    {
        std::mt19937 rng (11);
        std::uniform_real_distribution<float> u (0.0f, 1.0f);
        float worst = 0.0f;
        bool finite = true;
        for (int k = 0; k < 10; ++k)
        {
            EngineParams p;
            p.heatShield = false;
            p.follow = (Follow) (k % kNumFollow);
            p.voices = 1 + k % 4;
            p.arrangement = k % kNumArrangements;
            p.mix = u (rng);
            p.choir = u (rng);
            p.humanize = u (rng);
            p.tightness = u (rng);
            p.characterSemis = -6.0f + 12.0f * u (rng);
            for (auto& v : p.voice) { v.formant = -12.0f + 24.0f * u (rng); v.level = u (rng); v.pan = 2.0f * u (rng) - 1.0f; v.shift = (int) (48.0f * u (rng)) - 24; }
            p.doubleLevel = u (rng);
            p.sirenLevel = u (rng);
            p.sirenHaunt = u (rng);
            p.sirenSpaceS = 1.0f + 19.0f * u (rng);
            p.sirenPitch = k % kNumSirenPitches;
            p.stackLevel = 1.5f * u (rng);
            p.stackWidth = 2.0f * u (rng);
            p.stackGlue = u (rng);
            p.stackAirDb = -6.0f + 15.0f * u (rng);
            auto e = engineFor (p);
            const int notes[] = { 55, 60, 64, 67 };
            e->setHeldNotes (notes, 4);
            std::mt19937 nr (100u + (unsigned) k);
            std::normal_distribution<float> nd (0.0f, 0.5f);
            Singer s ([] (double t) { return 50.0 + 20.0 * std::fmod (t * 0.7, 1.0); });
            Beat b;
            b.chords = progression (0.7);
            b.drums = true;
            const auto out = runEngine (*e, (int) (2.0 * kSr), [&] { return 0.8f * s.next() + 0.1f * nd (nr); }, [&] { return b.next(); }, 480);
            for (float v : out.l) { finite = finite && std::isfinite (v); worst = std::max (worst, std::abs (v)); }
        }
        CHECK (finite, "fuzz: always finite");
        CHECK (worst < 4.0f, "fuzz: bounded with the Heat Shield off (peak %.2f)", worst);
    }
    {
        auto p = oneVoice (Iv3Up);
        p.follow = Follow::Key;
        p.key = 1;
        Singer s1 ([] (double) { return 60.0; }), s2 ([] (double) { return 60.0; });
        auto e1 = engineFor (p);
        const auto a = mono (runEngine (*e1, (int) kSr, [&] { return 3.0f * s1.next(); }));
        p.stackGlue = 1.0f;
        auto e2 = engineFor (p);
        const auto b = mono (runEngine (*e2, (int) kSr, [&] { return 3.0f * s2.next(); }));
        CHECK (rms (b, 24000, 12000) < rms (a, 24000, 12000), "Glue compresses a loud stack (%.3f vs %.3f)", rms (b, 24000, 12000), rms (a, 24000, 12000));
    }
    {
        auto p = oneVoice (Iv3Up);
        p.follow = Follow::Key;
        p.key = 1;
        p.voices = 2;
        p.voice[0].pan = -1.0f;
        p.voice[1].pan = 1.0f;
        p.stackWidth = 0.0f;
        auto e = engineFor (p);
        Singer s ([] (double) { return 60.0; });
        const auto out = runEngine (*e, (int) kSr, [&] { return s.next(); });
        double diff = 0.0;
        for (size_t i = 24000; i < 36000; ++i) diff = std::max (diff, (double) std::abs (out.l[i] - out.r[i]));
        CHECK (diff < 1.0e-5 && rms (out.l, 24000, 12000) > 0.005, "Width 0: the stack is mono (diff %.2g)", diff);
    }
}

void testSampleRates()
{
    section ("Sample rates");
    for (double sr : { 44100.0, 88200.0, 96000.0, 192000.0 })
    {
        auto p = oneVoice (Iv5Up);
        p.follow = Follow::Key;
        p.key = 1;
        auto e = engineFor (p, sr);
        Singer s ([] (double) { return 60.0; }, sr);
        const auto out = mono (runEngine (*e, (int) (1.0 * sr), [&] { return s.next(); }, nullptr, 512, {}, nullptr, sr));
        const double hz = pitchHz (out, (size_t) (0.6 * sr), (size_t) (0.08 * sr), sr);
        CHECK (std::abs (centsBetween (hz, 67)) < 12.0, "%.0f Hz: fifth above C4 = G4 (%.1f Hz)", sr, hz);
        CHECK (e->getNonFiniteCount() == 0, "%.0f Hz: finite", sr);
    }
}

// ------------------------------------------------------------------------------------ tonality gate (1.1.1)
/** Drums with tonal bodies at pitches off the A440 grid: an 808 kick sweeping to 52 Hz, a snare
    body (198 and 331 Hz) with noise, a tom (141 Hz), hats. `k` moves the bodies' pitch. This is
    what a Serato Studio drum kit sends: 1.1.0 read "tuned -43 cents" and chords from it. */
struct Drums
{
    double k = 1.0, t = 0.0;
    std::mt19937 rng { 3 };
    std::normal_distribution<float> nd { 0.0f, 1.0f };
    float hp = 0.0f, lastN = 0.0f;
    float next()
    {
        float y = 0.0f;
        const double bar = std::fmod (t, 2.0);
        auto hit = [&] (double at, double len) { const double p = bar - at; return (p >= 0.0 && p < len) ? p : -1.0; };
        for (double at : { 0.0, 0.75, 1.25 })
            if (const double p = hit (at, 0.9); p >= 0.0)
                y += (float) (0.7 * std::exp (-p * 3.5) * std::sin (kTwoPiD * (52.0 * p + 98.0 / 30.0 * (1.0 - std::exp (-p * 30.0)))));
        for (double at : { 0.5, 1.5 })
            if (const double p = hit (at, 0.25); p >= 0.0)
                y += (float) (std::exp (-p * 18.0) * (0.25 * std::sin (kTwoPiD * 198.0 * k * p) + 0.12 * std::sin (kTwoPiD * 331.0 * k * p))
                              + 0.35 * std::exp (-p * 25.0) * nd (rng));
        if (const double p = hit (1.75, 0.3); p >= 0.0) y += (float) (0.3 * std::exp (-p * 9.0) * std::sin (kTwoPiD * 141.0 * k * p));
        const double ph = std::fmod (t, 0.125);
        const float n = nd (rng);
        hp = 0.9f * (hp + n - lastN);
        lastN = n;
        if (ph < 0.03) y += 0.12f * hp * (float) std::exp (-ph * 120.0);
        t += 1.0 / kSr;
        return y;
    }
};

/** Tonal material that blurs the grid on purpose (each must still count as notes). */
struct Pad
{
    enum Kind { Supersaw, Vibrato, LoFi, Staccato } kind;
    double t = 0.0;
    std::vector<double> ph = std::vector<double> (21, 0.0), det = std::vector<double> (21, 0.0);
    explicit Pad (Kind k) : kind (k)
    {
        std::mt19937 rng (5);
        std::uniform_real_distribution<double> u (-1.0, 1.0);
        for (auto& d : det) d = 25.0 * u (rng);   // supersaw spread: +-25 cents
    }
    float next()
    {
        static const int prog[4][3] = { { 60, 63, 67 }, { 56, 60, 63 }, { 63, 67, 70 }, { 58, 62, 65 } };   // Cm Ab Eb Bb
        const int* c = prog[(int) (t / 2.0) % 4];
        double y = 0.0;
        switch (kind)
        {
            case Supersaw:
                for (int k = 0; k < 3; ++k)
                    for (int v = 0; v < 7; ++v)
                    {
                        auto& p = ph[(size_t) (k * 7 + v)];
                        p += midiHz (c[k] + det[(size_t) (k * 7 + v)] / 100.0) / kSr;
                        p -= std::floor (p);
                        y += 0.02 * (2.0 * p - 1.0);
                    }
                break;
            case Vibrato:   // +-30 cents at 5 Hz
            case LoFi:      // +-15 cents of wow at 0.5 Hz
            {
                // 1.2.0: the phase is integrated. (1.1.1 used sin (2 pi f(t) h t), whose pitch
                // sweeps further from the note every second: not a vibrato at all.)
                const double v = kind == Vibrato ? 0.3 * std::sin (kTwoPiD * 5.0 * t) : 0.15 * std::sin (kTwoPiD * 0.5 * t);
                for (int k = 0; k < 3; ++k)
                    for (int h = 1; h <= 5; ++h)
                    {
                        auto& p = ph[(size_t) (k * 5 + h - 1)];
                        p += midiHz (c[k] + v) * h / kSr;
                        p -= std::floor (p);
                        y += 0.05 / h * std::sin (kTwoPiD * p);
                    }
                break;
            }
            case Staccato:   // one saw line, 0.3 s on / 0.2 s off
            {
                static const int line[] = { 60, 63, 67, 70, 67, 63, 62, 60 };
                const double p = std::fmod (t, 0.5);
                ph[0] += midiHz (line[(int) (t / 0.5) % 8]) / kSr;
                ph[0] -= std::floor (ph[0]);
                y = p < 0.3 ? 0.3 * std::exp (-p * 4.0) * (2.0 * ph[0] - 1.0) : 0.0;
                break;
            }
        }
        t += 1.0 / kSr;
        return (float) y;
    }
};

/** Runs a listener over `seconds` of `src`; returns the share of sounding frames (after 1 s) judged tonal. */
template <typename Src>
double tonalShare (ChordListener& l, Src& src, double seconds)
{
    l.prepare (kSr);
    std::vector<float> buf (512);
    int sounding = 0, tonal = 0;
    for (int b = 0; b < (int) (seconds * kSr / 512.0); ++b)
    {
        for (auto& v : buf) v = src.next();
        if (l.push (buf.data(), 512) && l.reading().signal && b * 512 > (int) kSr)
        {
            ++sounding;
            if (l.reading().tonal) ++tonal;
        }
    }
    return sounding > 0 ? (double) tonal / sounding : 0.0;
}

void testTonalityGate()
{
    section ("Tonality gate: drums alone are not chords; blurred notes still are (1.1.1)");
    for (double k : { 1.0, 0.97, 0.96 })
    {
        ChordListener l;
        Drums d; d.k = k;
        const double share = tonalShare (l, d, 8.0);
        const auto& r = l.reading();
        CHECK (share < 0.1, "drums (bodies x%.2f): judged tonal only %.0f%% of the time", k, share * 100.0);
        CHECK (r.chord == 0 && r.key < 0, "drums alone: no chord, no key (%s)", r.chord > 0 ? chordName (r.chord).c_str() : "-");
        CHECK (r.tuningCents == 0.0f, "drums alone never move the tuning (%+.1f cents)", r.tuningCents);
    }
    {
        ChordListener l;
        Beat b; b.chords = { { 0.0, 0, { 0, 3, 7 } }, { 2.0, 8, { 0, 4, 7 } } }; b.drums = true;
        struct Both { Beat& b; Drums d; float next() { return b.next() + d.next(); } } src { b, {} };
        CHECK (tonalShare (l, src, 8.0) > 0.99, "chords with drums (both kits) stay tonal");
        CHECK (l.reading().chord == chordId (8, 0), "and the chord is read (Ab: %s)", chordName (l.reading().chord).c_str());
    }
    {
        ChordListener l;
        Beat b; b.chords = { { 0.0, 0, { 0, 4, 7 } } }; b.detune = -43.0;
        CHECK (tonalShare (l, b, 8.0) > 0.99, "a beat tuned -43 cents stays tonal");
        CHECK (std::abs (l.reading().tuningCents + 43.0f) < 3.0f, "and its tuning is still found (%+.1f cents)", l.reading().tuningCents);
    }
    const char* names[] = { "supersaw (+-25 cents)", "vibrato (+-30 cents)", "lo-fi wow", "staccato line" };
    for (auto kind : { Pad::Supersaw, Pad::Vibrato, Pad::LoFi, Pad::Staccato })
    {
        ChordListener l;
        Pad p (kind);
        const double share = tonalShare (l, p, 10.0);
        CHECK (share > 0.99, "%s stays tonal (%.0f%%)", names[kind], share * 100.0);
        if (kind == Pad::Vibrato)
            CHECK (std::abs (l.reading().tuningCents) < 10.0f, "vibrato does not fake a tuning (%+.1f cents; 1.1.0: +36)", l.reading().tuningCents);
    }
}

void testDrumsOnlySidechain()
{
    section ("An in-tune lead stays in tune with drums alone on the sidechain (1.1.1, the Serato capture)");
    // The capture: a C4 lead with vibrato, a third up, only the drum kit on the sidechain.
    // 1.1.0 read the drums as tuned (up to +-48 cents here), misread C4 as B3 and sang between notes.
    auto render = [] (bool drums, double k, int& lead, float& tuning)
    {
        auto p = oneVoice (Iv3Up);
        p.follow = Follow::Beat;
        auto e = engineFor (p);
        Singer s ([] (double) { return 60.0; }, kSr, 0.0, 0.25);
        Drums d; d.k = k;
        TransportInfo t; t.bpm = 120.0; t.isPlaying = true; t.hasPpq = true;
        const int block = 512, n = (int) (8.0 * kSr) / block * block;
        std::vector<float> L (block), R (block), sl (block), out;
        for (int i = 0; i < n; i += block)
        {
            for (int j = 0; j < block; ++j) { L[(size_t) j] = R[(size_t) j] = s.next(); sl[(size_t) j] = d.next(); }
            e->process (L.data(), R.data(), block, t, drums ? sl.data() : nullptr, drums ? sl.data() : nullptr);
            for (int j = 0; j < block; ++j) out.push_back (0.5f * (L[(size_t) j] + R[(size_t) j]));
            t.ppqAtBlockStart += block * t.bpm / 60.0 / kSr;
        }
        lead = e->getVisualState().leadNote.load();
        tuning = e->getListener().reading().tuningCents;
        return out;
    };
    int lead0 = 0; float tune0 = 0.0f;
    const auto ref = render (false, 1.0, lead0, tune0);
    for (double k : { 1.0, 0.97, 0.96 })
    {
        int lead = 0; float tune = 0.0f;
        const auto out = render (true, k, lead, tune);
        CHECK (lead == 60, "drums x%.2f: the lead is read as C4 (got %d)", k, lead);
        CHECK (! (tune != 0.0f), "drums x%.2f: no tuning taken from the drums (%+.1f)", k, tune);
        for (double at : { 6.0, 7.0 })
        {
            const double h = pitchHz (out, (size_t) (at * kSr), 4096), h0 = pitchHz (ref, (size_t) (at * kSr), 4096);
            CHECK (std::abs (1200.0 * std::log2 (h / h0)) < 8.0, "drums x%.2f at %.0f s: the harmony matches the no-sidechain one (%.1f vs %.1f Hz)", k, at, h, h0);
        }
    }
}

// ------------------------------------------------------------------------------------ Beat Link (1.1.0)
/** A private region per test run, so tests never meet a real Siren Link (or each other). */
std::string testRegionName (const char* tag)
{
#if defined(_WIN32)
    return std::string ("Local\\SirenLinkTest-") + tag + "-" + std::to_string (link::makeInstanceId());
#else
    return std::string ("/siren-link-test-") + tag + "-" + std::to_string ((long) getpid());
#endif
}

struct TestRegion
{
    std::string name;
    explicit TestRegion (const char* tag) : name (testRegionName (tag)) { link::Mapping::unlink (name); }
    ~TestRegion() { link::Mapping::unlink (name); }
};

void testLinkBasics()
{
    section ("Beat Link: exact samples, the mono rule, channels, ownership, timeouts, rates");
    using namespace siren::link;
    TestRegion tr ("basics");
    Mapping ms, mr;
    CHECK (ms.open (tr.name) && mr.open (tr.name), "the shared region maps twice (sender and reader views)");

    Sender snd (ms);
    Reader rd (mr);
    snd.prepare (48000.0);
    rd.prepare (48000.0);
    std::uint64_t now = 1'000'000'000'000ull;
    std::vector<float> out (512, 9.0f);

    Mapping closed;
    Reader none (closed);
    CHECK (none.read (out.data(), 512, now) == Reader::Status::Unavailable, "no mapping: Unavailable");
    CHECK (rd.read (out.data(), 512, now) == Reader::Status::NoSender, "no Siren Link yet: NoSender");
    rd.setChannel (0);
    CHECK (rd.read (out.data(), 512, now) == Reader::Status::Off, "channel 0: Off");
    rd.setChannel (1);

    // Exact samples and the engine's mono rule, block after block.
    std::mt19937 rng (3);
    std::uniform_real_distribution<float> u (-1.0f, 1.0f);
    bool exact = true, mono = true;
    for (int b = 0; b < 40; ++b)
    {
        std::vector<float> l (512), r (512);
        for (int i = 0; i < 512; ++i) { l[(size_t) i] = u (rng); r[(size_t) i] = u (rng); }
        CHECK (snd.write (l.data(), r.data(), 512, now) == Sender::Status::Sending, "sending");
        CHECK (rd.read (out.data(), 512, now) == Reader::Status::Live, "live");
        for (int i = 0; i < 512; ++i) exact = exact && out[(size_t) i] == 0.5f * (l[(size_t) i] + r[(size_t) i]);
        CHECK (snd.write (l.data(), nullptr, 512, now) == Sender::Status::Sending, "sending mono");
        rd.read (out.data(), 512, now);
        for (int i = 0; i < 512; ++i) mono = mono && out[(size_t) i] == 0.5f * (l[(size_t) i] + l[(size_t) i]);
        now += 10'000'000;
    }
    CHECK (exact, "every sample arrives exactly as 0.5 * (L + R)");
    CHECK (mono, "mono senders send L (the engine's sidechain mono rule)");
    CHECK (snd.listeners (now) == 1, "one Siren listening (%d)", snd.listeners (now));

    // Channels are separate.
    Reader rd2 (mr);
    rd2.prepare (48000.0);
    rd2.setChannel (2);
    CHECK (rd2.read (out.data(), 512, now) == Reader::Status::NoSender, "nothing on channel 2");

    // A second Siren Link on the same channel is refused while the first is live.
    Sender snd2 (ms);
    snd2.prepare (48000.0);
    std::vector<float> z (512, 0.25f);
    CHECK (snd2.write (z.data(), z.data(), 512, now) == Sender::Status::Busy, "channel 1 is busy");
    snd2.setChannel (2);
    CHECK (snd2.write (z.data(), z.data(), 512, now) == Sender::Status::Sending, "channel 2 is free");
    CHECK (rd2.read (out.data(), 512, now) == Reader::Status::Live && out[511] == 0.25f, "reader on 2 hears sender 2 only");
    CHECK (rd.read (out.data(), 512, now) == Reader::Status::Live && out[511] != 0.25f, "reader on 1 does not hear sender 2");

    // Timeouts: a silent sender stops counting after 250 ms; its channel frees after 1 s.
    CHECK (rd.read (out.data(), 512, now + 300'000'000) == Reader::Status::NoSender, "250 ms without a write: NoSender");
    snd2.setChannel (1);
    CHECK (snd2.write (z.data(), z.data(), 512, now + 500'000'000) == Sender::Status::Busy, "a just-silent owner keeps the channel");
    CHECK (snd2.write (z.data(), z.data(), 512, now + 1'200'000'000) == Sender::Status::Sending, "after 1 s another Siren Link takes over");
    CHECK (snd.write (z.data(), z.data(), 512, now + 1'201'000'000) == Sender::Status::Busy, "the old owner is now refused");
    snd2.release();
    CHECK (snd.write (z.data(), z.data(), 512, now + 1'202'000'000) == Sender::Status::Sending, "release frees the channel at once");
    now += 1'202'000'000;

    // Rates must match (one host runs one rate; a mismatch would mean another session).
    Reader rd44 (mr);
    rd44.prepare (44100.0);
    CHECK (rd44.read (out.data(), 512, now) == Reader::Status::RateMismatch, "a reader at another rate does not listen");
    CHECK (rd.senderRate() == 48000u, "sender rate is published (%u)", rd.senderRate());

    // Listener counts age out.
    CHECK (snd.listeners (now) >= 1, "listeners counted");
    CHECK (snd.listeners (now + 2'000'000'000) == 0, "listeners age out after a second");
}

void testLinkJitterAndWrap()
{
    section ("Beat Link: uneven block sizes and order, wrap-around, bounded backlog");
    using namespace siren::link;
    TestRegion tr ("jitter");
    Mapping m;
    CHECK (m.open (tr.name), "mapped");
    Sender snd (m);
    Reader rd (m);
    snd.prepare (48000.0);
    rd.prepare (48000.0);

    // The sender counts 1, 2, 3, ... (exact in float up to 2^24); the reader must deliver an
    // ordered stream: no sample twice, none backwards, few gaps, never a big delay.
    std::mt19937 rng (11);
    std::uniform_int_distribution<int> coin (0, 1);
    float next = 1.0f, lastSeen = 0.0f;
    std::uint64_t now = 5'000'000'000ull, sent = 0, delivered = 0, gaps = 0;
    bool ordered = true, bounded = true;
    std::vector<float> blk (441), out (512);
    const int rounds = 3000;   // > 1.3 M samples: wraps the 131072-sample ring 10 times
    for (int k = 0; k < rounds; ++k)
    {
        // Two different block sizes (441 vs 512) in a random order each round, like two tracks
        // that a host processes in whichever order it likes.
        auto send = [&] { for (auto& v : blk) v = next++; snd.write (blk.data(), nullptr, 441, now); sent += 441; };
        auto recv = [&]
        {
            if (rd.read (out.data(), 512, now) != Reader::Status::Live) return;
            for (float v : out)
            {
                if (v == 0.0f) { ++gaps; continue; }
                ordered = ordered && v > lastSeen;
                lastSeen = v;
                ++delivered;
            }
            bounded = bounded && (double) next - (double) lastSeen < 512 + 2048 + 512;
        };
        if (coin (rng) != 0) { send(); recv(); } else { recv(); send(); }
        // The reader runs a little faster on average (512 vs 441): it must not stall or repeat.
        now += 9'187'500;   // 441 samples at 48 kHz
    }
    CHECK (ordered, "the stream is in order (no repeats, nothing backwards)");
    CHECK (bounded, "the reader never falls more than one backlog behind");
    CHECK (sent - delivered < 2048, "nearly every sample arrives (%llu of %llu)", (unsigned long long) delivered, (unsigned long long) sent);
    CHECK (rd.read (out.data(), 512, now) == Reader::Status::Live, "still live after 10 trips round the ring");
    (void) gaps;
}

#if ! defined(_WIN32)
void testLinkAcrossProcesses()
{
    section ("Beat Link: a second process (bridged or sandboxed plug-ins)");
    using namespace siren::link;
    TestRegion tr ("process");
    const pid_t pid = fork();
    if (pid == 0)
    {
        // Child: a Siren Link sending 0.125 for ~1.5 s.
        Mapping m;
        if (! m.open (tr.name)) _exit (2);
        Sender snd (m);
        snd.prepare (48000.0);
        std::vector<float> v (480, 0.125f);
        for (int i = 0; i < 150; ++i) { snd.write (v.data(), nullptr, 480); usleep (10000); }
        _exit (0);
    }
    Mapping m;
    CHECK (m.open (tr.name), "parent mapped");
    Reader rd (m);
    rd.prepare (48000.0);
    std::vector<float> out (480);
    bool heard = false;
    for (int i = 0; i < 300 && ! heard; ++i)
    {
        if (rd.read (out.data(), 480) == Reader::Status::Live && out[479] == 0.125f) heard = true;
        usleep (5000);
    }
    CHECK (heard, "the parent hears the child's beat");
    int status = 0;
    waitpid (pid, &status, 0);
    CHECK (WIFEXITED (status) && WEXITSTATUS (status) == 0, "the child sent without errors");
    // The child exits without releasing the channel (like a crash): it times out after 250 ms.
    usleep (300000);
    CHECK (rd.read (out.data(), 480) == Reader::Status::NoSender, "a vanished sender times out (no stale beat)");
}
#endif

void testLinkDrivesEngine()
{
    section ("Beat Link: a linked beat drives Beat mode and the Chord Map exactly like a routed one");
    using namespace siren::link;
    TestRegion tr ("engine");
    Mapping ms, mr;
    CHECK (ms.open (tr.name) && mr.open (tr.name), "mapped");
    Sender snd (ms);
    Reader rd (mr);
    snd.prepare (kSr);
    rd.prepare (kSr);

    auto p = oneVoice (Iv3Up);
    p.follow = Follow::Beat;
    auto routed = engineFor (p), linked = engineFor (p);
    Beat b1, b2;
    b1.chords = b2.chords = { { 0.0, 0, { 0, 4, 7 } }, { 2.0, 9, { 0, 3, 7 } } };
    b1.drums = b2.drums = true;
    Singer s1 ([] (double) { return 64.0; }), s2 ([] (double) { return 64.0; });
    TransportInfo t; t.bpm = 120.0; t.isPlaying = true; t.hasPpq = true;

    const int block = 512, n = (int) (4.0 * kSr) / block * block;
    std::vector<float> ra (n), la (n);
    std::vector<float> vl (block), vr (block), wl (block), wr (block), sl (block), sr (block), beatL (block), beatR (block), linkBeat (block);
    std::uint64_t now = 9'000'000'000ull;
    float maxDiff = 0.0f;
    for (int i = 0; i < n; i += block)
    {
        for (int k = 0; k < block; ++k)
        {
            vl[(size_t) k] = vr[(size_t) k] = s1.next();
            wl[(size_t) k] = wr[(size_t) k] = s2.next();
            const float bl = b1.next();
            beatL[(size_t) k] = bl;
            beatR[(size_t) k] = 0.5f * bl;   // a stereo beat (L and R differ)
            (void) b2.next();
        }
        // Routed: the beat on the sidechain. Linked: Siren Link sends it, Siren reads it.
        routed->process (vl.data(), vr.data(), block, t, beatL.data(), beatR.data());
        snd.write (beatL.data(), beatR.data(), block, now);
        CHECK (rd.read (linkBeat.data(), block, now) == Reader::Status::Live, "live");
        linked->process (wl.data(), wr.data(), block, t, linkBeat.data(), linkBeat.data());
        for (int k = 0; k < block; ++k) maxDiff = std::max (maxDiff, std::abs (vl[(size_t) k] - wl[(size_t) k]));
        for (int k = 0; k < block; ++k) la[(size_t) (i + k)] = 0.5f * (wl[(size_t) k] + wr[(size_t) k]);
        t.ppqAtBlockStart += block * t.bpm / 60.0 / kSr;
        now += (std::uint64_t) (1.0e9 * block / kSr);
    }
    CHECK (maxDiff == 0.0f, "linked output == routed output, bit for bit (max diff %g)", (double) maxDiff);
    CHECK (linked->getChordSource() == ChordSource::Beat && linked->getChordInUse() == chordId (9, 1), "the linked beat's chord (Am) is in use");
    CHECK (linked->getChordMap().filledSlots() > 20, "the Chord Map learned from the linked beat (%d slots)", linked->getChordMap().filledSlots());
    const double h = pitchHz (la, (size_t) (3.4 * kSr), 4096);
    CHECK (std::abs (centsBetween (h, 69)) < 15.0, "E over Am through the link: harmony A4 (%.1f Hz)", h);
}
} // namespace


// ------------------------------------------------------------------------------------ 1.1.2
/** Synth chords (band-limited, under 5.5 kHz): each note fades in and out on its own, so notes
    are added to and removed from the chord all the time, as when Siren is on an instrument or
    a sample instead of a solo vocal. */
struct ChordSynth
{
    struct Note { double on, off; int midi; double env = 0.0; std::array<double, 3> ph { 0.0, 0.31, 0.67 }; };
    std::vector<Note> notes { { 0, 1.6, 62 }, { 0.4, 2.4, 66 }, { 0.8, 3.2, 69 }, { 2.0, 4.4, 74 },
                              { 3.6, 6.0, 60 }, { 4.0, 7.0, 64 }, { 4.8, 7.5, 67 }, { 5.6, 8.0, 71 } };
    double t = 0.0;
    float next()
    {
        double y = 0.0;
        for (auto& n : notes)
        {
            const bool held = t >= n.on && t < n.off;
            n.env += ((held ? 1.0 : 0.0) - n.env) * (held ? 0.004 : 0.0015);
            if (n.env < 1.0e-5) continue;
            for (int v = 0; v < 3; ++v)   // three slightly detuned saws
            {
                const double f = midiHz (n.midi + 0.1 * (v - 1));
                n.ph[(size_t) v] += f / kSr;
                n.ph[(size_t) v] -= std::floor (n.ph[(size_t) v]);
                for (int h = 1; h * f < 5500.0; ++h) y += 0.06 * n.env * std::sin (kTwoPiD * h * n.ph[(size_t) v]) / h;
            }
        }
        t += 1.0 / kSr;
        return (float) y;
    }
};

/** A supersaw lead line with glides and gaps (band-limited, under 5.5 kHz). */
struct LeadSynth
{
    std::vector<std::pair<double, double>> seq { { 0, 62 }, { 0.6, 64 }, { 1.2, 66 }, { 1.8, -1 }, { 2.0, 69 }, { 2.7, 67 }, { 3.3, 62 },
                                                 { 3.9, -1 }, { 4.1, 74 }, { 4.8, 71 }, { 5.5, 69 }, { 6.2, -1 }, { 6.4, 62 } };
    double t = 0.0, cur = 62.0, env = 0.0;
    std::array<double, 3> ph { 0.0, 0.3, 0.6 };
    float next()
    {
        double want = -1.0;
        for (const auto& s : seq) if (t >= s.first) want = s.second;
        const double target = want < 0.0 ? 0.0 : 1.0;
        env += (target - env) * (target > env ? 0.003 : 0.0008);
        if (want >= 0.0) cur += (want - cur) * 0.004;
        double y = 0.0;
        for (int v = 0; v < 3; ++v)
        {
            const double f = midiHz (cur + 0.12 * (v - 1) + 0.1 * std::sin (kTwoPiD * 5.0 * t));
            ph[(size_t) v] += f / kSr;
            ph[(size_t) v] -= std::floor (ph[(size_t) v]);
            for (int h = 1; h * f < 5500.0; ++h) y += std::sin (kTwoPiD * h * ph[(size_t) v]) / h;
        }
        t += 1.0 / kSr;
        return (float) (0.12 * env * y);
    }
};

/** Crackle meter: energy above 12 kHz relative to the whole signal (dB). The sources stop at
    5.5 kHz and these voices shift by less than an octave, so a clean stack stays near the
    input's own floor; a click or a grain cut part-way through its window is broadband. */
double highBandDb (const std::vector<float>& x, size_t from)
{
    std::array<Svf, 4> hp;
    for (auto& f : hp) { f.prepare (kSr); f.set (12000.0f, 0.7071f); }
    double hi = 0.0, all = 0.0;
    for (size_t i = 0; i < x.size(); ++i)
    {
        float y = x[i];
        for (auto& f : hp) y = f.process (y).high;
        if (i < from) continue;
        hi += (double) y * y;
        all += (double) x[i] * x[i];
    }
    return 10.0 * std::log10 (hi / (all + 1.0e-20) + 1.0e-20);
}

/** Chop meter: 2.5 ms frames where the output falls under half its local level while the
    input holds its own (the harmonies gating on and off). */
int chops (const std::vector<float>& in, const std::vector<float>& out, size_t from)
{
    constexpr int F = 120;
    std::vector<double> a, b;
    for (size_t i = from; i + F < in.size() && i + F < out.size(); i += F)
    {
        double x = 0.0, y = 0.0;
        for (int k = 0; k < F; ++k) { x += (double) in[i + (size_t) k] * in[i + (size_t) k]; y += (double) out[i + (size_t) k] * out[i + (size_t) k]; }
        a.push_back (std::sqrt (x / F));
        b.push_back (std::sqrt (y / F));
    }
    int count = 0;
    for (size_t k = 10; k + 10 < a.size(); ++k)
    {
        std::array<double, 21> wa {}, wb {};
        std::copy (a.begin() + (long) k - 10, a.begin() + (long) k + 11, wa.begin());
        std::copy (b.begin() + (long) k - 10, b.begin() + (long) k + 11, wb.begin());
        std::nth_element (wa.begin(), wa.begin() + 10, wa.end());
        std::nth_element (wb.begin(), wb.begin() + 10, wb.end());
        if (a[k] > 0.8 * wa[10] && a[k] > 1.0e-3 && b[k] < 0.5 * wb[10]) ++count;
    }
    return count;
}

void testNoCrackle()
{
    section ("1.1.2: no crackle on chords, a lead sample, or notes added and removed");
    auto stackOnly = [] (Follow f)
    {
        EngineParams p;
        p.mix = 1.0f;          // the stack alone: nothing hides an artefact
        p.heatShield = false;
        p.follow = f;
        p.key = 3;             // D major (Key mode)
        p.voices = 3;
        return p;
    };
    auto render = [] (EngineParams p, const std::function<float()>& src, std::vector<float>& in,
                      const std::function<void (SirenEngine&, int)>& each = nullptr)
    {
        auto e = engineFor (p);
        in.clear();
        const auto o = runEngine (*e, (int) (8.0 * kSr), [&] { const float v = src(); in.push_back (v); return v; }, nullptr, 256, {}, each);
        const int lat = e->getLatencySamples();
        std::vector<float> delayed (in.size(), 0.0f);
        for (size_t i = (size_t) lat; i < in.size(); ++i) delayed[i] = in[i - (size_t) lat];
        in = delayed;
        return mono (o);
    };
    const size_t from = (size_t) (0.5 * kSr);

    // Chords with notes coming and going (Siren on an instrument or a sample). Before 1.1.2 the
    // period jumps cut grains part-way through their window (-55 dB of crackle against a -93 dB
    // input) and the voicing flickered, gating the harmonies (153 chops).
    {
        ChordSynth c;
        std::vector<float> in;
        const auto out = render (stackOnly (Follow::Key), [&] { return c.next(); }, in);
        const double hiIn = highBandDb (in, from), hiOut = highBandDb (out, from);
        CHECK (hiOut < hiIn + 6.0, "chords in Key mode: no crackle (high band %.1f dB, input %.1f dB)", hiOut, hiIn);
        const int ch = chops (in, out, from);
        CHECK (ch < 100, "chords in Key mode: the harmonies hold through the detector's dropouts (%d chops)", ch);
    }
    // A supersaw lead with glides and gaps (before: 7 dB over the input).
    {
        LeadSynth l;
        std::vector<float> in;
        const auto out = render (stackOnly (Follow::Key), [&] { return l.next(); }, in);
        const double hiIn = highBandDb (in, from), hiOut = highBandDb (out, from);
        CHECK (hiOut < hiIn + 2.0, "lead sample: no crackle (high band %.1f dB, input %.1f dB)", hiOut, hiIn);
    }
    // MIDI Notes and MIDI Chord: notes added and removed every 300 ms, over chords and over a
    // sung note. A voice that enters starts from the bottom of its first grain's window.
    const std::vector<std::vector<int>> sets { { 65 }, { 65, 69 }, { 65, 69, 72 }, { 69, 72 }, { 57, 65 }, {},
                                               { 60, 64, 67, 71 }, { 64 }, {}, { 55, 59, 62 } };
    auto play = [&] (SirenEngine& e, int i)
    {
        const int k = (i / 14336) % (int) sets.size();   // every ~300 ms
        if (i % 14336 < 256) e.setHeldNotes (sets[(size_t) k].data(), (int) sets[(size_t) k].size());
    };
    for (auto f : { Follow::MidiNotes, Follow::MidiChord })
    {
        const char* name = f == Follow::MidiNotes ? "MIDI Notes" : "MIDI Chord";
        {
            ChordSynth c;
            std::vector<float> in;
            const auto out = render (stackOnly (f), [&] { return c.next(); }, in, play);
            const double hiIn = highBandDb (in, from), hiOut = highBandDb (out, from);
            CHECK (hiOut < hiIn + 6.0, "%s over chords, notes added and removed: no crackle (%.1f dB, input %.1f dB)", name, hiOut, hiIn);
        }
        {
            Singer s ([] (double) { return 62.0; });
            std::vector<float> in;
            const auto out = render (stackOnly (f), [&] { return s.next(); }, in, play);
            CHECK (std::all_of (out.begin(), out.end(), [] (float v) { return std::isfinite (v) && std::abs (v) < 2.0f; }),
                   "%s over a sung note, notes added and removed: contained", name);
        }
    }
}


// ------------------------------------------------------------------------------------ 1.2.0
/** Only the Undertone sings (Voice 1 muted), stack only, clean bus. */
EngineParams undertoneOnly (Follow f, int octaves = 1)
{
    auto p = oneVoice (Iv3Up);
    p.voice[0].mute = true;
    p.follow = f;
    p.underLevel = 1.0f;
    p.underOctaves = octaves;
    return p;
}

void testUndertone()
{
    section ("1.2.0 Undertone: the chord's root, the key's tonic, the lowest held note");
    auto measure = [] (EngineParams p, const std::function<float()>& beat, const std::vector<int>& heldNotes = {})
    {
        auto e = engineFor (p);
        if (! heldNotes.empty()) e->setHeldNotes (heldNotes.data(), (int) heldNotes.size());
        Singer s ([] (double) { return 60.0; });   // a C4 lead
        const auto out = mono (runEngine (*e, (int) (3.0 * kSr), [&] { return s.next(); }, beat));
        return pitchHz (out, (size_t) (2.0 * kSr), (size_t) (0.5 * kSr));
    };
    {
        const double hz = measure (undertoneOnly (Follow::Fixed), nullptr);
        CHECK (std::abs (centsBetween (hz, 48)) < 25.0, "Fixed: an octave under the lead (C3: %.1f Hz)", hz);
    }
    {
        const double hz = measure (undertoneOnly (Follow::Fixed, 2), nullptr);
        CHECK (std::abs (centsBetween (hz, 36)) < 25.0, "two octaves under the lead (C2: %.1f Hz)", hz);
    }
    {
        auto p = undertoneOnly (Follow::Key);
        p.key = 3;   // D major: the tonic is D
        const double hz = measure (p, nullptr);
        CHECK (std::abs (centsBetween (hz, 50)) < 25.0, "Key (D major): the tonic near the octave below (D3: %.1f Hz)", hz);
    }
    {
        Beat b;
        b.chords = { { 0.0, 5, { 0, 4, 7 } } };   // F major on the beat
        const double hz = measure (undertoneOnly (Follow::Beat), [&] { return b.next(); });
        CHECK (std::abs (centsBetween (hz, 41)) < 25.0, "Beat (F): the chord's root, leaning down (F2: %.1f Hz)", hz);
    }
    {
        const double hz = measure (undertoneOnly (Follow::MidiNotes), nullptr, { 64, 67 });
        CHECK (std::abs (centsBetween (hz, 52)) < 25.0, "MIDI Notes: the lowest held note, an octave down (E3: %.1f Hz)", hz);
    }
    {
        auto p = undertoneOnly (Follow::Fixed);
        p.underLevel = 0.0f;
        auto e = engineFor (p);
        Singer s ([] (double) { return 60.0; });
        const auto out = mono (runEngine (*e, (int) (2.0 * kSr), [&] { return s.next(); }));
        CHECK (rms (out, (size_t) kSr, (size_t) (0.5 * kSr)) == 0.0, "Undertone at 0: no voice at all");
    }
}

/** Voice 1 a 5th up, Pulse on with `lane0` (16 characters), 120 BPM, playing. */
Out pulseRender (const char* lane0, int block, int rate = 1, float swing = 0.0f, double seconds = 4.0)
{
    auto p = oneVoice (Iv5Up);
    p.follow = Follow::Key;
    p.key = 1;
    p.pulseOn = true;
    p.pulseRate = rate;
    p.pulseSwing = swing;
    p.pulseSmoothMs = 2.0f;
    for (int st = 0; st < kPulseSteps; ++st)
        p.pulse.step[0][(size_t) st] = lane0[st] == 'x' ? 1.0f : 0.0f;
    auto e = engineFor (p);
    Singer s ([] (double) { return 60.0; });
    TransportInfo t; t.isPlaying = true; t.hasPpq = true; t.bpm = 120.0;
    return runEngine (*e, (int) (seconds * kSr), [&] { return s.next(); }, nullptr, block, t);
}

void testPulse()
{
    section ("1.2.0 Pulse: tempo-locked steps, as heard");
    auto e = engineFor (oneVoice (Iv5Up));
    const int lat = e->getLatencySamples();
    const auto out = mono (pulseRender ("x-x-x-x-x-x-x-x-", 256));
    // 120 BPM, 1/16 steps: 6000 samples a step. The output at sample i is heard at i - latency.
    double on = 0.0, off = 0.0;
    for (int st = 8; st < 28; ++st)
    {
        const size_t from = (size_t) (st * 6000 + lat + 1200), len = 3600;   // the middle of the step
        (st % 2 == 0 ? on : off) += rms (out, from, len);
    }
    const double db = 20.0 * std::log10 (on / std::max (off, 1.0e-9));
    CHECK (db > 30.0, "closed steps are closed: %.1f dB between open and closed steps", db);
    CHECK (on > 0.0 && std::isfinite (db), "open steps sing");
    const auto a = pulseRender ("xx-x--x-xxx---x-", 64), b = pulseRender ("xx-x--x-xxx---x-", 512);
    float worstB = 0.0f;
    for (size_t i = 0; i < a.l.size(); ++i) worstB = std::max (worstB, std::abs (a.l[i] - b.l[i]));
    // (The test host sums its song position per block, so a step edge can land one sample
    // apart; anything more would be a block-size bug.)
    CHECK (worstB < 2.0e-3f, "the same at any block size (64 and 512: %.2g)", (double) worstB);
    {
        auto p = oneVoice (Iv5Up);
        p.follow = Follow::Key; p.key = 1;
        auto e1 = engineFor (p);
        p.pulseOn = true;
        p.pulse = pulsePreset (0);
        p.pulseDepth = 0.0f;   // Depth 0: open
        auto e2 = engineFor (p);
        Singer s1 ([] (double) { return 60.0; }), s2 ([] (double) { return 60.0; });
        TransportInfo t; t.isPlaying = true; t.hasPpq = true; t.bpm = 120.0;
        const auto o1 = runEngine (*e1, (int) (2.0 * kSr), [&] { return s1.next(); }, nullptr, 256, t);
        const auto o2 = runEngine (*e2, (int) (2.0 * kSr), [&] { return s2.next(); }, nullptr, 256, t);
        float worst = 0.0f;
        for (size_t i = 0; i < o1.l.size(); ++i) worst = std::max (worst, std::abs (o1.l[i] - o2.l[i]));
        CHECK (worst < 1.0e-6f, "Depth 0 leaves the stack as it is (%.2g)", (double) worst);
    }
    {
        // Swing: an off-beat step starts late. Pattern "-x-x..." (off-beats only), 60% swing.
        const auto st = mono (pulseRender ("-x-x-x-x-x-x-x-x", 256, 1, 0.6f));
        const size_t step = 6000, early = (size_t) (0.12 * step);   // inside the delayed part
        double lateRms = 0.0, startRms = 0.0;
        for (int k = 9; k < 27; k += 2)
        {
            startRms += rms (st, (size_t) (k * (int) step + lat) + 200, early);
            lateRms += rms (st, (size_t) (k * (int) step + lat) + step / 2, early);
        }
        CHECK (startRms < 0.3 * lateRms, "Swing: the off-beat step starts late (start %.3f, middle %.3f)", startRms, lateRms);
    }
}

void testHold()
{
    section ("1.2.0 Hold: the harmonies freeze into a pad while the lead goes on");
    auto render = [] (bool hold, double releaseAt)
    {
        auto p = oneVoice (Iv3Up);
        p.follow = Follow::Key;
        p.key = 1;   // C major: E4 over a C4 lead
        auto e = engineFor (p);
        Singer s ([] (double t) { return t < 1.5 ? 60.0 : -1.0; });   // sings 1.5 s, then stops
        return mono (runEngine (*e, (int) (4.0 * kSr), [&] { return s.next(); }, nullptr, 256, {},
                                [&] (SirenEngine& en, int i)
                                {
                                    auto q = en.getParams();
                                    q.hold = hold && i >= (int) (1.0 * kSr) && i < (int) (releaseAt * kSr);
                                    en.setParams (q);
                                }));
    };
    const auto free = render (false, 0.0), held = render (true, 10.0), released = render (true, 3.0);
    const double during = rms (held, (size_t) (2.0 * kSr), (size_t) (0.8 * kSr));
    const double before = rms (held, (size_t) (0.5 * kSr), (size_t) (0.4 * kSr));
    CHECK (rms (free, (size_t) (2.0 * kSr), (size_t) (0.8 * kSr)) < 1.0e-4, "without Hold the stack stops with the vocal");
    CHECK (during > 0.5 * before, "with Hold it sustains after the vocal stops (%.3f vs %.3f while singing)", during, before);
    const double hz = pitchHz (held, (size_t) (2.2 * kSr), (size_t) (0.5 * kSr));
    CHECK (std::abs (centsBetween (hz, 64)) < 30.0, "the held pad is the harmony that was sung (E4: %.1f Hz)", hz);
    CHECK (rms (released, (size_t) (3.3 * kSr), (size_t) (0.5 * kSr)) < 1.0e-4, "released: it fades out (80 ms)");
    float peak = 0.0f;
    bool finite = true;
    for (float v : held) { peak = std::max (peak, std::abs (v)); finite = finite && std::isfinite (v); }
    CHECK (finite && peak < 2.0f, "contained (peak %.2f)", peak);
}

void testThrows()
{
    section ("1.2.0 Throws: the last word echoes in time when the vocal stops");
    auto render = [] (float level, bool autoThrow, double requestAt)
    {
        auto p = oneVoice (Iv3Up);
        p.follow = Follow::Key;
        p.key = 1;
        p.throwLevel = level;
        p.throwAuto = autoThrow;
        p.throwTime = 4;        // 1/4 note: 0.5 s at 120 BPM
        p.throwFeedback = 0.5f;
        p.throwPingPong = false;
        auto e = engineFor (p);
        Singer s ([] (double t) { return t < 1.0 ? 60.0 : -1.0; });
        TransportInfo t; t.isPlaying = true; t.hasPpq = true; t.bpm = 120.0;
        return mono (runEngine (*e, (int) (3.0 * kSr), [&] { return s.next(); }, nullptr, 256, t,
                                [&] (SirenEngine& en, int i) { if (requestAt > 0.0 && i == (int) (requestAt * kSr) / 256 * 256) en.requestThrow(); }));
    };
    const auto off = render (0.0f, true, 0.0), on = render (1.0f, true, 0.0);
    // The vocal stops at 1.0 s (plus the latency): the word's first echo comes 0.5 s later.
    const double gapOff = rms (off, (size_t) (1.45 * kSr), (size_t) (0.25 * kSr));
    // A 1/8 note word (0.75 .. 1.0 s) echoes at 1.25 .. 1.5 s, then 1.75 .. 2.0 s.
    const double echo1 = rms (on, (size_t) (1.29 * kSr), (size_t) (0.18 * kSr));
    const double between = rms (on, (size_t) (1.07 * kSr), (size_t) (0.14 * kSr));
    const double echo2 = rms (on, (size_t) (1.79 * kSr), (size_t) (0.18 * kSr));
    const double gapOff2 = rms (off, (size_t) (1.29 * kSr), (size_t) (0.18 * kSr));
    CHECK (gapOff < 1.0e-4 && gapOff2 < 1.0e-4, "Throw at 0: nothing after the vocal");
    CHECK (echo1 > 0.01 && echo1 > 8.0 * between, "first echo one 1/4 note after the word (%.3f; just before it %.4f)", echo1, between);
    CHECK (echo2 > 0.2 * echo1 && echo2 < echo1, "it repeats, quieter (%.3f, then %.3f)", echo1, echo2);
    const auto manual = render (1.0f, false, 0.6), none = render (1.0f, false, 0.0);
    double diff = 0.0;
    for (size_t i = (size_t) (1.05 * kSr); i < (size_t) (1.3 * kSr); ++i) diff += std::abs (manual[i] - none[i]);
    CHECK (rms (none, (size_t) (1.29 * kSr), (size_t) (0.18 * kSr)) < 1.0e-4, "Auto off: no throw when the vocal stops");
    CHECK (diff > 1.0, "THROW throws the word sung just before it (echo about 0.5 s later)");
}

void testPerVoiceOutputs()
{
    section ("1.2.0 per-voice outputs: a layer on its own output leaves the main mix");
    auto base = []
    {
        auto p = oneVoice (Iv3Up);
        p.voices = 2;
        p.voice[1].interval = Iv5Up;
        p.voice[1].level = 0.7f;
        p.follow = Follow::Key;
        p.key = 1;
        return p;
    };
    const int n = (int) (2.0 * kSr);
    auto run = [&] (EngineParams p, bool routeV1, std::vector<float>* auxOut)
    {
        auto e = engineFor (p);
        Singer s ([] (double) { return 60.0; });
        std::vector<float> l ((size_t) n), r ((size_t) n), al ((size_t) n), ar ((size_t) n);
        for (int i = 0; i < n; ++i) l[(size_t) i] = r[(size_t) i] = s.next();
        for (int i = 0; i < n; i += 256)
        {
            AuxOut aux;
            if (routeV1) { aux.l[0] = al.data() + i; aux.r[0] = ar.data() + i; }
            e->process (l.data() + i, r.data() + i, 256, {}, nullptr, nullptr, routeV1 ? &aux : nullptr);
        }
        if (auxOut != nullptr) { *auxOut = al; for (size_t i = 0; i < al.size(); ++i) (*auxOut)[i] = 0.5f * (al[i] + ar[i]); }
        std::vector<float> m ((size_t) n);
        for (int i = 0; i < n; ++i) m[(size_t) i] = 0.5f * (l[(size_t) i] + r[(size_t) i]);
        return m;
    };
    std::vector<float> aux;
    const auto full = run (base(), false, nullptr), routed = run (base(), true, &aux);
    auto silent = base();
    silent.voice[0].level = 0.0f;
    const auto without = run (silent, false, nullptr);
    float worst = 0.0f;
    for (int i = n / 2; i < n; ++i) worst = std::max (worst, std::abs (routed[(size_t) i] - without[(size_t) i]));
    CHECK (worst < 1.0e-4f, "the main out is the mix without Voice 1 (%.2g)", (double) worst);
    double voice1 = 0.0, onAux = 0.0, err = 0.0;
    for (int i = n / 2; i < n; ++i)
    {
        const double v = (double) full[(size_t) i] - without[(size_t) i];
        voice1 += v * v;
        onAux += (double) aux[(size_t) i] * aux[(size_t) i];
        err += (v - aux[(size_t) i]) * (v - aux[(size_t) i]);
    }
    CHECK (onAux > 0.0 && std::abs (10.0 * std::log10 (onAux / voice1)) < 0.5, "Voice 1 is on its output, at its level (%.2f dB)", 10.0 * std::log10 (onAux / voice1));
    CHECK (err < 0.05 * voice1, "in time with the main out (residual %.1f%%)", 100.0 * err / voice1);
}

void testDeepVibrato()
{
    section ("1.2.0 deep vibrato on the beat: chords read by the centre of each note");
    auto accuracy = [] (double cents, double& tuning)
    {
        static const int prog[4][3] = { { 60, 63, 67 }, { 56, 60, 63 }, { 63, 67, 70 }, { 58, 62, 65 } };
        const int truth[4] = { chordId (0, 1), chordId (8, 0), chordId (3, 0), chordId (10, 0) };
        ChordListener l;
        l.prepare (kSr);
        std::vector<float> buf (512);
        std::array<double, 15> ph {};
        double t = 0.0;
        int frames = 0, right = 0;
        for (int b = 0; b < (int) (16.0 * kSr / 512.0); ++b)
        {
            for (auto& v : buf)
            {
                const int* c = prog[(int) (t / 2.0) % 4];
                const double vib = cents * 0.01 * std::sin (kTwoPiD * 5.0 * t);
                double y = 0.0;
                for (int k = 0; k < 3; ++k)
                    for (int h = 1; h <= 5; ++h)
                    {
                        auto& p = ph[(size_t) (k * 5 + h - 1)];
                        p += midiHz (c[k] + vib) * h / kSr;
                        p -= std::floor (p);
                        y += 0.05 / h * std::sin (kTwoPiD * p);
                    }
                v = (float) y;
                t += 1.0 / kSr;
            }
            if (l.push (buf.data(), 512) && t > 1.0 && std::fmod (t, 2.0) > 0.6)
            {
                ++frames;
                if (l.reading().chord == truth[(int) (t / 2.0) % 4]) ++right;
            }
        }
        tuning = l.reading().tuningCents;
        return (double) right / std::max (1, frames);
    };
    for (double cents : { 30.0, 50.0, 60.0 })
    {
        double tuning = 0.0;
        const double acc = accuracy (cents, tuning);
        CHECK (acc > 0.95, "+-%.0f cents vibrato: chords right %.0f%% of the time (1.1.2: %s)", cents, acc * 100.0,
               cents < 40.0 ? "100%" : cents < 55.0 ? "9%" : "0%");
        CHECK (std::abs (tuning) < 10.0f, "and no false tuning (%+.1f cents; 1.1.2: up to +50)", tuning);
    }
}

// ------------------------------------------------------------------------------------ 1.3.0
/** Share of energy above 1.5 kHz (a brightness measure: higher formants raise it). */
double brightness (const std::vector<float>& x, size_t from, size_t len)
{
    Svf hp;
    hp.prepare (kSr);
    hp.set (1500.0f, 0.7071f);
    double hi = 0.0, all = 0.0;
    for (size_t i = from; i < from + len && i < x.size(); ++i)
    {
        const float h = hp.process (x[i]).high;
        hi += (double) h * h;
        all += (double) x[i] * x[i];
    }
    return all > 0.0 ? hi / all : 0.0;
}

/** Goertzel power of `hz` in x[from, from+len). */
double tonePower (const std::vector<float>& x, double hz, size_t from, size_t len)
{
    const double w = kTwoPiD * hz / kSr, c = 2.0 * std::cos (w);
    double s1 = 0.0, s2 = 0.0;
    for (size_t i = from; i < from + len && i < x.size(); ++i)
    {
        const double w0 = 0.5 - 0.5 * std::cos (kTwoPiD * (double) (i - from) / (double) len);
        const double s0 = w0 * x[i] + c * s1 - s2;
        s2 = s1; s1 = s0;
    }
    return s1 * s1 + s2 * s2 - c * s1 * s2;
}

/** A low (C3) voice with broad formants: many harmonics under a smooth envelope, so a formant
    shift moves the measured brightness steadily (a narrow-formant singer hits or misses peaks). */
struct BroadSinger
{
    double phase = 0.0;
    std::array<Svf, 3> f;
    BroadSinger() { const float fc[3] = { 600.0f, 1300.0f, 2600.0f }; for (int k = 0; k < 3; ++k) { f[(size_t) k].prepare (kSr); f[(size_t) k].set (fc[k], 1.2f); } }
    float next()
    {
        phase += midiHz (48.0) / kSr;
        float pulse = 0.0f;
        if (phase >= 1.0) { phase -= 1.0; pulse = 1.0f; }
        const float g[3] = { 1.0f, 0.7f, 0.4f };
        float y = 0.0f;
        for (int k = 0; k < 3; ++k) y += g[k] * f[(size_t) k].process (pulse).band;
        return 0.5f * y;
    }
};

void testAutoFormant()
{
    section ("1.3.0 Auto Formant: voices above the lead lighter, below darker");
    auto render = [] (int interval, float amount)
    {
        auto p = oneVoice (interval);
        p.follow = Follow::Key; p.key = 1;
        p.autoFormant = amount;
        auto e = engineFor (p);
        BroadSinger s;
        return mono (runEngine (*e, (int) (2.0 * kSr), [&] { return s.next(); }));
    };
    const size_t from = (size_t) (1.0 * kSr), len = (size_t) (0.8 * kSr);
    for (auto [iv, name, up] : { std::tuple<int, const char*, bool> { IvOctUp, "an octave up", true }, { IvOctDown, "an octave down", false } })
    {
        const auto off = render (iv, 0.0f), full = render (iv, 1.0f);
        const double b0 = brightness (off, from, len), b1 = brightness (full, from, len);
        const double h0 = pitchHz (off, from, 8192), h1 = pitchHz (full, from, 8192);
        CHECK (up ? b1 > b0 * 1.05 : b1 < b0 / 1.05, "%s: %s at 100%% (bright share %.3f -> %.3f)", name, up ? "lighter" : "darker", b0, b1);
        CHECK (std::abs (1200.0 * std::log2 (h1 / h0)) < 5.0, "%s: the pitch is unchanged (%.1f vs %.1f Hz)", name, h0, h1);
    }
    VoiceParams vp;
    vp.autoFormant = 1.0f;
    CHECK (std::abs (vp.autoFormantFor (12.0f) - 3.0f) < 1.0e-6f && std::abs (vp.autoFormantFor (-24.0f) + 6.0f) < 1.0e-6f
           && vp.autoFormantFor (40.0f) == 6.0f, "a quarter of the interval, limited to +-6 semitones");
    vp.autoFormant = 0.0f;
    CHECK (vp.autoFormantFor (12.0f) == 0.0f, "0%%: no shift");
}

/** Three voices (a 3rd, a 5th and an octave up) over a C4 lead in C major, Pulse in Arp mode. */
Out arpRender (int order, float gate, double seconds = 4.0, int block = 256)
{
    auto p = oneVoice (Iv3Up);
    p.follow = Follow::Key; p.key = 1;
    p.voices = 3;
    p.voice[1] = p.voice[0]; p.voice[1].interval = IvOctUp;   // Voice 2 is the highest:
    p.voice[2] = p.voice[0]; p.voice[2].interval = Iv5Up;     // Played order differs from Up
    p.pulseOn = true;
    p.pulseMode = 1;
    p.arpOrder = order;
    p.arpGate = gate;
    p.pulseRate = 1;   // 1/16
    p.pulseSmoothMs = 2.0f;
    for (auto& lane : p.pulse.step) lane.fill (1.0f);
    auto e = engineFor (p);
    Singer s ([] (double) { return 60.0; });
    TransportInfo t; t.isPlaying = true; t.hasPpq = true; t.bpm = 120.0;
    return runEngine (*e, (int) (seconds * kSr), [&] { return s.next(); }, nullptr, block, t);
}

/** The note (MIDI, rounded) sung in the middle of each 1/16 step (120 BPM, 6000 samples). */
std::vector<int> arpNotes (const std::vector<float>& x, int lat, int firstStep, int steps)
{
    std::vector<int> n;
    for (int st = firstStep; st < firstStep + steps; ++st)
    {
        const double hz = pitchHz (x, (size_t) (st * 6000 + lat + 1300), 2400);
        n.push_back (hz > 0.0 ? (int) std::lround (69.0 + 12.0 * std::log2 (hz / 440.0)) : -1);
    }
    return n;
}

void testArp()
{
    section ("1.3.0 Arp: one voice per step, in order, on the beat");
    const int lat = engineFor (oneVoice (Iv3Up))->getLatencySamples();
    auto str = [] (const std::vector<int>& v) { std::string s; for (int x : v) s += std::to_string (x) + " "; return s; };
    auto expect = [&] (int order, const std::vector<int>& cycle, const char* name)
    {
        const auto got = arpNotes (mono (arpRender (order, 0.9f)), lat, 8, 12);
        bool ok = true;
        for (size_t i = 0; i < got.size(); ++i) ok &= got[i] == cycle[(size_t) (8 + i) % cycle.size()];
        CHECK (ok, "%s: %s", name, str (got).c_str());
    };
    expect (0, { 64, 67, 72 }, "Up (E4 G4 C5)");
    expect (1, { 72, 67, 64 }, "Down");
    expect (2, { 64, 67, 72, 67 }, "Up-Down (no repeated ends)");
    expect (4, { 64, 72, 67 }, "Played (Voice 1, 2, 3)");
    {
        const auto a = arpNotes (mono (arpRender (3, 0.9f)), lat, 8, 24), b = arpNotes (mono (arpRender (3, 0.9f, 4.0, 128)), lat, 8, 24);
        bool noRepeat = true, valid = true;
        for (size_t i = 0; i < a.size(); ++i)
        {
            valid &= a[i] == 64 || a[i] == 67 || a[i] == 72;
            if (i > 0) noRepeat &= a[i] != a[i - 1];
        }
        CHECK (valid && noRepeat, "Random: chord tones, never the same twice in a row (%s)", str (a).c_str());
        CHECK (a == b, "Random is repeatable (the same at another block size)");
    }
    {
        const auto x = mono (arpRender (0, 0.5f));
        double first = 0.0, second = 0.0;
        for (int st = 8; st < 28; ++st)
        {
            first += rms (x, (size_t) (st * 6000 + lat + 600), 1800);
            second += rms (x, (size_t) (st * 6000 + lat + 3600), 1800);
        }
        CHECK (second < 0.05 * first, "Gate 50%%: each note ends half-way through its step (%.4f vs %.4f)", second, first);
    }
}

void testVocoder()
{
    section ("1.3.0 Vocoder: the chord, shaped by the voice");
    auto render = [] (int carrier, int voices, float level = 1.0f, float formant = 0.0f, std::function<double (double)> note = nullptr)
    {
        auto p = oneVoice (Iv5Up);
        p.follow = Follow::Key; p.key = 1;
        p.voices = voices;
        p.vocLevel = level;
        p.vocCarrier = carrier;
        p.vocFormant = formant;
        p.vocSibilance = 0.0f;
        auto e = engineFor (p);
        Singer s (note ? note : [] (double) { return 60.0; });
        return mono (runEngine (*e, (int) (2.5 * kSr), [&] { return s.next(); }));
    };
    const size_t from = (size_t) (1.0 * kSr), len = (size_t) (1.0 * kSr);
    {
        const auto x = render (0, 0);
        const double hz = pitchHz (x, from, 8192);
        CHECK (std::abs (centsBetween (hz, 60)) < 15.0, "no harmonies: it plays the lead (C4: %.1f Hz)", hz);
        Singer s ([] (double) { return 60.0; });
        std::vector<float> in ((size_t) (2.5 * kSr));
        for (auto& v : in) v = s.next();
        const double ratio = 20.0 * std::log10 (rms (x, from, len) / rms (in, from, len));
        CHECK (std::abs (ratio) < 3.0, "at the voice's level (%+.1f dB)", ratio);
    }
    {
        // A 5th up: the stack sings G4. The Vocoder adds the chord, C4 (the lead) and G4.
        const auto off = render (0, 1, 0.0f), on = render (0, 1);
        const double c4off = tonePower (off, midiHz (60), from, len), c4on = tonePower (on, midiHz (60), from, len);
        const double fs4 = tonePower (on, midiHz (66), from, len), g4 = tonePower (on, midiHz (67), from, len);
        CHECK (c4on > 30.0 * c4off, "with a 5th up it adds the lead's note (C4 +%.1f dB)", 10.0 * std::log10 (c4on / std::max (c4off, 1.0e-12)));
        CHECK (g4 > 30.0 * fs4, "and the harmony's (G4 %.1f dB over F#4)", 10.0 * std::log10 (g4 / fs4));
    }
    for (int c = 1; c < Vocoder::kNumCarriers; ++c)
    {
        const auto x = render (c, 0);
        bool finite = true;
        for (float v : x) finite &= std::isfinite (v);
        const double hz = pitchHz (x, from, 8192);
        CHECK (finite && rms (x, from, len) > 0.01 && std::abs (centsBetween (hz, 60)) < 20.0, "%s carrier plays the note (rms %.3f, %.1f Hz)",
               c == 1 ? "Square" : "Choir", rms (x, from, len), hz);
    }
    {
        const auto down = render (0, 0, 1.0f, -6.0f), up = render (0, 0, 1.0f, 6.0f);
        CHECK (brightness (up, from, len) > 1.2 * brightness (down, from, len), "Formant +6 is brighter than -6 (%.3f vs %.3f)",
               brightness (up, from, len), brightness (down, from, len));
    }
    {
        const auto x = render (0, 0, 1.0f, 0.0f, [] (double t) { return t < 1.0 ? 60.0 : -1.0; });
        CHECK (rms (x, (size_t) (1.6 * kSr), (size_t) (0.5 * kSr)) < 1.0e-4, "silent when the voice stops (%.2g)", rms (x, (size_t) (1.6 * kSr), (size_t) (0.5 * kSr)));
    }
    {
        // Every band count: finite, and roughly the same level.
        double lo = 1e9, hi = 0.0;
        for (int b = 0; b < Vocoder::kNumBandChoices; ++b)
        {
            auto p = oneVoice (Iv5Up);
            p.follow = Follow::Key; p.key = 1; p.voices = 0; p.vocLevel = 1.0f; p.vocBands = b; p.vocSibilance = 0.0f;
            auto e = engineFor (p);
            Singer s ([] (double) { return 60.0; });
            const auto x = mono (runEngine (*e, (int) (2.0 * kSr), [&] { return s.next(); }));
            const double r = rms (x, from, (size_t) (0.8 * kSr));
            lo = std::min (lo, r); hi = std::max (hi, r);
        }
        CHECK (hi < 2.0 * lo, "8 to 32 bands: within 6 dB of each other (%.3f to %.3f)", lo, hi);
    }
}

void testMidiOut()
{
    section ("1.3.0 MIDI out: the notes the harmonies sing, with the audio");
    struct Ev { std::int64_t at; int note, vel; };
    auto run = [] (bool on, bool pulse)
    {
        auto p = oneVoice (Iv3Up);
        p.follow = Follow::Key; p.key = 1;
        p.voices = 2;
        p.voice[1] = p.voice[0]; p.voice[1].interval = Iv5Up;
        p.midiOut = on;
        if (pulse) { p.pulseOn = true; p.pulse = pulsePreset (0); }
        auto e = engineFor (p);
        Singer s ([] (double t) { return t < 1.5 ? 60.0 : -1.0; });
        std::vector<Ev> ev;
        TransportInfo t; t.isPlaying = true; t.hasPpq = true; t.bpm = 120.0;
        const int n = (int) (2.5 * kSr), block = 256;
        std::vector<float> l ((size_t) n), r ((size_t) n);
        for (int i = 0; i < n; ++i) l[(size_t) i] = r[(size_t) i] = s.next();
        for (int i = 0; i < n; i += block)
        {
            const int m = std::min (block, n - i);
            e->process (l.data() + i, r.data() + i, m, t);
            e->takeMidi (m, [&] (int off, int note, int vel) { ev.push_back ({ (std::int64_t) (i + off), note, vel }); });
            t.ppqAtBlockStart += m * t.bpm / 60.0 / kSr;
        }
        return std::make_pair (ev, mono ({ l, r }));
    };
    {
        const auto [ev, audio] = run (false, false);
        CHECK (ev.empty(), "off: no MIDI (%d events)", (int) ev.size());
    }
    {
        const auto [ev, audio] = run (true, false);
        std::set<int> ons;
        int offs = 0;
        std::int64_t firstOn = -1;
        for (const auto& x : ev) { if (x.vel > 0) { ons.insert (x.note); if (firstOn < 0) firstOn = x.at; } else ++offs; }
        CHECK (ons == std::set<int> ({ 64, 67 }), "on: E4 and G4 over a C4 lead (%d notes)", (int) ons.size());
        int heard = -1;   // where the harmonies start in the audio
        for (size_t i = 0; i < audio.size() && heard < 0; ++i) if (std::abs (audio[i]) > 0.01f) heard = (int) i;
        CHECK (firstOn >= 0 && std::abs ((int) firstOn - heard) < (int) (0.03 * kSr), "with the audio (note %lld, audio %d samples)",
               (long long) firstOn, heard);
        int sounding = 0;
        for (const auto& x : ev) sounding += x.vel > 0 ? 1 : -1;
        CHECK (sounding == 0 && offs >= 2, "every note ends when the voice stops (%d left)", sounding);
    }
    {
        const auto [ev, audio] = run (true, true);
        int ons = 0;
        for (const auto& x : ev) ons += x.vel > 0;
        // 1.5 s of singing at 120 BPM is 6 eighth notes: each voice starts a note on each open step.
        CHECK (ons >= 2 * 5 && ons <= 2 * 7, "with Pulse each open step is a note (%d note-ons)", ons);
    }
}

int main()
{
    testTheory();
    testHarmonyBrain();
    testChordListener();
    testChordMap();
    testVoicePitch();
    testLatencyAndDry();
    testBeatMode();
    testSilentSidechain();
    testChordMapRemovesLag();
    testSoundChange();
    testBlockSizeIndependence();
    testRobustness();
    testSampleRates();
    testTonalityGate();
    testDrumsOnlySidechain();
    testNoCrackle();
    testUndertone();
    testPulse();
    testHold();
    testThrows();
    testPerVoiceOutputs();
    testDeepVibrato();
    testAutoFormant();
    testArp();
    testVocoder();
    testMidiOut();
    testLinkBasics();
    testLinkJitterAndWrap();
#if ! defined(_WIN32)
    testLinkAcrossProcesses();
#endif
    testLinkDrivesEngine();

    std::printf ("\n%d checks, %d failures\n", checks, failures);
    return failures == 0 ? 0 : 1;
}
