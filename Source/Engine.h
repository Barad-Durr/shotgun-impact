#pragma once
// Gunshot Builder: sound engine (plain C++, no JUCE).
// Finds each gunshot by itself, adds layers (punch, kick, crack, body, tail), moves the whole
// thing away (distance), glues it and keeps it under the ceiling.
#include <algorithm>
#include <array>
#include <atomic>
#include <cmath>
#include <cstdint>
#include <memory>
#include <mutex>
#include <thread>
#include <chrono>
#include <vector>
#include "Synth.h"
#include "TailIR.h"

namespace sgi
{
constexpr float kPi = 3.14159265358979f;
enum Layer { LPunch = 0, LKick, LCrack, LBody, LTail, NumLayers };
inline const char* layerNameOf(int ly) { static const char* n[5] = { "Punch", "Kick", "Mechanism", "Body", "Tail" }; return n[ly < 0 ? 0 : ly > 4 ? 4 : ly]; }

// one button: every take of the tail is a new place, all of them in turn (field, hall, forest, hangar, street, cave,
// room, tunnel) and then again with other details
inline int tailEnvOf(int var) { static const int order[8] = { 0, 4, 1, 5, 2, 7, 3, 6 }; return order[((var + (var / 8) * 3) % 8 + 8) % 8]; }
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
constexpr float kEarlyMs = 45.0f;                                        // a layer may start up to this much before the shot
constexpr float kLateMs = 16.0f;                                         // ... or this much after it
// the knob: the middle is zero, left goes to -45 ms, right to +16 ms
inline float offsetMs(float x) { return x < 0.5f ? kEarlyMs * 2.0f * (x - 0.5f) : kLateMs * 2.0f * (x - 0.5f); }
inline float xFromMs(float ms) { ms = ms < -kEarlyMs ? -kEarlyMs : ms > kLateMs ? kLateMs : ms; return 0.5f + (ms < 0.0f ? ms / (kEarlyMs * 2.0f) : ms / (kLateMs * 2.0f)); }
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

constexpr int kExportAll = 99;

struct Params
{
    float punch = 0.5f, kick = 0.5f, kickTune = 0.4f;
    float crack = 0.5f, crackBright = 0.5f, crackWidth = 0.5f, crackLen = 0.5f;
    float body = 0.5f, bodyWidth = 0.5f;
    float tail = 0.4f, tailSize = 0.5f, tailWidth = 0.5f, tailLen = 0.25f;
    float distance = 0.0f, glue = 0.3f, mix = 1.0f;
    struct LayerFx // what every layer gets after it is made: drive, then low cut, one bell, high cut
    {
        float low = 0.0f, high = 1.0f, freq = 0.5f, gain = 0.5f, drive = 0.0f; // 0..1, see fxmap
        bool solo = false, mute = false;
        bool eqOn = true, driveOn = true; // switches: the EQ and the DRIVE can be taken out of the chain
        float offset = 0.5f;              // when the layer starts, compared with the shot (see fxmap::offsetMs)
    } fx[NumLayers];
    int var[NumLayers] = { 0, 0, 0, 0, 0 }; // which synth variant each layer uses (0 = the first one)
    int tailEnv = 0;                        // where the shot happens (see kEnvName)
    int mechPart = 0;                       // which part of that weapon (0 = the whole cycle)
    int mechMode = 0;                       // what the MECHANISM layer plays: pistol, rifle, ... (see mechModeName)
    int exportLayer = -1;                   // 0..4: output only this one layer; kExportAll: all made layers, no shot (used to save WAVs)
    int micro = 0; float microAmt = 0.0f;   // export only: copy number and how different the copies are (0 = the sound as it is)
    float trimDb[NumLayers] = { 0, 0, 0, 0, 0 }; // export only: small level differences between copies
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

} // namespace dsp

// How loud a layer is for a given knob position, relative to the peak of the shot (in dB, so that equal knob steps are
// equal loudness steps). The top of the knob is a little under the shot, the middle is clearly below it.
inline float layerGain(int ly, float a)
{
    static const float maxDb[NumLayers] = { -4.0f, -5.0f, -3.0f, -4.0f, -2.0f };
    if (a < 0.002f) return 0.0f;
    const float t = 1.0f - std::min(1.0f, a);
    const float db = maxDb[ly] - 30.0f * std::pow(t, 1.4f);
    float g = std::pow(10.0f, db / 20.0f);
    if (a < 0.06f) g *= a / 0.06f; // the bottom of the knob fades to silence
    return g;
}

class Engine
{
public:
    // ---- read by the editor ----
    std::array<std::array<std::atomic<float>, kBins>, 6> bins {}; // 0..4 layers, 5 = the shot itself
    std::atomic<int> shotCount { 0 };
    std::atomic<float> grDb { 0.0f };

    Engine()
    {
        for (auto& b : bins) for (auto& v : b) v.store(0.0f, std::memory_order_relaxed);
        for (auto& v : rVar) v.store(0);
    }

    ~Engine() { stopBuilder(); }

    void prepare(double sampleRate, bool startThread = true)
    {
        stopBuilder();
        sr = (float) sampleRate;
        LA = std::max(16, (int) std::lround(0.005 * sampleRate));
        limLA = std::max(8, (int) std::lround(0.0015 * sampleRate));
        E = std::max(8, (int) std::lround((double) fxmap::kEarlyMs * 0.001 * sampleRate));
        const int dryLen = LA + E + limLA + 4;
        for (int c = 0; c < 2; ++c)
        {
            shotD[c].resize(LA + E + 2);
            dryD[c].resize(dryLen);
            distD[c].resize((int) (0.36f * sr) + 8);
            apA[c].resize((int) (0.0073f * sr) + 2);
            apB[c].resize((int) (0.0119f * sr) + 2);
        }
        tailFeedD.resize((int) (0.022 * sampleRate) + 8);
        lpShot.assign((size_t) LA, 0.0f);
        tgtRing.assign((size_t) limLA + 1, 1.0f);
        avgRing.assign((size_t) limLA + 1, 1.0f);
        limDelay[0].resize(limLA + 2);
        limDelay[1].resize(limLA + 2);
        prepareTail();
        binLen = std::max(1, (int) std::lround(0.004 * sampleRate));
        holdDecay = std::exp(-1.0f / (0.04f * sr));
        lastDecay = std::exp(-1.0f / (0.5f * sr));
        fastHist.assign((size_t) std::max(8, (int) std::lround(0.002 * sampleRate)), 0.0f);
        reset();
        for (auto& v : bVar) v = -1;
        bTune = bBright = bLen = bMode = bPart = bEnv = bSize = bTLen = bTVar = bMicro = bMicroAmt = -1;
        for (auto& x : syn) x.reset();
        curIR.reset();
        if (startThread) startBuilder();
    }

    void reset()
    {
        for (int c = 0; c < 2; ++c) { shotD[c].clear(); dryD[c].clear(); distD[c].clear(); apA[c].clear(); apB[c].clear(); limDelay[c].clear(); }
        for (auto& c : conv) { c.active = false; c.feeding = false; }
        for (auto& l : voices) for (auto& v : l) v.on = false;
        fastEnv = slowEnv = 0; lockout = 0; pending = false; holdLvl = 0; lastPk = 0; std::fill(fastHist.begin(), fastHist.end(), 0.0f); fhPos = 0;
        std::fill(tgtRing.begin(), tgtRing.end(), 1.0f);
        std::fill(avgRing.begin(), avgRing.end(), 1.0f);
        tgtPos = avgPos = 0; avgSum = (float) avgRing.size();
        envC = 0; compG = 1; recActive = false;
        for (auto& f : fxs) { for (int c = 0; c < 2; ++c) { f.hp[c].clear(); f.bell[c].clear(); f.lp[c].clear(); } f.gate = 1; f.hpOn = f.bellOn = f.lpOn = false; }
        shotGate = 1.0f;
        tailFeedD.clear(); tdSm = (float) E;
        tsFast = tsSlow = 0; distLp[0] = distLp[1] = distLp[2] = distLp[3] = 0; dlySm = 0;
        for (auto& d : dec) d.clear();
        lpDet = dsp::OnePole(); lpDet.setFc(180.0f, sr);
    }

    int latency() const { return LA + E + limLA; }

    // Sounds loaded by the user. nullptr = use the built-in synth for that layer.
    void setSample(int layer, std::shared_ptr<const Sample> s) { smp[layer] = std::move(s); }
    bool hasSample(int layer) const { return smp[layer] != nullptr; }

    void process(float* L, float* R, int n, const Params& p)
    {
        request(p);
        adoptPublished();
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
            float sL = shotD[0].tap((float) (LA + E + 1)), sR = shotD[1].tap((float) (LA + E + 1));
            const float dryL = dryD[0].tap((float) (LA + E + limLA + 1)), dryR = dryD[1].tap((float) (LA + E + limLA + 1));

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
                    if (v.on) { if (v.wait > 0) { --v.wait; continue; } float vl = 0, vr = 0; renderVoice(v, ly, vl, vr); lay[ly][0] += vl; lay[ly][1] += vr; }
            // tail: the user's sound, or the built-in one: the shot run through the impulse response of the chosen place
            float tl = 0, tr = 0;
            for (auto& v : voices[LTail])
                if (v.on) { if (v.wait > 0) { --v.wait; continue; } float vl = 0, vr = 0; renderVoice(v, LTail, vl, vr); tl += vl; tr += vr; }
            if (!smp[LTail])
            {
                float cl = 0, cr = 0;
                // the shot goes into the response later or earlier, as the TIME knob of TAIL says (smooth, no clicks)
                tailFeedD.write(m);
                tdSm += 0.0004f * (offToSamples(p.fx[LTail].offset) + (float) E - tdSm);
                const float mf = tailFeedD.tap(1.0f + std::max(0.0f, tdSm));
                for (auto& c : conv)
                {
                    if (!c.active) continue;
                    float ol = 0, orr = 0;
                    c.pc.process(c.feeding ? mf : 0.0f, ol, orr);
                    cl += ol; cr += orr;
                    if (!c.feeding && ++c.retireAge > c.pc.irLength() + 8 * kBlkB) c.active = false;
                }
                const float gT = layerGain(LTail, p.tail) * kTailCal * std::pow(10.0f, p.trimDb[LTail] / 20.0f);
                tl += cl * gT; tr += cr * gT;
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
            // the clicks of the weapon's own parts are only heard close up: with distance they die out first
            if (sDist > 0.001f)
            {
                const float meters = 0.01f * std::pow(500000.0f, sDist);
                const float gM = 1.0f / (1.0f + std::pow(meters * 0.5f, 1.5f));
                lay[LCrack][0] *= gM; lay[LCrack][1] *= gM;
            }
            float dL = sL, dR = sR;
            for (int k = 0; k < NumLayers; ++k) { dL += lay[k][0]; dR += lay[k][1]; }
            if (p.exportLayer >= 0 && p.exportLayer < NumLayers) { dL = lay[p.exportLayer][0]; dR = lay[p.exportLayer][1]; }
            else if (p.exportLayer == kExportAll) { dL = dR = 0.0f; for (int k = 0; k < NumLayers; ++k) { dL += lay[k][0]; dR += lay[k][1]; } }
            float wL = dL, wR = dR, tL = lay[LTail][0], tR = lay[LTail][1];
            distance(wL, wR, tL, tR, sDist);

            // ---- GLUE + safety limiter ----
            glueLimit(wL, wR, sGlue);

            L[i] = wL * sMix + dryL * (1.0f - sMix);
            R[i] = wR * sMix + dryR * (1.0f - sMix);
        }
    }

private:
    struct Voice // one playing sound (a made one from the bank, or the user's own)
    {
        bool on = false, user = false;
        int age = 0, wait = 0; // wait: samples to go before it starts (the TIME knob of its layer)
        float amp = 1, sign = 1, bright = 0.5f, rate = 1, fadeTau = 0;
        double pos = 0;
        std::shared_ptr<const Sample> s;
        float tiltZ[2] = { 0, 0 };
    };

    float sr = 48000;
    int E = 192;          // samples a layer can start before the shot (the shot is held back by this much)
    dsp::DelayLine tailFeedD;
    float tdSm = 192;
    float offToSamples(float x) const { return fxmap::offsetMs(x) * 0.001f * sr; }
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
    // voices
    std::array<std::array<Voice, 6>, NumLayers> voices;
    std::shared_ptr<const Sample> smp[NumLayers];
    dsp::Rng seedRng;
    dsp::Decorrelator dec[3];
    float sDist = 0, sGlue = 0.3f, sMix = 1, sWc = 0.5f, sWb = 0.5f, sWt = 0.5f;
    float tsFast = 0, tsSlow = 0;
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
        for (int ly = 0; ly < NumLayers; ++ly)
        {
            const float g = layerGain(ly, amts[ly]) * std::pow(10.0f, p.trimDb[ly] / 20.0f);
            if (g <= 0.0f) continue;
            if (ly == LTail && !smp[LTail]) continue; // the built-in tail is the convolution, not a voice
            const std::shared_ptr<const Sample> s = smp[ly] ? smp[ly] : syn[ly];
            if (!s) continue; // the made sound is not ready yet
            Voice* v = allocVoice(ly);
            *v = Voice();
            v->on = true; v->age = 0;
            v->wait = std::max(0, (int) std::lround(offToSamples(p.fx[ly].offset)) + E);
            v->user = smp[ly] != nullptr;
            v->amp = ref * g;
            v->bright = p.crackBright;
            v->s = s;
            v->pos = (double) s->onset;
            float rate = 1.0f;
            if (v->user && ly == LKick) rate = std::pow(2.0f, p.kickTune - 0.5f); // the made kick is already tuned
            v->rate = rate;
            v->fadeTau = ly == LTail ? (0.25f + p.tailSize * 3.0f) : 0.0f;
            if (ly == LKick || ly == LBody)
            {
                std::vector<float> ref2((size_t) LA);
                for (int i = 0; i < LA; ++i)
                {
                    const int idx = s->onset + i;
                    ref2[(size_t) i] = idx < s->size() ? s->l[(size_t) idx] : 0.0f;
                }
                // the low part of the sound is what has to agree with the shot
                dsp::OnePole lp; lp.setFc(180.0f, sr);
                for (auto& x : ref2) x = lp.lp(x);
                v->sign = polarity(ref2);
            }
        }
    }

    void renderVoice(Voice& v, int layer, float& outL, float& outR)
    {
        const float t = (float) v.age / sr;
        const Sample& S = *v.s;
        const int i0 = (int) v.pos;
        if (i0 + 1 >= S.size()) { v.on = false; outL = outR = 0.0f; return; }
        const float f = (float) (v.pos - (double) i0);
        float l = S.l[(size_t) i0] * (1 - f) + S.l[(size_t) i0 + 1] * f;
        float r = S.stereo ? S.r[(size_t) i0] * (1 - f) + S.r[(size_t) i0 + 1] * f : l;
        if (layer == LCrack && v.user) // BRIGHT tilts the user's sound: left = softer, right = brighter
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

    // ---------------------------------------------------------------------------------
    // The made sounds (bank) and the tail impulse response are produced on a helper thread. The audio thread only picks
    // up finished results. What is wanted is written into the atomics below by request().
    static constexpr float kTailCal = 1.0f;
    struct ConvInst { PConv pc; bool active = false, feeding = false; int retireAge = 0; };
    ConvInst conv[3];
    std::shared_ptr<const Sample> syn[4];
    std::shared_ptr<const PIR> curIR;
    std::thread worker;
    std::atomic<bool> quit { false };
    std::atomic<int> rVar[4], rTune { 0 }, rBright { 0 }, rLen { 0 }, rMode { 0 }, rPart { 0 }, rEnv { 0 }, rSize { 0 }, rTLen { 0 }, rTVar { 0 }, rMicro { 0 }, rMicroAmt { 0 };
    int bVar[4] = { -1, -1, -1, -1 }, bTune = -1, bBright = -1, bLen = -1, bMode = -1, bPart = -1, bEnv = -1, bSize = -1, bTLen = -1, bTVar = -1, bMicro = -1, bMicroAmt = -1;
    std::mutex pubMx;
    std::shared_ptr<const Sample> pubSyn[4];
    std::shared_ptr<const PIR> pubIR;
    std::atomic<unsigned> pubSeq { 0 };
    unsigned seenSeq = 0;

    void prepareTail()
    {
        const int maxParts = (int) ((7.6 * (double) sr) / (double) kBlkB) + 2;
        for (auto& c : conv) { c.pc.prepare(maxParts); c.active = c.feeding = false; c.retireAge = 0; }
    }

    static std::shared_ptr<const Sample> toSample(const SynthOut& o)
    {
        auto s = std::make_shared<Sample>();
        s->l = o.l; s->r = o.r; s->stereo = true; s->onset = 0;
        return s;
    }

    void request(const Params& p)
    {
        for (int i = 0; i < 4; ++i) rVar[i].store(p.var[i], std::memory_order_relaxed);
        rTune.store((int) std::lround(dsp::clampf(p.kickTune, 0.0f, 1.0f) * 64.0f), std::memory_order_relaxed);
        rBright.store((int) std::lround(dsp::clampf(p.crackBright, 0.0f, 1.0f) * 32.0f), std::memory_order_relaxed);
        rLen.store((int) std::lround(dsp::clampf(p.crackLen, 0.0f, 1.0f) * 32.0f), std::memory_order_relaxed);
        rMode.store(std::max(0, std::min(mechModeCount() - 1, p.mechMode)), std::memory_order_relaxed);
        rPart.store(std::max(0, std::min(mechPartCount(std::max(0, std::min(mechModeCount() - 1, p.mechMode))) - 1, p.mechPart)), std::memory_order_relaxed);
        rEnv.store(p.tailEnv, std::memory_order_relaxed);
        rSize.store((int) std::lround(dsp::clampf(p.tailSize, 0.0f, 1.0f) * 24.0f), std::memory_order_relaxed);
        rTLen.store((int) std::lround(dsp::clampf(p.tailLen, 0.0f, 1.0f) * 32.0f), std::memory_order_relaxed);
        rTVar.store(p.var[LTail], std::memory_order_relaxed);
        rMicro.store(p.micro, std::memory_order_relaxed);
        rMicroAmt.store((int) std::lround(dsp::clampf(p.microAmt, 0.0f, 1.0f) * 8.0f), std::memory_order_relaxed);
    }

    void adoptPublished()
    {
        if (pubSeq.load(std::memory_order_acquire) == seenSeq) return;
        std::unique_lock<std::mutex> lk(pubMx, std::try_to_lock);
        if (!lk.owns_lock()) return;
        seenSeq = pubSeq.load(std::memory_order_relaxed);
        for (int i = 0; i < 4; ++i) if (pubSyn[i] != syn[i]) syn[i] = pubSyn[i];
        if (pubIR && pubIR != curIR)
        {
            curIR = pubIR;
            ConvInst* use = nullptr;
            for (auto& c : conv) if (c.feeding) { c.feeding = false; c.retireAge = 0; }
            for (auto& c : conv) if (!c.active) { use = &c; break; }
            if (!use) { use = &conv[0]; for (auto& c : conv) if (c.retireAge > use->retireAge) use = &c; }
            if (use->pc.fits(*curIR)) { use->pc.start(curIR); use->active = true; use->feeding = true; use->retireAge = 0; }
        }
    }

public:
    // Makes whatever the last request() asked for and is not made yet. Called by the helper thread (and by tests / export).
    void buildPending()
    {
        const int var[4] = { rVar[0].load(), rVar[1].load(), rVar[2].load(), rVar[3].load() };
        const int tune = rTune.load(), bright = rBright.load(), len = rLen.load(), micro = rMicro.load(), mamt = rMicroAmt.load(), mode = rMode.load(), part = rPart.load();
        const bool microChanged = micro != bMicro || mamt != bMicroAmt;
        for (int ly = 0; ly < 4; ++ly)
        {
            const bool need = microChanged || var[ly] != bVar[ly] || (ly == LKick && tune != bTune) || (ly == LCrack && (bright != bBright || len != bLen || mode != bMode || part != bPart));
            if (!need) continue;
            SynthOut o;
            const double ma = (double) mamt / 8.0;
            if (ly == LPunch) o = synthPunch(var[ly], (double) sr, micro, ma);
            else if (ly == LKick) o = synthKick(var[ly], (float) tune / 64.0f, (double) sr, micro, ma);
            else if (ly == LCrack) o = synthMech(var[ly], (float) bright / 32.0f, (float) len / 32.0f, mode, part, (double) sr, micro, ma);
            else o = synthBody(var[ly], (double) sr, micro, ma);
            auto sp = toSample(o);
            { std::lock_guard<std::mutex> g(pubMx); pubSyn[ly] = sp; pubSeq.fetch_add(1, std::memory_order_release); }
            bVar[ly] = var[ly];
            if (ly == LKick) bTune = tune;
            if (ly == LCrack) { bBright = bright; bLen = len; bMode = mode; bPart = part; }
        }
        const int env = tailEnvOf(rTVar.load()), size = rSize.load(), tlen = rTLen.load(), tv = rTVar.load();
        if (env != bEnv || size != bSize || tlen != bTLen || tv != bTVar || microChanged)
        {
            // engine (look-ahead) and convolution (one block) delay the sound: the response is moved back by the difference
            const int shift = (LA + 1) - kBlkA;
            auto ir = buildTailIR(env, (float) size / 24.0f, (float) tlen / 32.0f, tv, (double) sr, shift, micro, (double) mamt / 8.0);
            { std::lock_guard<std::mutex> g(pubMx); pubIR = ir; pubSeq.fetch_add(1, std::memory_order_release); }
            bEnv = env; bSize = size; bTLen = tlen; bTVar = tv;
            bMicro = micro; bMicroAmt = mamt;
        }
    }

    // For tests and for the export: make everything now, in this thread, and take it over.
    void syncBuild(const Params& p)
    {
        request(p);
        buildPending();
        adoptPublished();
    }

private:
    void startBuilder()
    {
        quit.store(false);
        worker = std::thread([this] {
            while (!quit.load())
            {
                buildPending();
                std::this_thread::sleep_for(std::chrono::milliseconds(12));
            }
        });
    }
    void stopBuilder()
    {
        quit.store(true);
        if (worker.joinable()) worker.join();
    }

    float grDbSm = 0;
};
} // namespace sgi
