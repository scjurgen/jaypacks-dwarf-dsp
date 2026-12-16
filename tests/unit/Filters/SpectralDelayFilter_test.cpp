#include <gtest/gtest.h>

#include <algorithm>
#include <cmath>
#include <complex>
#include <cstdint>
#include <initializer_list>
#include <random>
#include <tuple>
#include <vector>

#include "dsp/Filters/SpectralDelayFilter.h"
#include "tests/unit/TestHelpers.h"

namespace jp::test
{

namespace
{
constexpr float kSampleRate{48000.f};

SpectralDelayFilter makeFilter(const size_t sections, const float a, const float stretch)
{
    SpectralDelayFilter sut{sections, 16.f};
    sut.setSections(sections);
    sut.setCoefficient(a);
    sut.setStretch(stretch);
    return sut;
}

std::vector<double> impulseResponse(SpectralDelayFilter& sut, const size_t length)
{
    std::vector<double> h(length);
    for (size_t n = 0; n < length; ++n)
    {
        h[n] = static_cast<double>(sut.process(n == 0 ? 1.f : 0.f));
    }
    return h;
}

/// Group delay of a finite impulse response: Re(DFT(n h[n]) / DFT(h[n])), exact for the sampled response.
double measuredGroupDelay(const std::vector<double>& h, const double w)
{
    std::complex<double> sum{};
    std::complex<double> weighted{};
    for (size_t n = 0; n < h.size(); ++n)
    {
        const std::complex<double> e = h[n] * std::polar(1.0, -w * static_cast<double>(n));
        sum += e;
        weighted += static_cast<double>(n) * e;
    }
    return (weighted / sum).real();
}

/// Uniform noise in [-1, 1) from the raw generator, the same with every standard library.
std::vector<float> seededNoise(const uint32_t seed, const size_t length)
{
    std::mt19937 engine{seed};
    std::vector<float> noise(length);
    std::generate(noise.begin(), noise.end(), [&engine] { return static_cast<float>(engine() >> 8) * 0x1p-23f - 1.f; });
    return noise;
}

/// Output for seeded noise, one segment per stretch, summed against a second noise: any changed sample moves it.
double probedOutput(SpectralDelayFilter& sut, const std::initializer_list<float> stretches)
{
    const auto in = seededNoise(1, 4096);
    const auto probe = seededNoise(2, in.size());
    double sum{0.0};
    for (const float stretch : stretches)
    {
        sut.setStretch(stretch);
        for (size_t n = 0; n < in.size(); ++n)
        {
            sum += static_cast<double>(sut.process(in[n])) * static_cast<double>(probe[n]);
        }
    }
    return sum;
}
}

TEST(SpectralDelayFilterTest, RunningFilterHasTheTheoreticalGroupDelay)
{
    // a spring's low chirps (Gamper et al. DAFx-11: 100 sections, a 0.62, fC 4.3 kHz), its wide-band chirps
    // (200 sections, a -0.6, unstretched), a stretch in [1, 2) and an integer stretch
    const float springStretch = SpectralDelayFilter::stretchForTransition(4300.f, kSampleRate);
    for (const auto& [sections, a, stretch] :
         {std::tuple{size_t{100}, 0.62f, springStretch}, std::tuple{size_t{200}, -0.6f, 1.f},
          std::tuple{size_t{20}, 0.5f, 1.5f}, std::tuple{size_t{50}, 0.4f, 6.f}})
    {
        auto sut = makeFilter(sections, a, stretch);
        const auto h = impulseResponse(sut, 1 << 16);
        for (double f = 50.0; f < 20000.0; f *= 1.37)
        {
            const double w = 2.0 * c_pi * f / static_cast<double>(kSampleRate);
            const double theory = sut.groupDelay(w);
            EXPECT_NEAR(measuredGroupDelay(h, w), theory, 1e-3 * theory + 0.01)
                << sections << " sections, a " << a << ", stretch " << stretch << " at " << f << " Hz";
        }
    }
}

TEST(SpectralDelayFilterTest, IsAnAllpass)
{
    auto sut = makeFilter(100, 0.62f, 5.58f);
    const auto h = impulseResponse(sut, 1 << 16);
    double energy{0.0};
    for (const double v : h)
    {
        energy += v * v;
    }
    EXPECT_NEAR(energy, 1.0, 1e-4);
    for (const double w : {0.1, 0.7, 2.0, 3.0})
    {
        EXPECT_NEAR(std::abs(sut.response(w)), 1.0, 1e-12);
    }
}

TEST(SpectralDelayFilterTest, TransitionStretchPutsTheGroupDelayMaximumThere)
{
    for (const float hz : {2500.f, 4300.f, 7000.f})
    {
        auto sut = makeFilter(100, 0.62f, SpectralDelayFilter::stretchForTransition(hz, kSampleRate));
        double peakHz{0.0};
        double peak{0.0};
        for (double f = 100.0; f < 1.5 * static_cast<double>(hz); f += 0.5)
        {
            const double d = sut.groupDelay(2.0 * c_pi * f / static_cast<double>(kSampleRate));
            if (d > peak)
            {
                peak = d;
                peakHz = f;
            }
        }
        // a fractional stretch moves the maximum slightly below theta = pi
        EXPECT_NEAR(peakHz, static_cast<double>(hz), 0.003 * static_cast<double>(hz));
    }
    // integer case of eq. 4: fC = fs / (2 K)
    EXPECT_NEAR(SpectralDelayFilter::stretchForTransition(4000.f, kSampleRate), 6.f, 1e-5f);
}

TEST(SpectralDelayFilterTest, IntegerStretchEqualsTheDirectFormOfTheCascade)
{
    // H(z) = ((a + z^-k) / (1 + a z^-k))^M with plain delay lines, in double
    constexpr size_t sections{12};
    constexpr size_t k{5};
    constexpr double a{0.55};
    auto sut = makeFilter(sections, static_cast<float>(a), static_cast<float>(k));
    std::vector<std::vector<double>> in(sections, std::vector<double>(k, 0.0));
    std::vector<std::vector<double>> out(sections, std::vector<double>(k, 0.0));
    size_t pos{0};
    for (size_t n = 0; n < 4000; ++n)
    {
        const double x0 = std::sin(0.013 * static_cast<double>(n)) + (n % 97 == 0 ? 1.0 : 0.0);
        double x = x0;
        for (size_t s = 0; s < sections; ++s)
        {
            const double y = a * x + in[s][pos] - a * out[s][pos];
            in[s][pos] = x;
            out[s][pos] = y;
            x = y;
        }
        pos = (pos + 1) % k;
        EXPECT_NEAR(sut.process(static_cast<float>(x0)), x, 2e-5) << n;
    }
}

TEST(SpectralDelayFilterTest, ZeroCoefficientIsAPureDelay)
{
    auto sut = makeFilter(7, 0.f, 3.f);
    const auto h = impulseResponse(sut, 64);
    for (size_t n = 0; n < h.size(); ++n)
    {
        EXPECT_NEAR(h[n], n == 21 ? 1.0 : 0.0, 1e-7) << n;
    }
}

TEST(SpectralDelayFilterTest, ResetClearsTheState)
{
    auto sut = makeFilter(30, 0.6f, 4.3f);
    for (int n = 0; n < 500; ++n)
    {
        static_cast<void>(sut.process(n % 5 == 0 ? 1.f : -0.3f));
    }
    sut.reset();
    for (int n = 0; n < 500; ++n)
    {
        EXPECT_EQ(sut.process(0.f), 0.f);
    }
}

// Golden master: measured with this test, it guards against changes and says nothing about correctness.
TEST(SpectralDelayFilterTest, OutputMatchesTheRecordedValues)
{
    const float springStretch = SpectralDelayFilter::stretchForTransition(4300.f, kSampleRate);
    constexpr double tolerance{1e-3};

    auto unit = makeFilter(200, -0.6f, 1.f);
    EXPECT_NEAR(probedOutput(unit, {1.f}), 28.510520, tolerance);
    auto stretched = makeFilter(100, 0.62f, springStretch);
    EXPECT_NEAR(probedOutput(stretched, {springStretch}), 1.678959, tolerance);
    auto belowTwo = makeFilter(20, 0.5f, 1.5f);
    EXPECT_NEAR(probedOutput(belowTwo, {1.5f}), 23.832848, tolerance);
    auto changing = makeFilter(100, 0.62f, 1.f);
    EXPECT_NEAR(probedOutput(changing, {1.f, springStretch, 1.f}), 1.989337, tolerance);
}

}
