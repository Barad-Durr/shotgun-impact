#pragma once
// Small radix-2 FFT (float) used by the tail convolution. Not part of the audio-thread hot path except for the block transforms.
#include <cmath>
#include <vector>

namespace sgi
{
struct Cpx { float re = 0.0f, im = 0.0f; };

class Fft
{
public:
    void init(int size)
    {
        n = size;
        int lg = 0;
        while ((1 << lg) < n) ++lg;
        rev.assign((size_t) n, 0);
        for (int i = 1; i < n; ++i) rev[(size_t) i] = (rev[(size_t) (i >> 1)] >> 1) | ((i & 1) << (lg - 1));
        tw.resize((size_t) n / 2);
        for (int k = 0; k < n / 2; ++k)
        {
            const double a = -6.283185307179586 * (double) k / (double) n;
            tw[(size_t) k].re = (float) std::cos(a);
            tw[(size_t) k].im = (float) std::sin(a);
        }
    }

    void transform(Cpx* a, bool inverse) const
    {
        for (int i = 0; i < n; ++i)
        {
            const int j = rev[(size_t) i];
            if (i < j) { const Cpx t = a[i]; a[i] = a[j]; a[j] = t; }
        }
        for (int len = 2; len <= n; len <<= 1)
        {
            const int half = len >> 1, step = n / len;
            for (int i = 0; i < n; i += len)
                for (int j = 0; j < half; ++j)
                {
                    const Cpx w = tw[(size_t) (j * step)];
                    const float wr = w.re, wi = inverse ? -w.im : w.im;
                    const Cpx u = a[i + j], v0 = a[i + j + half];
                    const float vr = v0.re * wr - v0.im * wi, vi = v0.re * wi + v0.im * wr;
                    a[i + j].re = u.re + vr; a[i + j].im = u.im + vi;
                    a[i + j + half].re = u.re - vr; a[i + j + half].im = u.im - vi;
                }
        }
        if (inverse)
        {
            const float s = 1.0f / (float) n;
            for (int i = 0; i < n; ++i) { a[i].re *= s; a[i].im *= s; }
        }
    }

    int size() const { return n; }

private:
    int n = 0;
    std::vector<int> rev;
    std::vector<Cpx> tw;
};
} // namespace sgi
