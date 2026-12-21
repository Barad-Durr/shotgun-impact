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
    { const size_t fi = std::min<size_t>(n / 4, (size_t) (0.0004 * sr)); // 0.4 ms in: the sound never starts with a step
      for (size_t i = 0; i < fi; ++i) { const float g = 0.5f - 0.5f * std::cos((float) kPi * (float) i / (float) fi); o.l[i] *= g; o.r[i] *= g; } }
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
    const double ta = std::min(0.075, (0.058 - 0.024 * (double) tune) * J(0.12)); // a gun's low end is short: a long one rings like a piano note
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
        const double a = (1.0 - ex(t, 0.0005)) * (ex(t, ta) + 0.04 * ex(t, ta * 1.5)) * ex(t, 0.16);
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
    double mass = 0.0;                              // 0 a light click ... 1 a heavy steel part slamming home (low thump + housing thud)
    double air = 1.0, clack = 1.0;                  // the weight of the part: heavy ones have less air and more metal body, light ones the opposite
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

constexpr int kNum = 6;
inline const char* modeName(int m)
{
    static const char* n[kNum] = { "PISTOL", "RIFLE", "SHOTGUN", "SNIPER", "OTHER", "RELOAD" };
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
        case 0: return { 5800.0, 0.028, 0.60, false };  // pistol 9 mm: small, bright, short
        case 1: return { 4600.0, 0.040, 0.55, false };  // rifle 5.56: longer neck, lower
        case 3: return { 3500.0, 0.058, 0.60, false };  // sniper .308: big brass, deep ring
        default: return { 2500.0, 0.030, 0.60, true };  // shotgun 12 gauge: plastic hull with a brass head
    }
}
inline std::vector<Ev> brass(const Cal& c, double t0)
{
    std::vector<Ev> v;
    double t = t0, gap = 0.085, lv = c.lvl, f = c.f;
    for (int k = 0; k < 4; ++k)
    {
        if (c.plastic) { Ev e = click(t, lv, 0.45, 650.0 * (1.0 + 0.05 * k), 0.011, 2400, 0.003, f * (1.0 + 0.03 * k), c.tau * 0.5, 0.45); e.bodyLvl = 1.1; v.push_back(e); }
        else v.push_back(ping(t, lv, f * (1.0 + 0.025 * std::sin(1.7 * k + 1.0)), c.tau));
        t += gap; gap *= 0.68; lv *= 0.50;
    }
    return v;
}

inline void addAt(std::vector<Ev>& v, const std::vector<Ev>& src, double t0)
{
    for (Ev e : src) { e.t += t0; v.push_back(e); }
}
inline std::vector<Ev> magOutEvs()
{
    return { click(0, 0.70, 0.90, 700, 0.004, 4400, 0.0012, 2600, 0.012, 0.50),
             rubbed(click(0.0450, 0.60, 0.70, 260, 0.010, 2600, 0.0030, 1000, 0.025, 0.45), 40, 1700, 0.35) };
}
inline std::vector<Ev> magInEvs()
{
    return { rubbed(click(0.0, 1.00, 0.70, 165, 0.014, 2600, 0.0032, 850, 0.030, 0.60), 50, 1600, 0.45),
             click(0.0120, 0.80, 1.00, 650, 0.004, 5200, 0.0012, 2900, 0.012, 0.60) };
}
inline std::vector<Ev> shellLoadEvs()
{
    return { rubbed(click(0.0, 0.80, 0.70, 600, 0.005, 3000, 0.0025, 1600, 0.020, 0.40), 35, 2000, 0.30),
             click(0.0150, 0.55, 1.00, 900, 0.003, 4200, 0.0012, 2200, 0.010, 0.40) };
}

inline std::vector<Part> parts(int mode)
{
    // Every weapon has the same four parts: STRIKER, BACK, FORWARD, BRASS. OTHER has three loose ones.
    std::vector<Part> p;
    switch (mode)
    {
        default:
        case 0: // pistol (9 mm)
            p.push_back({ "STRIKER", 0.0, 0.0, true, { click(0, 1.00, 0.95, 520, 0.006, 4600, 0.0016, 2300, 0.014, 0.35) } });
            p.push_back({ "BACK", 0.0, 0.0, true, { rubbed(click(0, 0.85, 0.85, 270, 0.009, 3200, 0.0025, 1250, 0.022, 0.50), 16, 2200, 0.22) } });
            p.push_back({ "FORWARD", 0.0, 0.0, true, { rubbed(click(0, 0.95, 0.90, 340, 0.008, 3600, 0.0022, 1650, 0.018, 0.50), 26, 1800, 0.28),
                                                       click(0.0095, 0.35, 1.00, 600, 0.004, 5200, 0.0010, 2700, 0.010, 0.40) } });
            p.push_back({ "BRASS", 0.0, -5.0, true, brass(caliberOf(0), 0.0) });
            break;
        case 1: // rifle (5.56 / 7.62 style)
            p.push_back({ "STRIKER", 0.0, 0.0, true, { click(0, 1.00, 0.95, 420, 0.007, 4000, 0.0018, 1900, 0.016, 0.40) } });
            p.push_back({ "BACK", 0.0, 0.0, true, { click(0, 1.00, 0.75, 185, 0.014, 2500, 0.0032, 900, 0.030, 0.55),
                                                    click(0.0180, 0.30, 0.60, 420, 0.006, 3000, 0.0020, 1300, 0.020, 0.30) } });
            p.push_back({ "FORWARD", 0.0, 0.0, true, { click(0, 0.90, 0.85, 245, 0.010, 3000, 0.0026, 1400, 0.022, 0.50),
                                                       click(0.0065, 0.50, 1.00, 700, 0.003, 6000, 0.0010, 3600, 0.010, 0.40) } });
            p.push_back({ "BRASS", 0.0, -5.0, true, brass(caliberOf(1), 0.0) });
            break;
        case 2: // pump shotgun (12 gauge)
            p.push_back({ "STRIKER", 0.0, 0.0, true, { click(0, 1.00, 0.90, 300, 0.009, 3800, 0.0022, 1700, 0.018, 0.40) } });
            p.push_back({ "BACK", 0.0, 0.0, true, { rubbed(click(0, 1.00, 0.75, 150, 0.016, 2200, 0.0040, 700, 0.040, 0.60), 40, 1400, 0.30) } });
            p.push_back({ "FORWARD", 0.0, 0.0, true, { rubbed(click(0, 1.00, 0.80, 165, 0.015, 2400, 0.0036, 760, 0.036, 0.58), 45, 1500, 0.30),
                                                       click(0.0100, 0.55, 1.00, 600, 0.004, 4800, 0.0012, 2400, 0.012, 0.40) } });
            p.push_back({ "BRASS", 0.0, -3.0, true, brass(caliberOf(2), 0.0) });
            break;
        case 3: // sniper, bolt action (.308)
            p.push_back({ "STRIKER", 0.0, 0.0, true, { click(0, 1.00, 0.95, 380, 0.007, 4200, 0.0018, 2000, 0.016, 0.35) } });
            p.push_back({ "BACK", 0.0, 0.0, true, { rubbed(click(0, 1.00, 0.80, 200, 0.012, 2600, 0.0030, 1000, 0.030, 0.55), 70, 1800, 0.40) } });
            p.push_back({ "FORWARD", 0.0, 0.0, true, { rubbed(click(0, 1.00, 0.85, 240, 0.011, 2900, 0.0028, 1200, 0.026, 0.50), 60, 1900, 0.38),
                                                       click(0.0350, 0.70, 0.95, 450, 0.005, 3800, 0.0016, 1800, 0.016, 0.40) } });
            p.push_back({ "BRASS", 0.0, -5.0, true, brass(caliberOf(3), 0.0) });
            break;
        case 5: // RELOAD: a whole reload in one sound, built from the same parts (pistol, rifle, shotgun)
        {
            std::vector<Ev> v;
            addAt(v, magOutEvs(), 0.000); addAt(v, magInEvs(), 0.560);
            addAt(v, parts(0)[2].evs, 1.000);
            p.push_back({ "PISTOL", 0.0, 0.0, true, v });
            v.clear();
            addAt(v, magOutEvs(), 0.000); addAt(v, magInEvs(), 0.620);
            addAt(v, parts(1)[1].evs, 1.200); addAt(v, parts(1)[2].evs, 1.350);
            p.push_back({ "RIFLE", 0.0, 0.0, true, v });
            v.clear();
            addAt(v, shellLoadEvs(), 0.000); addAt(v, shellLoadEvs(), 0.420); addAt(v, shellLoadEvs(), 0.840);
            addAt(v, parts(2)[1].evs, 1.450); addAt(v, parts(2)[2].evs, 1.720);
            p.push_back({ "SHOTGUN", 0.0, 0.0, true, v });
            break;
        }
        case 4: // other: grenade pin, safety, magazine
            p.push_back({ "PIN PULL", 0.0, 0.0, true, { rubbed(click(0.0, 0.80, 0.90, 500, 0.004, 4200, 0.0014, 3800, 0.025, 0.90), 70, 3000, 0.60), ping(0.045, 0.30, 3200, 0.050) } }); // a metal scrape, the pin comes loose with a click, a faint ping
            p.push_back({ "SAFETY", 0.0, 0.0, true, { click(0, 0.90, 0.90, 700, 0.003, 5000, 0.0010, 3000, 0.010, 0.50), click(0.0340, 1.00, 0.85, 400, 0.006, 3800, 0.0016, 1800, 0.014, 0.50) } });
            p.push_back({ "MAGAZINE", 0.0, 0.0, true, { rubbed(click(0.0, 1.00, 0.70, 165, 0.014, 2600, 0.0032, 850, 0.030, 0.60), 50, 1600, 0.45), click(0.0120, 0.80, 1.00, 650, 0.004, 5200, 0.0012, 2900, 0.012, 0.60) } });
            break;
    }
    if (mode < 5)
    {
        // how heavy each weapon sounds: {air, clack}. The shotgun pump is dull and woody, the pistol and the safety are crisp.
        static const double vo[5][2] = { { 1.00, 0.90 }, { 0.80, 1.25 }, { 0.40, 1.80 }, { 0.65, 1.45 }, { 1.00, 1.00 } };
        for (size_t i = 0; i < p.size(); ++i)
        {
            double a = vo[mode][0], c = vo[mode][1];
            if (mode == 4) { if (i == 1) { a = 1.35; c = 0.75; } else if (i == 2) { a = 0.85; c = 1.40; } }
            for (auto& e : p[i].evs) { e.air *= a; e.clack *= c; }
        }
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

// ------------------------------------------------------------------ HANDLING: random runs of weapon-handling sounds
// A run is made of short "phrases" a person really does (rack the slide, change the magazine, load shells, drop a casing,
// flick the safety, strike the hammer ...) put one after another in a random order, with random pauses between them,
// so the whole run is exactly as long as the user asked. Every phrase gets its own small differences in level and pitch.
struct Phrase { std::vector<Ev> evs; double dur = 0.0; };

inline void addPh(Phrase& p, std::vector<Ev> src, double at, double lvl, Rng& g)
{
    for (Ev e : src)
    {
        e.t += at; e.lvl *= lvl;
        e.fBody *= 1.0 + 0.06 * g.gauss(); e.nHz *= 1.0 + 0.05 * g.gauss(); e.fRes *= 1.0 + 0.04 * g.gauss();
        p.evs.push_back(e);
    }
}
// what: 0 striker, 1 back+forward (rack / bolt / pump / charge), 2 back, 3 forward, 4 casing falls, 5 magazine change,
//       6 magazine in, 7 magazine out, 8 safety, 9 shells loaded one by one, 10 grenade pin, 11 handling (the hands grab and
//       shift the weapon, loose parts rattle a little)
// Timing follows real handling: a slide is pulled for 0.1-0.3 s before it stops, a magazine is pushed in and then slapped
// home a moment later, there are always breaths between the actions.
constexpr int kAct = 12;
inline Ev weighted(Ev e, double mass) { e.mass = mass; return e; }
inline Ev grab(double t, double lvl, Rng& g) // (not used any more: it sounded like rustling)
{
    lvl = 0.0;
    Ev e = rubbed(click(t, lvl, 0.35, 200, 0.012, 1600, 0.004, 700, 0.02, 0.10), g.range(220, 480), g.range(450, 850), 1.3);
    e.nLvl = 0.25; e.bodyLvl = 0.5; e.mass = 0.30; e.air = 0.2; return e;
}
inline Phrase makePhrase(int w, int what, Rng& g)
{
    Phrase p;
    const std::vector<Part> pt = parts(w);
    const double lv = 0.85 + 0.15 * g.uni();
    const double heavy = w == 0 ? 0.65 : w == 2 ? 1.0 : 0.85; // a pistol is lighter than a rifle or a shotgun
    auto back = [&](double at) {
        std::vector<Ev> v = pt[1].evs;
        v[0].rubMs = w == 2 ? g.range(90, 160) : w == 3 ? g.range(200, 320) : g.range(110, 260);
        v[0].rubLvl = std::max(v[0].rubLvl, 0.40); v[0].rubHz *= 0.8;
        for (auto& e : v) e.mass = 0.45 * heavy;
        addPh(p, v, at, lv, g); };
    auto fwd = [&](double at) {
        std::vector<Ev> v = pt[2].evs;
        v[0].rubMs = w == 2 ? g.range(80, 150) : w == 3 ? g.range(160, 260) : g.range(50, 120);
        v[0].rubLvl = std::max(v[0].rubLvl, 0.30); v[0].rubHz *= 0.8;
        v[0].mass = 0.95 * heavy; for (size_t k = 1; k < v.size(); ++k) v[k].mass = 0.3;
        addPh(p, v, at, lv * 1.05, g); };
    auto magOut = [&](double at) {
        addPh(p, { weighted(click(0, 0.45, 0.85, 700, 0.004, 3600, 0.0012, 2400, 0.010, 0.35), 0.15) }, at, lv, g); // release button
        const double t1 = at + g.range(0.06, 0.16) + 0.2;
        Ev sl = rubbed(click(0, 0.70, 0.65, 230, 0.012, 2200, 0.0035, 900, 0.025, 0.40), g.range(150, 280), 1300, 0.55);
        sl.mass = 0.45 * heavy; addPh(p, { sl }, t1, lv, g);
        if (g.uni() < 0.4) { Ev d = click(0, 0.65, 0.40, 160, 0.020, 1500, 0.004, 600, 0.03, 0.25); d.mass = 1.0; d.air = 0.15; addPh(p, { d }, t1 + g.range(0.30, 0.55), lv, g); } };
    auto magIn = [&](double at) {
        Ev ins = rubbed(click(0, 0.85, 0.65, 190, 0.013, 2300, 0.0032, 850, 0.028, 0.50), g.range(100, 200), 1400, 0.50);
        ins.mass = 0.6 * heavy;
        Ev slap = click(0, 1.0, 0.70, 170, 0.016, 2600, 0.0030, 800, 0.030, 0.55); slap.mass = 1.0 * heavy; slap.air = 0.5;
        addPh(p, { ins }, at + 0.2, lv, g);
        addPh(p, { slap }, at + 0.2 + g.range(0.08, 0.20), lv * 1.05, g); };
    switch (what)
    {
        case 0:
            if (g.uni() < 0.4) addPh(p, { grab(0.5, 0.30, g) }, 0.0, lv, g);
            { auto v = pt[0].evs; for (auto& e : v) e.mass = 0.30; addPh(p, v, p.evs.empty() ? 0.0 : g.range(0.65, 0.95), lv, g); }
            break;
        case 1: back(0.0); fwd(g.range(w == 3 ? 0.45 : 0.22, w == 3 ? 0.90 : 0.55)); break;
        case 2: back(0.0); break;
        case 3: fwd(0.0); break;
        case 4: { auto v = pt[3].evs; for (auto& e : v) e.mass = 0.08; addPh(p, v, 0.0, lv * 0.8, g); break; }
        case 5: magOut(0.0); if (g.uni() < 0.5) addPh(p, { grab(0.0, 0.25, g) }, g.range(0.75, 0.95), lv, g); magIn(g.range(0.95, 1.50)); break;
        case 6: magIn(0.0); break;
        case 7: magOut(0.0); break;
        case 8: { auto v = parts(4)[1].evs; for (auto& e : v) e.mass = 0.15; addPh(p, v, 0.0, lv * 0.85, g); break; }
        case 9:
        {
            const int n = 1 + (int) (g.uni() * 3.0); double t = 0;
            for (int k = 0; k < n; ++k)
            {
                std::vector<Ev> v = shellLoadEvs(); v[0].rubMs = g.range(80, 150); v[0].mass = 0.35; v[1].mass = 0.45;
                addPh(p, v, t, lv, g); t += g.range(0.45, 0.70);
            }
            break;
        }
        case 11:
        {
            addPh(p, { grab(0.0, 0.32, g) }, 0.0, lv, g);
            const int n = 1 + (int) (g.uni() * 3.0); double t = g.range(0.05, 0.25);
            for (int k = 0; k < n; ++k) { Ev r = click(0, 0.16 + 0.08 * g.uni(), 0.7, 450, 0.005, 3000, 0.0015, 1500 + 900 * g.uni(), 0.012, 0.3); r.mass = 0.15; addPh(p, { r }, t, lv, g); t += g.range(0.035, 0.08); }
            if (g.uni() < 0.5) addPh(p, { grab(0.0, 0.22, g) }, t + g.range(0.25, 0.5), lv, g);
            break;
        }
        default: addPh(p, parts(4)[0].evs, 0.0, lv, g); break;
    }
    double lead = 0.0, last = 0.0; // a sliding noise starts before its click: move the phrase so nothing begins before 0
    for (const Ev& e : p.evs) { lead = std::max(lead, e.rubMs * 0.001 - e.t); last = std::max(last, e.t); }
    for (Ev& e : p.evs) e.t += lead;
    p.dur = last + lead + 0.10;
    return p;
}
// which actions a weapon group has, and how likely each is (what = 0..10, see makePhrase). The chosen part is favoured.
inline void poolWeights(int mode, int part, double* w, int& weapon)
{
    static const double wp[4][kAct] = {
        { 1.0, 3.0, 1.0, 1.0, 0.6, 2.5, 1.0, 1.0, 0.5, 0.0, 0.2, 0.0 },   // pistol
        { 1.0, 3.0, 1.0, 1.0, 0.6, 2.5, 1.0, 1.0, 0.5, 0.0, 0.2, 0.0 },   // rifle
        { 0.8, 4.0, 1.0, 1.0, 0.6, 0.0, 0.0, 0.0, 0.5, 3.0, 0.2, 0.0 },   // shotgun
        { 1.0, 4.0, 1.0, 1.0, 0.6, 0.0, 1.0, 0.0, 0.5, 0.0, 0.2, 0.0 } }; // sniper
    for (int k = 0; k < kAct; ++k) w[k] = 0.0;
    weapon = 0;
    if (mode >= 0 && mode <= 3)
    {
        weapon = mode;
        for (int k = 0; k < kAct; ++k) w[k] = wp[mode][k];
        static const int fav[4] = { 0, 2, 3, 4 };  // STRIKER, BACK, FORWARD, BRASS
        if (part >= 0) w[fav[std::max(0, std::min(3, part))]] *= 4.0;
    }
    else if (mode == 4) // OTHER: grenade pin, safety, magazine
    {
        w[10] = 1.0; w[8] = 1.0; w[5] = 1.0; w[6] = 0.5; w[7] = 0.5; w[11] = 0.6;
        w[part == 0 ? 10 : part == 1 ? 8 : 5] *= 4.0;
    }
    else // RELOAD: PISTOL / RIFLE / SHOTGUN
    {
        weapon = std::max(0, std::min(2, part));
        if (weapon == 2) { w[9] = 4.0; w[1] = 3.0; w[2] = 1.0; w[3] = 1.0; w[0] = 0.5; w[11] = 1.0; }
        else { w[5] = 4.0; w[6] = 1.0; w[7] = 1.0; w[1] = 2.0; w[2] = 1.0; w[3] = 1.0; w[8] = 0.5; w[11] = 1.0; }
    }
}
inline int pickWhat(const double* wt, Rng& g, int notThis)
{
    double tot = 0; for (int k = 0; k < kAct; ++k) if (k != notThis) tot += wt[k];
    if (tot <= 0.0) { for (int k = 0; k < kAct; ++k) tot += wt[k]; notThis = -1; }
    double r = g.uni() * tot;
    for (int k = 0; k < kAct; ++k) { if (k == notThis || wt[k] <= 0.0) continue; r -= wt[k]; if (r <= 0.0) return k; }
    for (int k = kAct - 1; k >= 0; --k) if (wt[k] > 0.0) return k;
    return 0;
}
// A run of the sounds of the chosen weapon only, exactly D seconds long: phrases in random order with random pauses.
inline std::vector<Ev> handlingSeq(int mode, int part, double D, uint64_t seed, std::vector<double>* cuts = nullptr)
{
    Rng g(seed);
    double wt[kAct]; int weapon = 0;
    poolWeights(mode, part, wt, weapon);
    std::vector<Phrase> ph;
    double sum = 0.0;
    int lastWhat = -1;
    for (int guard = 0; guard < 60; ++guard)
    {
        bool took = false;
        for (int tries = 0; tries < 14 && !took; ++tries)
        {
            const int what = pickWhat(wt, g, lastWhat);
            Phrase p = makePhrase(weapon, what, g);
            if (sum + p.dur + 0.55 * (double) ph.size() <= D) { ph.push_back(p); sum += p.dur; lastWhat = what; took = true; }
        }
        if (!took) break;
        const double n = (double) ph.size();
        if (n >= 2.0 && (D - sum) / (n - 1.0) < 0.75) break; // enough: the pauses are now short enough to sound human
    }
    if (ph.empty()) ph.push_back(makePhrase(weapon, pickWhat(wt, g, -1), g));
    std::vector<double> gap(ph.size() > 1 ? ph.size() - 1 : 0);
    double wsum = 0; for (double& x : gap) { x = 0.5 + 1.0 * g.uni(); wsum += x; }
    const double room = std::max(0.08 * (double) gap.size(), D - sum);
    std::vector<Ev> out;
    double cur = 0.0;
    for (size_t i = 0; i < ph.size(); ++i)
    {
        for (Ev e : ph[i].evs) { e.t += cur; out.push_back(e); }
        cur += ph[i].dur;
        if (i < gap.size())
        {
            const double gp = room * gap[i] / wsum;
            if (cuts) cuts->push_back(cur + 0.5 * gp); // the middle of the pause: here one phrase hands over to the next
            cur += gp;
        }
    }
    return out;
}

// one click into one channel (ch 0 / 1: tiny differences, so the click has a little width)
inline void addEvent(std::vector<double>& y, const Ev& e, double R, double b, int ch, uint64_t seed)
{
    Rng rng(seed);
    // every single part has its own balance: some are crisp and airy, some are dull and heavy (real ones differ a lot)
    const double airF = e.air * (0.40 + 1.20 * rng.uni()), clackF = e.clack * (0.65 + 0.90 * rng.uni());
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
        BQ bp, hp; bp.set(2, e.nHz * sb * 0.95, 0.55, R); hp.set(1, std::max(800.0, e.nHz * sb * 0.3), 0.7071, R);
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
        BQ bp, hp; bp.set(2, 6800.0 * sb, 0.6, R); hp.set(1, 4000.0, 0.7071, R);
        const size_t n = (size_t) (std::min(0.05, e.nTau * 12.0 + 0.004) * R);
        for (size_t k = 0; k < n && s0 + k < N; ++k)
        {
            const double t = (double) k / R;
            const double x = 0.78 * common.gauss() + 0.45 * own.gauss();
            y[s0 + k] += hp.process(bp.process(x)) * ex(t, e.nTau * 2.0 + 0.0012) * (1.0 - ex(t, 0.00002)) * e.lvl * e.nLvl * 0.50 * airF * (0.5 + 0.5 * e.hard);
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
            y[s0 + k] += hp.process(bp.process(x)) * ex(t, e.nTau * 3.5 + 0.002) * (1.0 - ex(t, 0.00004)) * e.lvl * e.nLvl * 3.0 * clackF;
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
            y[s0 + k] += std::sin(ph) * ex(t, e.tauBody) * (1.0 - ex(t, 0.00015)) * e.lvl * e.bodyLvl * 0.45;
        }
    }
    // 3b. the weight: a heavy part slamming home moves the whole weapon. Two low damped modes with a falling pitch
    // (the receiver and the hand) and a short dull thud of the housing around 500-900 Hz.
    if (e.mass > 0.0)
    {
        const double m = std::min(1.0, e.mass), fM = (250.0 - 120.0 * m) * (0.9 + 0.2 * rng.uni()) * (ch == 0 ? 1.0 : 1.006);
        const double tM = 0.016 + 0.030 * m;
        double p1 = 0, p2 = 0;
        const size_t n = (size_t) (std::min(0.25, tM * 7.0) * R);
        for (size_t k = 0; k < n && s0 + k < N; ++k)
        {
            const double t = (double) k / R, f = fM * (1.0 + 0.35 * ex(t, 0.006));
            p1 += 2.0 * kPi * f / R; p2 += 2.0 * kPi * f * 2.31 / R;
            y[s0 + k] += (std::sin(p1) * ex(t, tM) + 0.45 * std::sin(p2) * ex(t, tM * 0.55)) * (1.0 - ex(t, 0.0004)) * e.lvl * m * 0.45;
        }
        Rng c2(seed * 41 + 4), o2(seed * 43 + (uint64_t) ch + 8);
        BQ bp; bp.set(2, (520.0 + 380.0 * (1.0 - m)) * (0.9 + 0.2 * rng.uni()), 1.3, R);
        const size_t n2 = (size_t) (0.06 * R);
        for (size_t k = 0; k < n2 && s0 + k < N; ++k)
        {
            const double t = (double) k / R;
            y[s0 + k] += bp.process(0.8 * c2.gauss() + 0.4 * o2.gauss()) * ex(t, 0.008 + 0.010 * m) * (1.0 - ex(t, 0.0002)) * e.lvl * m * 2.4;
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
            const double env = std::pow(std::sin(0.5 * kPi * u), 2.0); (void) t; (void) am; (void) amph; // smooth: no grain, no crackle
            y[st + k] += bp.process(0.75 * c.gauss() + 0.45 * o.gauss()) * env * e.lvl * e.rubLvl * 0.8;
        }
    }
}
} // namespace mechimpl

// one button: every take (arrow click) is a new piece of weapon handling - the weapon itself (pistol, rifle, shotgun,
// bolt action) is chosen by the take, so no menus are needed
inline int mechModeCount() { return 1; }
inline const char* mechModeName(int) { return "MECHANISM"; }
inline int mechPartCount(int) { return 1; }
inline const char* mechPartName(int, int) { return "SYNTH MECHANISM"; }
inline int mechWeaponOf(int var) { static const int order[8] = { 1, 0, 2, 3, 1, 0, 3, 2 }; return order[((var % 8) + 8) % 8]; }

inline SynthOut synthMech(int var, float bright, float length, int mode, int part, double sr, int micro = 0, double amt = 0.0)
{
    using namespace synthimpl;
    using namespace mechimpl;
    const double R = sr * OS;
    mode = mechWeaponOf(var); part = -1;
    Rng rng((uint64_t) (var * 577 + 53 + mode * 9173 + part * 389));
    Rng mr((uint64_t) (micro * 104729 + 977 + mode * 31));
    const bool plain = var == 0;
    const double b = std::min(1.0, std::max(0.0, (double) bright));
    auto J = [&](double a) { return plain ? 1.0 : std::max(0.5, 1.0 + a * rng.gauss()); };
    auto Jm = [&](double a) { return micro == 0 ? 1.0 : std::max(0.5, 1.0 + a * amt * mr.gauss()); };

    const Script sc = script(mode, part);
    std::vector<Ev> evs = sc.evs;
    // LENGTH (1 ... 4 s): the sound is a random run of this weapon's own handling sounds, exactly that long
    const double Lk = std::min(1.0, std::max(0.0, (double) length)), D = 1.0 + 3.0 * Lk;
    std::vector<double> cuts;
    evs = handlingSeq(mode, part, D, (uint64_t) (var * 1009 + mode * 211 + part * 77 + (int) std::lround(Lk * 32.0) * 131 + 17), &cuts);
    const double dCap = D + 0.12; // never longer than LENGTH says (the last ring is cut softly)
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
    const size_t N = (size_t) (R * std::min(dCap, tEnd + 0.06));
    std::vector<double> yl(N, 0.0), yr(N, 0.0);
    for (int ch = 0; ch < 2; ++ch)
    {
        std::vector<double>& y = ch == 0 ? yl : yr;
        for (size_t i = 0; i < evs.size(); ++i)
            addEvent(y, evs[i], R, b, ch, (uint64_t) (var * 101 + mode * 7919 + part * 1301 + (int) i * 613 + micro * 57 + 11));
        BQ hp, hp2, lp; hp.set(1, 55.0, 0.7071, R); hp2.set(1, 55.0, 0.7071, R); lp.set(0, 7000.0 + 6000.0 * b, 0.7071, R); // weight down to ~60 Hz, highs rounded off
        for (auto& v : y) v = lp.process(hp2.process(hp.process(v)));
        for (auto& v : y) v = std::atan(1.7 * v) / 1.7; // a firm, soft clip: fat, with no hard edges
    }
    // every phrase of the run is brought to the same loudness (the loudest peak of its stretch), so nothing jumps out or
    // falls away; the gain changes smoothly in the middle of the pauses
    if (!cuts.empty())
    {
        std::vector<size_t> edge; edge.push_back(0);
        for (double c : cuts) edge.push_back(std::min(N, (size_t) (c * R)));
        edge.push_back(N);
        std::vector<double> pk(edge.size() - 1, 0.0), gn(edge.size() - 1, 1.0);
        for (size_t s = 0; s + 1 < edge.size(); ++s)
            for (size_t i = edge[s]; i < edge[s + 1]; ++i) pk[s] = std::max(pk[s], std::max(std::fabs(yl[i]), std::fabs(yr[i])));
        std::vector<double> sorted(pk); std::sort(sorted.begin(), sorted.end());
        const double target = sorted[sorted.size() / 2]; // the typical phrase sets the level
        for (size_t s = 0; s < pk.size(); ++s) gn[s] = pk[s] > 1e-9 ? std::min(2.0, std::max(0.5, target / pk[s])) : 1.0;
        std::vector<double> g(N, 1.0);
        const size_t half = (size_t) (0.040 * R); // the change takes place over 80 ms around the cut
        for (size_t s = 0; s < gn.size(); ++s)
        {
            for (size_t i = edge[s]; i < edge[s + 1]; ++i) g[i] = gn[s];
            if (s + 1 < gn.size())
            {
                const size_t c = edge[s + 1], a = c > half ? c - half : 0, b = std::min(N, c + half);
                for (size_t i = a; i < b; ++i) { const double x = (double) (i - a) / (double) std::max<size_t>(1, b - a); const double w = 0.5 - 0.5 * std::cos(kPi * x); g[i] = gn[s] * (1.0 - w) + gn[s + 1] * w; }
            }
        }
        for (size_t i = 0; i < N; ++i) { yl[i] *= g[i]; yr[i] *= g[i]; }
    }
    return finish(yl, yr, sr, -25.0, 0.26, 1.0);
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
