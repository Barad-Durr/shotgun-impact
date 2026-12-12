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
    const bool sliding = winMs < 0; // a negative window: the loudest stretch of that length counts (sounds made of several clicks)
    const size_t w = std::min(n, (size_t) (std::fabs(winMs) * 0.001 * sr));
    double e = 0;
    if (!sliding) for (size_t i = 0; i < w; ++i) e += 0.5 * ((double) o.l[i] * o.l[i] + (double) o.r[i] * o.r[i]);
    else
    {
        std::vector<double> pw(n + 1, 0.0);
        for (size_t i = 0; i < n; ++i) pw[i + 1] = pw[i] + 0.5 * ((double) o.l[i] * o.l[i] + (double) o.r[i] * o.r[i]);
        for (size_t i = 0; i + w <= n; i += 8) e = std::max(e, pw[i + w] - pw[i]);
        if (w == 0 || e == 0) for (size_t i = 0; i < n; ++i) e = pw[n];
    }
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
    const double clickLvl = 0.36 * J(0.2), thudLvl = 0.22 * J(0.2);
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
        const double a = (1.0 - ex(t, 0.0005)) * (ex(t, ta) + 0.06 * ex(t, ta * 1.8));
        // the 2nd harmonic is what small speakers and headphones play: the kick stays audible when the sub is not
        const double s = std::tanh(drive * (std::sin(ph) + 0.85 * std::sin(2.0 * ph + 0.6) * ex(t, ta * 0.9) + bias)) / dn;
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

// ------------------------------------------------------------------------------------------ MECHANISM
// The moving parts of a weapon: hammer, bolt, slide, pump, spoon, safety, magazine, brass on the floor.
// Every click is built the way a real impact is (hard contact = short and bright, soft contact = long and dull):
//   1. a very short contact pulse            - the sharp "tick" itself
//   2. a burst of band-limited noise         - the crunch of metal on metal
//   3. a damped low knock with a pitch drop  - the fat "thock" of the part
//   4. a few free-bar modes, quickly damped  - the small ring of the steel (only a seasoning, never the main thing)
//   5. rubbing noise for sliding parts
// A mode is a short script of such clicks in the order and spacing they happen in the real weapon.
// (Ideas: Avanzini and Rocchesso on contact time and brightness; the Modern Warfare team on separate hammer, trigger reset,
// bolt carrier and slide lock-back sounds; layering practice of Russom, Ortega and others: bolt 10-25 ms after the shot,
// brass on the floor 40-120 ms.)
namespace mechimpl
{
using namespace synthimpl;
struct Ev
{
    double t = 0, lvl = 1.0, hard = 0.8;            // when (s), how loud, how hard the contact is (0..1)
    double fBody = 300, tauBody = 0.008, bodyLvl = 0.7; // the knock
    double nHz = 3500, nTau = 0.002, nLvl = 1.0;    // the crunch
    double fRes = 1500, tauRes = 0.02, resLvl = 0.4; // the ring
    double rubMs = 0, rubHz = 2000, rubLvl = 0.0;   // sliding noise that ENDS at t (it starts rubMs earlier)
};

inline Ev click(double t, double lvl, double hard, double fBody, double tauBody, double nHz, double nTau, double fRes, double tauRes, double resLvl)
{
    Ev e; e.t = t; e.lvl = lvl; e.hard = hard; e.fBody = fBody; e.tauBody = tauBody; e.nHz = nHz; e.nTau = nTau; e.fRes = fRes; e.tauRes = tauRes; e.resLvl = resLvl;
    return e;
}
inline Ev rubbed(Ev e, double ms, double hz, double lvl) { e.rubMs = ms; e.rubHz = hz; e.rubLvl = lvl; return e; }
inline Ev ping(double t, double lvl, double f, double tau) // a small hard part ringing: brass on the floor, a spoon
{
    Ev e = click(t, lvl, 0.9, f * 0.45, 0.003, f * 1.5, 0.0012, f, tau * 0.6, 1.6); e.bodyLvl = 0.35; return e;
}

constexpr int kNum = 7;
inline const char* modeName(int m)
{
    static const char* n[kNum] = { "PISTOL", "RIFLE", "BOLT ACTION", "SHOTGUN", "GRENADE", "SAFETY SWITCH", "MAGAZINE" };
    return n[m < 0 ? 0 : m >= kNum ? kNum - 1 : m];
}

// A part of a weapon: its own click(s), where it sits in the full cycle, how loud it is by nature, and whether the
// full cycle contains it at all (trigger reset, shell loading ... happen at other times).
struct Part { const char* name; double at; double db; bool inFull; std::vector<Ev> evs; };

// Brass on the floor. The size of the cartridge decides the pitch and the ring, a shotgun hull is hollow plastic.
struct Cal { double f, tau, lvl; bool plastic; };
inline Cal caliberOf(int mode)
{
    switch (mode)
    {
        case 0: return { 5800.0, 0.028, 0.60, false };  // 9 mm: small, bright, short
        case 1: return { 4600.0, 0.040, 0.55, false };  // 5.56: longer neck, lower
        case 2: return { 3500.0, 0.058, 0.60, false };  // .308: big brass, deep ring
        default: return { 2500.0, 0.030, 0.60, true };  // 12 gauge: plastic hull with a brass head
    }
}
inline std::vector<Ev> brass(const Cal& c, double t0)
{
    std::vector<Ev> v;
    double t = t0, gap = 0.040, lv = c.lvl, f = c.f;
    for (int k = 0; k < 5; ++k)
    {
        if (c.plastic) { Ev e = click(t, lv, 0.45, 650.0 * (1.0 + 0.05 * k), 0.011, 2400, 0.003, f * (1.0 + 0.03 * k), c.tau * 0.5, 0.45); e.bodyLvl = 1.1; v.push_back(e); }
        else v.push_back(ping(t, lv, f * (1.0 + 0.025 * std::sin(1.7 * k + 1.0)), c.tau));
        t += gap; gap *= 0.62; lv *= 0.56;
    }
    return v;
}

inline std::vector<Part> parts(int mode)
{
    std::vector<Part> p;
    switch (mode)
    {
        default:
        case 0: // pistol (9 mm)
            p.push_back({ "STRIKER", 0.0000, 0.0, true, { click(0, 1.00, 0.95, 520, 0.006, 4600, 0.0016, 2300, 0.014, 0.35) } });
            p.push_back({ "SLIDE BACK", 0.0095, 0.0, true, { rubbed(click(0, 0.85, 0.85, 270, 0.009, 3200, 0.0025, 1250, 0.022, 0.50), 16, 2200, 0.22) } });
            p.push_back({ "SLIDE FORWARD", 0.0620, 0.0, true, { rubbed(click(0, 0.95, 0.90, 340, 0.008, 3600, 0.0022, 1650, 0.018, 0.50), 26, 1800, 0.28),
                                                                click(0.0095, 0.35, 1.00, 600, 0.004, 5200, 0.0010, 2700, 0.010, 0.40) } });
            p.push_back({ "TRIGGER RESET", 0.0, -9.0, false, { click(0, 0.60, 0.70, 900, 0.003, 5200, 0.0012, 3000, 0.008, 0.30), click(0.0060, 0.30, 0.80, 1100, 0.003, 5600, 0.0010, 3200, 0.006, 0.30) } });
            p.push_back({ "BRASS 9 MM", 0.1050, -5.0, true, brass(caliberOf(0), 0.0) });
            break;
        case 1: // rifle (5.56 / 7.62 style)
            p.push_back({ "HAMMER", 0.0000, 0.0, true, { click(0, 1.00, 0.95, 420, 0.007, 4000, 0.0018, 1900, 0.016, 0.40) } });
            p.push_back({ "CARRIER BACK", 0.0140, 0.0, true, { click(0, 1.00, 0.75, 185, 0.014, 2500, 0.0032, 900, 0.030, 0.55),
                                                              click(0.0180, 0.30, 0.60, 420, 0.006, 3000, 0.0020, 1300, 0.020, 0.30) } });
            p.push_back({ "BOLT FORWARD", 0.0520, 0.0, true, { click(0, 0.90, 0.85, 245, 0.010, 3000, 0.0026, 1400, 0.022, 0.50),
                                                              click(0.0065, 0.50, 1.00, 700, 0.003, 6000, 0.0010, 3600, 0.010, 0.40) } });
            p.push_back({ "TRIGGER RESET", 0.0, -9.0, false, { click(0, 0.65, 0.75, 800, 0.004, 4800, 0.0014, 2600, 0.010, 0.30), click(0.0070, 0.35, 0.85, 1000, 0.003, 5400, 0.0010, 3000, 0.006, 0.30) } });
            p.push_back({ "BRASS 5.56", 0.0920, -5.0, true, brass(caliberOf(1), 0.0) });
            break;
        case 2: // bolt action (.308)
            p.push_back({ "FIRING PIN", 0.0000, 0.0, true, { click(0, 1.00, 0.95, 380, 0.007, 4200, 0.0018, 2000, 0.016, 0.35) } });
            p.push_back({ "BOLT UP", 0.1500, 0.0, true, { rubbed(click(0, 0.80, 0.80, 300, 0.008, 3000, 0.0022, 1500, 0.025, 0.45), 20, 2500, 0.22) } });
            p.push_back({ "BOLT BACK", 0.2750, 0.0, true, { rubbed(click(0, 1.00, 0.80, 200, 0.012, 2600, 0.0030, 1000, 0.030, 0.55), 70, 1800, 0.40) } });
            p.push_back({ "BRASS .308", 0.3050, -5.0, true, brass(caliberOf(2), 0.0) });
            p.push_back({ "BOLT FORWARD", 0.4350, 0.0, true, { rubbed(click(0, 1.00, 0.85, 240, 0.011, 2900, 0.0028, 1200, 0.026, 0.50), 60, 1900, 0.38) } });
            p.push_back({ "BOLT DOWN", 0.4700, 0.0, true, { click(0, 0.70, 0.95, 450, 0.005, 3800, 0.0016, 1800, 0.016, 0.40) } });
            break;
        case 3: // pump shotgun (12 gauge)
            p.push_back({ "HAMMER", 0.0000, 0.0, true, { click(0, 1.00, 0.90, 300, 0.009, 3800, 0.0022, 1700, 0.018, 0.40) } });
            p.push_back({ "PUMP BACK", 0.1500, 0.0, true, { rubbed(click(0, 1.00, 0.75, 150, 0.016, 2200, 0.0040, 700, 0.040, 0.60), 40, 1400, 0.30) } });
            p.push_back({ "SHELL OUT", 0.2050, -3.0, true, { click(0, 0.65, 0.70, 800, 0.006, 2800, 0.0030, 2600, 0.030, 0.55) } });
            p.push_back({ "SHELL DROP 12 GA", 0.2600, -3.0, true, brass(caliberOf(3), 0.0) });
            p.push_back({ "PUMP FORWARD", 0.3550, 0.0, true, { rubbed(click(0, 1.00, 0.80, 165, 0.015, 2400, 0.0036, 760, 0.036, 0.58), 45, 1500, 0.30),
                                                              click(0.0100, 0.55, 1.00, 600, 0.004, 4800, 0.0012, 2400, 0.012, 0.40) } });
            p.push_back({ "SHELL LOAD", 0.0, -2.0, false, { rubbed(click(0.0, 0.80, 0.70, 600, 0.005, 3000, 0.0025, 1600, 0.020, 0.40), 35, 2000, 0.30),
                                                            click(0.0150, 0.55, 1.00, 900, 0.003, 4200, 0.0012, 2200, 0.010, 0.40) } });
            break;
        case 4: // grenade
            p.push_back({ "PIN PULL", 0.0000, 0.0, true, { rubbed(click(0.0, 0.80, 0.90, 500, 0.004, 4200, 0.0014, 3800, 0.025, 0.90), 16, 3000, 0.40) } });
            p.push_back({ "SPOON RELEASE", 0.0420, 0.0, true, { [] { Ev e = click(0, 0.90, 1.00, 900, 0.004, 5500, 0.0020, 2750, 0.110, 2.60); e.bodyLvl = 0.5; return e; }(),
                                                               ping(0.0220, 0.50, 3400, 0.060), ping(0.0800, 0.40, 2100, 0.090) } });
            p.push_back({ "GROUND BOUNCE", 0.2300, 0.0, true, { click(0, 0.90, 0.60, 115, 0.020, 1800, 0.0050, 600, 0.050, 0.50),
                                                              click(0.0500, 0.50, 0.60, 125, 0.016, 1900, 0.0045, 640, 0.040, 0.45),
                                                              click(0.0800, 0.30, 0.60, 135, 0.012, 2000, 0.0040, 680, 0.030, 0.40) } });
            break;
        case 5: // safety / fire selector
            p.push_back({ "SAFE ON", 0.0000, 0.0, true, { click(0, 0.90, 0.90, 700, 0.003, 5000, 0.0010, 3000, 0.010, 0.50), click(0.0340, 1.00, 0.85, 400, 0.006, 3800, 0.0016, 1800, 0.014, 0.50) } });
            p.push_back({ "FIRE", 0.3000, -2.0, true, { click(0, 0.80, 0.90, 800, 0.003, 5200, 0.0010, 3200, 0.010, 0.50), click(0.0260, 0.80, 0.90, 500, 0.005, 4200, 0.0014, 2200, 0.012, 0.50) } });
            p.push_back({ "FULL AUTO", 0.0, 1.0, false, { rubbed(click(0.0, 1.00, 0.85, 350, 0.007, 3500, 0.0018, 1500, 0.016, 0.55), 26, 2400, 0.25), click(0.0450, 0.80, 0.90, 600, 0.004, 4600, 0.0012, 2600, 0.012, 0.50) } });
            break;
        case 6: // magazine
            p.push_back({ "MAG OUT", 0.0000, 0.0, true, { click(0, 0.70, 0.90, 700, 0.004, 4400, 0.0012, 2600, 0.012, 0.50), rubbed(click(0.0450, 0.60, 0.70, 260, 0.010, 2600, 0.0030, 1000, 0.025, 0.45), 40, 1700, 0.35) } });
            p.push_back({ "MAG DROP", 0.0900, -2.0, true, { click(0, 0.90, 0.55, 230, 0.014, 2200, 0.0050, 900, 0.040, 0.50), click(0.0620, 0.50, 0.55, 250, 0.010, 2400, 0.0040, 1000, 0.030, 0.45), click(0.1000, 0.25, 0.55, 270, 0.008, 2500, 0.0035, 1100, 0.020, 0.40) } });
            p.push_back({ "MAG IN", 0.5500, 0.0, true, { rubbed(click(0.0, 1.00, 0.70, 165, 0.014, 2600, 0.0032, 850, 0.030, 0.60), 50, 1600, 0.45), click(0.0120, 0.80, 1.00, 650, 0.004, 5200, 0.0012, 2900, 0.012, 0.60), click(0.0500, 0.25, 0.80, 800, 0.003, 4000, 0.0012, 2400, 0.012, 0.40) } });
            break;
    }
    return p;
}

inline int partCount(int mode) { return (int) parts(mode).size(); }
inline const char* partName(int mode, int part)
{
    static std::vector<Part> keep[kNum];
    const int m = mode < 0 ? 0 : mode >= kNum ? kNum - 1 : mode;
    if (keep[m].empty()) keep[m] = parts(m);
    return keep[m][(size_t) std::max(0, std::min(part, (int) keep[m].size() - 1))].name;
}

struct Script { std::vector<Ev> evs; double db = 0.0; };
inline Script script(int mode, int part)
{
    Script s;
    const std::vector<Part> ps = parts(mode);
    const Part& p = ps[(size_t) std::max(0, std::min(part, (int) ps.size() - 1))];
    s.evs = p.evs; s.db = p.db;
    double lead = 0.0; // sliding noise starts before its click: move everything so nothing begins before 0
    for (const Ev& e : s.evs) lead = std::max(lead, e.rubMs * 0.001 - e.t);
    for (Ev& e : s.evs) e.t += lead;
    return s;
}

// one click into one channel (ch 0 / 1: tiny differences, so the click has a little width)
inline void addEvent(std::vector<double>& y, const Ev& e, double R, double b, int ch, uint64_t seed)
{
    Rng rng(seed);
    const double sb = 0.82 + 0.36 * b;                        // BRIGHT moves every pitch a little
    const size_t N = y.size();
    const size_t s0 = (size_t) std::max(0.0, e.t * R);
    // 1. contact pulse (half sine); hard = short = bright
    {
        const double tc = 0.00007 + (1.0 - e.hard) * 0.0006;
        const size_t n = std::max<size_t>(3, (size_t) (tc * R));
        for (size_t k = 0; k < n && s0 + k < N; ++k) y[s0 + k] += e.lvl * 3.2 * std::sin(kPi * (double) k / (double) n);
    }
    // 2. the crunch: noise through a band around nHz, a very fast attack and a short decay
    {
        Rng common(seed * 7 + 1), own(seed * 13 + (uint64_t) ch + 5);
        BQ bp, hp; bp.set(2, e.nHz * sb * 1.25, 0.55, R); hp.set(1, std::max(1000.0, e.nHz * sb * 0.4), 0.7071, R);
        const size_t n = (size_t) (std::min(0.08, e.nTau * 16.0) * R);
        for (size_t k = 0; k < n && s0 + k < N; ++k)
        {
            const double t = (double) k / R;
            const double x = 0.78 * common.gauss() + 0.45 * own.gauss();
            y[s0 + k] += hp.process(bp.process(x)) * ex(t, e.nTau * 3.2) * (1.0 - ex(t, 0.00003)) * e.lvl * e.nLvl * 4.4;
        }
    }
    // 2b. air: the real parts are very bright, a lot of energy sits at 6-12 kHz
    {
        Rng common(seed * 11 + 2), own(seed * 17 + (uint64_t) ch + 6);
        BQ bp, hp; bp.set(2, 8200.0 * sb, 0.6, R); hp.set(1, 4500.0, 0.7071, R);
        const size_t n = (size_t) (std::min(0.05, e.nTau * 12.0 + 0.004) * R);
        for (size_t k = 0; k < n && s0 + k < N; ++k)
        {
            const double t = (double) k / R;
            const double x = 0.78 * common.gauss() + 0.45 * own.gauss();
            y[s0 + k] += hp.process(bp.process(x)) * ex(t, e.nTau * 2.0 + 0.0012) * (1.0 - ex(t, 0.00002)) * e.lvl * e.nLvl * 1.2 * (0.5 + 0.5 * e.hard);
        }
    }
    // 2c. the clack: real parts have a lot of energy at 1-3 kHz (the metal body of the part), short and dry
    {
        Rng common(seed * 19 + 3), own(seed * 23 + (uint64_t) ch + 7);
        BQ bp, hp; bp.set(2, std::min(2600.0, 900.0 + e.nHz * 0.3) * sb, 0.8, R); hp.set(1, 600.0, 0.7071, R);
        const size_t n = (size_t) (std::min(0.06, e.nTau * 14.0 + 0.004) * R);
        for (size_t k = 0; k < n && s0 + k < N; ++k)
        {
            const double t = (double) k / R;
            const double x = 0.78 * common.gauss() + 0.45 * own.gauss();
            y[s0 + k] += hp.process(bp.process(x)) * ex(t, e.nTau * 3.5 + 0.002) * (1.0 - ex(t, 0.00004)) * e.lvl * e.nLvl * 2.2;
        }
    }
    // 3. the knock: a damped sine that falls a little in pitch
    {
        double ph = 2.0 * kPi * rng.uni() * 0.0;
        const double f0 = e.fBody * (0.9 + 0.2 * b) * (ch == 0 ? 1.0 : 1.004);
        const size_t n = (size_t) (std::min(0.20, e.tauBody * 9.0) * R);
        for (size_t k = 0; k < n && s0 + k < N; ++k)
        {
            const double t = (double) k / R;
            const double f = f0 * (1.0 + 0.22 * ex(t, 0.0035));
            ph += 2.0 * kPi * f / R;
            y[s0 + k] += std::sin(ph) * ex(t, e.tauBody) * (1.0 - ex(t, 0.00015)) * e.lvl * e.bodyLvl * 0.55;
        }
    }
    // 4. the ring: free-bar modes
    {
        static const double ratio[4] = { 1.0, 2.756, 5.404, 8.933 }, amp[4] = { 1.0, 0.55, 0.30, 0.16 };
        for (int n = 0; n < 4; ++n)
        {
            const double fi = e.fRes * 1.7 * sb * ratio[n] * (1.0 + 0.012 * rng.bi()) * (ch == 0 ? 1.0 : 1.0035);
            if (fi > 11000.0) break;
            const double ti = 0.95 * e.tauRes / (1.0 + 0.8 * n), ph = 2.0 * kPi * rng.uni();
            const size_t len = (size_t) (std::min(0.7, ti * 8.0) * R);
            for (size_t k = 0; k < len && s0 + k < N; ++k)
            {
                const double t = (double) k / R;
                y[s0 + k] += std::sin(2.0 * kPi * fi * t + ph) * amp[n] * ex(t, ti) * (1.0 - ex(t, 0.00012)) * e.lvl * e.resLvl * 0.24;
            }
        }
    }
    // 5. sliding: rubbing noise that grows and stops at the click
    if (e.rubMs > 0.0 && e.rubLvl > 0.0)
    {
        Rng c(seed * 31 + 3), o(seed * 37 + (uint64_t) ch + 9);
        BQ bp; bp.set(2, e.rubHz * sb, 1.1, R);
        const size_t n = (size_t) (e.rubMs * 0.001 * R), st = s0 > n ? s0 - n : 0;
        const double am = 70.0 + 110.0 * rng.uni(), amph = 2.0 * kPi * rng.uni();
        for (size_t k = 0; k < n && st + k < N; ++k)
        {
            const double u = (double) k / (double) n, t = (double) k / R;
            const double env = std::pow(std::sin(0.5 * kPi * u), 2.0) * (0.55 + 0.45 * std::sin(2.0 * kPi * am * t + amph));
            y[st + k] += bp.process(0.75 * c.gauss() + 0.45 * o.gauss()) * env * e.lvl * e.rubLvl * 1.6;
        }
    }
}
} // namespace mechimpl

inline int mechModeCount() { return mechimpl::kNum; }
inline const char* mechModeName(int m) { return mechimpl::modeName(m); }
inline int mechPartCount(int mode) { return mechimpl::partCount(mode); }
inline const char* mechPartName(int mode, int part) { return mechimpl::partName(mode, part); }

inline SynthOut synthMech(int var, float bright, int mode, int part, double sr, int micro = 0, double amt = 0.0)
{
    using namespace synthimpl;
    using namespace mechimpl;
    const double R = sr * OS;
    Rng rng((uint64_t) (var * 577 + 53 + mode * 9173 + part * 389));
    Rng mr((uint64_t) (micro * 104729 + 977 + mode * 31));
    const bool plain = var == 0;
    const double b = std::min(1.0, std::max(0.0, (double) bright));
    auto J = [&](double a) { return plain ? 1.0 : std::max(0.5, 1.0 + a * rng.gauss()); };
    auto Jm = [&](double a) { return micro == 0 ? 1.0 : std::max(0.5, 1.0 + a * amt * mr.gauss()); };

    const Script sc = script(mode, part);
    std::vector<Ev> evs = sc.evs;
    double tEnd = 0;
    for (size_t i = 0; i < evs.size(); ++i)
    {
        Ev& e = evs[i];
        if (!plain) // every variant is a different "take" of the same weapon
        {
            const double t0 = e.t;
            e.t = i == 0 ? t0 : std::max(0.0, t0 * J(0.06) + 0.0008 * rng.gauss());
            e.lvl *= J(0.07); e.hard = std::min(1.0, std::max(0.3, e.hard + 0.05 * rng.gauss()));
            e.fBody *= J(0.08); e.tauBody *= J(0.14); e.nHz *= J(0.07); e.nTau *= J(0.14);
            e.fRes *= J(0.06); e.tauRes *= J(0.14); e.rubHz *= J(0.08);
        }
        if (micro != 0)
        {
            if (i != 0) e.t = std::max(0.0, e.t * Jm(0.01));
            e.lvl *= Jm(0.03); e.fBody *= Jm(0.015); e.fRes *= Jm(0.012); e.tauRes *= Jm(0.05); e.nHz *= Jm(0.02);
        }
        tEnd = std::max(tEnd, e.t + std::min(0.7, e.tauRes * 8.0));
    }
    const size_t N = (size_t) (R * std::min(1.0, tEnd + 0.06));
    std::vector<double> yl(N, 0.0), yr(N, 0.0);
    for (int ch = 0; ch < 2; ++ch)
    {
        std::vector<double>& y = ch == 0 ? yl : yr;
        for (size_t i = 0; i < evs.size(); ++i)
            addEvent(y, evs[i], R, b, ch, (uint64_t) (var * 101 + mode * 7919 + part * 1301 + (int) i * 613 + micro * 57 + 11));
        BQ hp, hp2, lp; hp.set(1, 420.0, 0.7071, R); hp2.set(1, 420.0, 0.7071, R); lp.set(0, 9500.0 + 5000.0 * b, 0.7071, R); // real parts are all bright: nothing low
        for (auto& v : y) v = lp.process(hp2.process(hp.process(v)));
        for (auto& v : y) v = std::atan(1.7 * v) / 1.7; // a firm, soft clip: fat, with no hard edges
    }
    return finish(yl, yr, sr, -25.0, 0.26 * std::pow(10.0, sc.db / 20.0), 1.0);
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
