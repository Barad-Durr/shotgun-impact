#pragma once
// The TAIL: for every place (environment) an impulse response is made from physical ingredients, off the audio thread:
//  - a dense, diffuse field: noise that dies away smoothly, slower in the lows and faster in the highs (air and
//    surfaces take the highs), made in the frequency domain so that no band edge or crossover can ring
//  - the few separate echoes of that place (tree line, houses, walls ...): each one soft, dark and smeared, as a real
//    echo is after a long way through the air, never a bright click and never evenly spaced
// The shot is then run through it by the partitioned convolution (PConv.h). A noise based response has no ringing
// modes, so it cannot sound metallic the way a small feedback delay network can.
#include <algorithm>
#include <cmath>
#include <memory>
#include <vector>
#include "OfflineDsp.h"
#include "Fft.h"
#include "PConv.h"

namespace sgi
{
#ifdef SGI_DUMP_IR
inline std::vector<float> gDumpL, gDumpR; // tests only: the response before it is prepared for convolution
#endif
constexpr int kNumEnv = 8;

struct TailEnv
{
    float rtA, rtB;        // decay time at 1 kHz for SIZE 0 / 1 (seconds)
    float band[7];         // decay multiplier per octave band: 125, 250, 500, 1k, 2k, 4k, 8k
    float preA, preB;      // ms before the first reflection
    float timeA, timeB;    // scale of all reflection times at SIZE 0 / 1
    float lateDb;          // diffuse field relative to the reflections (dB)
    float riseMs;          // how fast the diffuse field builds up
    float trimDb;          // loudness trim of the place
    float cornerHz;        // the diffuse field is dark above this (air, leaves, soft ground)
};

inline const TailEnv& tailEnv(int i)
{
    static const TailEnv e[kNumEnv] = {
        /* FIELD  */ { 0.22f, 0.80f, { 2.4f, 2.0f, 1.3f, 0.65f, 0.24f, 0.09f, 0.04f }, 22, 60, 0.9f, 1.8f, -1.0f, 30, 0.0f, 850 },
        /* FOREST */ { 0.28f, 0.95f, { 1.2f, 1.2f, 1.0f, 0.6f, 0.3f, 0.12f, 0.05f }, 8, 20, 0.8f, 1.6f, -1.0f, 14, 0.0f, 900 },
        /* STREET */ { 0.60f, 2.00f, { 1.0f, 1.0f, 1.0f, 0.9f, 0.7f, 0.45f, 0.25f }, 9, 24, 0.7f, 1.7f, -8.0f, 26, 0.0f, 2500 },
        /* ROOM   */ { 0.16f, 0.60f, { 1.2f, 1.1f, 1.0f, 0.8f, 0.55f, 0.3f, 0.16f }, 4.0f, 8.0f, 0.8f, 1.6f, -6.0f, 5, 0.0f, 4200 },
        /* HALL   */ { 1.20f, 3.60f, { 1.25f, 1.15f, 1.0f, 0.88f, 0.68f, 0.48f, 0.28f }, 16, 38, 0.8f, 1.6f, -5.0f, 24, 0.0f, 3500 },
        /* HANGAR */ { 2.00f, 6.00f, { 1.0f, 1.0f, 1.0f, 0.95f, 0.8f, 0.6f, 0.4f }, 14, 30, 0.8f, 1.6f, -6.0f, 14, 0.0f, 4500 },
        /* TUNNEL */ { 1.80f, 5.00f, { 1.3f, 1.2f, 1.0f, 0.78f, 0.55f, 0.36f, 0.2f }, 10, 26, 0.8f, 1.6f, -7.0f, 16, 0.0f, 2200 },
        /* CAVE   */ { 2.60f, 7.00f, { 1.15f, 1.1f, 1.0f, 0.68f, 0.4f, 0.22f, 0.12f }, 20, 60, 0.8f, 1.5f, -3.0f, 45, 0.0f, 1100 },
    };
    return e[i < 0 ? 0 : (i >= kNumEnv ? kNumEnv - 1 : i)];
}

namespace tailimpl
{
struct Echo { double ms, relDb, fc, smear; }; // when, how far above the diffuse field around it (dB), how dark, how smeared

inline int echoTable(int env, Echo* out)
{
    static const Echo field[] = { { 260, 1.5, 900, 45 }, { 620, 1.0, 700, 90 } }; // far, dark, smeared: the horizon, a distant tree line
    static const Echo forest[] = { { 28, 1, 2200, 6 }, { 41, 0.5, 2000, 7 }, { 63, 1, 1900, 9 }, { 88, 0, 1700, 11 }, { 117, 0.5, 1500, 13 }, { 155, -0.5, 1300, 16 }, { 205, -1, 1100, 20 }, { 270, -1.5, 950, 26 } }; // trunks and branches: many small soft scatterers
    static const Echo street[] = { { 45, 6, 4200, 9 }, { 95, 4, 3300, 14 }, { 170, 3, 2600, 22 }, { 300, 1, 1900, 34 } };
    static const Echo room[] = { { 5.2, 3, 4200, 3.0 }, { 9.4, 2.5, 3800, 4.0 }, { 14.7, 2, 3400, 5.0 }, { 22, 1, 3000, 6.0 } }; // soft, dark, smeared: no hard bright slaps that sound like metal
    static const Echo hall[] = { { 17, 6, 7000, 3.0 }, { 26, 5, 6500, 3.5 }, { 37, 5, 6000, 4.0 }, { 52, 4, 5500, 5.0 }, { 71, 3, 5000, 6.0 }, { 95, 2, 4500, 8.0 } };
    static const Echo hangar[] = { { 38, 7, 6500, 5 }, { 74, 6, 5500, 7 }, { 121, 5, 4800, 9 }, { 190, 4, 4200, 12 }, { 290, 3, 3600, 16 } };
    static const Echo tunnel[] = { { 55, 6, 3200, 12 }, { 140, 6, 2800, 16 }, { 235, 5, 2500, 20 }, { 350, 4, 2200, 26 }, { 480, 3, 1900, 32 }, { 640, 2, 1600, 40 }, { 820, 1, 1400, 50 } };
    static const Echo cave[] = { { 95, 3, 1800, 40 }, { 210, 3, 1500, 60 }, { 390, 2, 1200, 80 } };
    const Echo* src = field; int n = 0;
    switch (env)
    {
        case 0: src = field; n = (int) (sizeof(field) / sizeof(Echo)); break;
        case 1: src = forest; n = (int) (sizeof(forest) / sizeof(Echo)); break;
        case 2: src = street; n = (int) (sizeof(street) / sizeof(Echo)); break;
        case 3: src = room; n = (int) (sizeof(room) / sizeof(Echo)); break;
        case 4: src = hall; n = (int) (sizeof(hall) / sizeof(Echo)); break;
        case 5: src = hangar; n = (int) (sizeof(hangar) / sizeof(Echo)); break;
        case 6: src = tunnel; n = (int) (sizeof(tunnel) / sizeof(Echo)); break;
        default: src = cave; n = (int) (sizeof(cave) / sizeof(Echo)); break;
    }
    for (int i = 0; i < n; ++i) out[i] = src[i];
    return n;
}

// The diffuse field. White noise is cut into overlapping windows, every window is shaped in the frequency domain by
// the spectrum of the place (dark above 'corner') and by how far the sound has died by then (every frequency has its own
// decay time, smooth over frequency, so there is no band edge that could ring), and put back together.
// The two channels share the low frequencies and differ in the highs, as a real room does.
inline void diffuse(size_t len, double sr, double t0Ms, double riseMs, double rt1k, const double band[7], double corner,
                    uint64_t seed, std::vector<double>& outL, std::vector<double>& outR)
{
    const int N = 2048, hop = N / 4;
    Fft fft; fft.init(N);
    const size_t P = len + (size_t) (2 * N);
    off::Rng rl(seed * 2 + 1), rr(seed * 2 + 2);
    std::vector<float> nl(P), nr(P);
    for (size_t i = 0; i < P; ++i) { nl[i] = (float) rl.gauss(); nr[i] = (float) rr.gauss(); }
    std::vector<double> yl(P, 0.0), yr(P, 0.0), win((size_t) N);
    for (int i = 0; i < N; ++i) win[(size_t) i] = std::sin(off::kPi * ((double) i + 0.5) / (double) N);

    auto mult = [&](double f) // decay multiplier at frequency f: octave values, joined smoothly over log frequency
    {
        const double x = std::log2(std::max(f, 20.0) / 125.0);
        if (x <= 0.0) return band[0];
        if (x >= 6.0) return band[6] * std::min(1.0, 8000.0 / f);
        const int i = (int) x; const double fr = x - (double) i;
        const double s = fr * fr * (3.0 - 2.0 * fr);
        return band[i] * (1.0 - s) + band[i + 1] * s;
    };
    const int H = N / 2;
    std::vector<double> spec((size_t) H + 1), rhoK((size_t) H + 1), rtK((size_t) H + 1);
    for (int k = 0; k <= H; ++k)
    {
        const double f = std::max(1.0, (double) k * sr / (double) N);
        const double dark = std::pow(1.0 + (f / corner) * (f / corner), -0.75);       // darker above the corner
        const double hp = f * f / std::sqrt(f * f * f * f + 40.0 * 40.0 * 40.0 * 40.0); // nothing below ~40 Hz
        spec[(size_t) k] = dark * hp;
        rhoK[(size_t) k] = 0.15 + 0.75 / (1.0 + (f / 350.0) * (f / 350.0));           // lows shared, highs different
        rtK[(size_t) k] = std::max(0.05, rt1k * mult(f));
    }
    std::vector<Cpx> A((size_t) N), B((size_t) N);
    const double t0 = t0Ms * 0.001;
    for (size_t s = 0; s + (size_t) N <= P; s += (size_t) hop)
    {
        for (int i = 0; i < N; ++i)
        {
            A[(size_t) i].re = (float) (nl[s + (size_t) i] * win[(size_t) i]); A[(size_t) i].im = 0.0f;
            B[(size_t) i].re = (float) (nr[s + (size_t) i] * win[(size_t) i]); B[(size_t) i].im = 0.0f;
        }
        fft.transform(A.data(), false); fft.transform(B.data(), false);
        const double t = ((double) s + 0.5 * (double) N - (double) N) / sr - t0; // time of the window centre since the start
        const double td = std::max(0.0, t);
        for (int k = 0; k < N; ++k)
        {
            const int kk = k <= H ? k : N - k;
            const double rho = rhoK[(size_t) kk], other = std::sqrt(1.0 - rho * rho);
            const double g = spec[(size_t) kk] * std::pow(10.0, -3.0 * td / rtK[(size_t) kk]);
            const Cpx a = A[(size_t) k], b = B[(size_t) k];
            const float ar = (float) (a.re * g), ai = (float) (a.im * g);
            const float br = (float) ((rho * a.re + other * b.re) * g), bi = (float) ((rho * a.im + other * b.im) * g);
            A[(size_t) k].re = ar; A[(size_t) k].im = ai; B[(size_t) k].re = br; B[(size_t) k].im = bi;
        }
        fft.transform(A.data(), true); fft.transform(B.data(), true);
        for (int i = 0; i < N; ++i) { yl[s + (size_t) i] += A[(size_t) i].re * win[(size_t) i] * 0.5; yr[s + (size_t) i] += B[(size_t) i].re * win[(size_t) i] * 0.5; }
    }
    outL.assign(len, 0.0); outR.assign(len, 0.0);
    const double rs = std::max(1.0, riseMs) * 0.001 * sr;
    const size_t s0 = (size_t) (t0Ms * 0.001 * sr);
    for (size_t i = 0; i < len; ++i)
    {
        if (i < s0) continue;
        const double x = std::min(1.0, (double) (i - s0) / rs);
        const double r = 0.5 - 0.5 * std::cos(off::kPi * x);
        outL[i] = yl[i + (size_t) N] * r; outR[i] = yr[i + (size_t) N] * r;
    }
}

// One echo: noise, darkened by a steep low pass, with a soft start and a long soft decay. Placed so that its loudest part
// stands relDb above the diffuse field around it.
inline void addEcho(std::vector<double>& L, std::vector<double>& R, double sr, off::Rng& rng, const Echo& e, double pan,
                    const std::vector<double>& dl, const std::vector<double>& dr, double& endOut)
{
    const size_t t0 = (size_t) std::max(0.0, e.ms * 0.001 * sr);
    const double tau = std::max(0.0008, e.smear * 0.001);
    const size_t n = (size_t) (tau * sr * 7.0) + 32;
    if (t0 + n + 4 >= L.size()) return;
    off::BQ lp1[2], lp2[2], hp[2];
    for (int c = 0; c < 2; ++c) { lp1[c].set(0, e.fc, 0.6, sr); lp2[c].set(0, e.fc, 0.6, sr); hp[c].set(1, 140.0, 0.7071, sr); }
    const double ra = tau * 0.35 * sr;
    std::vector<double> bl(n), br(n);
    double e2 = 0, ePeak = 0;
    const double pl = std::cos((pan + 1.0) * off::kPi * 0.25), pr = std::sin((pan + 1.0) * off::kPi * 0.25);
    for (size_t i = 0; i < n; ++i)
    {
        const double common = rng.gauss(), il = rng.gauss(), ir = rng.gauss();
        const double xl = 0.6 * common + 0.8 * il, xr = 0.6 * common + 0.8 * ir;
        const double env = (1.0 - std::exp(-(double) i / ra)) * std::exp(-(double) i / (tau * sr));
        bl[i] = hp[0].process(lp2[0].process(lp1[0].process(xl))) * env * pl * 1.414;
        br[i] = hp[1].process(lp2[1].process(lp1[1].process(xr))) * env * pr * 1.414;
        if (i < (size_t) (tau * sr * 2.0)) e2 += bl[i] * bl[i] + br[i] * br[i];
    }
    ePeak = std::sqrt(e2 / (2.0 * std::max(1.0, tau * sr * 2.0)));
    // the diffuse field around it (the same window)
    double d2 = 0; const size_t w = (size_t) (tau * sr * 2.0) + 1;
    for (size_t i = 0; i < w && t0 + i < dl.size(); ++i) d2 += dl[t0 + i] * dl[t0 + i] + dr[t0 + i] * dr[t0 + i];
    const double dRms = std::sqrt(d2 / (2.0 * (double) w));
    const double target = std::max(dRms, 1e-9) * std::pow(10.0, e.relDb / 20.0);
    const double s = ePeak > 1e-12 ? target / ePeak : 0.0;
    for (size_t i = 0; i < n; ++i) { L[t0 + i] += bl[i] * s; R[t0 + i] += br[i] * s; }
    endOut = std::max(endOut, (double) (t0 + n));
}
} // namespace tailimpl

// shiftSamples: how many samples the tail has to be moved (the engine and the convolution each add a delay)
inline std::shared_ptr<PIR> buildTailIR(int env, float size, int variant, double sr, int shiftSamples, int micro = 0, double amt = 0.0)
{
    using namespace off;
    const TailEnv& E = tailEnv(env);
    const double z = std::min(1.0, std::max(0.0, (double) size));
    auto lerp = [z](double a, double b) { return a + (b - a) * z; };
    Rng rng((uint64_t) (variant * 7919 + env * 104729 + 17));
    Rng mr((uint64_t) (micro * 104729 + 977)); // copies of the same place: the same room, another throw of the dice
    const bool plain = variant == 0;
    auto jit = [&](double a) { return plain ? 1.0 : std::max(0.5, 1.0 + a * rng.gauss()); };
    auto mj = [&](double a) { return micro == 0 ? 1.0 : std::max(0.5, 1.0 + a * amt * mr.gauss()); };

    const double rt = lerp(E.rtA, E.rtB) * jit(0.06);
    const double ts = lerp(E.timeA, E.timeB);
    const double pre = std::max(3.0, lerp(E.preA, E.preB)); // the tail never starts earlier than 3 ms
    double band[7], maxRt = 0;
    for (int b = 0; b < 7; ++b) { band[b] = E.band[b] * mj(0.04); maxRt = std::max(maxRt, rt * band[b]); }
    const double corner = E.cornerHz * jit(0.12);
    const size_t len0 = (size_t) (std::min(7.2, pre * 0.001 + maxRt * 1.02 + 0.05) * sr);

    tailimpl::Echo ech[16];
    const int ne = tailimpl::echoTable(env, ech);
    double lastEnd = 0;
    for (int i = 0; i < ne; ++i) lastEnd = std::max(lastEnd, (pre + ech[i].ms * ts) * 0.001 * sr + ech[i].smear * 0.001 * sr * 7.0);
    const size_t len = std::min((size_t) (7.4 * sr), std::max(len0, (size_t) lastEnd + 64));

    std::vector<double> dL, dR;
    tailimpl::diffuse(len, sr, pre, E.riseMs, rt, band, corner, (uint64_t) (variant * 31337 + env * 7001 + 5 + micro * 4093), dL, dR);
    if (env == 0 || env == 1) // outdoors the roll is not even: it comes in lumps (ground, hills, trees), like distant thunder
    {
        Rng rr((uint64_t) (variant * 5011 + env * 977 + micro * 131 + 3));
        const double depth = env == 0 ? 0.55 : 0.40, hz = env == 0 ? 3.5 : 7.0;
        BQ lpc, lpl, lpr; lpc.set(0, hz, 0.7071, sr); lpl.set(0, hz, 0.7071, sr); lpr.set(0, hz, 0.7071, sr);
        const double nrm = std::sqrt(2.0 * hz / (sr * 0.5)) ; (void) nrm;
        std::vector<double> mc(len), ml(len), mrr(len);
        double sc = 0, sl = 0, sr2 = 0;
        for (size_t i = 0; i < len; ++i) { mc[i] = lpc.process(rr.gauss()); ml[i] = lpl.process(rr.gauss()); mrr[i] = lpr.process(rr.gauss()); sc += mc[i] * mc[i]; }
        const double k = 1.0 / std::sqrt(std::max(1e-12, sc / (double) len)); (void) sl; (void) sr2;
        for (size_t i = 0; i < len; ++i)
        {
            const double a = 0.8 * mc[i] * k + 0.45 * ml[i] * k, b = 0.8 * mc[i] * k + 0.45 * mrr[i] * k;
            dL[i] *= std::exp(depth * std::max(-2.0, std::min(2.0, a))) / 1.2;
            dR[i] *= std::exp(depth * std::max(-2.0, std::min(2.0, b))) / 1.2;
        }
    }
    std::vector<double> L(dL), R(dR);
    // the echoes; no two are evenly spaced, and with another variant they move a little
    double endMax = 0;
    for (int i = 0; i < ne; ++i)
    {
        tailimpl::Echo e = ech[i];
        e.ms = pre + e.ms * ts * jit(0.08) * mj(0.03);
        e.relDb += (plain ? 0.0 : 1.5 * rng.bi()) + 1.0 * amt * (micro == 0 ? 0.0 : mr.bi());
        e.smear *= ts;
        tailimpl::addEcho(L, R, sr, rng, e, 0.6 * rng.bi(), dL, dR, endMax);
    }

    double eAll = 0;
    for (size_t i = 0; i < len; ++i) eAll += L[i] * L[i] + R[i] * R[i];
    // loudness of every place: the same total energy (a longer place is not louder), then a small trim
    const double norm = eAll > 0 ? std::sqrt(2.0 / eAll) * dbToGain(E.trimDb) : 0.0;
    std::vector<float> Lf(len), Rf(len);
    // a soft end so the tail never stops with a click
    const size_t fade = std::max<size_t>(16, len / 25);
    for (size_t i = 0; i < len; ++i)
    {
        float g = (float) norm;
        if (i >= len - fade) g *= 0.5f + 0.5f * std::cos((float) off::kPi * (float) (i - (len - fade)) / (float) fade);
        Lf[i] = (float) L[i] * g; Rf[i] = (float) R[i] * g;
    }
    // the engine and the convolution each delay the sound: put the tail back where it belongs
    if (shiftSamples > 0) { Lf.insert(Lf.begin(), (size_t) shiftSamples, 0.0f); Rf.insert(Rf.begin(), (size_t) shiftSamples, 0.0f); }
    else if (shiftSamples < 0)
    {
        const size_t d = std::min(len, (size_t) (-shiftSamples));
        Lf.erase(Lf.begin(), Lf.begin() + (long) d); Rf.erase(Rf.begin(), Rf.begin() + (long) d);
    }
#ifdef SGI_DUMP_IR
    gDumpL = Lf; gDumpR = Rf;
#endif
    return makePIR(Lf, Rf);
}
} // namespace sgi
