#pragma once
#include <cstdint>
#include <cstdio>
#include <cmath>
#include <algorithm>
#include <fstream>
#include <memory>
#include <string>
#include <vector>
#include "Engine.h"

// Makes one layer (with its EQ and DRIVE) as a finished stereo sound for saving as a WAV file.
namespace sgi
{
// A made-up gunshot is played through a private copy of the engine. kind = one layer (0..4) or kExportAll (all made layers
// together, without the shot). The result is the whole run, not yet cut or loudness-set.
inline bool renderRaw(const Params& base, int kind, const std::shared_ptr<const Sample> samples[NumLayers],
                      double sampleRate, std::vector<float>& L, std::vector<float>& R)
{
    L.clear(); R.clear();
    const bool all = kind == kExportAll;
    if (!all && (kind < 0 || kind >= NumLayers)) return false;
    double seconds = (all || kind == LTail) ? 9.0 : 1.6;
    for (int ly = 0; ly < NumLayers; ++ly)
        if ((all || ly == kind) && samples[ly]) seconds = std::max(seconds, (double) samples[ly]->l.size() / sampleRate + 0.6);
    const int total = (int) (seconds * sampleRate);
    const int at = (int) (0.05 * sampleRate);
    L.assign((size_t) total, 0.0f);
    dsp::Rng rng; rng.s = 12345u;
    const int shotLen = (int) (0.05 * sampleRate);
    for (int i = 0; i < shotLen && at + i < total; ++i)
    {
        const float t = (float) i / (float) sampleRate;
        L[(size_t) (at + i)] = 0.6f * rng.next() * std::exp(-t / 0.006f) * std::min(1.0f, t / 0.0004f);
    }
    R = L;

    auto eng = std::make_unique<Engine>(); // on the heap: the export runs in a helper thread with a small stack
    Engine& e = *eng;
    e.prepare(sampleRate, false);
    for (int ly = 0; ly < NumLayers; ++ly) e.setSample(ly, samples[ly]);
    Params p = base;
    p.distance = 0.0f; p.glue = 0.0f; p.mix = 1.0f; p.exportLayer = kind;
    for (auto& f : p.fx) { f.solo = false; if (!all) f.mute = false; }
    e.syncBuild(p); // the made sounds and the tail response, finished before the shot is played
    for (int i = 0; i < total; i += 512)
    {
        const int n = std::min(512, total - i);
        e.process(&L[(size_t) i], &R[(size_t) i], n, p);
    }
    return true;
}

inline float peakOf(const std::vector<float>& L, const std::vector<float>& R)
{
    float pk = 0.0f;
    for (size_t i = 0; i < L.size(); ++i) pk = std::max(pk, std::max(std::fabs(L[i]), std::fabs(R[i])));
    return pk;
}

// cut the silence at both ends, set the level (gain g), fade the end softly. pkRef decides what counts as silence.
inline bool finishFile(const std::vector<float>& L, const std::vector<float>& R, double sampleRate, float pkRef, float g,
                       std::vector<float>& outL, std::vector<float>& outR)
{
    outL.clear(); outR.clear();
    const int total = (int) L.size();
    if (total < 16 || !(pkRef > 1.0e-4f)) return false;
    int first = 0, last = total - 1;
    while (first < total && std::max(std::fabs(L[(size_t) first]), std::fabs(R[(size_t) first])) < pkRef * 0.003f) ++first;
    while (last > first && std::max(std::fabs(L[(size_t) last]), std::fabs(R[(size_t) last])) < pkRef * 0.001f) --last;
    first = std::max(0, first - 4);
    const int n = last - first + 1;
    if (n < 16) return false;
    outL.assign(L.begin() + first, L.begin() + first + n);
    outR.assign(R.begin() + first, R.begin() + first + n);
    const int fade = std::min(n / 3, (int) (0.012 * sampleRate));
    for (int i = 0; i < n; ++i)
    {
        float k = g;
        if (i >= n - fade) k *= 0.5f + 0.5f * std::cos(kPi * (float) (i - (n - fade)) / (float) fade);
        outL[(size_t) i] *= k; outR[(size_t) i] *= k;
    }
    return true;
}

// One layer, its own loudest point at -8 dB (headroom).
inline bool renderLayer(const Params& base, int layer, const std::shared_ptr<const Sample> samples[NumLayers],
                        double sampleRate, std::vector<float>& outL, std::vector<float>& outR)
{
    outL.clear(); outR.clear();
    if (layer < 0 || layer >= NumLayers) return false;
    std::vector<float> L, R;
    if (!renderRaw(base, layer, samples, sampleRate, L, R)) return false;
    const float pk = peakOf(L, R);
    if (!(pk > 1.0e-4f)) return false;
    return finishFile(L, R, sampleRate, pk, 0.398f / pk, outL, outR);
}

// ---------------------------------------------------------------------------------------------------------------------
// A SET: the same sound several times, each copy a little different (for a random container in FMOD and the like).
// Copy 1 is the sound exactly as it is in the plugin. The others move small things by a small random amount: the kick and
// crack pitch, the tail room size, when each layer starts, how loud each layer is, and the noise the sounds are made of.
inline Params makeVariation(const Params& base, int i, float amt)
{
    Params p = base;
    if (i <= 0 || amt < 0.01f) return p;
    dsp::Rng r; r.s = 7001u + (uint32_t) i * 7919u;
    for (int k = 0; k < 6; ++k) r.next();
    auto u = [&]() { return r.next(); }; // -1 ... 1
    auto cl = [](float v) { return dsp::clampf(v, 0.0f, 1.0f); };
    p.micro = i; p.microAmt = amt;
    p.kickTune = cl(p.kickTune + u() * 2.5f / 64.0f * amt);
    p.crackBright = cl(p.crackBright + u() * 1.5f / 32.0f * amt);
    p.tailSize = cl(p.tailSize + u() * 1.5f / 24.0f * amt);
    for (int ly = 0; ly < NumLayers; ++ly)
    {
        p.trimDb[ly] = u() * (ly == LTail ? 1.5f : 1.0f) * amt;
        const float ms = u() * (ly == LTail ? 1.0f : 0.4f) * amt;
        p.fx[ly].offset = cl(p.fx[ly].offset + ms / 20.0f);
    }
    return p;
}

enum SetWhat { kSetBoth = 0, kSetFull = 1, kSetLayers = 2, kSetOne = 10 }; // kSetOne + layer: only that layer

// Makes the whole set. sink gets each finished file (name without extension); it returns false to stop.
// All copies of one sound get the same gain (the loudest of them at -8 dB), so the small level differences stay.
template <class Sink, class Progress>
inline int renderSet(const Params& base, const std::shared_ptr<const Sample> samples[NumLayers], double sampleRate,
                     int count, float amt, int what, Sink&& sink, Progress&& progress)
{
    count = std::max(1, std::min(count, 10));
    std::vector<int> kinds;
    if (what >= kSetOne && what < kSetOne + NumLayers) kinds.push_back(what - kSetOne); // just one layer
    else
    {
        if (what != kSetLayers) kinds.push_back(kExportAll);
        if (what != kSetFull) for (int ly = 0; ly < NumLayers; ++ly) kinds.push_back(ly);
    }
    static const char* nm[NumLayers] = { "Punch", "Kick", "Crack", "Body", "Tail" };
    const int total = (int) kinds.size() * count;
    int done = 0, written = 0;
    for (int kind : kinds)
    {
        std::vector<std::vector<float>> rl((size_t) count), rr((size_t) count);
        float pkMax = 0.0f;
        for (int i = 0; i < count; ++i)
        {
            Params p = makeVariation(base, i, amt);
            if (!renderRaw(p, kind, samples, sampleRate, rl[(size_t) i], rr[(size_t) i])) { rl[(size_t) i].clear(); rr[(size_t) i].clear(); }
            pkMax = std::max(pkMax, peakOf(rl[(size_t) i], rr[(size_t) i]));
            progress(++done, total);
        }
        if (!(pkMax > 1.0e-4f)) continue; // this layer makes no sound at the moment: no files for it
        const float g = 0.398f / pkMax;
        for (int i = 0; i < count; ++i)
        {
            std::vector<float> ol, orr;
            if (!finishFile(rl[(size_t) i], rr[(size_t) i], sampleRate, pkMax, g, ol, orr)) continue;
            char num[16]; std::snprintf(num, sizeof(num), "_%02d", i + 1);
            const std::string name = std::string(kind == kExportAll ? "Full" : nm[kind]) + num;
            if (!sink(name, ol, orr)) return written;
            ++written;
        }
    }
    return written;
}

// 24-bit stereo WAV
inline bool writeWav24(const std::string& path, const std::vector<float>& l, const std::vector<float>& r, int sampleRate)
{
    std::ofstream f(path, std::ios::binary | std::ios::trunc);
    if (!f) return false;
    const uint32_t frames = (uint32_t) l.size(), dataBytes = frames * 2u * 3u;
    auto w32 = [&](uint32_t v) { char b[4] = { (char) (v & 255), (char) ((v >> 8) & 255), (char) ((v >> 16) & 255), (char) ((v >> 24) & 255) }; f.write(b, 4); };
    auto w16 = [&](uint16_t v) { char b[2] = { (char) (v & 255), (char) ((v >> 8) & 255) }; f.write(b, 2); };
    f.write("RIFF", 4); w32(36u + dataBytes); f.write("WAVE", 4);
    f.write("fmt ", 4); w32(16); w16(1); w16(2); w32((uint32_t) sampleRate); w32((uint32_t) sampleRate * 6u); w16(6); w16(24);
    f.write("data", 4); w32(dataBytes);
    for (uint32_t i = 0; i < frames; ++i)
        for (int c = 0; c < 2; ++c)
        {
            const float v = std::max(-1.0f, std::min(1.0f, (c == 0 ? l : r)[i]));
            const int32_t q = (int32_t) std::lround(v * 8388607.0f);
            const char b[3] = { (char) (q & 255), (char) ((q >> 8) & 255), (char) ((q >> 16) & 255) };
            f.write(b, 3);
        }
    return (bool) f;
}
} // namespace sgi
