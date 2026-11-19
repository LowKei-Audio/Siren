#pragma once
// ChordListener: hears the chords (and the key) of the beat on the sidechain.
//
//   sidechain mono -> low-pass + decimate (~12 kHz) -> ring
//   every hop (512 decimated samples, ~43 ms): 4096-point Hann FFT (~341 ms)
//     -> spectral peaks (parabolic interpolation, local-floor threshold)
//     -> treble chroma (55 Hz .. 2 kHz) and bass chroma (40 .. 260 Hz)
//     -> tuning estimate (circular mean of the peaks' offsets from the grid)
//     -> 108 chord templates (9 types x 12 roots): cosine score + simplicity
//        prior + bass-root bonus
//     -> hysteresis (Ear: a new chord must win 2, 3 or 6 frames in a row)
//     -> key: Krumhansl-Kessler profiles against a ~10 s chroma
//
// Peak picking ignores drums and noise (they are not narrow peaks), which is
// what makes this usable on a full beat, not only on a clean keys part.
//
// Plain C++, allocation-free after prepare(). The analysis runs inline on the
// audio thread: one 4096-point FFT every ~43 ms (a few microseconds).

#include "Common.h"
#include "Fft.h"
#include "Theory.h"

#include <array>
#include <complex>
#include <vector>

namespace siren
{
/** Correlation of a 12-bin chroma with the 24 key profiles. Returns the best key
    (root + 12 * minor) or -1 when the chroma is empty; `score` gets its correlation. */
int estimateKey (const std::array<float, 12>& chroma, float& score) noexcept;

struct ChordReading
{
    int chord = 0;               // chord id (Theory.h), 0 = none
    float confidence = 0.0f;     // template score of the current chord, 0..1
    int key = -1;                // root + 12 * minor, -1 = unknown
    float keyConfidence = 0.0f;
    float tuningCents = 0.0f;    // the beat's offset from A440
    bool signal = false;         // the sidechain carries sound right now
};

class ChordListener
{
public:
    static constexpr int kFftSize = 4096;
    static constexpr int kHop = 512;

    void prepare (double sampleRate);
    void reset() noexcept;

    /** Ear: 0 = Fast, 1 = Normal, 2 = Steady (frames a new chord must win in a row). */
    void setEar (int ear) noexcept { framesNeeded = ear <= 0 ? 2 : ear == 1 ? 3 : 6; }

    /** Pushes full-rate mono samples. Returns true when at least one frame was analysed. */
    bool push (const float* x, int n) noexcept;

    const ChordReading& reading() const noexcept { return result; }
    const std::array<float, 12>& getChroma() const noexcept { return chromaS; }

    /** Full-rate samples between the middle of the analysed audio and the moment a
        chord change is reported (window centre + hysteresis). Used to place chords
        on the song timeline at the position they describe. */
    int lagSamples() const noexcept { return (kFftSize / 2 + kHop * framesNeeded) * decim; }

    /** Number of frames analysed since reset (tests). */
    std::uint32_t framesAnalysed() const noexcept { return frames; }

    /** Scores one chord against a chroma (cosine with the weighted template + prior). */
    static float scoreChord (int id, const std::array<float, 12>& chroma, const std::array<float, 12>& bass) noexcept;

private:
    void analyse() noexcept;

    double fs = 48000.0, fsd = 12000.0;
    int decim = 4, phase = 0, hopCount = 0, framesNeeded = 3;
    Svf aa1, aa2;
    std::vector<float> ring, window, mag;
    std::vector<std::complex<float>> buf;
    std::int64_t nDec = 0;
    Fft fft;

    std::array<float, 12> chromaS {}, longChroma {}, bassS {};
    float tuneRe = 1.0f, tuneIm = 0.0f;
    int pending = 0, pendingCount = 0, silentFrames = 0, keyPending = -1, keyPendingCount = 0;
    std::uint32_t frames = 0;
    ChordReading result;
};
} // namespace siren
