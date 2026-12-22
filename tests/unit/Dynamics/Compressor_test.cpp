#include <cmath>
#include <gtest/gtest.h>
#include <iostream>
#include <utility>
#include <vector>

#include "dsp/Dynamics/Compressor.h"
#include "dsp/Numbers/Random.h"
#include "tests/unit/TestHelpers.h"

namespace jp::test
{

namespace
{
struct CurveCase
{
    const char* name;
    float threshold;
    float knee;
    float ratio;
    std::vector<std::pair<float, float>> points;
};

/// Sine of the given peak level in dBFS; returns the gain change in dB after the settle time and the ripple
/// (largest minus smallest gain change) over the next second.
struct SteadyState
{
    double gainDb;
    double rippleDb;
};

SteadyState steadyState(Compressor& compressor, const double frequency, const double peakDb)
{
    compressor.reset();
    const double amplitude = std::pow(10.0, peakDb / 20.0);
    double low = 1e9;
    double high = -1e9;
    double sum = 0.0;
    const size_t settle = 96000;
    const size_t measure = 48000;
    for (size_t i = 0; i < settle + measure; ++i)
    {
        const auto x =
            static_cast<float>(amplitude * std::sin(2.0 * c_pi * frequency * static_cast<double>(i) / 48000.0));
        static_cast<void>(compressor.process(x));
        if (i >= settle)
        {
            const double g = static_cast<double>(compressor.getGainDb());
            low = std::min(low, g);
            high = std::max(high, g);
            sum += g;
        }
    }
    return {sum / static_cast<double>(measure), high - low};
}
}

TEST(CompressorCurve, MatchesTheCasesOfTheAbacDspTest)
{
    // the expected gain changes of AbacDsp's DynamicRangeCompression test (GainComputer, no makeup)
    const std::vector<CurveCase> cases{
        {"hard knee",
         -20.0f,
         0.0f,
         4.0f,
         {{0.0f, -15.0f}, {-10.0f, -7.5f}, {-11.0f, -6.75f}, {-19.0f, -0.75f}, {-20.0f, 0.0f}, {-60.0f, 0.0f}}},
        {"soft knee 6 dB",
         -20.0f,
         6.0f,
         4.0f,
         {{0.0f, -15.0f},
          {-17.0f, -2.25f},
          {-18.0f, -1.5625f},
          {-19.0f, -1.0f},
          {-20.0f, -0.5625f},
          {-21.0f, -0.25f},
          {-22.0f, -0.0625f},
          {-23.0f, 0.0f},
          {-60.0f, 0.0f}}},
        {"threshold -40",
         -40.0f,
         6.0f,
         4.0f,
         {{0.0f, -30.0f}, {-35.0f, -3.75f}, {-38.0f, -1.5625f}, {-40.0f, -0.5625f}, {-43.0f, 0.0f}}},
        {"ratio 200 (AbacDsp's limiter ratio)",
         -20.0f,
         2.0f,
         200.0f,
         {{-10.0f, -9.95f}, {-19.0f, -0.995f}, {-20.0f, -0.24875f}, {-21.0f, 0.0f}}},
        {"ratio 8", -20.0f, 0.0f, 8.0f, {{-15.0f, -4.375f}, {-17.0f, -2.625f}, {-20.0f, 0.0f}, {-21.0f, 0.0f}}},
        {"ratio 1", -20.0f, 0.0f, 1.0f, {{-15.0f, 0.0f}, {0.0f, 0.0f}, {-24.0f, 0.0f}}}};
    for (const auto& c : cases)
    {
        for (const auto& [level, expected] : c.points)
        {
            EXPECT_NEAR(compressorGainDb(level, c.threshold, c.ratio, c.knee), expected, 1e-4f)
                << c.name << " at " << level << " dB";
        }
    }
}

TEST(CompressorCurve, KneeJoinsWithTheSameValueAndSlope)
{
    const float knee = 6.0f;
    const float threshold = -20.0f;
    for (const float edge : {threshold - 0.5f * knee, threshold + 0.5f * knee})
    {
        const float below = compressorGainDb(edge - 1e-3f, threshold, 4.0f, knee);
        const float above = compressorGainDb(edge + 1e-3f, threshold, 4.0f, knee);
        EXPECT_NEAR(below, above, 2e-3f);
        EXPECT_NEAR((above - below) / 2e-3f, edge < threshold ? 0.0f : -0.75f, 0.01f);
    }
}

TEST(CompressorCurve, RatioBelowOneIsClampedToNoChange)
{
    EXPECT_EQ(compressorGainDb(0.0f, -20.0f, 0.5f, 6.0f), 0.0f);
    EXPECT_EQ(compressorGainDb(0.0f, -20.0f, -3.0f, 6.0f), 0.0f);
}

TEST(Compressor, RatioOneIsTransparentBitForBit)
{
    Compressor compressor;
    compressor.setThresholdDb(-60.0f);
    compressor.setRatio(1.0f);
    Random random(5);
    for (size_t i = 0; i < 48000; ++i)
    {
        const float x = random.uniform() * 2.0f - 1.0f;
        EXPECT_EQ(compressor.process(x), x);
    }
}

TEST(Compressor, SteadyGainFollowsTheStaticCurveOfTheRmsLevel)
{
    // the detector reads the RMS, so a sine of peak P dBFS is at P - 3.01 dB
    for (const double frequency : {98.0, 1000.0})
    {
        for (const auto [thresholdDb, ratio, peakDb] : {std::tuple<float, float, double>{-30.0f, 4.0f, -12.0},
                                                        {-30.0f, 20.0f, -6.0},
                                                        {-20.0f, 2.0f, -3.0},
                                                        {-20.0f, 4.0f, -40.0}})
        {
            Compressor compressor;
            compressor.setThresholdDb(thresholdDb);
            compressor.setRatio(ratio);
            const auto result = steadyState(compressor, frequency, peakDb);
            const double rmsDb = peakDb - 10.0 * std::log10(2.0);
            const double expected = static_cast<double>(
                compressorGainDb(static_cast<float>(rmsDb), thresholdDb, ratio, Compressor::c_kneeDb));
            std::cout << "[ compress ] " << frequency << " Hz, " << peakDb << " dBFS, threshold " << thresholdDb
                      << " ratio " << ratio << ": gain " << result.gainDb << " dB (curve " << expected << "), ripple "
                      << result.rippleDb << " dB\n";
            // the peak follower after the RMS stage sees the ripple of the mean square: up to 0.1 dB at 98 Hz
            EXPECT_NEAR(result.gainDb, expected, 0.15);
        }
    }
}

TEST(Compressor, LowNotesRippleLittle)
{
    // a peak follower ripples 0.32 dB on this note (documentation/Compressor); the RMS stage 0.03 dB
    Compressor compressor;
    compressor.setThresholdDb(-30.0f);
    compressor.setRatio(4.0f);
    compressor.setAttackMs(20.0f);
    compressor.setReleaseMs(100.0f);
    for (const double frequency : {40.0, 98.0})
    {
        const auto result = steadyState(compressor, frequency, -12.0);
        std::cout << "[ compress ] " << frequency << " Hz at -12 dBFS: ripple " << result.rippleDb << " dB\n";
        EXPECT_LT(result.rippleDb, 0.1) << frequency;
    }
}

TEST(Compressor, AttackAndReleaseSetTheSpeed)
{
    // time until 90 % of the final gain reduction is reached after a step from silence to -12 dBFS
    const auto attackSamples = [](const float attackMs)
    {
        Compressor compressor;
        compressor.setThresholdDb(-30.0f);
        compressor.setRatio(4.0f);
        compressor.setAttackMs(attackMs);
        compressor.setReleaseMs(100.0f);
        for (size_t i = 0; i < 480000; ++i)
        {
            static_cast<void>(compressor.process(0.25f * std::sin(0.3f * static_cast<float>(i))));
            if (compressor.getGainDb() < -0.9f * 11.2f)
            {
                return i;
            }
        }
        return size_t{0};
    };
    const size_t fast = attackSamples(5.0f);
    const size_t medium = attackSamples(20.0f);
    const size_t slow = attackSamples(100.0f);
    std::cout << "[ compress ] 90 % of the gain reduction after " << fast << ", " << medium << ", " << slow
              << " samples at attack 5, 20, 100 ms\n";
    EXPECT_GT(fast, 0u);
    EXPECT_LT(fast, medium);
    EXPECT_LT(medium, slow);
    // the RMS stage (20 ms) bounds the fastest attack; the slow one is set by the follower
    EXPECT_GT(static_cast<double>(slow), 0.05 * 48000.0);

    // release: the gain reduction is gone sooner with a short release
    const auto releaseSamples = [](const float releaseMs)
    {
        Compressor compressor;
        compressor.setThresholdDb(-30.0f);
        compressor.setRatio(4.0f);
        compressor.setAttackMs(5.0f);
        compressor.setReleaseMs(releaseMs);
        for (size_t i = 0; i < 48000; ++i)
        {
            static_cast<void>(compressor.process(0.25f * std::sin(0.3f * static_cast<float>(i))));
        }
        for (size_t i = 0; i < 480000; ++i)
        {
            static_cast<void>(compressor.process(0.0f));
            if (compressor.getGainDb() > -0.5f)
            {
                return i;
            }
        }
        return size_t{0};
    };
    const size_t shortRelease = releaseSamples(50.0f);
    const size_t longRelease = releaseSamples(500.0f);
    std::cout << "[ compress ] gain reduction below 0.5 dB after " << shortRelease << " and " << longRelease
              << " samples at release 50 and 500 ms\n";
    EXPECT_GT(shortRelease, 0u);
    EXPECT_LT(shortRelease, longRelease);
}

TEST(Compressor, SilenceAndResetAreClean)
{
    Compressor compressor;
    compressor.setThresholdDb(-30.0f);
    compressor.setRatio(10.0f);
    for (size_t i = 0; i < 4800; ++i)
    {
        const float y = compressor.process(0.0f);
        EXPECT_EQ(y, 0.0f);
        EXPECT_EQ(compressor.getGainDb(), 0.0f);
    }
    for (size_t i = 0; i < 4800; ++i)
    {
        static_cast<void>(compressor.process(0.8f));
    }
    EXPECT_LT(compressor.getGainDb(), -1.0f);
    compressor.reset();
    EXPECT_EQ(compressor.getGainDb(), 0.0f);
    EXPECT_EQ(compressor.process(0.0f), 0.0f);
}

TEST(Compressor, ProcessIsTheGainForTheInputItself)
{
    Compressor whole;
    Compressor split;
    for (auto* compressor : {&whole, &split})
    {
        compressor->setThresholdDb(-30.0f);
        compressor->setRatio(4.0f);
    }
    Random random(7);
    for (size_t i = 0; i < 48000; ++i)
    {
        const float x = random.uniform() * 2.0f - 1.0f;
        EXPECT_EQ(whole.process(x), x * split.gainFor(x));
    }
}

TEST(Compressor, TheGainFollowsTheKeyNotTheSignal)
{
    Compressor compressor;
    compressor.setThresholdDb(-30.0f);
    compressor.setRatio(4.0f);
    float gain = 1.0f;
    for (size_t i = 0; i < 48000; ++i)
    {
        gain = compressor.gainFor(0.0f);
    }
    EXPECT_EQ(gain, 1.0f);
    for (size_t i = 0; i < 48000; ++i)
    {
        gain = compressor.gainFor(0.5f);
    }
    // a constant 0.5 reads -6.02 dB: 23.98 dB above the threshold, three quarters of it reduced
    EXPECT_NEAR(20.0f * std::log10(gain), -0.75f * (30.0f - 6.0206f), 0.01f);
}

TEST(Compressor, TheKneeIsSettable)
{
    for (const float knee : {0.0f, 6.0f, 18.0f})
    {
        Compressor compressor;
        compressor.setThresholdDb(-20.0f);
        compressor.setRatio(4.0f);
        compressor.setKneeDb(knee);
        for (size_t i = 0; i < 96000; ++i)
        {
            static_cast<void>(compressor.gainFor(0.1f)); // -20 dB, at the threshold
        }
        // at the threshold the soft knee has reduced s (knee / 2)^2 / (2 knee) = s knee / 8
        EXPECT_NEAR(compressor.getGainDb(), -0.75f * knee / 8.0f, 0.01f) << knee;
    }
}

TEST(Compressor, AWindowOfZeroIsAPeakDetector)
{
    Compressor compressor;
    compressor.setThresholdDb(-30.0f);
    compressor.setRatio(4.0f);
    compressor.setRmsMs(0.0f);
    compressor.setAttackMs(5.0f);
    compressor.setReleaseMs(1000.0f);
    const auto result = steadyState(compressor, 997.0, -12.0);
    // the peak, not the RMS value 3 dB below it (which would give 2.3 dB less reduction); the follower settles
    // a little under the peak, because it rises only while the wave is above it (0.13 dB of gain here)
    EXPECT_NEAR(result.gainDb, compressorGainDb(-12.0f, -30.0f, 4.0f, Compressor::c_kneeDb), 0.2);
}

TEST(Compressor, TheEnvelopeRunsAtRatioOne)
{
    Compressor compressor;
    compressor.setRatio(1.0f);
    for (size_t i = 0; i < 48000; ++i)
    {
        static_cast<void>(compressor.gainFor(0.5f));
    }
    EXPECT_NEAR(compressor.getEnvelope(), 0.5f, 1e-3f);
}

TEST(Compressor, TimesFollowTheSampleRate)
{
    const auto samplesToGain = [](const float sampleRate)
    {
        Compressor compressor;
        compressor.setSampleRate(sampleRate);
        compressor.setThresholdDb(-30.0f);
        compressor.setRatio(4.0f);
        compressor.setAttackMs(50.0f);
        for (size_t i = 0; i < static_cast<size_t>(sampleRate); ++i)
        {
            static_cast<void>(compressor.process(
                0.25f * std::sin(static_cast<float>(c_pi) * 2.0f * 1000.0f * static_cast<float>(i) / sampleRate)));
            if (compressor.getGainDb() < -0.9f * 11.2f)
            {
                return static_cast<double>(i) / static_cast<double>(sampleRate);
            }
        }
        return 0.0;
    };
    const double at48 = samplesToGain(48000.0f);
    const double at96 = samplesToGain(96000.0f);
    std::cout << "[ compress ] time to 90 % of the gain reduction: " << at48 << " s at 48 kHz, " << at96
              << " s at 96 kHz\n";
    EXPECT_NEAR(at96, at48, 0.003);
}

}
