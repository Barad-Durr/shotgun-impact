#pragma once
// The built-in sounds of PUNCH, KICK, CRACK and BODY. They are made off the audio thread, at 4x oversampling and in
// double precision, then loudness-matched so that every variant of a layer sits at the same level in the mix.
#include <algorithm>
#include <cmath>
#include <vector>
#include "OfflineDsp.h"

namespace sgi
{
struct SynthOut { std::vector<float> l, r; };

namespace synthimpl
{
constexpr int OS = 4;
using off::BQ;
using off::Rng;
constexpr double kPi = off::kPi;

inline double ex(double t, double tau) { return std::exp(-t / std::max(1e-6, tau)); }

// 4x -> 1x, trim the silent end, fade it out, match the loudness (RMS of the first winMs, stereo average)
inline SynthOut finish(const std::vector<double>& l, const std::vector<double>& r, double sr, double winMs, double targetRms, double maxPeak)
{
    SynthOut o;
    o.l = off::decimate(l, OS); o.r = off::decimate(r, OS);
    size_t n = std::min(o.l.size(), o.r.size());
    double pk = 0;
    for (size_t i = 0; i < n; ++i) pk = std::max(pk, (double) std::max(std::fabs(o.l[i]), std::fabs(o.r[i])));
    if (pk < 1e-9) { o.l.clear(); o.r.clear(); return o; }
    size_t last = n - 1;
    while (last > 16 && std::max(std::fabs(o.l[last]), std::fabs(o.r[last])) < pk * 0.0008) --last;
    n = std::min(n, last + 1);
    const size_t fade = std::min<size_t>(n / 3, (size_t) (0.008 * sr));
    for (size_t i = 0; i < n; ++i)
        if (i >= n - fade) { const float g = 0.5f + 0.5f * std::cos((float) kPi * (float) (i - (n - fade)) / (float) fade); o.l[i] *= g; o.r[i] *= g; }
    o.l.resize(n); o.r.resize(n);
    // DC and first-sample click
    double dcl = 0, dcr = 0; for (size_t i = 0; i < n; ++i) { dcl += o.l[i]; dcr += o.r[i]; }
    dcl /= (double) n; dcr /= (double) n;
    for (size_t i = 0; i < n; ++i) { o.l[i] -= (float) dcl; o.r[i] -= (float) dcr; }
    const size_t w = std::min(n, (size_t) (winMs * 0.001 * sr));
    double e = 0; for (size_t i = 0; i < w; ++i) e += 0.5 * ((double) o.l[i] * o.l[i] + (double) o.r[i] * o.r[i]);
    const double rms = std::sqrt(e / (double) std::max<size_t>(1, w));
    double g = rms > 1e-9 ? targetRms / rms : 1.0;
    pk = 0; for (size_t i = 0; i < n; ++i) pk = std::max(pk, (double) std::max(std::fabs(o.l[i]), std::fabs(o.r[i])));
    if (pk * g > maxPeak) g = maxPeak / pk; // a very spiky variant is not allowed to jump out
    for (size_t i = 0; i < n; ++i) { o.l[i] *= (float) g; o.r[i] *= (float) g; }
    return o;
}
} // namespace synthimpl

// ------------------------------------------------------------------------------------------ KICK
// A kick drum: a sine whose pitch falls fast (two stages), a soft saturation for harmonics, a short beater click
// and a mid thud. No sub below 28 Hz (it only costs headroom).
inline SynthOut synthKick(int var, float tune, double sr, int micro = 0, double amt = 0.0)
{
    using namespace synthimpl;
    const double R = sr * OS;
    Rng rng((uint64_t) (var * 911 + 101));
    Rng mr((uint64_t) (micro * 104729 + 977)); // small natural differences between copies of the same sound (micro 0 = none)
    auto Jm = [&](double a) { return micro == 0 ? 1.0 : std::max(0.5, 1.0 + a * amt * mr.gauss()); };

    const bool plain = var == 0;
    auto J = [&](double a) { return plain ? 1.0 : std::max(0.7, 1.0 + a * rng.gauss()); };
    const double f0 = 40.0 * std::pow(2.0, (double) tune) * J(0.08) * Jm(0.012);
    const double ratio = 3.4 * J(0.14) * Jm(0.04), tp = 0.013 * J(0.2) * Jm(0.07), tp2 = 0.0035 * J(0.25) * Jm(0.07);
    const double ta = (0.085 - 0.035 * (double) tune) * J(0.12);
    const double drive = 1.7 * J(0.12), bias = plain ? 0.05 : 0.03 + 0.06 * rng.uni();
    const double clickLvl = 0.26 * J(0.2), thudLvl = 0.22 * J(0.2);
    const double ph0 = plain ? 0.9 : 0.6 + 0.6 * rng.uni();
    const size_t N = (size_t) (R * std::min(0.9, ta * 8.0 + 0.05));
    std::vector<double> y(N);
    BQ click; click.set(2, 3200.0 * J(0.15), 0.8, R);
    Rng nz((uint64_t) (var * 31 + 7 + micro * 57));
    double ph = ph0, ph2 = 0;
    const double dn = std::tanh(drive);
    for (size_t i = 0; i < N; ++i)
    {
        const double t = (double) i / R;
        const double f = f0 * (1.0 + (ratio - 1.0) * (0.52 * ex(t, tp) + 0.31 * ex(t, tp2) + 0.17 * ex(t, 0.0007)));
        ph += 2.0 * kPi * f / R;
        const double a = (1.0 - ex(t, 0.0005)) * (ex(t, ta) + 0.12 * ex(t, ta * 2.4));
        const double s = std::tanh(drive * (std::sin(ph) + bias)) / dn;
        const double cl = click.process(nz.gauss()) * ex(t, 0.0017) * clickLvl * 3.0;
        ph2 += 2.0 * kPi * (150.0 + 120.0 * ex(t, 0.004)) / R;
        const double th = std::sin(ph2) * ex(t, 0.007) * thudLvl;
        y[i] = s * a + cl + th;
    }
    BQ hp, lp; hp.set(1, 28.0, 0.7071, R); lp.set(0, 8000.0, 0.7071, R);
    for (auto& v : y) v = lp.process(hp.process(v));
    return finish(y, y, sr, 90.0, 0.40, 1.0);
}

// ------------------------------------------------------------------------------------------ PUNCH
// The air-pressure thump of the blast: a short falling sine, a noise burst around 500 Hz and a thin sharp edge.
inline SynthOut synthPunch(int var, double sr, int micro = 0, double amt = 0.0)
{
    using namespace synthimpl;
    const double R = sr * OS;
    Rng rng((uint64_t) (var * 733 + 29));
    Rng mr((uint64_t) (micro * 104729 + 977)); // small natural differences between copies of the same sound (micro 0 = none)
    auto Jm = [&](double a) { return micro == 0 ? 1.0 : std::max(0.5, 1.0 + a * amt * mr.gauss()); };

    const bool plain = var == 0;
    auto J = [&](double a) { return plain ? 1.0 : std::max(0.7, 1.0 + a * rng.gauss()); };
    const double fEnd = 62.0 * J(0.12) * Jm(0.015), fStart = 150.0 * J(0.15), tpitch = 0.014 * J(0.2) * Jm(0.07), ta = 0.040 * J(0.2) * Jm(0.05);
    const double drive = 2.2 * J(0.15);
    const double bodyLvl = 1.5 * J(0.2), edgeLvl = 0.55 * J(0.25);
    const size_t N = (size_t) (R * 0.24);
    std::vector<double> yl(N), yr(N);
    BQ body[2], edgeHp[2]; off::SweepLP edgeLp[2]; off::Pink pk[2];
    for (int c = 0; c < 2; ++c) { body[c].set(2, 520.0 * J(0.2), 0.9, R); edgeHp[c].set(1, 1800.0, 0.7071, R); edgeLp[c].init(R, 8500.0, 2600.0, 0.004); }
    Rng nzl((uint64_t) (var * 17 + 3 + micro * 57)), nzr((uint64_t) (var * 17 + 4 + micro * 57));
    double ph = 0.8;
    const double dn = std::tanh(drive);
    for (size_t i = 0; i < N; ++i)
    {
        const double t = (double) i / R;
        ph += 2.0 * kPi * (fEnd + (fStart - fEnd) * ex(t, tpitch)) / R;
        const double thump = 0.7 * std::tanh(drive * std::sin(ph)) / dn * (1.0 - ex(t, 0.0004)) * ex(t, ta);
        for (int c = 0; c < 2; ++c)
        {
            Rng& nz = c == 0 ? nzl : nzr;
            const double bn = body[c].process(pk[c].process(nz.gauss())) * ex(t, 0.010) * bodyLvl * 5.0; // pink: weightier than white
            const double ed = edgeLp[c].process(edgeHp[c].process(nz.gauss()), t) * ex(t, 0.0020) * edgeLvl;
            (c == 0 ? yl : yr)[i] = thump + bn + ed;
        }
    }
    BQ hl, hr; hl.set(1, 50.0, 0.7071, R); hr.set(1, 50.0, 0.7071, R);
    for (size_t i = 0; i < N; ++i) { yl[i] = hl.process(yl[i]); yr[i] = hr.process(yr[i]); }
    return finish(yl, yr, sr, 40.0, 0.40, 1.0);
}

// ------------------------------------------------------------------------------------------ CRACK
// Metal. In a real gun several steel parts strike and ring at once (bolt, carrier, slide, spring ...). Each part is a
// struck free bar: modes at ((2n+1)^2 / 9) times its base pitch, every mode with its own decay and random phase and a
// tiny vibrato, the way modal models of weapon sounds are built (16 to 22 modes per sound). A very short sharp snap
// starts it, a second strike follows (the part bouncing), a falling-corner noise adds air, and a soft saturation
// ties it together.
inline SynthOut synthCrack(int var, float bright, double sr, int micro = 0, double amt = 0.0)
{
    using namespace synthimpl;
    const double R = sr; // modes are plain sines, no oversampling needed
    Rng rng((uint64_t) (var * 577 + 53));
    Rng mr((uint64_t) (micro * 104729 + 977)); // small natural differences between copies of the same sound (micro 0 = none)
    auto Jm = [&](double a) { return micro == 0 ? 1.0 : std::max(0.5, 1.0 + a * amt * mr.gauss()); };

    const bool plain = var == 0;
    auto J = [&](double a) { return plain ? 1.0 : std::max(0.6, 1.0 + a * rng.gauss()); };
    const double b = std::min(1.0, std::max(0.0, (double) bright));
    struct Part { double f0, lvl, tau; };
    const double bright2 = 0.85 + 0.3 * b;
    Part parts[3] = {
        { (plain ? 420.0 : 330.0 + 200.0 * rng.uni()) * bright2, 0.70, 0.034 * J(0.25) },   // heavy part: low, long
        { (plain ? 1350.0 : 1000.0 + 700.0 * rng.uni()) * bright2, 1.00, 0.022 * J(0.3) },  // the main part
        { (plain ? 2900.0 : 2300.0 + 1200.0 * rng.uni()) * bright2, 0.60, 0.012 * J(0.3) } // light part: high, short
    };
    const double d2 = plain ? 0.019 : 0.012 + 0.020 * rng.uni(), g2 = plain ? 0.9 : 0.86 + 0.28 * rng.uni();
    const double lvl2 = plain ? 0.30 : 0.18 + 0.2 * rng.uni();
    const double snapLvl = 1.2 * J(0.2), airLvl = 0.10 + 0.22 * b;
    const size_t N = (size_t) (R * 0.30);
    std::vector<double> yl(N, 0.0), yr(N, 0.0);
    for (int ch = 0; ch < 2; ++ch)
    {
        std::vector<double>& y = ch == 0 ? yl : yr;
        Rng pr((uint64_t) (var * 101 + 7 + micro * 57)); // the same phases in both channels: only the pitch differs a little
        for (int strike = 0; strike < 2; ++strike)
        {
            const double t0 = strike == 0 ? 0.0 : d2, lv = strike == 0 ? 1.0 : lvl2, gf = strike == 0 ? 1.0 : g2, tf = strike == 0 ? 1.0 : 0.6;
            const size_t s0 = (size_t) (t0 * R);
            for (int pi = 0; pi < 3; ++pi)
            {
                const Part& P = parts[pi];
                for (int n = 0; n < 8; ++n)
                {
                    const double ratio = n == 0 ? 1.0 : ((2.0 * n + 1.0) * (2.0 * n + 1.0)) / 9.0;
                    const double fi = P.f0 * ratio * gf * J(0.008) * Jm(0.008) * (ch == 0 ? 1.0 : 1.0035);
                    if (fi > 10500.0) break;
                    const double ai = lv * P.lvl / std::pow((double) (n + 1), 0.8) * (0.7 + 0.6 * pr.uni()) * std::pow(std::max(0.05, 2.0 * b), 0.3 * n);
                    const double ti = P.tau * tf / (1.0 + 0.5 * n) * Jm(0.05);
                    const double ph = 2.0 * kPi * pr.uni();
                    const double vib = 0.002 * pr.uni(), vr = 70.0 + 130.0 * pr.uni(); // slight frequency modulation
                    for (size_t k = 0; s0 + k < N; ++k)
                    {
                        const double t = (double) k / R;
                        if (t > ti * 9.0) break;
                        y[s0 + k] += ai * std::sin(2.0 * kPi * fi * t * (1.0 + 0.0) + vib * fi / vr * std::sin(2.0 * kPi * vr * t) + ph) * (1.0 - ex(t, 0.00012)) * ex(t, ti);
                    }
                }
            }
        }
        Rng nz((uint64_t) (var * 61 + 11 + ch + micro * 57));
        BQ snap, air; snap.set(2, 4200.0 * J(0.1), 0.7, R); air.set(2, 2800.0, 0.6, R);
        off::SweepLP airLp; airLp.init(R, 7500.0, 2200.0, 0.006);
        for (size_t i = 0; i < N; ++i)
        {
            const double t = (double) i / R;
            y[i] += snap.process(nz.gauss()) * ex(t, 0.0004) * snapLvl * 2.2 + airLp.process(air.process(nz.gauss()), t) * ex(t, 0.008) * airLvl * 2.0;
        }
        BQ hp, lp; hp.set(1, 650.0, 0.7071, R); lp.set(0, 7000.0 + 5000.0 * b, 0.7071, R);
        for (auto& v : y) v = lp.process(hp.process(v));
        for (auto& v : y) v = std::atan(1.4 * v) / 1.4; // soft saturation, no hard edges
    }
    return finish(yl, yr, sr, 25.0, 0.19, 1.0);
}

// ------------------------------------------------------------------------------------------ BODY
// The weight of the shot in the middle: a chest "knock" made of a few quickly damped modes (all above 180 Hz, never
// a low sine), two resonant noise bands and a short soft blast, tied together by gentle saturation.
inline SynthOut synthBody(int var, double sr, int micro = 0, double amt = 0.0)
{
    using namespace synthimpl;
    const double R = sr * OS;
    Rng rng((uint64_t) (var * 457 + 91));
    Rng mr((uint64_t) (micro * 104729 + 977)); // small natural differences between copies of the same sound (micro 0 = none)
    auto Jm = [&](double a) { return micro == 0 ? 1.0 : std::max(0.5, 1.0 + a * amt * mr.gauss()); };

    const bool plain = var == 0;
    auto J = [&](double a) { return plain ? 1.0 : std::max(0.7, 1.0 + a * rng.gauss()); };
    const double m1 = 215.0 * J(0.15) * Jm(0.012), m2 = m1 * (plain ? 1.6 : 1.5 + 0.2 * rng.uni()), m3 = m1 * (plain ? 2.6 : 2.4 + 0.5 * rng.uni());
    const double tau1 = 0.045 * J(0.2);
    const size_t N = (size_t) (R * 0.5);
    std::vector<double> yl(N), yr(N);
    BQ b1[2], b2[2]; off::SweepLP bl[2]; off::Pink pk[2];
    for (int c = 0; c < 2; ++c) { b1[c].set(2, 300.0 * J(0.2), 1.1, R); b2[c].set(2, 780.0 * J(0.2), 1.0, R); bl[c].init(R, 3200.0, 700.0, 0.02); }
    const double tauN1 = 0.085 * J(0.2), tauN2 = 0.045 * J(0.2);
    Rng nzl((uint64_t) (var * 13 + 1 + micro * 57)), nzr((uint64_t) (var * 13 + 2 + micro * 57));
    double p1 = 1.0, p2 = 2.0, p3 = 0.5;
    for (size_t i = 0; i < N; ++i)
    {
        const double t = (double) i / R;
        const double drop = 1.0 - 0.08 * (1.0 - ex(t, 0.025));
        p1 += 2.0 * kPi * m1 * drop / R; p2 += 2.0 * kPi * m2 * drop / R; p3 += 2.0 * kPi * m3 * drop / R;
        const double knock = (0.8 * std::sin(p1) * ex(t, tau1) + 0.5 * std::sin(p2) * ex(t, tau1 * 0.66) + 0.35 * std::sin(p3) * ex(t, tau1 * 0.45)) * (1.0 - ex(t, 0.0005));
        for (int c = 0; c < 2; ++c)
        {
            Rng& nz = c == 0 ? nzl : nzr;
            const double x = nz.gauss(), xp = pk[c].process(x);
            const double n1 = b1[c].process(xp) * ex(t, tauN1) * 5.0, n2 = b2[c].process(xp) * ex(t, tauN2) * 3.2, bl_ = bl[c].process(xp, t) * ex(t, 0.012) * 1.0;
            (c == 0 ? yl : yr)[i] = std::tanh(1.3 * (knock + n1 + n2 + bl_)) / 1.3;
        }
    }
    BQ h1[2], h2[2], lp[2];
    for (int c = 0; c < 2; ++c) { h1[c].set(1, 95.0, 0.7071, R); h2[c].set(1, 95.0, 0.7071, R); lp[c].set(0, 6500.0, 0.7071, R); }
    for (size_t i = 0; i < N; ++i)
    {
        yl[i] = lp[0].process(h2[0].process(h1[0].process(yl[i])));
        yr[i] = lp[1].process(h2[1].process(h1[1].process(yr[i])));
    }
    return finish(yl, yr, sr, 90.0, 0.24, 1.0);
}
} // namespace sgi
