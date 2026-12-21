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
// The moving parts of a weapon, played as whole, ordered actions (a reload: magazine out, a breath, magazine in and
// home, then the slide or bolt), never as a random spray of clicks.
// Every hit of a part is built from clean, deterministic pieces (no grainy noise, so no "crunch" and no rustle):
//   1. a very short shaped contact pulse         - the edge of the "chk"
//   2. 8 damped modes of the part, 0.6-5 kHz     - the steel body of the click (each hit gets its own set)
//   3. a tiny, smooth noise burst (2-5 ms)        - texture only
//   4. the weight: low damped modes 70-220 Hz and a dull thud of the housing for heavy parts (magazine home, slam)
//   5. a small metal ring, only where real parts ring (brass, a bolt)
// Sliding is a quiet, smooth, dark friction swell (no modulation).
// LENGTH sets how slowly the hands do the action: 1 s quick ... 4 s slow, with natural breaths between the steps.
namespace mechimpl
{
using namespace synthimpl;

struct Hit
{
    double t = 0, lvl = 1.0;
    double f0 = 2000;      // centre of the part's steel modes
    double tone = 0.5;     // 0 dull ... 1 bright
    double mass = 0.0;     // 0 a light click ... 1 a heavy part slamming home
    double ring = 0.0;     // 0 dry ... 1 rings like brass
    double dec = 1.0;      // decay scale of the modes
    bool plastic = false;  // a shotgun hull, a polymer pump: dull, no ring
};
struct Slide { double t0 = 0, dur = 0.1, lvl = 0.2, f = 1300; };
struct Seq { std::vector<Hit> hits; std::vector<Slide> slides; };

constexpr int kNum = 5;
inline const char* modeName(int m)
{
    static const char* n[kNum] = { "PISTOL", "RIFLE", "SHOTGUN", "SNIPER", "OTHER" };
    return n[m < 0 ? 0 : m >= kNum ? kNum - 1 : m];
}
// the actions of every weapon, in plain words
enum Act { aReload, aMagOut, aMagIn, aSlide, aBolt, aPump, aLoadShell, aTrigger, aShell, aPin, aSafety };
struct ActName { int act; const char* name; };
inline const std::vector<ActName>& acts(int mode)
{
    static const std::vector<ActName> a[kNum] = {
        { { aReload, "RELOAD" }, { aMagOut, "MAG OUT" }, { aMagIn, "MAG IN" }, { aSlide, "SLIDE" }, { aTrigger, "TRIGGER" }, { aShell, "SHELL" } },
        { { aReload, "RELOAD" }, { aMagOut, "MAG OUT" }, { aMagIn, "MAG IN" }, { aBolt, "BOLT" }, { aTrigger, "TRIGGER" }, { aShell, "SHELL" } },
        { { aReload, "RELOAD" }, { aLoadShell, "LOAD SHELL" }, { aPump, "PUMP" }, { aTrigger, "TRIGGER" }, { aShell, "SHELL" } },
        { { aReload, "RELOAD" }, { aMagOut, "MAG OUT" }, { aMagIn, "MAG IN" }, { aBolt, "BOLT" }, { aTrigger, "TRIGGER" }, { aShell, "SHELL" } },
        { { aPin, "GRENADE PIN" }, { aSafety, "SAFETY" } } };
    return a[mode < 0 ? 0 : mode >= kNum ? kNum - 1 : mode];
}
inline int partCount(int mode) { return (int) acts(mode).size(); }
inline const char* partName(int mode, int part)
{
    const auto& a = acts(mode);
    return a[(size_t) std::max(0, std::min((int) a.size() - 1, part))].name;
}

// how a weapon is built: small parts are higher and lighter
struct Gun { double sz, mass, ring; bool plasticPump; double cal, calTau; bool hull; };
inline Gun gunOf(int mode)
{
    switch (mode)
    {
        case 0:  return { 0.85, 0.60, 0.10, false, 5200, 0.060, false };
        case 1:  return { 1.00, 0.85, 0.10, false, 4300, 0.080, false };
        case 2:  return { 1.10, 0.95, 0.05, true,  900,  0.020, true };
        case 3:  return { 1.12, 0.90, 0.22, false, 3600, 0.110, false };
        default: return { 0.90, 0.50, 0.15, false, 4600, 0.070, false };
    }
}

// builds one action as steps on a timeline. Pauses between steps ("breaths") are stretchable: LENGTH spreads them.
struct Builder
{
    Seq s; Rng& g; const Gun& G; double t = 0;
    std::vector<std::pair<double, double>> breaths; // (time where the pause starts, weight)
    Builder(Rng& r, const Gun& gun) : g(r), G(gun) {}
    double j(double a, double b) { return a + (b - a) * g.uni(); }
    void hit(double dt, double lvl, double f0, double tone, double mass, double ring = 0.0, double dec = 1.0, bool plastic = false)
    {
        Hit h; h.t = t + dt; h.lvl = lvl * j(0.9, 1.08); h.f0 = f0 * 1.4 / G.sz * j(0.92, 1.08); h.tone = tone; h.mass = std::min(1.0, mass);
        h.ring = ring; h.dec = dec; h.plastic = plastic; s.hits.push_back(h);
    }
    void slide(double dur, double lvl, double f) { Slide x; x.t0 = t; x.dur = dur; x.lvl = lvl; x.f = f / std::sqrt(G.sz); s.slides.push_back(x); t += dur; }
    void wait(double a, double b) { t += j(a, b); }
    void breath(double a, double b, double w) { breaths.push_back({ t, w }); t += j(a, b); }

    // ---- the steps
    void magOut()
    {
        hit(0, 0.42, 3400, 0.7, 0.10); wait(0.05, 0.12);                                  // release button
        slide(j(0.10, 0.18), 0.16, 1200);                                                  // the magazine slides out
        hit(0, 0.62, 1500, 0.45, 0.45 * G.mass);                                           // ... and leaves the well
        if (g.uni() < 0.35) { const double keep = t; wait(0.32, 0.55); hit(0, 0.45, 700, 0.15, 1.0, 0.0, 1.3, true); t = std::max(keep, t - 0.25); } // dropped
    }
    void magIn()
    {
        slide(j(0.06, 0.12), 0.14, 1100);                                                  // guided into the well
        hit(0, 1.00, 1250, 0.45, 1.00 * G.mass);                                           // home: the heavy one
        hit(j(0.012, 0.025), 0.50, 2600, 0.65, 0.25);                                      // the catch locks
        t += 0.03;
        if (g.uni() < 0.55) { wait(0.10, 0.22); hit(0, 0.55, 650, 0.15, 0.85 * G.mass, 0.0, 1.2, true); t += 0.03; } // palm tap
    }
    void slideBack(double ms0, double ms1)
    {
        slide(j(ms0, ms1), 0.15, 1500);
        hit(0, 0.80, 1800, 0.55, 0.50 * G.mass, G.ring);
    }
    void slideForward(double ms0, double ms1)
    {
        slide(j(ms0, ms1), 0.12, 1700);
        hit(0, 1.00, 1500, 0.5, 0.95 * G.mass, G.ring);                                    // the slam
        hit(j(0.008, 0.016), 0.38, 3000, 0.7, 0.15);                                       // locked
        t += 0.02;
    }
    void slideRelease() { hit(0, 0.35, 3200, 0.7, 0.10); wait(0.03, 0.06); slideForward(0.03, 0.05); } // thumb on the slide stop
    void pumpBack() { slide(j(0.07, 0.11), 0.17, 850); hit(0, 0.90, 1000, 0.35, 0.90 * G.mass, 0.04, 1.1); }
    void pumpForward() { slide(j(0.07, 0.11), 0.15, 900); hit(0, 1.00, 1150, 0.4, 0.95 * G.mass, 0.04, 1.1); hit(j(0.010, 0.02), 0.35, 2600, 0.6, 0.1); t += 0.02; }
    void loadShell()
    {
        slide(j(0.06, 0.10), 0.13, 1000);                                                  // thumb pushes the shell in
        hit(0, 0.60, 1300, 0.4, 0.45, 0.0, 1.0, true);
        hit(j(0.025, 0.045), 0.32, 2800, 0.65, 0.1);                                       // the follower clicks behind it
        t += 0.04;
    }
    void boltUp() { hit(0, 0.55, 2300, 0.6, 0.35, G.ring); t += 0.02; }
    void boltBack() { slide(j(0.14, 0.24), 0.15, 1600); hit(0, 0.75, 1700, 0.55, 0.50, G.ring); }
    void boltForward() { slide(j(0.11, 0.18), 0.13, 1600); hit(0, 0.85, 1600, 0.5, 0.70, G.ring); }
    void boltDown() { hit(0, 0.85, 2000, 0.55, 0.55, G.ring); t += 0.02; }
    void trigger() { hit(0, 0.32, 3600, 0.75, 0.05); wait(0.08, 0.18); hit(0, 0.85, 2500, 0.6, 0.35 * G.mass + 0.1); t += 0.03; }
    void shellFalls()
    {
        if (G.hull) { double gap = 0.11; double lv = 0.55; for (int k = 0; k < 3; ++k) { hit(0, lv, G.cal / 1.4 * j(0.9, 1.1), 0.25, 0.3, 0.0, 1.0, true); t += gap; gap *= 0.7; lv *= 0.55; } return; }
        double gap = j(0.09, 0.13), lv = 0.6;
        for (int k = 0; k < 4; ++k) { hit(0, lv, G.cal * G.sz / 1.4 * j(0.96, 1.04), 0.7, 0.05, 1.0, G.calTau / 0.035); t += gap; gap *= 0.66; lv *= 0.5; }
    }
    void pin()
    {
        hit(0, 0.35, 3000, 0.6, 0.05, 0.3); wait(0.05, 0.10); hit(0, 0.30, 3300, 0.6, 0.05, 0.3); // the ring is wiggled
        wait(0.06, 0.12); slide(j(0.08, 0.14), 0.12, 2400); hit(0, 0.60, 2700, 0.65, 0.10, 0.5);  // the pin comes out
        breath(0.30, 0.60, 1.0); hit(0, 0.70, 2100, 0.6, 0.15, 0.9, 1.6);                         // the spoon flies off
    }
    void safety() { hit(0, 0.60, 2800, 0.6, 0.20); hit(j(0.015, 0.03), 0.30, 3400, 0.7, 0.05); t += 0.03; }

    void reload(int mode)
    {
        if (mode == 2)
        {
            const int n = 2 + (int) (g.uni() * 3.0);
            for (int k = 0; k < n; ++k) { loadShell(); if (k + 1 < n) breath(0.22, 0.38, 0.6); }
            breath(0.20, 0.40, 1.0); pumpBack(); breath(0.08, 0.15, 0.3); pumpForward();
            return;
        }
        magOut(); breath(0.35, 0.70, 1.0); magIn(); breath(0.18, 0.40, 0.8);
        if (mode == 3) { boltUp(); breath(0.04, 0.08, 0.2); boltBack(); breath(0.10, 0.20, 0.3); boltForward(); breath(0.04, 0.08, 0.2); boltDown(); }
        else if (mode == 0 && g.uni() < 0.5) slideRelease();
        else { slideBack(mode == 0 ? 0.08 : 0.12, mode == 0 ? 0.14 : 0.22); breath(0.10, 0.25, 0.4); slideForward(0.04, 0.08); }
    }
    void act(int mode, int a)
    {
        switch (a)
        {
            case aReload: reload(mode); break;
            case aMagOut: magOut(); break;
            case aMagIn: magIn(); break;
            case aSlide: slideBack(0.08, 0.15); breath(0.10, 0.30, 1.0); slideForward(0.04, 0.08); break;
            case aBolt:
                if (mode == 3) { boltUp(); breath(0.04, 0.08, 0.3); boltBack(); breath(0.10, 0.25, 1.0); boltForward(); breath(0.04, 0.08, 0.3); boltDown(); }
                else { slideBack(0.12, 0.22); breath(0.12, 0.30, 1.0); slideForward(0.04, 0.08); }
                break;
            case aPump: pumpBack(); breath(0.08, 0.16, 1.0); pumpForward(); break;
            case aLoadShell: loadShell(); break;
            case aTrigger: trigger(); break;
            case aShell: shellFalls(); break;
            case aPin: pin(); break;
            default: safety(); break;
        }
    }
};

// LENGTH: the action takes about D seconds. Extra time goes into the breaths (and the hands move a little slower);
// if the action is too long for D, the breaths shrink and then everything is played a bit faster (not below 0.7x).
inline Seq buildAction(int mode, int part, double D, Rng& g)
{
    const Gun G = gunOf(mode);
    Builder B(g, G);
    const int a = acts(mode)[(size_t) std::max(0, std::min(partCount(mode) - 1, part))].act;
    B.act(mode, a);
    Seq s = B.s;
    double end = 0;
    for (auto& h : s.hits) end = std::max(end, h.t);
    for (auto& x : s.slides) end = std::max(end, x.t0 + x.dur);
    end += 0.12;
    double wsum = 0; for (auto& b : B.breaths) wsum += b.second;
    auto shift = [&](double from, double by) { for (auto& h : s.hits) if (h.t > from) h.t += by; for (auto& x : s.slides) if (x.t0 > from) x.t0 += by; };
    if (wsum > 0.0 && end < D)
    {
        // most of the spare time becomes breathing room, but a pause never grows absurd: a short action (a pump, a
        // slide) only gets a slower, calmer hand, a reload can take its time
        const double cap = wsum * (a == aReload ? 1.1 : 0.45);
        const double extra = std::min((D - end) * 0.85, cap);
        for (int i = (int) B.breaths.size() - 1; i >= 0; --i) shift(B.breaths[(size_t) i].first + 1e-6, extra * B.breaths[(size_t) i].second / wsum);
        for (auto& x : s.slides) x.dur *= 1.0 + 0.5 * std::min(1.0, (D - end) / 2.0); // a slow hand pulls slower
    }
    else if (end > D)
    {
        const double k = std::max(0.7, D / end);
        for (auto& h : s.hits) h.t *= k;
        for (auto& x : s.slides) { x.t0 *= k; x.dur *= k; }
    }
    return s;
}

inline void addHit(std::vector<double>& y, const Hit& h, double R, double b, int ch, uint64_t seed)
{
    Rng r(seed);
    const size_t N = y.size(), s0 = (size_t) std::max(0.0, h.t * R);
    const double tone = std::min(1.0, std::max(0.0, h.tone + 0.25 * (b - 0.5)));
    const double det = ch == 0 ? 1.0 : 1.003;
    // 1. contact pulse: raised cosine, 0.15 ms (bright) ... 0.6 ms (dull)
    {
        const size_t n = std::max<size_t>(4, (size_t) ((0.00015 + 0.00045 * (1.0 - tone)) * R));
        for (size_t k = 0; k < n && s0 + k < N; ++k) y[s0 + k] += h.lvl * 1.2 * (0.5 - 0.5 * std::cos(2.0 * kPi * (double) k / (double) n));
    }
    // 2. the steel modes of the part
    {
        Rng m(seed * 3 + 1); // the same set in both ears
        const int nm = h.plastic ? 4 : 8;
        for (int i = 0; i < nm; ++i)
        {
            const double spread = std::pow(2.0, (m.uni() * 2.6 - 1.0) * (0.6 + 0.6 * tone)); // about 0.5x ... 2.5x
            const double f = std::min(9000.0, h.f0 * spread * (0.85 + 0.3 * tone)) * det;
            const double tau = (h.plastic ? 0.0025 : 0.0045) * h.dec * (0.6 + 0.8 * m.uni()) * std::sqrt(1500.0 / f) * 1.6;
            const double a = (0.35 + 0.65 * m.uni()) * std::pow(f / 1500.0, tone - 0.3);
            const double ph = 2.0 * kPi * m.uni();
            const size_t n = (size_t) (std::min(0.1, tau * 7.0) * R);
            for (size_t k = 0; k < n && s0 + k < N; ++k)
            {
                const double t = (double) k / R;
                y[s0 + k] += std::sin(2.0 * kPi * f * t + ph) * a * ex(t, tau) * (1.0 - ex(t, 0.00008)) * h.lvl * 0.42;
            }
        }
    }
    // 3. a tiny smooth noise burst (texture)
    {
        Rng c(seed * 7 + 2), o(seed * 11 + (uint64_t) ch + 3);
        BQ bp; bp.set(2, std::min(7000.0, h.f0 * (1.2 + 1.2 * tone)), 0.7, R);
        const double tau = 0.0010 + 0.0012 * (1.0 - tone);
        const size_t n = (size_t) (tau * 6.0 * R);
        for (size_t k = 0; k < n && s0 + k < N; ++k)
        {
            const double t = (double) k / R;
            y[s0 + k] += bp.process(0.85 * c.gauss() + 0.35 * o.gauss()) * ex(t, tau) * (1.0 - ex(t, 0.00005)) * h.lvl * (0.6 + 0.6 * tone);
        }
    }
    // 4. the weight
    if (h.mass > 0.0)
    {
        const double m = h.mass, fM = (220.0 - 130.0 * m) * (0.9 + 0.2 * r.uni()) * det, tM = 0.018 + 0.035 * m;
        double p1 = 0, p2 = 0;
        const size_t n = (size_t) (std::min(0.3, tM * 7.0) * R);
        for (size_t k = 0; k < n && s0 + k < N; ++k)
        {
            const double t = (double) k / R, f = fM * (1.0 + 0.4 * ex(t, 0.008));
            p1 += 2.0 * kPi * f / R; p2 += 2.0 * kPi * f * 2.4 / R;
            y[s0 + k] += (std::sin(p1) * ex(t, tM) + 0.4 * std::sin(p2) * ex(t, tM * 0.5)) * (1.0 - ex(t, 0.0006)) * h.lvl * m * 0.24;
        }
        // the housing: a dull mid thud (one damped mode, not noise, so it stays clean)
        const double fH = (480.0 + 320.0 * (1.0 - m)) * (0.9 + 0.2 * r.uni()) * det, tH = 0.006 + 0.008 * m;
        const size_t n2 = (size_t) (tH * 7.0 * R);
        for (size_t k = 0; k < n2 && s0 + k < N; ++k)
        {
            const double t = (double) k / R;
            y[s0 + k] += std::sin(2.0 * kPi * fH * t) * ex(t, tH) * (1.0 - ex(t, 0.0003)) * h.lvl * m * 0.28;
        }
    }
    // 5. ring
    if (h.ring > 0.0 && !h.plastic)
    {
        static const double ratio[3] = { 1.0, 2.76, 5.40 }, amp[3] = { 1.0, 0.5, 0.25 };
        for (int i = 0; i < 3; ++i)
        {
            const double f = h.f0 * ratio[i] * (1.0 + 0.01 * r.bi()) * det;
            if (f > 11000.0) break;
            const double tau = 0.035 * h.dec / (1.0 + 0.7 * i), ph = 2.0 * kPi * r.uni();
            const size_t n = (size_t) (std::min(0.6, tau * 7.0) * R);
            for (size_t k = 0; k < n && s0 + k < N; ++k)
            {
                const double t = (double) k / R;
                y[s0 + k] += std::sin(2.0 * kPi * f * t + ph) * amp[i] * ex(t, tau) * (1.0 - ex(t, 0.0001)) * h.lvl * h.ring * 0.22;
            }
        }
    }
}

inline void addSlide(std::vector<double>& y, const Slide& s, double R, double b, int ch, uint64_t seed)
{
    Rng c(seed * 5 + 1), o(seed * 9 + (uint64_t) ch + 2);
    BQ b1, b2; b1.set(2, s.f * (0.85 + 0.3 * b), 0.7, R); b2.set(2, s.f * (0.85 + 0.3 * b) * 1.25, 0.7, R);
    const size_t N = y.size(), st = (size_t) std::max(0.0, s.t0 * R), n = (size_t) (s.dur * R);
    for (size_t k = 0; k < n && st + k < N; ++k)
    {
        const double u = (double) k / (double) n;
        const double env = std::sin(kPi * std::pow(u, 0.7)); // grows, then eases into the stop
        y[st + k] += b2.process(b1.process(0.85 * c.gauss() + 0.4 * o.gauss())) * env * s.lvl * 0.8;
    }
}
} // namespace mechimpl

inline int mechModeCount() { return mechimpl::kNum; }
inline const char* mechModeName(int m) { return mechimpl::modeName(m); }
inline int mechPartCount(int mode) { return mechimpl::partCount(mode); }
inline const char* mechPartName(int mode, int part) { return mechimpl::partName(mode, part); }

inline SynthOut synthMech(int var, float bright, float length, int mode, int part, double sr, int micro = 0, double amt = 0.0)
{
    using namespace synthimpl;
    using namespace mechimpl;
    const double R = sr * OS;
    mode = std::max(0, std::min(kNum - 1, mode));
    part = std::max(0, std::min(partCount(mode) - 1, part));
    const double b = std::min(1.0, std::max(0.0, (double) bright));
    const double Lk = std::min(1.0, std::max(0.0, (double) length)), D = 1.0 + 3.0 * Lk;
    Rng g((uint64_t) (var * 1009 + mode * 211 + part * 77 + (int) std::lround(Lk * 32.0) * 131 + 17));
    Seq s = buildAction(mode, part, D, g);
    if (micro != 0) // copies of the same take: tiny differences only
    {
        Rng mr((uint64_t) (micro * 104729 + 977 + mode * 31));
        for (auto& h : s.hits) { h.t = std::max(0.0, h.t * (1.0 + 0.01 * amt * mr.gauss())); h.lvl *= 1.0 + 0.04 * amt * mr.gauss(); h.f0 *= 1.0 + 0.015 * amt * mr.gauss(); }
    }
    double tEnd = 0;
    for (auto& h : s.hits) tEnd = std::max(tEnd, h.t + (h.ring > 0.3 ? 0.35 : 0.15));
    for (auto& x : s.slides) tEnd = std::max(tEnd, x.t0 + x.dur + 0.05);
    const size_t N = (size_t) (R * std::min(D + 0.3, tEnd + 0.05));
    std::vector<double> yl(N, 0.0), yr(N, 0.0);
    for (int ch = 0; ch < 2; ++ch)
    {
        std::vector<double>& y = ch == 0 ? yl : yr;
        for (size_t i = 0; i < s.slides.size(); ++i) addSlide(y, s.slides[i], R, b, ch, (uint64_t) (var * 31 + (int) i * 97 + micro * 7 + 5));
        for (size_t i = 0; i < s.hits.size(); ++i) addHit(y, s.hits[i], R, b, ch, (uint64_t) (var * 101 + mode * 7919 + part * 1301 + (int) i * 613 + 11));
        BQ hp, hp2, lp; hp.set(1, 45.0, 0.7071, R); hp2.set(1, 45.0, 0.7071, R); lp.set(0, 8000.0 + 5000.0 * b, 0.7071, R);
        for (auto& v : y) v = lp.process(hp2.process(hp.process(v)));
    }
    double pk = 0; for (size_t i = 0; i < N; ++i) pk = std::max(pk, std::max(std::fabs(yl[i]), std::fabs(yr[i])));
    if (pk > 1e-9) for (size_t i = 0; i < N; ++i) { yl[i] = std::tanh(yl[i] / pk * 0.9) ; yr[i] = std::tanh(yr[i] / pk * 0.9); } // gentle, only on the very peaks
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
