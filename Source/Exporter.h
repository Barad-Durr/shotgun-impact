#pragma once
#include <cstdint>
#include <fstream>
#include <memory>
#include <string>
#include <vector>
#include "Engine.h"

// Makes one layer (with its EQ and DRIVE) as a finished stereo sound for saving as a WAV file.
namespace sgi
{
// A made-up gunshot is played through a private copy of the engine and only the chosen layer is kept.
// Silence at the start and end is cut, the end fades out softly, the loudest point is set to -8 dB (headroom).
inline bool renderLayer(const Params& base, int layer, const std::shared_ptr<const Sample> samples[NumLayers],
                        double sampleRate, std::vector<float>& outL, std::vector<float>& outR)
{
    outL.clear(); outR.clear();
    if (layer < 0 || layer >= NumLayers) return false;
    double seconds = layer == LTail ? 9.0 : 1.6;
    if (samples[layer]) seconds = std::max(seconds, (double) samples[layer]->l.size() / sampleRate + 0.6);
    const int total = (int) (seconds * sampleRate);
    const int at = (int) (0.05 * sampleRate);
    std::vector<float> L((size_t) total, 0.0f);
    dsp::Rng rng; rng.s = 12345u;
    const int shotLen = (int) (0.05 * sampleRate);
    for (int i = 0; i < shotLen && at + i < total; ++i)
    {
        const float t = (float) i / (float) sampleRate;
        L[(size_t) (at + i)] = 0.6f * rng.next() * std::exp(-t / 0.006f) * std::min(1.0f, t / 0.0004f);
    }
    std::vector<float> R = L;

    Engine e;
    e.prepare((float) sampleRate);
    for (int ly = 0; ly < NumLayers; ++ly) e.setSample(ly, samples[ly]);
    Params p = base;
    p.distance = 0.0f; p.glue = 0.0f; p.mix = 1.0f; p.exportLayer = layer;
    for (auto& f : p.fx) f.solo = f.mute = false;
    for (int i = 0; i < total; i += 512)
    {
        const int n = std::min(512, total - i);
        e.process(&L[(size_t) i], &R[(size_t) i], n, p);
    }

    float pk = 0.0f;
    for (int i = 0; i < total; ++i) pk = std::max(pk, std::max(std::fabs(L[(size_t) i]), std::fabs(R[(size_t) i])));
    if (!(pk > 1.0e-4f)) return false;
    int first = 0, last = total - 1;
    while (first < total && std::max(std::fabs(L[(size_t) first]), std::fabs(R[(size_t) first])) < pk * 0.003f) ++first;
    while (last > first && std::max(std::fabs(L[(size_t) last]), std::fabs(R[(size_t) last])) < pk * 0.001f) --last;
    first = std::max(0, first - 4);
    const int n = last - first + 1;
    if (n < 16) return false;
    const float g = 0.398f / pk; // -8 dB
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
