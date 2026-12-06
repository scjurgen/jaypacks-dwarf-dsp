#include <algorithm>
#include <cmath>
#include <cstddef>
#include <gtest/gtest.h>
#include <iostream>
#include <vector>

#include "dsp/Filters/HalfbandFir.h"
#include "tests/unit/TestHelpers.h"

namespace jp::test
{

namespace
{
constexpr size_t c_taps{23};
constexpr double c_attenuationDb{90.0};
constexpr double c_rate{48000.0};
using Kernel = HalfbandKernel<c_taps>;

std::vector<float> sine(const double hz, const double rate, const size_t samples, const double amplitude = 0.5)
{
    std::vector<float> x(samples);
    for (size_t i = 0; i < samples; ++i)
    {
        x[i] = static_cast<float>(amplitude * std::sin(2.0 * c_pi * hz * static_cast<double>(i) / rate));
    }
    return x;
}

std::vector<float> decimate(const Kernel& kernel, const std::vector<float>& x)
{
    HalfbandDecimator<c_taps> decimator{kernel};
    std::vector<float> y;
    for (size_t i = 0; i + 1 < x.size(); i += 2)
    {
        y.push_back(decimator.process(x[i], x[i + 1]));
    }
    return y;
}

std::vector<float> interpolate(const Kernel& kernel, const std::vector<float>& x)
{
    HalfbandInterpolator<c_taps> interpolator{kernel};
    std::vector<float> y;
    for (const float v : x)
    {
        float first = 0.0f;
        float second = 0.0f;
        interpolator.process(v, first, second);
        y.push_back(first);
        y.push_back(second);
    }
    return y;
}

/// The part after the filters' start-up.
std::vector<float> tail(const std::vector<float>& x, const size_t skip)
{
    return {x.begin() + static_cast<std::ptrdiff_t>(skip), x.end()};
}
}

TEST(HalfbandFir, KernelIsHalfBandWithUnitDcAndZeroNyquist)
{
    const auto kernel = designHalfband<c_taps>(c_attenuationDb);
    EXPECT_EQ(Kernel::c_centre, 11u);
    EXPECT_EQ(Kernel::c_pairs, 6u);
    EXPECT_NEAR(halfbandAmplitude(kernel, 0.0, c_rate), 1.0, 1e-15);
    EXPECT_NEAR(halfbandAmplitude(kernel, 24000.0, c_rate), 0.0, 1e-15);
    // A(w) + A(pi - w) = 1
    for (const double f : {100.0, 3000.0, 7000.0, 11000.0, 12000.0})
    {
        EXPECT_NEAR(halfbandAmplitude(kernel, f, c_rate) + halfbandAmplitude(kernel, 24000.0 - f, c_rate), 1.0, 1e-14)
            << f;
    }
    // the sign of the ideal half-band response: positive, negative, positive ... from the centre
    for (size_t k = 0; k < Kernel::c_pairs; ++k)
    {
        EXPECT_EQ(kernel.odd[k] > 0.0, k % 2 == 0) << k;
    }
}

TEST(HalfbandFir, PassBandToFiveKilohertzAndStopBandFromNineteen)
{
    // the tank of Jays Twin needs the pass band up to its 4.3 kHz lowpass, and what folds below 5 kHz attenuated
    const auto kernel = designHalfband<c_taps>(c_attenuationDb);
    double pass = 0.0;
    for (double f = 0.0; f <= 5000.0; f += 10.0)
    {
        pass = std::max(pass, std::abs(toDb(halfbandAmplitude(kernel, f, c_rate))));
    }
    double stop = -300.0;
    for (double f = 19000.0; f <= 24000.0; f += 10.0)
    {
        stop = std::max(stop, toDb(halfbandAmplitude(kernel, f, c_rate)));
    }
    std::cout << "[ halfband ] " << c_taps << " taps, " << c_attenuationDb << " dB: pass ripple to 5 kHz " << pass
              << " dB, stop band from 19 kHz " << stop << " dB\n";
    EXPECT_LT(pass, 0.001);
    EXPECT_LT(stop, -88.0);
}

TEST(HalfbandFir, DecimatorFollowsTheTheoryAndRejectsWhatWouldFold)
{
    const auto kernel = designHalfband<c_taps>(c_attenuationDb);
    const size_t n = 96000;
    for (const double f : {200.0, 1000.0, 4000.0, 8000.0})
    {
        const auto y = tail(decimate(kernel, sine(f, c_rate, n)), 100);
        const double gain = std::abs(toneAmplitude(y, f, c_rate / 2.0)) / 0.5;
        EXPECT_NEAR(toDb(gain), toDb(halfbandAmplitude(kernel, f, c_rate)), 0.001) << f;
    }
    // 20 kHz folds to 4 kHz at 24 kHz
    const auto y = tail(decimate(kernel, sine(20000.0, c_rate, n)), 100);
    const double folded = std::abs(toneAmplitude(y, 4000.0, c_rate / 2.0)) / 0.5;
    std::cout << "[ halfband ] 20 kHz folded to 4 kHz: " << toDb(folded) << " dB\n";
    EXPECT_LT(toDb(folded), -88.0);
}

TEST(HalfbandFir, InterpolatorFollowsTheTheoryAndRejectsTheImage)
{
    const auto kernel = designHalfband<c_taps>(c_attenuationDb);
    const size_t n = 48000;
    for (const double f : {200.0, 3000.0, 5000.0})
    {
        const auto y = tail(interpolate(kernel, sine(f, c_rate / 2.0, n)), 100);
        const double gain = std::abs(toneAmplitude(y, f, c_rate)) / 0.5;
        const double image = std::abs(toneAmplitude(y, 24000.0 - f, c_rate)) / 0.5;
        EXPECT_NEAR(toDb(gain), toDb(halfbandAmplitude(kernel, f, c_rate)), 0.001) << f;
        EXPECT_LT(toDb(image), -88.0) << f;
    }
}

TEST(HalfbandFir, DownAndUpIsTheInputDelayedInThePassBand)
{
    const auto kernel = designHalfband<c_taps>(c_attenuationDb);
    const auto x = sine(1234.5, c_rate, 9600);
    const auto y = interpolate(kernel, decimate(kernel, x));
    // the decimator's output stands for the second of its two inputs, the interpolator puts it at the first of its
    // two outputs: one sample less than the two filter delays
    const size_t delay = 2 * Kernel::c_centre - 1;
    double worst = 0.0;
    for (size_t i = 200; i < y.size(); ++i)
    {
        worst = std::max(worst, static_cast<double>(std::abs(y[i] - x[i - delay])));
    }
    std::cout << "[ halfband ] down and up against the input " << delay << " samples earlier: worst " << worst << "\n";
    EXPECT_LT(worst, 1e-4);
}

TEST(HalfbandFir, ResetClearsTheState)
{
    const auto kernel = designHalfband<c_taps>(c_attenuationDb);
    HalfbandDecimator<c_taps> decimator{kernel};
    HalfbandInterpolator<c_taps> interpolator{kernel};
    for (int i = 0; i < 50; ++i)
    {
        float a = 0.0f;
        float b = 0.0f;
        static_cast<void>(decimator.process(1.0f, -1.0f));
        interpolator.process(1.0f, a, b);
    }
    decimator.reset();
    interpolator.reset();
    float a = 1.0f;
    float b = 1.0f;
    EXPECT_EQ(decimator.process(0.0f, 0.0f), 0.0f);
    interpolator.process(0.0f, a, b);
    EXPECT_EQ(a, 0.0f);
    EXPECT_EQ(b, 0.0f);
}

}
