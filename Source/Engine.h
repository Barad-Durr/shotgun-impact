#pragma once
// Shotgun Impact: sound engine (plain C++, no JUCE).
// Finds each gunshot by itself, adds layers (punch, kick, crack, body, tail), moves the whole
// thing away (distance), glues it and keeps it under the ceiling.
#include <algorithm>
#include <array>
#include <atomic>
#include <cmath>
#include <cstdint>
#include <memory>
#include <vector>

namespace sgi
{
constexpr float kPi = 3.14159265358979f;
enum Layer { LPunch = 0, LKick, LCrack, LBody, LTail, NumLayers };
constexpr int kNumEnv = 8;
inline const char* envName(int i)
{
    static const char* n[kNumEnv] = { "FIELD", "FOREST", "STREET", "ROOM", "HALL", "HANGAR", "TUNNEL", "CAVE" };
    return n[i < 0 ? 0 : (i >= kNumEnv ? kNumEnv - 1 : i)];
}
// how the 0..1 EQ knobs turn into Hz and dB (the editor draws the same curve)
namespace fxmap
{
inline float lowHz(float x) { return 20.0f * std::pow(100.0f, x); }     // 20 Hz ... 2 kHz
inline float highHz(float x) { return 200.0f * std::pow(100.0f, x); }   // 200 Hz ... 20 kHz
inline float bellHz(float x) { return 40.0f * std::pow(400.0f, x); }    // 40 Hz ... 16 kHz
inline float bellDb(float x) { return (x - 0.5f) * 36.0f; }             // -18 ... +18 dB
constexpr float kBellQ = 1.0f, kCutQ = 0.7071f;
} // namespace fxmap
constexpr int kBins = 400; // result screen: 400 bins x 4 ms = 1.6 s

struct Sample // a loaded user sound, already at the host sample rate, normalised to peak 1
{
    std::vector<float> l, r;
    int onset = 0;
    bool stereo = false;
    int size() const { return (int) l.size(); }
};

struct Params
{
    float punch = 0.5f, kick = 0.5f, kickTune = 0.4f;
    float crack = 0.4f, crackBright = 0.5f, crackWidth = 0.5f;
    float body = 0.4f, bodyWidth = 0.5f;
    float tail = 0.3f, tailSize = 0.5f, tailWidth = 0.5f;
    float distance = 0.0f, glue = 0.3f, mix = 1.0f;
    struct LayerFx // what every layer gets after it is made: drive, then low cut, one bell, high cut
    {
        float low = 0.0f, high = 1.0f, freq = 0.5f, gain = 0.5f, drive = 0.0f; // 0..1, see fxmap
        bool solo = false, mute = false;
        bool eqOn = true, driveOn = true; // switches: the EQ and the DRIVE can be taken out of the chain
    } fx[NumLayers];
    int var[NumLayers] = { 0, 0, 0, 0, 0 }; // which synth variant each layer uses (0 = the first one)
    int tailEnv = 0;                        // where the shot happens (see kEnvName)
    int exportLayer = -1;                   // >= 0: output only this one layer (used to save it as a WAV file)
};

namespace dsp
{
inline float clampf(float v, float a, float b) { return v < a ? a : (v > b ? b : v); }

struct Rng
{
    uint32_t s = 22222u;
    float next()
    {
        s = s * 1664525u + 1013904223u;
        return (float) (s >> 8) * (1.0f / 8388608.0f) - 1.0f;
    }
};

struct OnePole
{
    float a = 0.0f, z = 0.0f;
    void setFc(float fc, float sr) { a = 1.0f - std::exp(-2.0f * kPi * fc / sr); }
    float lp(float x) { z += a * (x - z); return z; }
};

struct Biquad
{
    float b0 = 1, b1 = 0, b2 = 0, a1 = 0, a2 = 0, z1 = 0, z2 = 0;
    // type 0 = low pass, 1 = high pass, 2 = band pass
    void set(int type, float fc, float q, float sr)
    {
        fc = std::min(fc, 0.45f * sr);
        const float w = 2.0f * kPi * fc / sr, cs = std::cos(w), sn = std::sin(w), al = sn / (2.0f * q);
        float B0, B1, B2;
        if (type == 0) { B0 = (1 - cs) * 0.5f; B1 = 1 - cs; B2 = B0; }
        else if (type == 1) { B0 = (1 + cs) * 0.5f; B1 = -(1 + cs); B2 = B0; }
        else { B0 = al; B1 = 0; B2 = -al; }
        const float A0 = 1 + al;
        b0 = B0 / A0; b1 = B1 / A0; b2 = B2 / A0; a1 = -2 * cs / A0; a2 = (1 - al) / A0;
    }
    float process(float x)
    {
        const float y = b0 * x + z1;
        z1 = b1 * x - a1 * y + z2;
        z2 = b2 * x - a2 * y;
        return y;
    }
    void clear() { z1 = z2 = 0; }
    void setPeak(float fc, float q, float gainDb, float sr)
    {
        fc = std::min(fc, 0.45f * sr);
        const float A = std::pow(10.0f, gainDb / 40.0f), w = 2.0f * kPi * fc / sr, cs = std::cos(w), al = std::sin(w) / (2.0f * q);
        const float A0 = 1 + al / A;
        b0 = (1 + al * A) / A0; b1 = -2 * cs / A0; b2 = (1 - al * A) / A0; a1 = -2 * cs / A0; a2 = (1 - al / A) / A0;
    }
    // size of the response at frequency f (in dB), for drawing
    float magDb(float f, float sr) const
    {
        const float w = 2.0f * kPi * f / sr;
        const float c1 = std::cos(w), s1 = std::sin(w), c2 = std::cos(2 * w), s2 = std::sin(2 * w);
        const float nr = b0 + b1 * c1 + b2 * c2, ni = -(b1 * s1 + b2 * s2);
        const float dr = 1 + a1 * c1 + a2 * c2, di = -(a1 * s1 + a2 * s2);
        return 10.0f * std::log10(std::max(1e-12f, (nr * nr + ni * ni) / std::max(1e-12f, dr * dr + di * di)));
    }
};

struct Allpass1 // first order all-pass (used to spread a mono sound a little)
{
    float g = 0.6f, x1 = 0, y1 = 0;
    float process(float x)
    {
        const float y = -g * x + x1 + g * y1;
        x1 = x; y1 = y;
        return y;
    }
};

struct Decorrelator
{
    Allpass1 a[3];
    Decorrelator() { a[0].g = 0.62f; a[1].g = -0.55f; a[2].g = 0.7f; }
    float process(float x) { return a[2].process(a[1].process(a[0].process(x))); }
    void clear() { for (auto& p : a) p.x1 = p.y1 = 0; }
};

struct DelayLine
{
    std::vector<float> buf;
    int pos = 0;
    void resize(int n) { buf.assign((size_t) std::max(1, n), 0.0f); pos = 0; }
    float read() const { return buf[(size_t) pos]; }
    void write(float x) { buf[(size_t) pos] = x; if (++pos >= (int) buf.size()) pos = 0; }
    void clear() { std::fill(buf.begin(), buf.end(), 0.0f); pos = 0; }
    // read a point 'd' samples back (1 <= d < size), fractional
    float tap(float d) const
    {
        const int n = (int) buf.size();
        float rp = (float) pos - d;
        while (rp < 0) rp += (float) n;
        const int i0 = (int) rp, i1 = (i0 + 1) % n;
        const float f = rp - (float) i0;
        return buf[(size_t) (i0 % n)] * (1 - f) + buf[(size_t) i1] * f;
    }
};

struct EnvPreset
{
    float t60a, t60b;       // decay time at SIZE 0 / 1 (seconds)
    float lenA, lenB;       // scale of the delay lines
    float dampA, dampB;     // high-frequency damping (Hz)
    float preA, preB;       // gap before the reflections start (ms)
    float erGain;           // how loud the separate reflections are
    float erA, erB;         // time scale of the separate reflections
    float outGain;
    int nEr;
    float er[6];            // reflection times (ms)
};

inline const EnvPreset& envPreset(int i)
{
    static const EnvPreset p[kNumEnv] = {
        /* FIELD  */ { 0.25f, 0.9f, 1.2f, 2.4f, 3500, 1800, 18, 70, 0.35f, 0.7f, 1.8f, 0.55f, 3, { 95, 160, 230, 0, 0, 0 } },
        /* FOREST */ { 0.5f, 1.7f, 0.8f, 1.5f, 2600, 1300, 6, 22, 0.5f, 0.8f, 1.5f, 0.8f, 6, { 11, 17, 26, 38, 52, 71 } },
        /* STREET */ { 0.6f, 2.0f, 0.8f, 1.8f, 5500, 3500, 12, 45, 0.75f, 0.6f, 1.8f, 0.9f, 4, { 38, 76, 118, 160, 0, 0 } },
        /* ROOM   */ { 0.18f, 0.7f, 0.3f, 0.7f, 6500, 4500, 1, 6, 0.8f, 0.7f, 1.4f, 1.0f, 6, { 4.5f, 7.5f, 11, 15, 21, 29 } },
        /* HALL   */ { 1.1f, 3.2f, 1.2f, 2.3f, 5500, 3000, 14, 32, 0.6f, 0.8f, 1.5f, 1.0f, 6, { 23, 37, 52, 70, 93, 121 } },
        /* HANGAR */ { 1.8f, 5.0f, 1.8f, 2.6f, 7500, 4500, 18, 42, 0.85f, 0.8f, 1.4f, 1.0f, 4, { 47, 83, 121, 167, 0, 0 } },
        /* TUNNEL */ { 1.4f, 3.8f, 1.4f, 2.6f, 6000, 3500, 8, 26, 1.0f, 0.7f, 1.5f, 0.95f, 6, { 40, 80, 120, 160, 200, 240 } },
        /* CAVE   */ { 2.4f, 6.5f, 1.8f, 2.6f, 3600, 1800, 22, 60, 0.6f, 0.8f, 1.5f, 0.9f, 5, { 35, 62, 97, 141, 189, 0 } },
    };
    return p[i < 0 ? 0 : (i >= kNumEnv ? kNumEnv - 1 : i)];
}

// 8-line feedback delay network + separate early reflections. One place (environment), its size
// and a "variant" number (a different set of reflections of the same place).
struct Reverb
{
    static constexpr int N = 8;
    DelayLine dl[N], pre, ap1, ap2;
    OnePole damp[N];
    float g[N] = {};
    float sgn[N] = { 1, -1, 1, 1, -1, 1, -1, -1 };
    float sr = 48000;
    const float lensMs[N] = { 29.7f, 37.1f, 41.1f, 43.7f, 53.9f, 61.3f, 67.7f, 73.1f };
    float lenCur[N] = {}, lenTgt[N] = {}, lenJit[N] = {};
    float preCur = 0, preTgt = 0;
    float erCur[6] = {}, erTgt[6] = {}, erJit[6] = {}, erGn[6] = {}, erPan[6] = {};
    float t60 = 1.0f, dampHz = 6000.0f, erGainNow = 0.5f, outGain = 1.0f;
    int curEnv = -1, curVar = -1, nEr = 0, maxLen = 0, tick = 0;

    void prepare(float sampleRate)
    {
        sr = sampleRate;
        maxLen = (int) (0.26f * sr);
        for (auto& d : dl) d.resize(maxLen + 4);
        pre.resize((int) (0.7f * sr));
        ap1.resize((int) (0.0053f * sr) + 2);
        ap2.resize((int) (0.0079f * sr) + 2);
        for (auto& d : damp) { d = OnePole(); d.setFc(6000.0f, sr); }
        curEnv = curVar = -1;
        setup(0, 0.5f, 0, true);
        refresh();
    }

    static float hashf(uint32_t& s) { s = s * 1664525u + 1013904223u; return (float) (s >> 8) * (1.0f / 8388608.0f) - 1.0f; }

    void setup(int env, float size, int variant, bool snap = false)
    {
        const EnvPreset& P = envPreset(env);
        if (env != curEnv || variant != curVar)
        {
            curEnv = env; curVar = variant;
            uint32_t s = (uint32_t) (variant * 2654435761u) + (uint32_t) env * 97531u + 12345u;
            const bool plain = variant == 0;
            for (int i = 0; i < N; ++i) { lenJit[i] = plain ? 1.0f : 1.0f + 0.14f * hashf(s); sgn[i] = plain ? (i == 0 || i == 2 || i == 3 || i == 5 ? 1.0f : -1.0f) : (hashf(s) > 0 ? 1.0f : -1.0f); }
            for (int k = 0; k < 6; ++k)
            {
                erJit[k] = plain ? 1.0f : 1.0f + 0.18f * hashf(s);
                erGn[k] = plain ? 1.0f : 1.0f + 0.3f * hashf(s);
                erPan[k] = plain ? ((k & 1) ? 0.6f : -0.6f) : 0.9f * hashf(s);
            }
        }
        const float z = clampf(size, 0.0f, 1.0f);
        auto lerp = [z](float a, float b) { return a + (b - a) * z; };
        t60 = lerp(P.t60a, P.t60b);
        dampHz = lerp(P.dampA, P.dampB);
        erGainNow = P.erGain;
        outGain = P.outGain;
        nEr = P.nEr;
        const float ls = lerp(P.lenA, P.lenB), es = lerp(P.erA, P.erB);
        for (int i = 0; i < N; ++i)
            lenTgt[i] = clampf(lensMs[i] * 0.001f * sr * ls * lenJit[i], 16.0f, (float) (maxLen - 4));
        preTgt = lerp(P.preA, P.preB) * 0.001f * sr;
        for (int k = 0; k < nEr; ++k)
            erTgt[k] = clampf(P.er[k] * 0.001f * sr * es * erJit[k], 8.0f, (float) pre.buf.size() - 8.0f);
        if (snap)
        {
            for (int i = 0; i < N; ++i) lenCur[i] = lenTgt[i];
            preCur = preTgt;
            for (int k = 0; k < 6; ++k) erCur[k] = erTgt[k];
        }
    }

    void refresh() // decay gains follow the (gliding) line lengths
    {
        for (int i = 0; i < N; ++i)
        {
            g[i] = std::pow(10.0f, -3.0f * (lenCur[i] / sr) / std::max(0.05f, t60));
            damp[i].setFc(dampHz, sr);
        }
    }

    void clear()
    {
        for (auto& d : dl) d.clear();
        pre.clear(); ap1.clear(); ap2.clear();
        for (auto& d : damp) d.z = 0;
    }

    void process(float in, float& outL, float& outR)
    {
        if ((++tick & 63) == 0) refresh();
        const float k = 0.0004f;
        for (int i = 0; i < N; ++i) lenCur[i] += k * (lenTgt[i] - lenCur[i]);
        preCur += k * (preTgt - preCur);
        for (int e = 0; e < nEr; ++e) erCur[e] += k * (erTgt[e] - erCur[e]);

        pre.write(in);
        float x = pre.tap(std::max(1.0f, preCur)) * 0.5f;
        {
            const float o = ap1.read(); const float v = x + 0.6f * o; ap1.write(v); x = o - 0.6f * v;
        }
        {
            const float o = ap2.read(); const float v = x + 0.6f * o; ap2.write(v); x = o - 0.6f * v;
        }
        float y[N], f[N];
        for (int i = 0; i < N; ++i) { y[i] = dl[i].tap(lenCur[i]); f[i] = damp[i].lp(y[i]) * g[i]; }
        for (int h = 1; h < N; h <<= 1)
            for (int i = 0; i < N; i += h << 1)
                for (int j = i; j < i + h; ++j) { const float a = f[j], b = f[j + h]; f[j] = a + b; f[j + h] = a - b; }
        const float sc = 0.35355339f;
        for (int i = 0; i < N; ++i) dl[i].write(x * sgn[i] * 0.35f + f[i] * sc);
        float oL = (y[0] - y[1] + y[2] - y[3] + y[4] - y[5] + y[6] - y[7]) * 0.35f;
        float oR = (y[0] + y[1] - y[2] - y[3] + y[4] + y[5] - y[6] - y[7]) * 0.35f;
        // separate reflections (walls, trees, buildings), spread over left and right
        float eL = 0, eR = 0;
        for (int e = 0; e < nEr; ++e)
        {
            const float v = pre.tap(erCur[e]) * erGn[e] * (1.0f / (1.0f + 0.35f * (float) e)) * ((e & 2) ? -1.0f : 1.0f);
            eL += v * (1.0f - erPan[e]) * 0.5f; eR += v * (1.0f + erPan[e]) * 0.5f;
        }
        outL = (oL * 1.5f + eL * erGainNow * 0.8f) * outGain;
        outR = (oR * 1.5f + eR * erGainNow * 0.8f) * outGain;
    }
};
} // namespace dsp

class Engine
{
public:
    // ---- read by the editor ----
    std::array<std::array<std::atomic<float>, kBins>, 6> bins {}; // 0..4 layers, 5 = the shot itself
    std::atomic<int> shotCount { 0 };
    std::atomic<float> grDb { 0.0f };

    Engine() { for (auto& b : bins) for (auto& v : b) v.store(0.0f, std::memory_order_relaxed); }

    void prepare(double sampleRate)
    {
        sr = (float) sampleRate;
        LA = std::max(16, (int) std::lround(0.005 * sampleRate));
        limLA = std::max(8, (int) std::lround(0.0015 * sampleRate));
        const int dryLen = LA + limLA + 4;
        for (int c = 0; c < 2; ++c)
        {
            shotD[c].resize(LA + 2);
            dryD[c].resize(dryLen);
            distD[c].resize((int) (0.36f * sr) + 8);
            apA[c].resize((int) (0.0073f * sr) + 2);
            apB[c].resize((int) (0.0119f * sr) + 2);
        }
        lpShot.assign((size_t) LA, 0.0f);
        tgtRing.assign((size_t) limLA + 1, 1.0f);
        avgRing.assign((size_t) limLA + 1, 1.0f);
        limDelay[0].resize(limLA + 2);
        limDelay[1].resize(limLA + 2);
        reverb.prepare(sr);
        binLen = std::max(1, (int) std::lround(0.004 * sampleRate));
        holdDecay = std::exp(-1.0f / (0.04f * sr));
        lastDecay = std::exp(-1.0f / (0.5f * sr));
        fastHist.assign((size_t) std::max(8, (int) std::lround(0.002 * sampleRate)), 0.0f);
        reset();
    }

    void reset()
    {
        for (int c = 0; c < 2; ++c) { shotD[c].clear(); dryD[c].clear(); distD[c].clear(); apA[c].clear(); apB[c].clear(); limDelay[c].clear(); }
        reverb.clear();
        for (auto& l : voices) for (auto& v : l) v.on = false;
        fastEnv = slowEnv = 0; lockout = 0; pending = false; holdLvl = 0; lastPk = 0; std::fill(fastHist.begin(), fastHist.end(), 0.0f); fhPos = 0;
        std::fill(tgtRing.begin(), tgtRing.end(), 1.0f);
        std::fill(avgRing.begin(), avgRing.end(), 1.0f);
        tgtPos = avgPos = 0; avgSum = (float) avgRing.size();
        envC = 0; compG = 1; recActive = false;
        for (auto& f : fxs) { for (int c = 0; c < 2; ++c) { f.hp[c].clear(); f.bell[c].clear(); f.lp[c].clear(); } f.gate = 1; f.hpOn = f.bellOn = f.lpOn = false; }
        shotGate = 1.0f;
        tsFast = tsSlow = 0; distLp[0] = distLp[1] = distLp[2] = distLp[3] = 0; dlySm = 0;
        for (auto& d : dec) d.clear();
        lpDet = dsp::OnePole(); lpDet.setFc(180.0f, sr);
    }

    int latency() const { return LA + limLA; }

    // Sounds loaded by the user. nullptr = use the built-in synth for that layer.
    void setSample(int layer, std::shared_ptr<const Sample> s) { smp[layer] = std::move(s); }
    bool hasSample(int layer) const { return smp[layer] != nullptr; }

    void process(float* L, float* R, int n, const Params& p)
    {
        for (int i = 0; i < n; ++i)
        {
            const float inL = L[i], inR = R[i];
            const float m = 0.5f * (inL + inR);

            // ---- find the shot ----
            const float am = std::fabs(m);
            fastEnv = am > fastEnv ? am : fastEnv * relF;
            slowEnv += (am > slowEnv ? atS : relS) * (am - slowEnv);
            if (lockout > 0) --lockout;
            const float lpm = lpDet.lp(m);
            // a new shot is a clear jump above what the last shot has fallen to
            // (the reference only sees the level from 2 ms ago, so a rising edge can still be caught)
            const float lagged = fastHist[(size_t) fhPos];
            fastHist[(size_t) fhPos] = fastEnv;
            if (++fhPos >= (int) fastHist.size()) fhPos = 0;
            holdLvl = std::max(holdLvl * holdDecay, lagged);
            lastPk *= lastDecay;
            if (!pending && lockout == 0 && fastEnv > 0.012f && fastEnv > slowEnv * 2.0f && fastEnv > holdLvl * 1.6f && fastEnv > lastPk * 0.5f)
            {
                pending = true; pendCnt = LA + 1; pk = 0; pIdx = 0; lockout = (int) (0.025f * sr);
            }
            if (pending)
            {
                pk = std::max(pk, am);
                if (pIdx < LA) lpShot[(size_t) pIdx++] = lpm;
                if (--pendCnt <= 0) { fire(std::max(pk, 0.02f), p); lastPk = std::max(pk, 0.02f); pending = false; }
            }

            // ---- the shot, delayed by the look-ahead ----
            shotD[0].write(inL); shotD[1].write(inR);
            dryD[0].write(inL); dryD[1].write(inR);
            float sL = shotD[0].tap((float) (LA + 1)), sR = shotD[1].tap((float) (LA + 1));
            const float dryL = dryD[0].tap((float) (LA + limLA + 1)), dryR = dryD[1].tap((float) (LA + limLA + 1));

            // smoothed controls
            sDist += 0.0015f * (p.distance - sDist);
            sGlue += 0.002f * (p.glue - sGlue);
            sMix += 0.002f * (p.mix - sMix);
            sWc += 0.002f * (p.crackWidth - sWc);
            sWb += 0.002f * (p.bodyWidth - sWb);
            sWt += 0.002f * (p.tailWidth - sWt);

            // ---- PUNCH on the shot itself (only when the built-in punch is used) ----
            if (!smp[LPunch] && p.punch > 0.001f)
            {
                const float a = 0.5f * (std::fabs(sL) + std::fabs(sR));
                const float pv = p.var[LPunch] == 0 ? 1.0f : 0.55f + 0.9f * (float) std::fmod((double) p.var[LPunch] * 0.6180339887, 1.0); // each punch variant hits a little differently
                tsFast += (a > tsFast ? 0.07f : 0.0035f * pv) * (a - tsFast);
                tsSlow += (a > tsSlow ? 0.0035f : 0.0005f) * (a - tsSlow);
                const float r = tsFast / (tsSlow + 1e-4f);
                const float boost = dsp::clampf((r - 1.0f) * 0.5f, 0.0f, 1.5f);
                const float gP = 1.0f + p.punch * 0.9f * boost * pv;
                sL *= gP; sR *= gP;
            }

            // ---- layers ----
            float lay[NumLayers][2] = {};
            for (int ly = 0; ly < LTail; ++ly)
                for (auto& v : voices[ly])
                    if (v.on) { float vl = 0, vr = 0; renderVoice(v, ly, vl, vr); lay[ly][0] += vl; lay[ly][1] += vr; }
            // tail: user sound, or the built-in reverb fed by the shot
            float tl = 0, tr = 0;
            for (auto& v : voices[LTail])
                if (v.on) { float vl = 0, vr = 0; renderVoice(v, LTail, vl, vr); tl += vl; tr += vr; }
            if (!smp[LTail])
            {
                if ((++envTick & 31) == 1) reverb.setup(p.tailEnv, p.tailSize, p.var[LTail]);
                float rl = 0, rr = 0;
                reverb.process(0.5f * (sL + sR), rl, rr);
                const float gT = p.tail * 3.5f;
                tl = rl * gT; tr = rr * gT;
            }
            lay[LTail][0] = tl; lay[LTail][1] = tr;

            // width per layer (mid/side)
            applyWidth(lay[LCrack], sWc, 0);
            applyWidth(lay[LBody], sWb, 1);
            applyWidth(lay[LTail], sWt, 2);

            // ---- drive, EQ, solo / mute for every layer ----
            if ((++fxTick & 15) == 0) updateFxCoefs(p);
            for (int k = 0; k < NumLayers; ++k) fxLayer(k, p.fx[k], lay[k]);

            // ---- display ----
            if (recActive)
            {
                const int bi = recPos / binLen;
                if (bi >= kBins) recActive = false;
                else
                {
                    for (int k = 0; k < NumLayers; ++k)
                    {
                        const float a = std::max(std::fabs(lay[k][0]), std::fabs(lay[k][1]));
                        if (a > bins[(size_t) k][(size_t) bi].load(std::memory_order_relaxed)) bins[(size_t) k][(size_t) bi].store(a, std::memory_order_relaxed);
                    }
                    const float a = std::max(std::fabs(sL), std::fabs(sR));
                    if (a > bins[5][(size_t) bi].load(std::memory_order_relaxed)) bins[5][(size_t) bi].store(a, std::memory_order_relaxed);
                    ++recPos;
                }
            }

            // ---- solo / mute (soft, no clicks); with a solo on, the original shot is silent too ----
            bool anySolo = false;
            for (int k = 0; k < NumLayers; ++k) anySolo = anySolo || p.fx[k].solo;
            shotGate += 0.004f * ((anySolo ? 0.0f : 1.0f) - shotGate);
            sL *= shotGate; sR *= shotGate;
            for (int k = 0; k < NumLayers; ++k)
            {
                const float tg = (!p.fx[k].mute && (!anySolo || p.fx[k].solo)) ? 1.0f : 0.0f;
                fxs[k].gate += 0.004f * (tg - fxs[k].gate);
                lay[k][0] *= fxs[k].gate; lay[k][1] *= fxs[k].gate;
            }

            // ---- sum, DISTANCE ----
            float dL = sL, dR = sR;
            for (int k = 0; k < NumLayers; ++k) { dL += lay[k][0]; dR += lay[k][1]; }
            if (p.exportLayer >= 0 && p.exportLayer < NumLayers) { dL = lay[p.exportLayer][0]; dR = lay[p.exportLayer][1]; }
            float wL = dL, wR = dR, tL = lay[LTail][0], tR = lay[LTail][1];
            distance(wL, wR, tL, tR, sDist);

            // ---- GLUE + safety limiter ----
            glueLimit(wL, wR, sGlue);

            L[i] = wL * sMix + dryL * (1.0f - sMix);
            R[i] = wR * sMix + dryR * (1.0f - sMix);
        }
    }

private:
    struct Voice
    {
        bool on = false;
        int age = 0, life = 0;
        float amp = 1, sign = 1, f0 = 50, tau = 0.08f, phase = 0, bright = 0.5f, rate = 1, fadeTau = 0;
        float k[6] = { 1, 1, 1, 1, 1, 1 }; // per-variant shape of the built-in sounds
        double pos = 0;
        dsp::Biquad bq[6];
        float dcx[2] = { 0, 0 }, dcy[2] = { 0, 0 }; // removes any DC / sub-bass drift from the short synth bursts
        dsp::Rng rng;
        std::shared_ptr<const Sample> s;
        float tiltZ[2] = { 0, 0 };
        dsp::Decorrelator dc;
    };

    float sr = 48000;
    int LA = 240, limLA = 72, binLen = 192;
    // detector
    float fastEnv = 0, slowEnv = 0, relF = 0.9985f, atS = 0.0004f, relS = 0.0006f;
    int lockout = 0, pendCnt = 0, pIdx = 0;
    bool pending = false;
    float holdLvl = 0, holdDecay = 0.9995f, lastPk = 0, lastDecay = 0.99996f;
    std::vector<float> fastHist;
    int fhPos = 0;
    float pk = 0;
    std::vector<float> lpShot;
    dsp::OnePole lpDet;
    // delays
    dsp::DelayLine shotD[2], dryD[2], distD[2], apA[2], apB[2], limDelay[2];
    dsp::Reverb reverb;
    // voices
    std::array<std::array<Voice, 6>, NumLayers> voices;
    std::shared_ptr<const Sample> smp[NumLayers];
    dsp::Rng seedRng;
    dsp::Decorrelator dec[3];
    float sDist = 0, sGlue = 0.3f, sMix = 1, sWc = 0.5f, sWb = 0.5f, sWt = 0.5f;
    float tsFast = 0, tsSlow = 0;
    int envTick = 0;
    struct FxState
    {
        dsp::Biquad hp[2], bell[2], lp[2];
        float sLow = 0, sHigh = 1, sFreq = 0.5f, sGain = 0.5f, sDrive = 0, gate = 1;
        bool hpOn = false, bellOn = false, lpOn = false;
    } fxs[NumLayers];
    float shotGate = 1.0f;
    int fxTick = 0;
    // distance state
    float distLp[4] = { 0, 0, 0, 0 };
    float dlySm = 0;
    // glue / limiter state
    float envC = 0, compG = 1;
    std::vector<float> tgtRing, avgRing;
    int tgtPos = 0, avgPos = 0;
    float avgSum = 0;
    // display
    bool recActive = false;
    int recPos = 0;

    // ---------------------------------------------------------------------------------
    void updateFxCoefs(const Params& p)
    {
        for (int k = 0; k < NumLayers; ++k)
        {
            FxState& f = fxs[k];
            const Params::LayerFx& q = p.fx[k];
            const float a = 0.12f; // smoothing per update (every 16 samples)
            f.sLow += a * ((q.eqOn ? q.low : 0.0f) - f.sLow); f.sHigh += a * ((q.eqOn ? q.high : 1.0f) - f.sHigh);
            f.sFreq += a * (q.freq - f.sFreq); f.sGain += a * ((q.eqOn ? q.gain : 0.5f) - f.sGain);
            f.sDrive += a * ((q.driveOn ? q.drive : 0.0f) - f.sDrive);
            const bool hpNow = f.sLow > 0.004f, lpNow = f.sHigh < 0.996f, bellNow = std::fabs(fxmap::bellDb(f.sGain)) > 0.05f;
            if (hpNow) { for (int c = 0; c < 2; ++c) f.hp[c].set(1, fxmap::lowHz(f.sLow), fxmap::kCutQ, sr); }
            if (lpNow) { for (int c = 0; c < 2; ++c) f.lp[c].set(0, fxmap::highHz(f.sHigh), fxmap::kCutQ, sr); }
            if (bellNow) { for (int c = 0; c < 2; ++c) f.bell[c].setPeak(fxmap::bellHz(f.sFreq), fxmap::kBellQ, fxmap::bellDb(f.sGain), sr); }
            f.hpOn = hpNow; f.lpOn = lpNow; f.bellOn = bellNow;
        }
    }

    void fxLayer(int k, const Params::LayerFx&, float* l2)
    {
        FxState& f = fxs[k];
        if (f.sDrive > 0.004f)
        {
            const float g = 1.0f + 7.0f * f.sDrive, comp = 1.0f / std::pow(g, 0.7f);
            l2[0] = std::tanh(g * l2[0]) * comp; l2[1] = std::tanh(g * l2[1]) * comp;
        }
        for (int c = 0; c < 2; ++c)
        {
            float x = l2[c];
            if (f.hpOn) x = f.hp[c].process(x); else { f.hp[c].z1 = f.hp[c].z2 = 0; }
            if (f.bellOn) x = f.bell[c].process(x); else { f.bell[c].z1 = f.bell[c].z2 = 0; }
            if (f.lpOn) x = f.lp[c].process(x); else { f.lp[c].z1 = f.lp[c].z2 = 0; }
            l2[c] = x;
        }
    }

    void applyWidth(float* l2, float w01, int which)
    {
        const float wf = dsp::clampf(w01, 0.0f, 1.0f) * 2.0f; // 0.5 = as made, 0 = mono, 1 = double
        const float m = 0.5f * (l2[0] + l2[1]), s = 0.5f * (l2[0] - l2[1]);
        float extra = 0.0f;
        if (wf > 1.0f) extra = 0.45f * (wf - 1.0f) * dec[which].process(m);
        else dec[which].process(m);
        const float s2 = s * wf + extra;
        l2[0] = m + s2; l2[1] = m - s2;
    }

    Voice* allocVoice(int layer)
    {
        Voice* best = &voices[layer][0];
        for (auto& v : voices[layer])
        {
            if (!v.on) return &v;
            if (v.age > best->age) best = &v;
        }
        return best;
    }

    float polarity(const std::vector<float>& ref) const
    {
        double dot = 0, e1 = 0, e2 = 0;
        const int n = std::min((int) ref.size(), (int) lpShot.size());
        for (int i = 0; i < n; ++i) { dot += (double) lpShot[(size_t) i] * ref[(size_t) i]; e1 += (double) lpShot[(size_t) i] * lpShot[(size_t) i]; e2 += (double) ref[(size_t) i] * ref[(size_t) i]; }
        if (e1 < 1e-9 || e2 < 1e-9) return 1.0f;
        const double c = dot / std::sqrt(e1 * e2);
        return c < -0.15 ? -1.0f : 1.0f;
    }

    void fire(float ref, const Params& p)
    {
        // new shot: clear the picture
        for (auto& b : bins) for (auto& v : b) v.store(0.0f, std::memory_order_relaxed);
        recPos = 0; recActive = true;
        shotCount.fetch_add(1, std::memory_order_relaxed);

        const float amts[NumLayers] = { p.punch, p.kick, p.crack, p.body, p.tail };
        const float gains[NumLayers] = { 1.0f, 1.0f, 0.35f, 1.0f, 1.0f };
        for (int ly = 0; ly < NumLayers; ++ly)
        {
            if (amts[ly] < 0.002f) continue;
            if (ly == LTail && !smp[LTail]) continue; // the built-in tail is a reverb, not a voice
            Voice* v = allocVoice(ly);
            *v = Voice();
            v->on = true; v->age = 0;
            v->amp = ref * amts[ly] * gains[ly];
            v->bright = p.crackBright;
            v->rng.s = (uint32_t) (seedRng.next() * 1e6f) + 12345u + (uint32_t) ly * 777u;
            if (smp[ly])
            {
                v->s = smp[ly];
                v->pos = (double) smp[ly]->onset;
                float rate = 1.0f;
                if (ly == LKick || ly == LBody) rate = std::pow(2.0f, (p.kickTune - 0.5f) * (ly == LKick ? 1.0f : 0.0f));
                v->rate = rate;
                v->fadeTau = ly == LTail ? (0.25f + p.tailSize * 3.0f) : 0.0f;
                v->life = 1 << 30;
                if (ly == LKick || ly == LBody)
                {
                    std::vector<float> ref2((size_t) LA);
                    for (int i = 0; i < LA; ++i)
                    {
                        const int idx = smp[ly]->onset + i;
                        ref2[(size_t) i] = idx < smp[ly]->size() ? smp[ly]->l[(size_t) idx] : 0.0f;
                    }
                    // the sample's own low part is what has to agree with the shot
                    dsp::OnePole lp; lp.setFc(180.0f, sr);
                    for (auto& x : ref2) x = lp.lp(x);
                    v->sign = polarity(ref2);
                }
                continue;
            }
            // every variant number gives a different, repeatable sound (0 = the plain one)
            const int var = p.var[ly];
            dsp::Rng vr; vr.s = (uint32_t) (var * 2654435761u) + (uint32_t) (ly + 1) * 40503u + 777u;
            vr.next(); vr.next();
            auto jit = [&](float a) { return var == 0 ? 1.0f : 1.0f + a * vr.next(); };
            switch (ly)
            {
                case LPunch:
                {
                    v->k[0] = jit(0.7f);   // band of the click
                    v->k[1] = jit(0.8f);   // click length
                    v->k[2] = jit(0.6f);   // thump length
                    v->k[3] = jit(0.5f);   // thump pitch
                    v->k[4] = jit(0.8f);   // how much thump
                    v->k[5] = jit(0.4f);   // click level
                    v->life = (int) (0.12f * sr);
                    v->bq[0].set(2, 2800.0f * v->k[0], 0.8f * jit(0.3f), sr);
                    break;
                }
                case LKick:
                {
                    v->k[0] = jit(0.4f);   // depth of the pitch drop
                    v->k[1] = jit(0.4f);   // speed of the drop
                    v->k[2] = jit(0.4f);   // drive
                    v->f0 = 40.0f * std::pow(2.0f, p.kickTune) * jit(0.22f);
                    v->tau = (0.11f - 0.05f * p.kickTune) * jit(0.35f);
                    v->life = (int) (v->tau * 6.0f * sr);
                    std::vector<float> ref2((size_t) LA);
                    float ph = 0;
                    for (int i = 0; i < LA; ++i)
                    {
                        const float f = v->f0 * (1.0f + 2.2f * v->k[0] * std::exp(-(float) i / (0.014f * v->k[1] * sr)));
                        ph += 2.0f * kPi * f / sr;
                        ref2[(size_t) i] = std::sin(ph);
                    }
                    v->sign = polarity(ref2);
                    break;
                }
                case LCrack:
                {
                    v->k[0] = jit(0.6f);   // spike size
                    v->k[1] = jit(0.8f);   // spike length
                    const float fc = (1800.0f + p.crackBright * 8200.0f) * jit(0.35f);
                    v->tau = 0.0065f * (1.3f - p.crackBright) * jit(0.5f);
                    v->life = (int) (v->tau * 7.0f * sr);
                    const float q = 0.7f * jit(0.5f);
                    v->bq[0].set(1, fc, q, sr); v->bq[1].set(1, fc, q, sr);
                    const float lpf = std::min(0.45f * sr, std::max(4500.0f, fc * 1.6f)); // a real crack does not hiss up to Nyquist
                    v->bq[4].set(0, lpf, 0.7071f, sr); v->bq[5].set(0, lpf, 0.7071f, sr);
                    // a short ringing note inside the crack: different pitch and amount for every variant
                    v->k[2] = var == 0 ? 0.0f : 0.5f + 0.5f * (1.0f + vr.next());
                    const float rf = 2500.0f + 5500.0f * (0.5f + 0.5f * vr.next());
                    v->bq[2].set(2, rf, 5.0f, sr); v->bq[3].set(2, rf, 5.0f, sr);
                    break;
                }
                case LBody:
                {
                    v->k[0] = jit(0.4f);   // thump decay
                    v->k[1] = jit(0.5f);   // pitch drop
                    v->k[2] = jit(0.2f);   // noise level
                    v->tau = 0.07f * jit(0.4f);
                    v->life = (int) (v->tau * 6.0f * sr);
                    v->f0 = 150.0f * jit(0.3f);
                    const float bc = 320.0f * jit(0.3f);
                    v->bq[0].set(2, bc, 0.7f, sr); v->bq[1].set(2, bc, 0.7f, sr);
                    std::vector<float> ref2((size_t) LA);
                    float ph = 0;
                    for (int i = 0; i < LA; ++i) { ph += 2.0f * kPi * (v->f0 + 40.0f * v->k[1] * std::exp(-(float) i / (0.01f * sr))) / sr; ref2[(size_t) i] = std::sin(ph); }
                    v->sign = polarity(ref2);
                    break;
                }
                default: break;
            }
        }
    }

    float dcBlock(Voice& v, int ch, float x) const
    {
        const float R = 1.0f - 2.0f * kPi * 30.0f / sr;
        const float y = x - v.dcx[ch] + R * v.dcy[ch];
        v.dcx[ch] = x; v.dcy[ch] = y;
        return y;
    }

    void renderVoice(Voice& v, int layer, float& outL, float& outR)
    {
        const float t = (float) v.age / sr;
        float l = 0, r = 0;
        if (v.s)
        {
            const Sample& S = *v.s;
            const int i0 = (int) v.pos;
            if (i0 + 1 >= S.size()) { v.on = false; return; }
            const float f = (float) (v.pos - (double) i0);
            l = S.l[(size_t) i0] * (1 - f) + S.l[(size_t) i0 + 1] * f;
            r = S.stereo ? S.r[(size_t) i0] * (1 - f) + S.r[(size_t) i0 + 1] * f : l;
            if (layer == LCrack) // BRIGHT tilts the sound: left = softer, right = brighter
            {
                const float tl = (v.bright - 0.5f) * 1.6f;
                const float a = 1.0f - std::exp(-2.0f * kPi * 3000.0f / sr);
                v.tiltZ[0] += a * (l - v.tiltZ[0]); v.tiltZ[1] += a * (r - v.tiltZ[1]);
                l = v.tiltZ[0] * (1 - tl) + (l - v.tiltZ[0]) * (1 + tl);
                r = v.tiltZ[1] * (1 - tl) + (r - v.tiltZ[1]) * (1 + tl);
            }
            float env = 1.0f;
            if (v.fadeTau > 0) env = std::exp(-t / v.fadeTau);
            else if (S.size() - i0 < 256) env = (float) (S.size() - i0) / 256.0f;
            l *= v.amp * v.sign * env; r *= v.amp * v.sign * env;
            v.pos += (double) v.rate;
            if (v.fadeTau > 0 && env < 0.0005f) v.on = false;
        }
        else
        {
            switch (layer)
            {
                case LPunch:
                {
                    const float n = v.bq[0].process(v.rng.next());
                    const float e1 = std::exp(-t / (0.0025f * v.k[1])), e2 = std::exp(-t / (0.012f * v.k[2]));
                    v.phase += 2.0f * kPi * (90.0f + 130.0f * std::exp(-t / 0.006f)) * v.k[3] / sr;
                    const float s = 1.6f * v.k[5] * n * e1 + 0.6f * v.k[4] * std::sin(v.phase) * e2;
                    l = r = dcBlock(v, 0, s * v.amp * 0.4f);
                    break;
                }
                case LKick:
                {
                    const float f = v.f0 * (1.0f + 2.2f * v.k[0] * std::exp(-t / (0.014f * v.k[1])));
                    v.phase += 2.0f * kPi * f / sr;
                    const float env = std::exp(-t / v.tau) * std::min(1.0f, t / 0.0006f);
                    const float s = std::tanh(1.6f * v.k[2] * std::sin(v.phase)) * (0.8f / std::tanh(1.6f * v.k[2]) * std::tanh(1.6f));
                    l = r = s * env * v.amp * v.sign;
                    break;
                }
                case LCrack:
                {
                    const float env = std::exp(-t / v.tau) * (1.0f + 2.5f * v.k[0] * std::exp(-t / (0.0004f * v.k[1])));
                    const float nl = v.rng.next(), nr = v.rng.next();
                    l = v.bq[4].process(v.bq[0].process(nl) + 2.0f * v.k[2] * v.bq[2].process(nl)) * env * v.amp * 1.6f;
                    r = v.bq[5].process(v.bq[1].process(nr) + 2.0f * v.k[2] * v.bq[3].process(nr)) * env * v.amp * 1.6f;
                    break;
                }
                case LBody:
                {
                    const float e1 = std::exp(-t / v.tau), e2 = std::exp(-t / (0.05f * v.k[0]));
                    v.phase += 2.0f * kPi * (v.f0 + 40.0f * v.k[1] * std::exp(-t / 0.01f)) / sr;
                    const float tone = std::sin(v.phase) * e2 * 0.5f * v.sign;
                    l = (v.bq[0].process(v.rng.next()) * 2.6f * v.k[2] * e1 + tone) * v.amp;
                    r = (v.bq[1].process(v.rng.next()) * 2.6f * v.k[2] * e1 + tone) * v.amp;
                    l = dcBlock(v, 0, l); r = dcBlock(v, 1, r);
                    break;
                }
                default: break;
            }
            if (v.age >= v.life) v.on = false;
        }
        ++v.age;
        outL = l; outR = r;
    }

    // ---------------------------------------------------------------------------------
    void distance(float& wL, float& wR, float tL, float tR, float d)
    {
        if (d < 0.001f) { distD[0].write(wL); distD[1].write(wR); return; }
        const float meters = 0.01f * std::pow(500000.0f, d); // 1 cm ... 5 km (log)
        // the direct sound gets quiet, the tail loses less (ground and hills), but never gets far above it
        const float gDirect = std::max(0.01f, std::pow(1.0f + meters / 6.0f, -0.75f));
        const float gTail = std::min(1.0f, std::min(std::pow(gDirect, 0.45f), 3.0f * gDirect));
        const float mk = 1.0f / std::pow(std::max(gDirect, gTail), 0.7f); // keeps far sounds usable, no more
        const float dirL = wL - tL, dirR = wR - tR;
        float xl = (dirL * gDirect + tL * gTail) * mk, xr = (dirR * gDirect + tR * gTail) * mk;
        // air takes the highs: two soft low-pass stages
        const float fc = std::min(0.45f * sr, 20000.0f / std::pow(1.0f + meters / 30.0f, 0.55f));
        const float a = 1.0f - std::exp(-2.0f * kPi * fc / sr);
        distLp[0] += a * (xl - distLp[0]); distLp[1] += a * (xr - distLp[1]);
        distLp[2] += a * (distLp[0] - distLp[2]); distLp[3] += a * (distLp[1] - distLp[3]);
        xl = distLp[2]; xr = distLp[3];
        // the sound needs time to travel (shortened so it stays usable)
        const float target = sr * 0.33f * d * d;
        dlySm += 0.0004f * (target - dlySm);
        distD[0].write(xl); distD[1].write(xr);
        wL = distD[0].tap(std::max(1.0f, dlySm)); wR = distD[1].tap(std::max(1.0f, dlySm));
    }

    void glueLimit(float& wL, float& wR, float glue)
    {
        // --- glue: a smooth bus compressor ---
        if (glue > 0.002f)
        {
            const float a = std::max(std::fabs(wL), std::fabs(wR));
            envC += (a > envC ? 0.03f : 0.0002f) * (a - envC);
            const float lvl = 20.0f * std::log10(std::max(envC, 1e-6f));
            const float thr = -3.0f - glue * 21.0f, ratio = 2.0f + glue * 4.0f;
            const float over = std::max(0.0f, lvl - thr);
            const float grDbNow = -over * (1.0f - 1.0f / ratio);
            const float makeup = glue * 21.0f * (1.0f - 1.0f / ratio) * 0.3f;
            const float gT = std::pow(10.0f, (grDbNow + makeup) / 20.0f);
            compG += 0.01f * (gT - compG);
            wL *= compG; wR *= compG;
            grDbSm += 0.0005f * (grDbNow - grDbSm);
        }
        else { compG += 0.01f * (1.0f - compG); grDbSm += 0.0005f * (0.0f - grDbSm); }
        grDb.store(grDbSm, std::memory_order_relaxed);

        // --- limiter: looks ahead, so it never clips ---
        const float ceil = 0.966f;
        const float peak = std::max(std::fabs(wL), std::fabs(wR));
        const float target = peak > ceil ? ceil / peak : 1.0f;
        tgtRing[(size_t) tgtPos] = target;
        tgtPos = (tgtPos + 1) % (int) tgtRing.size();
        float gmin = 1.0f;
        for (float v : tgtRing) gmin = std::min(gmin, v);
        avgSum += gmin - avgRing[(size_t) avgPos];
        avgRing[(size_t) avgPos] = gmin;
        avgPos = (avgPos + 1) % (int) avgRing.size();
        const float g = avgSum / (float) avgRing.size();
        limDelay[0].write(wL); limDelay[1].write(wR);
        float oL = limDelay[0].tap((float) (limLA + 1)) * g, oR = limDelay[1].tap((float) (limLA + 1)) * g;
        // slow release helper: keep the gain from jumping back up too quickly
        oL = dsp::clampf(oL, -ceil, ceil); oR = dsp::clampf(oR, -ceil, ceil);
        wL = oL; wR = oR;
    }

    float grDbSm = 0;
};
} // namespace sgi
