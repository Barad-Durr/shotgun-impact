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
    float rhoLo;           // how alike the two ears stay in the highs (0 = completely different)
};

inline const TailEnv& tailEnv(int i)
{
    static const TailEnv e[kNumEnv] = {
        /* FIELD  */ { 0.22f, 0.80f, { 0.90f, 1.25f, 1.25f, 1.00f, 0.75f, 0.50f, 0.45f }, 10, 25, 0.9f, 1.8f, -1.0f, 90, 0.0f, 1200, 0.28f },
        /* FOREST */ { 0.28f, 0.95f, { 0.80f, 1.10f, 1.20f, 0.95f, 0.70f, 0.45f, 0.30f }, 8, 20, 0.8f, 1.6f, -1.0f, 60, 0.0f, 1100, 0.18f },
        /* STREET */ { 0.60f, 2.00f, { 0.90f, 1.10f, 1.20f, 1.02f, 0.88f, 0.70f, 0.52f }, 9, 24, 0.7f, 1.7f, -8.0f, 16, 0.0f, 3000, 0.28f },
        /* ROOM   */ { 0.16f, 0.60f, { 1.15f, 1.10f, 1.00f, 0.90f, 0.74f, 0.52f, 0.32f }, 4.0f, 8.0f, 0.8f, 1.6f, -6.0f, 4, 0.0f, 3500, 0.32f },
        /* HALL   */ { 1.20f, 3.60f, { 1.25f, 1.15f, 1.0f, 0.88f, 0.68f, 0.48f, 0.28f }, 16, 38, 0.8f, 1.6f, -5.0f, 24, 0.0f, 3500, 0.15f },
        /* HANGAR */ { 2.00f, 6.00f, { 1.0f, 1.0f, 1.0f, 0.95f, 0.8f, 0.6f, 0.4f }, 14, 30, 0.8f, 1.6f, -6.0f, 14, 0.0f, 4500, 0.15f },
        /* TUNNEL */ { 1.80f, 5.00f, { 1.3f, 1.2f, 1.0f, 0.78f, 0.55f, 0.36f, 0.2f }, 10, 26, 0.8f, 1.6f, -7.0f, 16, 0.0f, 2200, 0.15f },
        /* CAVE   */ { 2.60f, 7.00f, { 1.15f, 1.1f, 1.0f, 0.68f, 0.4f, 0.22f, 0.12f }, 20, 60, 0.8f, 1.5f, -3.0f, 45, 0.0f, 1100, 0.15f },
    };
    return e[i < 0 ? 0 : (i >= kNumEnv ? kNumEnv - 1 : i)];
}

namespace tailimpl
{
struct Echo { double ms, relDb, fc, smear; }; // when, how far above the diffuse field around it (dB), how dark, how smeared

inline int echoTable(int env, Echo* out)
{
    static const Echo field[] = { { 90, 3.0, 1100, 25 } }; // the ground and the nearest edge of the field; the far echoes are made for the chosen length
    static const Echo forest[] = { { 28, 1, 2200, 6 }, { 41, 0.5, 2000, 7 }, { 63, 1, 1900, 9 }, { 88, 0, 1700, 11 }, { 117, 0.5, 1500, 13 }, { 155, -0.5, 1300, 16 }, { 205, -1, 1100, 20 }, { 270, -1.5, 950, 26 } }; // trunks and branches: many small soft scatterers
    static const Echo street[] = { { 45, 4, 4200, 9 }, { 95, 3, 3300, 14 }, { 170, 2, 2600, 22 }, { 300, 1, 1900, 34 } };
    static const Echo room[] = { { 0, 0, 1000, 1 } };   // none: a small room is a dense cluster of soft reflections (see Cluster)
    static const Echo hall[] = { { 0, 0, 1000, 1 } };
    static const Echo hangar[] = { { 0, 0, 1000, 1 } };
    static const Echo tunnel[] = { { 55, 6, 3200, 12 }, { 140, 6, 2800, 16 }, { 235, 5, 2500, 20 }, { 350, 4, 2200, 26 }, { 480, 3, 1900, 32 }, { 640, 2, 1600, 40 }, { 820, 1, 1400, 50 } };
    static const Echo cave[] = { { 95, 3, 1800, 40 }, { 210, 3, 1500, 60 }, { 390, 2, 1200, 80 } };
    const Echo* src = field; int n = 0;
    switch (env)
    {
        case 0: src = field; n = 0; break;
        case 1: src = forest; n = 0; break;
        case 2: src = street; n = 0; break;
        case 3: src = room; n = 0; break;
        case 4: src = hall; n = 0; break;
        case 5: src = hangar; n = 0; break;
        case 6: src = tunnel; n = (int) (sizeof(tunnel) / sizeof(Echo)); break;
        default: src = cave; n = (int) (sizeof(cave) / sizeof(Echo)); break;
    }
    for (int i = 0; i < n; ++i) out[i] = src[i];
    return n;
}

// decay multiplier at frequency f: octave values, joined smoothly over log frequency
inline double bandMult(const double band[7], double f)
{
    const double x = std::log2(std::max(f, 20.0) / 125.0);
    if (x <= 0.0) return band[0];
    if (x >= 6.0) return band[6] * std::min(1.0, 8000.0 / f);
    const int i = (int) x; const double fr = x - (double) i;
    const double s = fr * fr * (3.0 - 2.0 * fr);
    return band[i] * (1.0 - s) + band[i + 1] * s;
}
inline double fieldSpec(double f, double corner)
{
    const double dark = std::pow(1.0 + (f / corner) * (f / corner), -0.75);       // darker above the corner
    const double x3 = f * f * f / (140.0 * 140.0 * 140.0), hp = x3 / std::sqrt(1.0 + x3 * x3); // little below ~90 Hz (outdoors the lowest octave is weaker than the mids)
    return dark * hp;
}
// LENGTH: the decay time scale (the 1 kHz decay time) for which the whole tail has fallen by 50 dB after 'seconds'
inline double solveRt(double sr, double corner, const double band[7], double seconds)
{
    const int N = 2048, H = N / 2;
    std::vector<double> w2((size_t) H + 1), sh((size_t) H + 1);
    for (int k = 1; k <= H; ++k)
    {
        const double f = std::max(1.0, (double) k * sr / (double) N), s = fieldSpec(f, corner);
        w2[(size_t) k] = s * s; sh[(size_t) k] = bandMult(band, f);
    }
    double e0 = 0; for (int k = 1; k <= H; ++k) e0 += w2[(size_t) k];
    double lo = 0.02, hi = 80.0;
    for (int it = 0; it < 40; ++it)
    {
        const double r = std::sqrt(lo * hi);
        double e = 0;
        for (int k = 1; k <= H; ++k) e += w2[(size_t) k] * std::pow(10.0, -6.0 * seconds / std::max(0.05, r * sh[(size_t) k]));
        if (e / e0 > 1e-5) hi = r; else lo = r; // still louder than -50 dB after that time: it has to decay faster
    }
    return std::sqrt(lo * hi);
}

// A dense cluster of soft early reflections (walls, floor, ceiling). Many small soft taps instead of a few strong ones:
// a few strong echoes only 5-20 ms apart make a comb filter, and a comb is exactly the "metal" sound of a bad small room.
struct Cluster { int count; double t0, t1, db0, db1, fc, sm0, sm1; };
inline Cluster clusterOf(int env)
{
    switch (env)
    {
        case 2: return { 10, 22, 260, 3.5, -1.0, 3900, 5.5, 22 };    // street
        case 3: return { 20, 2, 40, 2.0, -3.0, 4800, 0.8, 2.6 }; // room
        case 4: return { 18, 8, 120, 3.0, -1.0, 5500, 1.5, 6 };  // hall
        case 5: return { 24, 12, 210, 4.0, 0.0, 5200, 2, 10 };   // hangar
        default: return { 0, 0, 0, 0, 0, 1000, 1, 1 };
    }
}

// Smooths the fine spectral roughness of the response: a noise response has random peaks and dips (about +-6 dB) in its
// spectrum, and in a short, dense tail those peaks are what the ear takes for a metallic ring. Each frequency is pulled a
// part of the way (a = 0 none, 1 completely) to the 1/6-octave average of its neighbours; the phase stays as it is.
inline void smoothSpectrum(std::vector<double>& x, double sr, double a)
{
    if (a <= 0.0 || x.size() < 64) return;
    int N = 1024; while ((size_t) N < x.size() + 8192) N <<= 1;
    Fft fft; fft.init(N);
    std::vector<Cpx> c((size_t) N);
    for (size_t i = 0; i < x.size(); ++i) c[i].re = (float) x[i];
    fft.transform(c.data(), false);
    const int H = N / 2;
    std::vector<double> cum((size_t) H + 2, 0.0);
    for (int k = 0; k <= H; ++k) cum[(size_t) k + 1] = cum[(size_t) k] + (double) c[(size_t) k].re * c[(size_t) k].re + (double) c[(size_t) k].im * c[(size_t) k].im;
    const double df = sr / (double) N, r = std::pow(2.0, 1.0 / 12.0);
    for (int k = 1; k <= H; ++k)
    {
        const double f = (double) k * df;
        if (f < 60.0 || f > 0.45 * sr) continue;
        const int lo = std::max(1, (int) std::floor(f / r / df)), hi = std::min(H, (int) std::ceil(f * r / df));
        const double trend = (cum[(size_t) hi + 1] - cum[(size_t) lo]) / (double) (hi - lo + 1);
        const double p = (double) c[(size_t) k].re * c[(size_t) k].re + (double) c[(size_t) k].im * c[(size_t) k].im + 1e-30;
        const double g = std::pow(trend / p, 0.5 * a);
        const float gf = (float) std::min(8.0, std::max(0.125, g));
        c[(size_t) k].re *= gf; c[(size_t) k].im *= gf;
        if (k < H) { c[(size_t) (N - k)].re *= gf; c[(size_t) (N - k)].im *= gf; }
    }
    fft.transform(c.data(), true);
    for (size_t i = 0; i < x.size(); ++i) x[i] = c[i].re;
}
// the same, but separately for the early part, the middle and the late part of the response (each of them has its own
// spectrum, and each of them is what the ear hears at that moment); the parts are joined with smooth cross-fades
inline void smoothSegmented(std::vector<double>& x, double sr, double a)
{
    if (a <= 0.0) return;
    const double edge[3][2] = { { 0.15, 0.30 }, { 0.60, 1.00 }, { 1e9, 1e9 } };
    auto fadeOut = [&](size_t i, int s) // 1 before the first edge, then falls to 0 at the second
    {
        const double t = (double) i / sr;
        if (t <= edge[s][0]) return 1.0;
        if (t >= edge[s][1]) return 0.0;
        return 0.5 + 0.5 * std::cos(off::kPi * (t - edge[s][0]) / (edge[s][1] - edge[s][0]));
    };
    std::vector<double> sum(x.size(), 0.0), seg(x.size());
    for (int s = 0; s < 3; ++s)
    {
        bool any = false;
        for (size_t i = 0; i < x.size(); ++i)
        {
            const double lo = s == 0 ? 1.0 : 1.0 - fadeOut(i, s - 1);       // fades in after the previous part
            const double hi = s == 2 ? 1.0 : fadeOut(i, s);                   // and out before the next
            seg[i] = x[i] * lo * hi * (s == 0 ? 1.0 : 1.0);
            if (seg[i] != 0.0) any = true;
        }
        if (!any) continue;
        // only the stretch that holds the part is transformed (the rest is zero)
        size_t a0 = 0, a1 = x.size();
        while (a0 < a1 && seg[a0] == 0.0) ++a0;
        while (a1 > a0 && seg[a1 - 1] == 0.0) --a1;
        std::vector<double> part(seg.begin() + (long) a0, seg.begin() + (long) a1);
        if (s == 0) smoothSpectrum(part, sr, a); // only the early part: smoothing a long part would smear its decay over time
        for (size_t i = 0; i < part.size(); ++i) sum[a0 + i] += part[i];
    }
    x = sum;
}
inline double smoothAmount(int env)
{
    static const double a[kNumEnv] = { 0.25, 0.30, 0.40, 0.60, 0.50, 0.50, 0.30, 0.30 }; // field, forest, street, room, hall, hangar, tunnel, cave
    return a[env < 0 ? 0 : env >= kNumEnv ? kNumEnv - 1 : env];
}

// The diffuse field. White noise is cut into overlapping windows, every window is shaped in the frequency domain by
// the spectrum of the place (dark above 'corner') and by how far the sound has died by then (every frequency has its own
// decay time, smooth over frequency, so there is no band edge that could ring), and put back together.
// The two channels share the low frequencies and differ in the highs, as a real room does.
inline void diffuse(size_t len, double sr, double t0Ms, double riseMs, double rt1k, const double band[7], double corner, double rhoLo,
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

    auto mult = [&](double f) { return bandMult(band, f); };
    const int H = N / 2;
    std::vector<double> spec((size_t) H + 1), rhoK((size_t) H + 1), rtK((size_t) H + 1);
    for (int k = 0; k <= H; ++k)
    {
        const double f = std::max(1.0, (double) k * sr / (double) N);
        spec[(size_t) k] = fieldSpec(f, corner);
        rhoK[(size_t) k] = rhoLo + (0.90 - rhoLo) / (1.0 + std::pow(f / 450.0, 1.6)); // lows shared, highs less so (as measured in open-air recordings)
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
                    const std::vector<double>& dl, const std::vector<double>& dr, double& endOut, size_t refStart = 0)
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
    double d2 = 0; const size_t w = (size_t) (tau * sr * 2.0) + 1, rs = std::max(t0, refStart); // not inside the build-up of the field
    for (size_t i = 0; i < w && rs + i < dl.size(); ++i) d2 += dl[rs + i] * dl[rs + i] + dr[rs + i] * dr[rs + i];
    const double dRms = std::sqrt(d2 / (2.0 * (double) w));
    const double target = std::max(dRms, 1e-9) * std::pow(10.0, e.relDb / 20.0);
    const double s = ePeak > 1e-12 ? target / ePeak : 0.0;
    for (size_t i = 0; i < n; ++i) { L[t0 + i] += bl[i] * s; R[t0 + i] += br[i] * s; }
    endOut = std::max(endOut, (double) (t0 + n));
}
} // namespace tailimpl

// shiftSamples: how many samples the tail has to be moved (the engine and the convolution each add a delay)
// size: how big the place is (distance of the walls, so when the first reflections come); length: 0..1 = a tail of 1 ... 5 s
inline std::shared_ptr<PIR> buildTailIR(int env, float size, float length, int variant, double sr, int shiftSamples, int micro = 0, double amt = 0.0)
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

    const double Tlen = 1.0 + 4.0 * std::min(1.0, std::max(0.0, (double) length));
    const double ts = lerp(E.timeA, E.timeB);
    const double pre = std::max(3.0, lerp(E.preA, E.preB)); // the tail never starts earlier than 3 ms
    double band[7], maxBand = 0;
    for (int b = 0; b < 7; ++b) { band[b] = E.band[b] * mj(0.04); maxBand = std::max(maxBand, band[b]); }
    const double corner = E.cornerHz * jit(0.12);
    const double rt = tailimpl::solveRt(sr, corner, band, std::max(0.3, Tlen - pre * 0.001)) * jit(0.04); // the decay that gives exactly that length
    const size_t len0 = (size_t) (std::min(7.4, pre * 0.001 + Tlen * 1.12 + 0.05) * sr);
    (void) maxBand;

    tailimpl::Echo ech[16];
    const int ne = tailimpl::echoTable(env, ech);
    double lastEnd = 0;
    for (int i = 0; i < ne; ++i) lastEnd = std::max(lastEnd, (pre + ech[i].ms * ts) * 0.001 * sr + ech[i].smear * 0.001 * sr * 7.0);
    const size_t len = std::min((size_t) (7.4 * sr), std::max(len0, (size_t) lastEnd + 64));

    std::vector<double> dL, dR;
    tailimpl::diffuse(len, sr, pre, E.riseMs, rt, band, corner, E.rhoLo, (uint64_t) (variant * 31337 + env * 7001 + 5 + micro * 4093), dL, dR);
    if (env <= 2) // outdoors the energy comes back in broad, soft swells (ground, hills, trees, houses), never as single knocks:
    {             // one smooth gain curve, the same for both ears, so nothing jumps from one ear to the other
        const int m = env == 0 ? 3 + (int) std::lround(Tlen) : env == 1 ? 2 + (int) std::lround(0.6 * Tlen) : 3;
        const double a0 = env == 0 ? 1.0 : env == 1 ? 0.30 : 0.36;
        std::vector<double> g(len, 1.0);
        for (int i = 0; i < m; ++i)
        {
            const double u = ((double) i + 0.2 + 0.6 * rng.uni()) / (double) m;
            const double tc = (pre * 0.001 + Tlen * (0.10 + 0.72 * u)) * mj(0.03), sg = Tlen * (0.045 + 0.07 * u) * (0.8 + 0.4 * rng.uni());
            const double amp = a0 * (1.0 - 0.6 * u) * (0.7 + 0.6 * rng.uni());
            const size_t a = (size_t) std::max(0.0, (tc - 4.0 * sg) * sr), b = std::min(len, (size_t) ((tc + 4.0 * sg) * sr));
            for (size_t k = a; k < b; ++k) { const double x = ((double) k / sr - tc) / sg; g[k] += amp * std::exp(-0.5 * x * x); }
        }
        for (size_t k = 0; k < len; ++k) { dL[k] *= g[k]; dR[k] *= g[k]; }
    }
    if (env <= 2) // rolling thunder: outdoors the low end of the shot comes back from far hills, tree lines and houses as
    {             // broad rumbles that swell and fade (rise fast, fall slowly), low and soft, never as a single knock.
                  // How much of it there is changes from variant to variant: from a calm tail to a big roll.
        const double u0 = plain ? 0.5 : rng.uni();
        const double amtR = (env == 0 ? 0.55 + 1.0 * u0 : env == 1 ? 0.35 + 0.55 * u0 : 0.30 + 0.50 * u0) * mj(0.10);
        const double fLp = env == 0 ? 420.0 : env == 1 ? 320.0 : 600.0;
        // the level of the field around each moment (80 ms windows), so a roll always sits relative to the tail
        const size_t W = (size_t) (0.08 * sr);
        std::vector<double> ref(len, 0.0);
        {
            std::vector<double> pw(len + 1, 0.0);
            for (size_t k = 0; k < len; ++k) pw[k + 1] = pw[k] + 0.5 * (dL[k] * dL[k] + dR[k] * dR[k]);
            for (size_t k = 0; k < len; ++k) { const size_t a = k > W / 2 ? k - W / 2 : 0, b = std::min(len, k + W / 2); ref[k] = std::sqrt((pw[b] - pw[a]) / (double) std::max<size_t>(1, b - a)); }
        }
        // the shape: a few rumbles, more of them in a longer tail
        const int m = (env == 0 ? 2 : 1) + (int) std::lround((env == 0 ? 0.8 : 0.5) * Tlen * (0.6 + 0.8 * (plain ? 0.5 : rng.uni())));
        std::vector<double> gl(len, 0.0), gr(len, 0.0);
        for (int i = 0; i < m; ++i)
        {
            const double u = ((double) i + 0.15 + 0.7 * rng.uni()) / (double) m;
            const double tc = pre * 0.001 + Tlen * (0.06 + 0.70 * u) * mj(0.04);
            const double w = (0.18 + 0.30 * rng.uni()) * (0.7 + 0.5 * Tlen / 3.0), wr = 0.35 * w;
            const double amp = (0.7 + 0.6 * rng.uni()) * (1.0 - 0.35 * u), pan = 0.15 * rng.bi();
            const size_t a = (size_t) std::max(0.0, (tc - 3.5 * wr) * sr), b = std::min(len, (size_t) ((tc + 3.5 * w) * sr));
            for (size_t k = a; k < b; ++k)
            {
                const double x = (double) k / sr - tc, sg = x < 0.0 ? wr : w, v = amp * std::exp(-0.5 * (x / sg) * (x / sg));
                gl[k] += v * (1.0 + pan); gr[k] += v * (1.0 - pan);
            }
        }
        // the rumble itself: low noise, mostly the same in both ears, with a slow grain inside (thunder is never smooth)
        off::BQ l1[2], l2[2], h1[2], gm;
        for (int c = 0; c < 2; ++c) { l1[c].set(0, fLp, 0.7071, sr); l2[c].set(0, fLp * 1.2, 0.7071, sr); h1[c].set(1, 40.0, 0.7071, sr); }
        gm.set(0, 7.0, 0.7071, sr);
        Rng nr((uint64_t) (variant * 6151 + env * 307 + micro * 89 + 3));
        std::vector<double> xl(len), xr(len), gr8(len);
        double el = 0, er = 0, eg = 0;
        for (size_t k = 0; k < len; ++k)
        {
            const double c = nr.gauss(), il = nr.gauss(), ir = nr.gauss();
            xl[k] = h1[0].process(l2[0].process(l1[0].process(0.85 * c + 0.45 * il)));
            xr[k] = h1[1].process(l2[1].process(l1[1].process(0.85 * c + 0.45 * ir)));
            gr8[k] = gm.process(nr.gauss());
            el += xl[k] * xl[k]; er += xr[k] * xr[k]; eg += gr8[k] * gr8[k];
        }
        const double nl = 1.0 / std::sqrt(el / (double) len + 1e-30), nrm = 1.0 / std::sqrt(er / (double) len + 1e-30), ng = 1.0 / std::sqrt(eg / (double) len + 1e-30);
        for (size_t k = 0; k < len; ++k)
        {
            const double grain = std::max(0.2, 1.0 + 0.45 * gr8[k] * ng);
            dL[k] += xl[k] * nl * gl[k] * ref[k] * amtR * grain * 1.3;
            dR[k] += xr[k] * nrm * gr[k] * ref[k] * amtR * grain * 1.3;
        }
    }
    std::vector<double> L(dL), R(dR);
    // the echoes; no two are evenly spaced, and with another variant they move a little
    double endMax = 0;
    const size_t refStart = (size_t) ((pre + E.riseMs * 1.5) * 0.001 * sr);
    const double lenMs = 1000.0 * (double) len / sr;
    {
        const tailimpl::Cluster c = tailimpl::clusterOf(env);
        for (int i = 0; i < c.count; ++i)
        {
            const double u = ((double) i + rng.uni()) / (double) c.count;
            tailimpl::Echo e;
            e.ms = pre + (c.t0 + (c.t1 - c.t0) * std::pow(u, 0.8)) * ts * mj(0.03);
            e.relDb = c.db0 + (c.db1 - c.db0) * u + 1.2 * rng.bi();
            e.fc = c.fc * (1.0 - 0.3 * u); e.smear = (c.sm0 + (c.sm1 - c.sm0) * u) * ts;
            tailimpl::addEcho(L, R, sr, rng, e, (env == 3 || env == 2 ? 0.35 : 0.9) * rng.bi(), dL, dR, endMax, refStart);
        }
    }
    for (int i = 0; i < ne; ++i)
    {
        tailimpl::Echo e = ech[i];
        e.ms = pre + e.ms * ts * jit(0.08) * mj(0.03);
        e.relDb += (plain ? 0.0 : 1.5 * rng.bi()) + 1.0 * amt * (micro == 0 ? 0.0 : mr.bi());
        e.smear *= ts;
        tailimpl::addEcho(L, R, sr, rng, e, 0.6 * rng.bi(), dL, dR, endMax, refStart);
    }

    tailimpl::smoothSegmented(L, sr, tailimpl::smoothAmount(env));
    tailimpl::smoothSegmented(R, sr, tailimpl::smoothAmount(env));
    { // the smoothing may leave a little before the start: nothing may sound before the first reflection
        const size_t z = (size_t) (std::max(0.0, pre - 2.0) * 0.001 * sr);
        for (size_t i = 0; i < z && i < len; ++i) { const double x = (double) i / (double) std::max<size_t>(1, z); const double g2 = x * x; L[i] *= g2; R[i] *= g2; }
    }
    if (env <= 2) // outdoors the far reflections come over long paths through the air: the start of the tail is dull and
    {             // the highs grow in slowly, so the shot's crack never comes back as a hard slap ("bullet on a steel wall")
        const double g0 = env == 0 ? 0.22 : env == 1 ? 0.28 : 0.45, rampMs = env == 0 ? 220.0 : env == 1 ? 170.0 : 110.0;
        const size_t a0 = (size_t) (pre * 0.001 * sr), n = (size_t) (rampMs * 0.001 * sr);
        off::BQ lp[2]; lp[0].set(0, 1100.0, 0.7071, sr); lp[1].set(0, 1100.0, 0.7071, sr);
        for (size_t i = 0; i < std::min(len, a0 + n + 1); ++i)
        {
            const double lo = lp[0].process(L[i]), ro = lp[1].process(R[i]);
            const double u = i < a0 ? 0.0 : std::min(1.0, (double) (i - a0) / (double) n);
            const double g = g0 + (1.0 - g0) * (0.5 - 0.5 * std::cos(off::kPi * u));
            L[i] = lo + (L[i] - lo) * g; R[i] = ro + (R[i] - ro) * g;
        }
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
