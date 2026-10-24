#include <gtest/gtest.h>

#include <cmath>
#include <cstdio>
#include <vector>

#include "dsp/Generators/NoiseCarrierSource.h"
#include "tests/unit/TestHelpers.h"

namespace jp::test
{

namespace
{
/// RMS and mean of the equal-RMS output while the phase runs at the given increment.
std::pair<double, double> measure(NoiseCarrierSource& source, const double increment, const size_t length)
{
    double sum = 0.0;
    double sumOfSquares = 0.0;
    double phase = 0.0;
    for (size_t i = 0; i < length; ++i)
    {
        const double v = static_cast<double>(source.process(phase).equalRms);
        sum += v;
        sumOfSquares += v * v;
        phase += increment;
        phase -= std::floor(phase);
    }
    return {std::sqrt(sumOfSquares / static_cast<double>(length)), sum / static_cast<double>(length)};
}
}

TEST(NoiseCarrierSource, TheAnchorsAreASineAPinkNoiseAndAWhiteNoise)
{
    NoiseCarrierSource source;
    source.setShape(0.0f);
    for (const double phase : {0.0, 0.1, 0.25, 0.6, 0.9})
    {
        EXPECT_NEAR(static_cast<double>(source.process(phase).equalRms),
                    static_cast<double>(c_carrierRms) * std::sqrt(2.0) * std::sin(2.0 * c_pi * phase), 1e-6);
    }
    source.setShape(1.0f);
    float peak = 0.0f;
    for (int i = 0; i < 100000; ++i)
    {
        peak = std::max(peak, std::abs(source.process(0.0).equalRms));
    }
    EXPECT_NEAR(static_cast<double>(peak), static_cast<double>(c_carrierRms) * std::sqrt(3.0), 0.01)
        << "uniform white noise: bounded by its peak";
}

TEST(NoiseCarrierSource, PinkNoiseFallsByThreeDecibelsPerOctave)
{
    NoiseCarrierSource source;
    source.setShape(0.5f);
    for (int i = 0; i < 4096; ++i)
    {
        static_cast<void>(source.process(0.0));
    }
    const auto deviation = pinkSlopeDeviation([&] { return source.process(0.0).equalRms; }, 400);
    std::printf("[ noise    ] pink anchor: largest deviation from -3 dB per octave %.3f dB at %.0f Hz\n",
                deviation.worstDb, deviation.atHz);
    EXPECT_LT(deviation.worstDb, 0.6) << "the filter's own 0.45 dB plus the scatter of the measurement";
}

TEST(NoiseCarrierSource, WhiteNoiseIsFlat)
{
    NoiseCarrierSource source;
    source.setShape(1.0f);
    const auto deviation = pinkSlopeDeviation([&] { return source.process(0.0).equalRms; }, 200);
    // white noise has a slope of +3 dB per octave relative to the pink line: a power density that does not fall
    EXPECT_GT(deviation.worstDb, 6.0) << "far from pink, as it should be";
}

TEST(NoiseCarrierSource, TheLevelIsTheSameAtEveryShape)
{
    double lowest = 1e9;
    double highest = 0.0;
    double worstMean = 0.0;
    for (int step = 0; step <= 10; ++step)
    {
        NoiseCarrierSource source;
        source.setShape(static_cast<float>(step) / 10.0f);
        const auto [rms, mean] = measure(source, 440.0 / 48000.0, 4000000);
        lowest = std::min(lowest, rms);
        highest = std::max(highest, rms);
        worstMean = std::max(worstMean, std::abs(mean));
    }
    const double spreadDb = 20.0 * std::log10(highest / lowest);
    std::printf("[ noise    ] shape 0 to 100 %%: rms %.5f to %.5f (%.4f dB), largest mean %.2e over 4e6 samples\n",
                lowest, highest, spreadDb, worstMean);
    EXPECT_LT(spreadDb, 0.1);
    EXPECT_NEAR(lowest, static_cast<double>(c_carrierRms), 0.01);
    // a statistical mean: pink noise wanders slowly, about 0.9 % of the RMS over 4e6 samples
    EXPECT_LT(worstMean, 0.015 * static_cast<double>(c_carrierRms));
}

TEST(NoiseCarrierSource, WithTheNoiseAtFullShapeTheFrequencyIsDead)
{
    NoiseCarrierSource a;
    NoiseCarrierSource b;
    a.setShape(1.0f);
    b.setShape(1.0f);
    for (int i = 0; i < 10000; ++i)
    {
        EXPECT_EQ(a.process(0.0).equalRms, b.process(static_cast<double>(i % 997) / 997.0).equalRms) << i;
    }
}

TEST(NoiseCarrierSource, TheToneStillFollowsThePhaseBelowFullShape)
{
    NoiseCarrierSource source;
    source.setShape(0.1f);
    const float a = source.process(0.25).equalRms;
    NoiseCarrierSource other;
    other.setShape(0.1f);
    const float b = other.process(0.75).equalRms;
    EXPECT_GT(std::abs(a - b), 0.3f);
}

TEST(NoiseCarrierSource, ItIsTheSameSequenceAfterEveryReset)
{
    NoiseCarrierSource source;
    source.setShape(0.7f);
    std::vector<float> first;
    for (int i = 0; i < 5000; ++i)
    {
        first.push_back(source.process(0.1).equalRms);
    }
    source.reset();
    for (int i = 0; i < 5000; ++i)
    {
        EXPECT_EQ(source.process(0.1).equalRms, first[static_cast<size_t>(i)]) << i;
    }
    NoiseCarrierSource fresh;
    fresh.setShape(0.7f);
    for (int i = 0; i < 5000; ++i)
    {
        EXPECT_EQ(fresh.process(0.1).equalRms, first[static_cast<size_t>(i)]) << i;
    }
}

TEST(NoiseCarrierSource, TheGateFormStaysInsideOneAndTheSineIsAtFullPeak)
{
    NoiseCarrierSource source;
    for (const float shape : {0.0f, 0.2f, 0.5f, 0.8f, 1.0f})
    {
        source.setShape(shape);
        float highest = 0.0f;
        for (int i = 0; i < 20000; ++i)
        {
            const auto out = source.process(static_cast<double>(i % 1000) / 1000.0);
            ASSERT_LE(std::abs(out.peakNormalised), 1.0f);
            highest = std::max(highest, std::abs(out.peakNormalised));
        }
        if (shape == 0.0f)
        {
            EXPECT_NEAR(highest, 1.0f, 1e-3f);
        }
        EXPECT_GT(highest, 0.5f);
    }
}

TEST(NoiseCarrierSource, AShapeOutsideTheRangeIsClamped)
{
    NoiseCarrierSource source;
    source.setShape(4.0f);
    EXPECT_EQ(source.shape(), 1.0f);
    source.setShape(-4.0f);
    EXPECT_EQ(source.shape(), 0.0f);
    source.setShape(std::nanf(""));
    EXPECT_EQ(source.shape(), 0.0f);
}

}
