#include <gtest/gtest.h>

#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstdio>
#include <vector>

#include "dsp/Generators/PulseCarrierSource.h"

namespace jp::test
{

namespace
{
constexpr double c_sampleRate{48000.0};
constexpr double c_pi{3.14159265358979323846};

const PulseCarrierSource& sharedSource()
{
    static const PulseCarrierSource source;
    return source;
}

/// The share of a cycle in which the pulse is above zero, on a fine grid of phases.
double measuredDuty(PulseCarrierSource& source)
{
    constexpr int points = 20000;
    int above = 0;
    for (int i = 0; i < points; ++i)
    {
        above += source.process((static_cast<double>(i) + 0.5) / points).peakNormalised > 0.0f ? 1 : 0;
    }
    return static_cast<double>(above) / points;
}

struct Measure
{
    double rms;
    double mean;
};

/// RMS and mean of the equal-RMS output over a whole number of periods at frequency f (a fine phase grid).
Measure measure(PulseCarrierSource& source, const double f)
{
    source.setIncrement(f / c_sampleRate);
    constexpr int points = 100000;
    double sum = 0.0;
    double sumOfSquares = 0.0;
    for (int i = 0; i < points; ++i)
    {
        const double v = static_cast<double>(source.process((static_cast<double>(i) + 0.5) / points).equalRms);
        sum += v;
        sumOfSquares += v * v;
    }
    return {std::sqrt(sumOfSquares / points), sum / points};
}
}

TEST(PulseCarrierSource, TheDutyAtTheAnchorsIsFiftyTwentyAndFivePercent)
{
    PulseCarrierSource source = sharedSource();
    source.setIncrement(100.0 / c_sampleRate);
    for (const auto& [shape, duty] : {std::pair{0.0f, 0.5}, std::pair{0.5f, 0.2}, std::pair{1.0f, 0.05}})
    {
        source.setShape(shape);
        const double measured = measuredDuty(source);
        std::printf("[ pulse    ] shape %.1f: duty %.4f (%.2f)\n", static_cast<double>(shape), measured, duty);
        EXPECT_NEAR(measured, duty, 0.01) << shape;
    }
}

TEST(PulseCarrierSource, TheDutySweepsContinuouslyWithoutAStaircase)
{
    PulseCarrierSource source = sharedSource();
    source.setIncrement(100.0 / c_sampleRate);
    double previous = 1.0;
    double largestStep = 0.0;
    for (int i = 0; i <= 100; ++i)
    {
        const auto shape = static_cast<float>(i) / 100.0f;
        source.setShape(shape);
        const double duty = measuredDuty(source);
        EXPECT_NEAR(duty, static_cast<double>(PulseCarrierSource::dutyForShape(shape)), 0.01) << shape;
        if (i > 0)
        {
            EXPECT_LT(duty, previous) << "monotonic at " << shape;
            largestStep = std::max(largestStep, previous - duty);
        }
        previous = duty;
    }
    // 45 % over 100 steps; a staircase between three anchors would make steps of at least 15 %
    EXPECT_LT(largestStep, 0.01);
}

TEST(PulseCarrierSource, ThePulseHasTwoLevelsApartFromItsEdges)
{
    PulseCarrierSource source = sharedSource();
    source.setIncrement(100.0 / c_sampleRate);
    for (const float shape : {0.0f, 0.25f, 0.5f, 0.75f, 1.0f})
    {
        source.setShape(shape);
        constexpr int points = 20000;
        int between = 0;
        for (int i = 0; i < points; ++i)
        {
            const float v = source.process((static_cast<double>(i) + 0.5) / points).peakNormalised;
            ASSERT_LE(std::abs(v), 1.0f);
            between += std::abs(v) < 0.95f ? 1 : 0;
        }
        const double share = static_cast<double>(between) / points;
        std::printf("[ pulse    ] shape %.2f: %.2f %% of the cycle between the two levels (edges)\n",
                    static_cast<double>(shape), 100.0 * share);
        EXPECT_LT(share, 0.04) << shape;
    }
}

TEST(PulseCarrierSource, TheEdgeSpeedDoesNotDependOnTheDuty)
{
    // the largest slope of the pulse per cycle: 2 pi k at the crossing, whatever the threshold
    PulseCarrierSource source = sharedSource();
    source.setIncrement(100.0 / c_sampleRate);
    std::vector<double> slopes;
    for (const float shape : {0.0f, 0.5f, 1.0f})
    {
        source.setShape(shape);
        constexpr int points = 400000;
        double largest = 0.0;
        double previous = static_cast<double>(source.process(0.0).peakNormalised);
        for (int i = 1; i <= points; ++i)
        {
            const double v = static_cast<double>(source.process(static_cast<double>(i) / points).peakNormalised);
            largest = std::max(largest, std::abs(v - previous) * points);
            previous = v;
        }
        slopes.push_back(largest);
    }
    std::printf("[ pulse    ] steepest edge per cycle at shape 0, 0.5, 1: %.1f %.1f %.1f (2 pi k = %.1f)\n", slopes[0],
                slopes[1], slopes[2], 2.0 * c_pi * PulseCarrierSource::edgeGainForIncrement(100.0 / c_sampleRate));
    for (const double slope : slopes)
    {
        EXPECT_NEAR(slope, slopes[0], 0.03 * slopes[0]);
    }
}

TEST(PulseCarrierSource, MeanAndLevelAreTheSameAtEveryShapeAndFrequency)
{
    PulseCarrierSource source = sharedSource();
    double lowest = 1e9;
    double highest = 0.0;
    double worstMean = 0.0;
    double worstShape = 0.0;
    double worstFrequency = 0.0;
    for (const double f : {0.5, 4.0, 100.0, 440.0, 2000.0, 5000.0, 11000.0})
    {
        for (int step = 0; step <= 10; ++step)
        {
            source.setShape(static_cast<float>(step) / 10.0f);
            const auto m = measure(source, f);
            lowest = std::min(lowest, m.rms);
            highest = std::max(highest, m.rms);
            if (std::abs(m.mean) > worstMean)
            {
                worstMean = std::abs(m.mean);
                worstShape = static_cast<double>(step) / 10.0;
                worstFrequency = f;
            }
        }
    }
    const double spreadDb = 20.0 * std::log10(highest / lowest);
    std::printf("[ pulse    ] 0.5 Hz to 11 kHz, shape 0 to 100 %%: rms %.5f to %.5f (%.4f dB), largest mean %.2e "
                "(shape %.1f, %.1f Hz)\n",
                lowest, highest, spreadDb, worstMean, worstShape, worstFrequency);
    EXPECT_LT(spreadDb, 0.05);
    EXPECT_NEAR(lowest, static_cast<double>(c_carrierRms), 0.003);
    EXPECT_LT(worstMean, 1e-4);
}

TEST(PulseCarrierSource, TheTablesAgreeWithADirectQuadratureBetweenGridPoints)
{
    PulseCarrierSource source = sharedSource();
    // off-grid shapes and frequencies: the interpolated gain must still give RMS 0.5 and no DC when measured
    double worstDb = 0.0;
    double worstMean = 0.0;
    for (const float shape : {0.013f, 0.171f, 0.337f, 0.499f, 0.503f, 0.62f, 0.777f, 0.941f})
    {
        for (const double f : {63.0, 187.0, 313.0, 877.0, 1500.0, 3333.0})
        {
            source.setShape(shape);
            const auto m = measure(source, f);
            worstDb = std::max(worstDb, std::abs(20.0 * std::log10(m.rms / static_cast<double>(c_carrierRms))));
            worstMean = std::max(worstMean, std::abs(m.mean));
        }
    }
    std::printf("[ pulse    ] between grid points: level within %.4f dB, mean %.2e\n", worstDb, worstMean);
    EXPECT_LT(worstDb, 0.02);
    EXPECT_LT(worstMean, 5e-5);
}

TEST(PulseCarrierSource, TheEdgesAreSofterAtAudioRates)
{
    EXPECT_NEAR(PulseCarrierSource::edgeGainForIncrement(1.0 / c_sampleRate), PulseCarrierSource::c_maxEdgeGain, 1e-9);
    EXPECT_NEAR(PulseCarrierSource::edgeGainForIncrement(2000.0 / c_sampleRate), 0.175 / (2.0 * 2000.0 / c_sampleRate),
                1e-9);
    EXPECT_NEAR(PulseCarrierSource::edgeGainForIncrement(0.25), PulseCarrierSource::c_minEdgeGain, 0.0);
}

TEST(PulseCarrierSource, BuildingTakesALimitedTime)
{
    const auto start = std::chrono::steady_clock::now();
    const PulseCarrierSource source;
    const double milliseconds =
        std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - start).count();
    std::printf("[ pulse    ] tables built in %.2f ms on this machine\n", milliseconds);
    EXPECT_LT(milliseconds, 200.0);
    EXPECT_GT(source.duty(), 0.0f);
}

TEST(PulseCarrierSource, AShapeOutsideTheRangeIsClamped)
{
    PulseCarrierSource source = sharedSource();
    source.setShape(7.0f);
    EXPECT_EQ(source.shape(), 1.0f);
    source.setShape(-1.0f);
    EXPECT_EQ(source.shape(), 0.0f);
    source.setShape(std::nanf(""));
    EXPECT_EQ(source.shape(), 0.0f);
}

}
