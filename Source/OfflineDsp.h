#pragma once
// Helpers for the sounds that are made off the audio thread (synth bank, tail impulse responses).
#include <algorithm>
#include <cmath>
#include <cstdint>
#include <vector>

namespace sgi { namespace off
{
constexpr double kPi = 3.14159265358979323846;

struct Rng
{
    uint64_t s = 88172645463325252ull;
    explicit Rng(uint64_t seed = 1) { s = seed * 0x9E3779B97F4A7C15ull + 0x1234567ull; for (int i = 0; i < 4; ++i) next(); }
    uint64_t next() { s ^= s << 13; s ^= s >> 7; s ^= s << 17; return s; }
    double uni() { return (double) (next() >> 11) * (1.0 / 9007199254740992.0); }       // 0..1
    double bi() { return 2.0 * uni() - 1.0; }                                               // -1..1
    double gauss() { return (bi() + bi() + bi() + bi()) * 0.8660254; }                      // about N(0,1)
    double range(double a, double b) { return a + (b - a) * uni(); }
};

struct BQ // RBJ biquad in double
{
    double b0 = 1, b1 = 0, b2 = 0, a1 = 0, a2 = 0, z1 = 0, z2 = 0;
    void set(int type, double fc, double q, double sr) // 0 LP, 1 HP, 2 BP (const 0 dB peak)
    {
        fc = std::min(fc, sr * 0.49); fc = std::max(fc, 1.0);
        const double w = 2.0 * kPi * fc / sr, cs = std::cos(w), sn = std::sin(w), al = sn / (2.0 * q);
        const double a0 = 1.0 + al;
        if (type == 0) { b0 = (1 - cs) * 0.5; b1 = 1 - cs; b2 = b0; }
        else if (type == 1) { b0 = (1 + cs) * 0.5; b1 = -(1 + cs); b2 = b0; }
        else { b0 = al; b1 = 0; b2 = -al; }
        a1 = -2.0 * cs / a0; a2 = (1.0 - al) / a0; b0 /= a0; b1 /= a0; b2 /= a0;
    }
    double process(double x) { const double y = b0 * x + z1; z1 = b1 * x - a1 * y + z2; z2 = b2 * x - a2 * y; return y; }
    void clear() { z1 = z2 = 0; }
};

struct Pink // 1/f noise (Paul Kellet's filter); heavier and less hissy than white noise
{
    double b0 = 0, b1 = 0, b2 = 0, b3 = 0, b4 = 0, b5 = 0, b6 = 0;
    double process(double w)
    {
        b0 = 0.99886 * b0 + w * 0.0555179; b1 = 0.99332 * b1 + w * 0.0750759; b2 = 0.96900 * b2 + w * 0.1538520;
        b3 = 0.86650 * b3 + w * 0.3104856; b4 = 0.55000 * b4 + w * 0.5329522; b5 = -0.7616 * b5 - w * 0.0168980;
        const double p = b0 + b1 + b2 + b3 + b4 + b5 + b6 + w * 0.5362;
        b6 = w * 0.115926;
        return p * 0.11;
    }
};

// A low pass whose corner falls while the sound dies: the highs go first, as in a real blast and its decay.
struct SweepLP
{
    BQ f; double fStart = 8000, fEnd = 1500, tau = 0.02, sr = 48000, q = 0.7071; int tick = 0;
    void init(double s, double a, double b, double t, double qq = 0.7071) { sr = s; fStart = a; fEnd = b; tau = t; q = qq; f.set(0, a, q, sr); tick = 0; }
    double process(double x, double t)
    {
        if ((tick++ & 7) == 0) f.set(0, fEnd + (fStart - fEnd) * std::exp(-t / tau), q, sr);
        return f.process(x);
    }
};

inline double dbToGain(double db) { return std::pow(10.0, db / 20.0); }

// rate*OS -> rate, windowed-sinc low pass (about 90 dB down above 0.54 of the target rate)
inline std::vector<float> decimate(const std::vector<double>& x, int OS)
{
    if (OS <= 1) { std::vector<float> o(x.size()); for (size_t i = 0; i < x.size(); ++i) o[i] = (float) x[i]; return o; }
    const int taps = 48 * OS + 1, mid = taps / 2;
    std::vector<double> h((size_t) taps);
    const double fc = 0.47 / (double) OS; // cycles per (oversampled) sample
    const double beta = 8.0;
    auto i0 = [](double v) { double s = 1, t = 1; for (int k = 1; k < 30; ++k) { t *= (v / (2 * k)) * (v / (2 * k)); s += t; } return s; };
    double sum = 0;
    for (int i = 0; i < taps; ++i)
    {
        const double m = (double) (i - mid);
        const double sinc = m == 0 ? 2 * fc : std::sin(2 * kPi * fc * m) / (kPi * m);
        const double r = m / (double) mid;
        h[(size_t) i] = sinc * i0(beta * std::sqrt(std::max(0.0, 1 - r * r))) / i0(beta);
        sum += h[(size_t) i];
    }
    for (auto& v : h) v /= sum;
    const size_t n = x.size() / (size_t) OS;
    std::vector<float> o(n);
    for (size_t i = 0; i < n; ++i)
    {
        const long c = (long) (i * (size_t) OS);
        double a = 0;
        for (int k = 0; k < taps; ++k) { const long j = c + k - mid; if (j >= 0 && j < (long) x.size()) a += h[(size_t) k] * x[(size_t) j]; }
        o[i] = (float) a;
    }
    return o;
}
}} // namespace sgi::off
