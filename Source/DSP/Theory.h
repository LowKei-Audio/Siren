#pragma once
// Music theory tables for Siren: scales, chord types, the harmony intervals,
// the factory arrangements and the key profiles. Pure data plus small helpers.
//
// Pitch-class sets are 12-bit masks (bit 0 = C). A chord id packs root and
// type: id = 1 + root * kNumChordTypes + type (0 = no chord), so 108 chords
// fit in one byte and a map slot stays tiny.

#include <array>
#include <cstdint>
#include <string>

namespace siren
{
using Mask = std::uint16_t;
inline constexpr Mask kAllNotes = 0x0FFF;

inline int pc (int note) noexcept { return ((note % 12) + 12) % 12; }
inline bool hasPc (Mask m, int note) noexcept { return ((static_cast<unsigned> (m) >> static_cast<unsigned> (pc (note))) & 1u) != 0u; }
inline Mask rotate (Mask m, int root) noexcept
{
    const int r = pc (root);
    return (Mask) (((m << r) | (m >> (12 - r))) & kAllNotes);
}
inline int popcount12 (Mask m) noexcept { int c = 0; for (int i = 0; i < 12; ++i) c += (m >> i) & 1; return c; }

inline const char* noteName (int p) noexcept
{
    static const char* names[] = { "C", "C#", "D", "Eb", "E", "F", "F#", "G", "Ab", "A", "Bb", "B" };
    return names[pc (p)];
}

// ----------------------------------------------------------------------------- scales
struct ScaleDef { const char* name; Mask mask; };
inline constexpr ScaleDef kScales[] = {
    { "Major",           0b101010110101 },   // C D E F G A B
    { "Minor",           0b010110101101 },   // C D Eb F G Ab Bb
    { "Harmonic Minor",  0b100110101101 },   // C D Eb F G Ab B
    { "Dorian",          0b011010101101 },   // C D Eb F G A Bb
    { "Mixolydian",      0b011010110101 },   // C D E F G A Bb
    { "Major Pentatonic",0b001010010101 },   // C D E G A
    { "Minor Pentatonic",0b010010101001 },   // C Eb F G Bb
    { "Blues",           0b010011101001 },   // C Eb F F# G Bb
};
inline constexpr int kNumScales = (int) (sizeof (kScales) / sizeof (kScales[0]));
inline Mask scaleMask (int root, int scale) noexcept { return rotate (kScales[(size_t) (scale < 0 ? 0 : scale % kNumScales)].mask, root); }

// ----------------------------------------------------------------------------- chords
struct ChordType
{
    const char* suffix;           // "" for major, "m", "7", ...
    std::array<int, 4> tones;     // semitones above the root (-1 = unused)
    std::array<float, 4> weight;  // template weights (root, 3rd, 5th, 7th)
    float prior;                  // simplicity prior added to the score
};
inline constexpr ChordType kChordTypes[] = {
    { "",     { 0, 4, 7, -1 },  { 1.0f, 0.9f, 0.8f, 0.0f },  0.020f },
    { "m",    { 0, 3, 7, -1 },  { 1.0f, 0.9f, 0.8f, 0.0f },  0.020f },
    { "7",    { 0, 4, 7, 10 },  { 1.0f, 0.85f, 0.7f, 0.75f }, -0.004f },
    { "maj7", { 0, 4, 7, 11 },  { 1.0f, 0.85f, 0.7f, 0.75f }, -0.008f },
    { "m7",   { 0, 3, 7, 10 },  { 1.0f, 0.85f, 0.7f, 0.75f }, -0.004f },
    { "sus2", { 0, 2, 7, -1 },  { 1.0f, 0.8f, 0.8f, 0.0f },  -0.015f },
    { "sus4", { 0, 5, 7, -1 },  { 1.0f, 0.8f, 0.8f, 0.0f },  -0.015f },
    { "dim",  { 0, 3, 6, -1 },  { 1.0f, 0.85f, 0.85f, 0.0f }, -0.030f },
    { "5",    { 0, 7, -1, -1 }, { 1.0f, 0.9f, 0.0f, 0.0f },  -0.010f },
};
inline constexpr int kNumChordTypes = (int) (sizeof (kChordTypes) / sizeof (kChordTypes[0]));
inline constexpr int kNumChords = 12 * kNumChordTypes;   // ids 1..kNumChords

inline int chordId (int root, int type) noexcept { return 1 + pc (root) * kNumChordTypes + type; }
inline int chordRoot (int id) noexcept { return id > 0 ? (id - 1) / kNumChordTypes : -1; }
inline int chordType (int id) noexcept { return id > 0 ? (id - 1) % kNumChordTypes : -1; }

inline Mask chordMask (int id) noexcept
{
    if (id <= 0 || id > kNumChords) return 0;
    const auto& t = kChordTypes[(size_t) chordType (id)];
    Mask m = 0;
    for (int s : t.tones) if (s >= 0) m |= (Mask) (1u << pc (chordRoot (id) + s));
    return m;
}

inline bool chordIsMinor (int id) noexcept
{
    const int t = chordType (id);
    return t == 1 || t == 4 || t == 7;
}

inline std::string chordName (int id)
{
    if (id <= 0 || id > kNumChords) return "-";
    return std::string (noteName (chordRoot (id))) + kChordTypes[(size_t) chordType (id)].suffix;
}

// ----------------------------------------------------------------------------- keys
// A key is packed as root + 12 * minor (0..23); -1 = unknown.
inline int keyRoot (int key) noexcept { return key < 0 ? -1 : key % 12; }
inline bool keyMinor (int key) noexcept { return key >= 12; }
inline Mask keyMask (int key) noexcept { return key < 0 ? kAllNotes : scaleMask (keyRoot (key), keyMinor (key) ? 1 : 0); }
inline std::string keyName (int key)
{
    if (key < 0) return "-";
    return std::string (noteName (keyRoot (key))) + (keyMinor (key) ? " minor" : " major");
}

// Krumhansl-Kessler key profiles (C major / C minor).
inline constexpr std::array<float, 12> kMajorProfile { 6.35f, 2.23f, 3.48f, 2.33f, 4.38f, 4.09f, 2.52f, 5.19f, 2.39f, 3.66f, 2.29f, 2.88f };
inline constexpr std::array<float, 12> kMinorProfile { 6.33f, 2.68f, 3.52f, 5.38f, 2.60f, 3.53f, 2.54f, 4.75f, 3.98f, 2.69f, 3.34f, 3.17f };

// ----------------------------------------------------------------------------- intervals
// A harmony interval is a number of scale steps (a third = 2) and the size it
// has in semitones on average (used to pick the nearest chord tone).
struct IntervalDef { const char* name; int steps; float semis; };
inline constexpr IntervalDef kIntervals[] = {
    { "Oct + 5th Down", -11, -19.0f },
    { "Octave Down",     -7, -12.0f },
    { "6th Down",        -5,  -8.5f },
    { "5th Down",        -4,  -7.0f },
    { "4th Down",        -3,  -5.0f },
    { "3rd Down",        -2,  -3.5f },
    { "3rd Up",           2,   3.5f },
    { "4th Up",           3,   5.0f },
    { "5th Up",           4,   7.0f },
    { "6th Up",           5,   8.5f },
    { "Octave Up",        7,  12.0f },
    { "10th Up",          9,  15.5f },
    { "Oct + 5th Up",    11,  19.0f },
};
inline constexpr int kNumIntervals = (int) (sizeof (kIntervals) / sizeof (kIntervals[0]));
enum IntervalIndex : int { IvOct5Down = 0, IvOctDown, Iv6Down, Iv5Down, Iv4Down, Iv3Down, Iv3Up, Iv4Up, Iv5Up, Iv6Up, IvOctUp, Iv10Up, IvOct5Up };

// ----------------------------------------------------------------------------- arrangements
// Arrangement 0 = Custom (each voice's own Interval). Voices sing in this
// order, so "Voices = 2" keeps the first two of an arrangement.
struct ArrangementDef { const char* name; std::array<int, 4> intervals; };
inline constexpr ArrangementDef kArrangements[] = {
    { "Custom",        { Iv3Up, Iv5Up, Iv3Down, IvOctDown } },
    { "Thirds Up",     { Iv3Up, Iv5Up, IvOctUp, Iv3Down } },
    { "Thirds Down",   { Iv3Down, Iv5Down, IvOctDown, Iv3Up } },
    { "Triad Stack",   { Iv3Up, Iv5Up, Iv3Down, IvOctDown } },
    { "Power Fifths",  { Iv5Up, IvOctDown, IvOctUp, Iv4Down } },
    { "Octaves",       { IvOctUp, IvOctDown, Iv5Up, IvOct5Up } },
    { "Gospel Spread", { Iv3Up, Iv6Up, Iv4Down, IvOctDown } },
    { "Open Choir",    { Iv5Down, Iv3Up, Iv10Up, IvOctDown } },
    { "Dark Low",      { IvOctDown, Iv5Down, Iv3Down, IvOct5Down } },
    { "Sky High",      { IvOctUp, Iv10Up, Iv5Up, IvOct5Up } },
};
inline constexpr int kNumArrangements = (int) (sizeof (kArrangements) / sizeof (kArrangements[0]));

// ----------------------------------------------------------------------------- follow modes
enum class Follow : int { Beat = 0, Key, MidiChord, MidiNotes, Fixed };
inline constexpr int kNumFollow = 5;
inline constexpr const char* kFollowNames[] = { "Beat", "Key", "MIDI Chord", "MIDI Notes", "Fixed" };

// Siren voice pitch (semitones above the lead).
struct SirenPitchDef { const char* name; float semis; };
inline constexpr SirenPitchDef kSirenPitches[] = {
    { "Octave Up", 12.0f }, { "Fifth Up", 7.0f }, { "Oct + 5th", 19.0f }, { "Two Octaves", 24.0f }, { "Octave Down", -12.0f },
};
inline constexpr int kNumSirenPitches = (int) (sizeof (kSirenPitches) / sizeof (kSirenPitches[0]));

// Where the chord Siren is using came from (for the UI).
enum class ChordSource : int { None = 0, Beat, Map, Midi, Key };
} // namespace siren
