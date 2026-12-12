#pragma once
// The TAIL: for every place (environment) an impulse response is made from physical ingredients, off the audio thread:
//  - the separate reflections of that place (tree line, building slap, walls, tunnel flutter ...), each one a short
//    burst of noise (a real reflection is smeared and darker than the source), not a bare click
//  - a dense, diffuse late field: noise that dies away with its own decay time in every octave band
// The shot is then run through it by the partitioned convolution (PConv.h). A noise based response has no ringing
// modes, so it cannot sound metallic the way a small feedback delay network can.
#include <algorithm>
#include <cmath>
#include <memory>
#include <vector>
#include "OfflineDsp.h"
#include "PConv.h"

namespace sgi
{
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
};

inline const TailEnv& tailEnv(int i)
{
    static const TailEnv e[kNumEnv] = {
        /* FIELD  */ { 0.30f, 1.10f, { 0.9f, 1.0f, 1.0f, 0.85f, 0.55f, 0.32f, 0.16f }, 14, 40, 0.8f, 1.6f, 0.0f, 40, 0.0f },
        /* FOREST */ { 0.45f, 1.50f, { 0.8f, 0.9f, 1.0f, 0.85f, 0.6f, 0.35f, 0.18f }, 6, 16, 0.8f, 1.5f, -4.0f, 18, 0.0f },
        /* STREET */ { 0.60f, 2.00f, { 0.9f, 1.0f, 1.0f, 0.95f, 0.8f, 0.55f, 0.35f }, 9, 24, 0.7f, 1.7f, -8.0f, 26, 0.0f },
        /* ROOM   */ { 0.20f, 0.75f, { 1.1f, 1.05f, 1.0f, 0.9f, 0.72f, 0.5f, 0.32f }, 3.2f, 6.0f, 0.7f, 1.5f, -6.0f, 6, 0.0f },
        /* HALL   */ { 1.20f, 3.60f, { 1.25f, 1.15f, 1.0f, 0.9f, 0.7f, 0.5f, 0.3f }, 16, 38, 0.8f, 1.6f, -5.0f, 24, 0.0f },
        /* HANGAR */ { 2.00f, 6.00f, { 1.0f, 1.0f, 1.0f, 1.0f, 0.9f, 0.72f, 0.5f }, 14, 30, 0.8f, 1.6f, -6.0f, 14, 0.0f },
        /* TUNNEL */ { 1.80f, 5.00f, { 1.3f, 1.2f, 1.0f, 0.8f, 0.6f, 0.42f, 0.28f }, 10, 26, 0.8f, 1.6f, -7.0f, 16, 0.0f },
        /* CAVE   */ { 2.60f, 7.00f, { 1.15f, 1.1f, 1.0f, 0.7f, 0.45f, 0.28f, 0.16f }, 20, 60, 0.8f, 1.5f, -3.0f, 45, 0.0f },
    };
    return e[i < 0 ? 0 : (i >= kNumEnv ? kNumEnv - 1 : i)];
}

namespace tailimpl
{
struct Ir
{
    std::vector<double> l, r;
    double sr = 48000;
    size_t maxEnd = 0; // where the last reflection stops
    void ensure(size_t n) { if (l.size() < n) { l.resize(n, 0.0); r.resize(n, 0.0); } }

    // one reflection: a burst of noise with a sharp start and a soft decay, darker the farther it came
    void burst(off::Rng& rng, double tMs, double gain, double pan, double smearMs, double lpHz, double lateMs = 0.0)
    {
        const size_t t0 = (size_t) std::max(0.0, tMs * 0.001 * sr);
        const size_t n = (size_t) (smearMs * 0.001 * sr * 6.0) + 24;
        ensure(t0 + n + 4);
        maxEnd = std::max(maxEnd, t0 + n);
        const double a = 1.0 - std::exp(-2.0 * off::kPi * lpHz / sr);
        const double decay = std::exp(-1.0 / (std::max(0.0001, smearMs * 0.001) * sr));
        const double rise = std::exp(-1.0 / (0.00045 * sr + lateMs * 0.001 * sr));
        const double pl = std::cos((pan + 1.0) * off::kPi * 0.25), pr = std::sin((pan + 1.0) * off::kPi * 0.25);
        double zl = 0, zr = 0, env = 1.0, att = 0.0;
        double e2 = 0;
        std::vector<double> bl(n), br(n);
        for (size_t i = 0; i < n; ++i)
        {
            att = 1.0 - (1.0 - att) * rise;
            const double common = rng.gauss(), il = rng.gauss(), ir = rng.gauss();
            zl += a * ((0.55 * common + 0.83 * il) - zl);
            zr += a * ((0.55 * common + 0.83 * ir) - zr);
            const double e = env * att;
            bl[i] = zl * e; br[i] = zr * e;
            e2 += bl[i] * bl[i] + br[i] * br[i];
            env *= decay;
        }
        const double s = e2 > 1e-12 ? gain / std::sqrt(e2 * 0.5) : 0.0;
        for (size_t i = 0; i < n; ++i) { l[t0 + i] += bl[i] * s * pl * 1.414; r[t0 + i] += br[i] * s * pr * 1.414; }
    }
};
} // namespace tailimpl

// shiftSamples: how many samples the tail has to be moved (the engine and the convolution each add a delay)
inline std::shared_ptr<PIR> buildTailIR(int env, float size, int variant, double sr, int shiftSamples, int micro = 0, double amt = 0.0)
{
    using namespace off;
    const TailEnv& E = tailEnv(env);
    const double z = std::min(1.0, std::max(0.0, (double) size));
    auto lerp = [z](double a, double b) { return a + (b - a) * z; };
    Rng rng((uint64_t) (variant * 7919 + env * 104729 + 17));
    const bool plain = variant == 0;
    auto jit = [&](double a) { return plain ? 1.0 : std::max(0.5, 1.0 + a * rng.gauss()); };
    auto jpan = [&](double def) { return plain ? def : std::min(1.0, std::max(-1.0, rng.bi() * 0.9)); };

    const double rt = lerp(E.rtA, E.rtB);
    const double ts = lerp(E.timeA, E.timeB);
    const double pre = std::max(3.0, lerp(E.preA, E.preB)); // the tail never starts earlier than 3 ms
    double rtBand[7], maxRt = 0;
    Rng mr((uint64_t) (micro * 104729 + 977)); // copies of the same place: the same room, another throw of the dice
    for (int b = 0; b < 7; ++b) { rtBand[b] = std::max(0.05, rt * E.band[b] * (micro == 0 ? 1.0 : std::max(0.8, 1.0 + 0.04 * amt * mr.gauss()))); maxRt = std::max(maxRt, rtBand[b]); }
    const double maxSec = 7.2;
    const double lenSec = std::min(maxSec, pre * 0.001 + maxRt * 1.02 + 0.05);
    const size_t len0 = (size_t) (lenSec * sr);

    tailimpl::Ir er; er.sr = sr; er.ensure(len0 + 8192);
    // ------------------------------------------------ the separate reflections of the place
    switch (env)
    {
        case 0: // FIELD: open ground. Faint ground scatter, then a few soft echoes from tree lines and hills far away
        {
            er.burst(rng, pre, 0.45, jpan(0.0), 22 * jit(0.2), 4200);
            for (int i = 0; i < 4; ++i)
                er.burst(rng, (110 + 150 * i + 40 * rng.uni()) * ts, std::pow(10.0, (-4.0 - 3.2 * i) / 20.0), jpan(i % 2 ? 0.5 : -0.5),
                         (28 + 9 * i) * jit(0.2), 2600 - 380 * i);
            break;
        }
        case 1: // FOREST: lots of soft scatter from trunks and leaves; no distinct echo
        {
            const int n = 30;
            for (int i = 0; i < n; ++i)
            {
                const double u = (double) i / (n - 1);
                const double t = pre + (8.0 * std::pow(22.0, u) + 3.0 * rng.uni()) * ts;
                const double g = std::pow(10.0, (-3.0 - 11.0 * u + 2.5 * rng.bi()) / 20.0);
                er.burst(rng, t, g, jpan(rng.bi() * 0.9), (6 + 12 * u) * jit(0.2), 3800 - 2000 * u);
            }
            break;
        }
        case 2: // STREET: side walls early, then the slap echo from the buildings across, repeating and fading
        {
            for (int i = 0; i < 5; ++i)
                er.burst(rng, pre + (4 + 11.0 * i + 4 * rng.uni()) * ts, std::pow(10.0, (-5.0 - 2.5 * i) / 20.0), jpan(i % 2 ? 0.7 : -0.7),
                         2.6 * jit(0.2), 7200 - 500 * i);
            const double round = (95.0 + 80.0 * rng.uni()) * ts;
            for (int k = 1; k <= 5; ++k)
                er.burst(rng, pre + round * k, std::pow(10.0, (-3.0 - 5.0 * (k - 1)) / 20.0), jpan(k % 2 ? -0.4 : 0.4),
                         (6 + 2.5 * k) * jit(0.15), 6800 - 900 * k);
            er.burst(rng, pre + round * 0.63, std::pow(10.0, -9.0 / 20.0), jpan(0.6), 9 * jit(0.2), 5200);
            break;
        }
        case 3: // ROOM: dense early reflections of a small room
        {
            const double base[9] = { 0.0, 1.6, 3.9, 6.3, 9.4, 13.2, 17.9, 23.7, 30.5 };
            for (int i = 0; i < 9; ++i)
                er.burst(rng, pre + base[i] * ts * jit(0.04), std::pow(10.0, (-3.0 - 1.3 * i) / 20.0), jpan(i % 2 ? 0.65 : -0.65),
                         1.6 * jit(0.2), 9500 - 600 * i);
            break;
        }
        case 4: // HALL: smooth, wider spaced early reflections
        {
            for (int i = 0; i < 10; ++i)
                er.burst(rng, pre + (4.0 + 9.2 * i + 4.0 * rng.uni()) * ts, std::pow(10.0, (-3.5 - 1.2 * i) / 20.0), jpan(i % 2 ? 0.7 : -0.7),
                         (3.5 + 0.4 * i) * jit(0.15), 7000 - 400 * i);
            break;
        }
        case 5: // HANGAR: big hard walls, strong slap echoes and a lot of early density
        {
            for (int i = 0; i < 8; ++i)
                er.burst(rng, pre + (3.0 + 5.5 * i + 3 * rng.uni()) * ts, std::pow(10.0, (-4.5 - 1.1 * i) / 20.0), jpan(i % 2 ? 0.6 : -0.6),
                         2.2 * jit(0.2), 10000 - 450 * i);
            const double step = (42.0 + 18.0 * rng.uni()) * ts;
            for (int k = 1; k <= 5; ++k)
                er.burst(rng, pre + step * k * (1.0 + 0.07 * rng.bi()), std::pow(10.0, (-3.0 - 3.6 * k) / 20.0), jpan(k % 2 ? 0.5 : -0.5),
                         (4.5 + 1.0 * k) * jit(0.15), 9500 - 700 * k);
            break;
        }
        case 6: // TUNNEL: a flutter echo bouncing between the two walls / ends, getting darker each time
        {
            const double period = lerp(78.0, 190.0) * jit(0.05);
            for (int k = 1; k <= 14; ++k)
                er.burst(rng, pre + period * k, std::pow(10.0, (-2.5 - 2.4 * k) / 20.0), (k & 1) ? -0.45 : 0.45,
                         (3.2 + 0.9 * k) * jit(0.1), 8200 * std::pow(0.86, k));
            for (int i = 0; i < 7; ++i)
                er.burst(rng, pre + (2.0 + 5.0 * i + 2.0 * rng.uni()) * ts, std::pow(10.0, (-5.0 - 1.4 * i) / 20.0), jpan(i % 2 ? 0.6 : -0.6),
                         2.4 * jit(0.2), 8500 - 500 * i);
            break;
        }
        default: // CAVE: a few very dark, long, distant echoes and heavy soft scatter
        {
            const double t[6] = { 62, 150, 245, 365, 505, 690 };
            for (int i = 0; i < 6; ++i)
                er.burst(rng, pre + t[i] * ts * jit(0.05), std::pow(10.0, (-4.5 - 2.6 * i) / 20.0), jpan(i % 2 ? 0.55 : -0.55),
                         (22 + 6 * i) * jit(0.15), 2600 - 260 * i);
            for (int i = 0; i < 16; ++i)
                er.burst(rng, pre + (10.0 + 330.0 * rng.uni()) * ts, std::pow(10.0, (-9.0 - 6.0 * rng.uni()) / 20.0), jpan(rng.bi() * 0.8),
                         (14 + 14 * rng.uni()) * jit(0.1), 3000);
            break;
        }
    }
    // the response is never cut in the middle of a reflection
    const size_t len = std::min(std::max(len0, er.maxEnd + 16), (size_t) (7.4 * sr));
    er.ensure(len + 8192);
    // ------------------------------------------------ the diffuse late field, octave band by octave band
    std::vector<double> lateL(len + 8192, 0.0), lateR(len + 8192, 0.0);
    {
        const double split[6] = { 177, 354, 707, 1414, 2828, 5657 };
        for (int ch = 0; ch < 2; ++ch)
        {
            std::vector<double>& out = ch == 0 ? lateL : lateR;
            Rng nr((uint64_t) (variant * 31337 + env * 7001 + ch * 99991 + 5 + micro * 4093));
            std::vector<double> rest(len);
            for (size_t i = 0; i < len; ++i) rest[i] = nr.gauss();
            const size_t t0 = (size_t) (pre * 0.001 * sr);
            const double tau = std::max(1.0, (double) E.riseMs) * 0.001 * sr;
            for (int b = 0; b < 7; ++b)
            {
                std::vector<double> band(len);
                if (b < 6)
                {
                    BQ f1, f2; f1.set(0, split[b], 0.7071, sr); f2.set(0, split[b], 0.7071, sr);
                    for (size_t i = 0; i < len; ++i) { band[i] = f2.process(f1.process(rest[i])); rest[i] -= band[i]; }
                }
                else band = rest;
                const double dec = std::pow(10.0, -3.0 / (rtBand[b] * sr)); // -60 dB after rtBand seconds (amplitude)
                double env = 1.0;
                for (size_t i = t0; i < len; ++i)
                {
                    const double rise = 1.0 - std::exp(-(double) (i - t0) / tau);
                    out[i] += band[i] * env * rise;
                    env *= dec;
                }
            }
        }
    }
    // ------------------------------------------------ mix: reflections + late field
    double eEr = 0, eLate = 0;
    for (size_t i = 0; i < len; ++i) { eEr += er.l[i] * er.l[i] + er.r[i] * er.r[i]; eLate += lateL[i] * lateL[i] + lateR[i] * lateR[i]; }
    const double wantLate = std::max(1e-9, eEr) * std::pow(10.0, E.lateDb / 10.0);
    const double sLate = eLate > 0 ? std::sqrt(wantLate / eLate) : 0.0;
    std::vector<float> L(len), R(len);
    double eAll = 0;
    for (size_t i = 0; i < len; ++i)
    {
        const double a = er.l[i] + lateL[i] * sLate, b = er.r[i] + lateR[i] * sLate;
        L[i] = (float) a; R[i] = (float) b; eAll += a * a + b * b;
    }
    // loudness of every place: the same total energy (a longer place is not louder), then a small trim
    const double norm = eAll > 0 ? std::sqrt(2.0 / eAll) * dbToGain(E.trimDb) : 0.0;
    // a soft end so the tail never stops with a click
    const size_t fade = std::max<size_t>(16, len / 25);
    for (size_t i = 0; i < len; ++i)
    {
        float g = (float) norm;
        if (i >= len - fade) g *= 0.5f + 0.5f * std::cos((float) off::kPi * (float) (i - (len - fade)) / (float) fade);
        L[i] *= g; R[i] *= g;
    }
    // the engine and the convolution each delay the sound: put the tail back where it belongs
    if (shiftSamples > 0) { L.insert(L.begin(), (size_t) shiftSamples, 0.0f); R.insert(R.begin(), (size_t) shiftSamples, 0.0f); }
    else if (shiftSamples < 0)
    {
        const size_t d = std::min(len, (size_t) (-shiftSamples));
        L.erase(L.begin(), L.begin() + (long) d); R.erase(R.begin(), R.begin() + (long) d);
    }
    return makePIR(L, R);
}
} // namespace sgi
