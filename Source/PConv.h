#pragma once
// Two-level partitioned convolution (stereo impulse response, mono input) for the TAIL.
//   level A: blocks of 256 samples for the first 4096 taps (overlap-save)
//   level B: blocks of 2048 samples for the rest (overlap-add), spread over the block so there are no CPU spikes
// Everything is delayed by exactly kBlkA samples; the impulse response builder compensates for that.
#include <algorithm>
#include <memory>
#include <vector>
#include "Fft.h"

namespace sgi
{
constexpr int kBlkA = 256, kBlkB = 2048, kPartsA = 16;
constexpr int kT0 = kBlkA * kPartsA; // first tap of level B (4096)
constexpr int kBinsA = kBlkA + 1, kBinsB = kBlkB + 1;

struct PIR // a prepared impulse response; made on a helper thread, never in the audio thread
{
    int len = 0, partsA = 0, partsB = 0;
    std::vector<Cpx> HA[2], HB[2];
};

inline std::shared_ptr<PIR> makePIR(const std::vector<float>& l, const std::vector<float>& r)
{
    auto p = std::make_shared<PIR>();
    const int len = (int) std::min(l.size(), r.size());
    p->len = len;
    p->partsA = std::max(1, std::min(kPartsA, (len + kBlkA - 1) / kBlkA));
    p->partsB = len > kT0 ? (len - kT0 + kBlkB - 1) / kBlkB : 0;
    Fft fa, fb; fa.init(2 * kBlkA); fb.init(2 * kBlkB);
    std::vector<Cpx> w((size_t) 2 * kBlkB);
    for (int ch = 0; ch < 2; ++ch)
    {
        const std::vector<float>& h = ch == 0 ? l : r;
        p->HA[ch].assign((size_t) p->partsA * kBinsA, Cpx());
        for (int k = 0; k < p->partsA; ++k)
        {
            std::fill(w.begin(), w.begin() + 2 * kBlkA, Cpx());
            for (int i = 0; i < kBlkA; ++i) { const int t = k * kBlkA + i; if (t < len) w[(size_t) i].re = h[(size_t) t]; }
            fa.transform(w.data(), false);
            std::copy(w.begin(), w.begin() + kBinsA, p->HA[ch].begin() + (size_t) k * kBinsA);
        }
        p->HB[ch].assign((size_t) p->partsB * kBinsB, Cpx());
        for (int k = 0; k < p->partsB; ++k)
        {
            std::fill(w.begin(), w.end(), Cpx());
            for (int i = 0; i < kBlkB; ++i) { const int t = kT0 + k * kBlkB + i; if (t < len) w[(size_t) i].re = h[(size_t) t]; }
            fb.transform(w.data(), false);
            std::copy(w.begin(), w.begin() + kBinsB, p->HB[ch].begin() + (size_t) k * kBinsB);
        }
    }
    return p;
}

class PConv
{
public:
    void prepare(int maxPartsB)
    {
        M = std::max(1, maxPartsB);
        fa.init(2 * kBlkA); fb.init(2 * kBlkB);
        fdlA.assign((size_t) kPartsA * kBinsA, Cpx());
        fdlB.assign((size_t) M * kBinsB, Cpx());
        racc[0].assign(kBinsB, Cpx()); racc[1].assign(kBinsB, Cpx());
        xa.assign(2 * kBlkA, 0.0f); xb.assign(kBlkB, 0.0f);
        work.assign((size_t) 2 * kBlkB, Cpx());
        yl.assign(kBinsB, Cpx()); yr.assign(kBinsB, Cpx());
        ring[0].assign(kRing, 0.0f); ring[1].assign(kRing, 0.0f);
        ir.reset();
    }

    void start(std::shared_ptr<const PIR> p)
    {
        ir = std::move(p);
        headA = headB = 0; seenA = seenB = 0; cA = cB = 0; n = 0;
        std::fill(xa.begin(), xa.end(), 0.0f); std::fill(xb.begin(), xb.end(), 0.0f);
        std::fill(ring[0].begin(), ring[0].end(), 0.0f); std::fill(ring[1].begin(), ring[1].end(), 0.0f);
        // the history of earlier blocks is never read (seenA / seenB), so the big arrays need no clearing
    }

    bool hasIR() const { return ir != nullptr; }
    int irLength() const { return ir ? ir->len : 0; }
    bool fits(const PIR& p) const { return p.partsB <= M; }

    void process(float in, float& outL, float& outR)
    {
        const int idx = (int) (n & (kRing - 1));
        outL = ring[0][(size_t) idx]; outR = ring[1][(size_t) idx];
        ring[0][(size_t) idx] = 0.0f; ring[1][(size_t) idx] = 0.0f;
        if (!ir) { ++n; return; }

        xa[(size_t) (kBlkA + cA)] = in;
        xb[(size_t) cB] = in;

        // level B: the products with older blocks, a few partitions per sample
        const int pB = ir->partsB;
        if (pB > 0)
        {
            if (cB == 0) { std::fill(racc[0].begin(), racc[0].end(), Cpx()); std::fill(racc[1].begin(), racc[1].end(), Cpx()); }
            const int k0 = 1 + (cB * (pB - 1)) / kBlkB, k1 = 1 + ((cB + 1) * (pB - 1)) / kBlkB;
            for (int k = k0; k < k1; ++k)
                if (k <= seenB) accumulate(k);
        }

        ++cA; ++cB;
        if (cA == kBlkA) { blockA(); cA = 0; }
        if (cB == kBlkB) { blockB(); cB = 0; }
        ++n;
    }

private:
    static constexpr int kRing = 16384;

    void accumulate(int k) // racc += X[m-k] * HB[k]
    {
        int slot = headB - (k - 1);
        while (slot < 0) slot += M;
        const Cpx* X = &fdlB[(size_t) slot * kBinsB];
        const Cpx* H0 = &ir->HB[0][(size_t) k * kBinsB];
        const Cpx* H1 = &ir->HB[1][(size_t) k * kBinsB];
        Cpx* a0 = racc[0].data(); Cpx* a1 = racc[1].data();
        for (int b = 0; b < kBinsB; ++b)
        {
            const float xr = X[b].re, xi = X[b].im;
            a0[b].re += xr * H0[b].re - xi * H0[b].im; a0[b].im += xr * H0[b].im + xi * H0[b].re;
            a1[b].re += xr * H1[b].re - xi * H1[b].im; a1[b].im += xr * H1[b].im + xi * H1[b].re;
        }
    }

    // two real signals from their half spectra with one inverse transform
    void inverseStereo(Fft& f, int N, const Cpx* YL, const Cpx* YR)
    {
        const int half = N / 2;
        for (int k = 0; k <= half; ++k)
        {
            work[(size_t) k].re = YL[k].re - YR[k].im;
            work[(size_t) k].im = YL[k].im + YR[k].re;
            if (k > 0 && k < half)
            {
                work[(size_t) (N - k)].re = YL[k].re + YR[k].im;
                work[(size_t) (N - k)].im = -YL[k].im + YR[k].re;
            }
        }
        f.transform(work.data(), true);
    }

    void blockA()
    {
        for (int i = 0; i < 2 * kBlkA; ++i) { work[(size_t) i].re = xa[(size_t) i]; work[(size_t) i].im = 0.0f; }
        fa.transform(work.data(), false);
        headA = (headA + 1) % kPartsA;
        std::copy(work.begin(), work.begin() + kBinsA, fdlA.begin() + (size_t) headA * kBinsA);
        if (seenA < kPartsA) ++seenA;
        const int pa = std::min(ir->partsA, seenA);
        std::fill(yl.begin(), yl.begin() + kBinsA, Cpx()); std::fill(yr.begin(), yr.begin() + kBinsA, Cpx());
        for (int k = 0; k < pa; ++k)
        {
            const Cpx* X = &fdlA[(size_t) ((headA - k + kPartsA) % kPartsA) * kBinsA];
            const Cpx* H0 = &ir->HA[0][(size_t) k * kBinsA];
            const Cpx* H1 = &ir->HA[1][(size_t) k * kBinsA];
            for (int b = 0; b < kBinsA; ++b)
            {
                const float xr = X[b].re, xi = X[b].im;
                yl[(size_t) b].re += xr * H0[b].re - xi * H0[b].im; yl[(size_t) b].im += xr * H0[b].im + xi * H0[b].re;
                yr[(size_t) b].re += xr * H1[b].re - xi * H1[b].im; yr[(size_t) b].im += xr * H1[b].im + xi * H1[b].re;
            }
        }
        inverseStereo(fa, 2 * kBlkA, yl.data(), yr.data());
        // the valid half is the second one; it plays one block later
        const long start = n + 1; // first sample of the next block
        for (int i = 0; i < kBlkA; ++i)
        {
            const int ri = (int) ((start + i) & (kRing - 1));
            ring[0][(size_t) ri] += work[(size_t) (kBlkA + i)].re;
            ring[1][(size_t) ri] += work[(size_t) (kBlkA + i)].im;
        }
        std::copy(xa.begin() + kBlkA, xa.end(), xa.begin());
    }

    void blockB()
    {
        for (int i = 0; i < kBlkB; ++i) { work[(size_t) i].re = xb[(size_t) i]; work[(size_t) i].im = 0.0f; }
        for (int i = kBlkB; i < 2 * kBlkB; ++i) work[(size_t) i] = Cpx();
        fb.transform(work.data(), false);
        if (ir->partsB > 0)
        {
            const Cpx* H0 = &ir->HB[0][0];
            const Cpx* H1 = &ir->HB[1][0];
            for (int b = 0; b < kBinsB; ++b)
            {
                const float xr = work[(size_t) b].re, xi = work[(size_t) b].im;
                yl[(size_t) b].re = racc[0][(size_t) b].re + xr * H0[b].re - xi * H0[b].im;
                yl[(size_t) b].im = racc[0][(size_t) b].im + xr * H0[b].im + xi * H0[b].re;
                yr[(size_t) b].re = racc[1][(size_t) b].re + xr * H1[b].re - xi * H1[b].im;
                yr[(size_t) b].im = racc[1][(size_t) b].im + xr * H1[b].im + xi * H1[b].re;
            }
        }
        // push this block's spectrum into the history first (work still holds it)
        headB = (headB + 1) % M;
        std::copy(work.begin(), work.begin() + kBinsB, fdlB.begin() + (size_t) headB * kBinsB);
        ++seenB;
        if (ir->partsB > 0)
        {
            inverseStereo(fb, 2 * kBlkB, yl.data(), yr.data());
            const long blockStart = n + 1 - kBlkB;
            const long at = blockStart + kT0 + kBlkA;
            for (int i = 0; i < 2 * kBlkB; ++i)
            {
                const int ri = (int) ((at + i) & (kRing - 1));
                ring[0][(size_t) ri] += work[(size_t) i].re;
                ring[1][(size_t) ri] += work[(size_t) i].im;
            }
        }
    }

    Fft fa, fb;
    std::shared_ptr<const PIR> ir;
    std::vector<Cpx> fdlA, fdlB, racc[2], work, yl, yr;
    std::vector<float> xa, xb, ring[2];
    int M = 1, headA = 0, headB = 0, seenA = 0, seenB = 0, cA = 0, cB = 0;
    long n = 0;
};
} // namespace sgi
