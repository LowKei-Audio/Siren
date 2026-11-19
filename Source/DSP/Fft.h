#pragma once
// Small in-place radix-2 complex FFT (iterative, precomputed twiddles and
// bit-reversal table). Used once every ~43 ms by the chord listener, so
// clarity beats speed here. Allocation happens in prepare() only.

#include "Common.h"

#include <complex>
#include <vector>

namespace siren
{
class Fft
{
public:
    void prepare (int size)
    {
        n = size;
        bits = 0;
        while ((1 << bits) < n) ++bits;
        rev.assign ((size_t) n, 0);
        for (int i = 0; i < n; ++i)
        {
            int r = 0;
            for (int b = 0; b < bits; ++b) if (i & (1 << b)) r |= 1 << (bits - 1 - b);
            rev[(size_t) i] = r;
        }
        tw.resize ((size_t) n / 2);
        for (int k = 0; k < n / 2; ++k)
            tw[(size_t) k] = std::polar (1.0f, -kTwoPi * (float) k / (float) n);
    }

    int size() const noexcept { return n; }

    /** Forward transform in place (`data` has size() elements). */
    void forward (std::complex<float>* data) const noexcept
    {
        for (int i = 0; i < n; ++i)
            if (i < rev[(size_t) i]) std::swap (data[i], data[rev[(size_t) i]]);
        for (int len = 2; len <= n; len <<= 1)
        {
            const int half = len >> 1, step = n / len;
            for (int i = 0; i < n; i += len)
                for (int j = 0; j < half; ++j)
                {
                    const auto t = tw[(size_t) (j * step)] * data[i + j + half];
                    data[i + j + half] = data[i + j] - t;
                    data[i + j] += t;
                }
        }
    }

private:
    int n = 0, bits = 0;
    std::vector<int> rev;
    std::vector<std::complex<float>> tw;
};
} // namespace siren
