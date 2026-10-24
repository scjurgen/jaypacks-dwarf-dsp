#include <gtest/gtest.h>

#include <cmath>
#include <cstdio>
#include <vector>

#include "dsp/Generators/CarrierPhase.h"

namespace jp::test
{

namespace
{
constexpr float c_sampleRate{48000.0f};

CarrierFrequencyPath makePath()
{
    CarrierFrequencyPath path;
    path.setSampleRate(c_sampleRate);
    path.reset();
    return path;
}

double cents(const double hz, const double reference)
{
    return 1200.0 * std::log2(hz / reference);
}
}

TEST(CarrierFrequencyPath, StartsAsASineFrequencyOf440Hz)
{
    auto path = makePath();
    for (int i = 0; i < 100; ++i)
    {
        EXPECT_NEAR(cents(static_cast<double>(path.next()), 440.0), 0.0, 0.01);
    }
}

TEST(CarrierFrequencyPath, AGlideIsLinearInSemitonesAndEndsOnTheTarget)
{
    auto path = makePath();
    EXPECT_FALSE(path.setFrequency(200.0f, 0));
    ASSERT_NEAR(cents(static_cast<double>(path.next()), 200.0), 0.0, 0.01);
    const int64_t length = 48000;
    EXPECT_FALSE(path.setFrequency(800.0f, length));
    float halfway = 0.0f;
    float last = 0.0f;
    for (int64_t i = 1; i <= length; ++i)
    {
        last = path.next();
        if (i == length / 2)
        {
            halfway = last;
        }
    }
    std::printf("[ carrier  ] glide 200 to 800 Hz: halfway %.4f Hz (%.4f cent from 400), end %.4f Hz (%.4f cent)\n",
                static_cast<double>(halfway), cents(static_cast<double>(halfway), 400.0), static_cast<double>(last),
                cents(static_cast<double>(last), 800.0));
    EXPECT_NEAR(cents(static_cast<double>(halfway), 400.0), 0.0, 1.0);
    EXPECT_NEAR(cents(static_cast<double>(last), 800.0), 0.0, 1.0);
    EXPECT_FALSE(path.isGliding());
}

TEST(CarrierFrequencyPath, ACommandDuringAGlideContinuesFromTheFrequencyItIsAt)
{
    auto path = makePath();
    EXPECT_FALSE(path.setFrequency(200.0f, 0));
    static_cast<void>(path.next());
    EXPECT_FALSE(path.setFrequency(800.0f, 1000));
    float before = 0.0f;
    for (int i = 0; i < 500; ++i)
    {
        before = path.next();
    }
    EXPECT_FALSE(path.setFrequency(100.0f, 1000));
    const float after = path.next();
    EXPECT_LT(std::abs(cents(static_cast<double>(after), static_cast<double>(before))), 5.0)
        << "no jump: one sample of a glide of 1000 samples";
    for (int i = 0; i < 1000; ++i)
    {
        static_cast<void>(path.next());
    }
    EXPECT_NEAR(cents(static_cast<double>(path.frequency()), 100.0), 0.0, 1.0);
}

TEST(CarrierFrequencyPath, ClampsToTheRangeAndSaysSo)
{
    auto path = makePath();
    EXPECT_TRUE(path.setFrequency(0.01f, 0));
    EXPECT_FLOAT_EQ(path.next(), CarrierFrequencyPath::c_minFrequency);
    EXPECT_TRUE(path.setFrequency(1e6f, 0));
    EXPECT_NEAR(static_cast<double>(path.next()), 12000.0, 0.01);
    EXPECT_TRUE(path.setFrequency(std::nanf(""), 0));
    EXPECT_FLOAT_EQ(path.next(), CarrierFrequencyPath::c_minFrequency);
    EXPECT_FALSE(path.setFrequency(0.1f, 0));
    EXPECT_FALSE(path.setFrequency(12000.0f, 0));
    EXPECT_TRUE(path.setFrequency(-5.0f, 0));
}

TEST(CarrierFrequencyPath, NoDriftMeansNoChangeAndDriftHasTheSetDepth)
{
    auto steady = makePath();
    for (int i = 0; i < 1000; ++i)
    {
        EXPECT_FLOAT_EQ(steady.next(), steady.frequency());
        EXPECT_EQ(steady.driftSemitones(), 0.0f);
    }
    auto drifting = makePath();
    drifting.setDrift(2.0f, 20.0f);
    double sum = 0.0;
    double sumOfSquares = 0.0;
    double largest = 0.0;
    const size_t length = 48000 * 120;
    for (size_t i = 0; i < length; ++i)
    {
        const auto semitones = 12.0 * std::log2(static_cast<double>(drifting.next()) / 440.0);
        if (i > 48000)
        {
            sum += semitones;
            sumOfSquares += semitones * semitones;
            largest = std::max(largest, std::abs(semitones));
        }
    }
    const double n = static_cast<double>(length - 48001);
    const double deviation = std::sqrt(sumOfSquares / n - (sum / n) * (sum / n));
    std::printf("[ carrier  ] drift depth 2 semitones, rate 20 Hz: standard deviation %.3f, largest %.3f semitones\n",
                deviation, largest);
    EXPECT_NEAR(deviation, 2.0, 0.4);
}

TEST(CarrierFrequencyPath, DriftDoesNotDependOnHowOftenParametersAreSet)
{
    auto a = makePath();
    auto b = makePath();
    a.setDrift(3.0f, 5.0f);
    b.setDrift(3.0f, 5.0f);
    for (int i = 0; i < 48000; ++i)
    {
        if (i % 7 == 0)
        {
            a.setDrift(3.0f, 5.0f);
        }
        if (i % 1000 == 0)
        {
            b.setDrift(3.0f, 5.0f);
        }
        EXPECT_EQ(a.next(), b.next()) << i;
    }
}

TEST(CarrierFrequencyPath, ResetRestartsTheDriftFromItsSeed)
{
    auto path = makePath();
    path.setDrift(4.0f, 10.0f);
    std::vector<float> first;
    for (int i = 0; i < 5000; ++i)
    {
        first.push_back(path.next());
    }
    path.reset();
    path.setDrift(4.0f, 10.0f);
    for (int i = 0; i < 5000; ++i)
    {
        EXPECT_EQ(path.next(), first[static_cast<size_t>(i)]) << i;
    }
}

TEST(CarrierFrequencyPath, DriftNeverLeavesTheRange)
{
    auto path = makePath();
    path.setFrequency(11000.0f, 0);
    path.setDrift(12.0f, 20.0f);
    for (int i = 0; i < 480000; ++i)
    {
        const float hz = path.next();
        ASSERT_GE(hz, CarrierFrequencyPath::c_minFrequency);
        ASSERT_LE(hz, 0.25f * c_sampleRate);
    }
}

TEST(CarrierPhase, TheFirstSampleAfterAResetHasPhaseZeroExactly)
{
    CarrierPhase phase;
    phase.setSampleRate(c_sampleRate);
    for (int i = 0; i < 12345; ++i)
    {
        static_cast<void>(phase.advance(440.0f));
    }
    phase.reset();
    EXPECT_EQ(phase.advance(440.0f), 0.0);
    EXPECT_NEAR(phase.advance(440.0f), 440.0 / 48000.0, 1e-15);
}

TEST(CarrierPhase, ThePitchIsExactToRounding)
{
    CarrierPhase phase;
    phase.setSampleRate(c_sampleRate);
    const size_t length = 48000 * 100;
    double last = 0.0;
    for (size_t i = 0; i < length; ++i)
    {
        last = phase.advance(55.5f);
    }
    const double expected = std::fmod(55.5 * static_cast<double>(length - 1) / 48000.0, 1.0);
    EXPECT_NEAR(last, expected, 1e-8);
}

TEST(CarrierPhase, StaysInTheUnitInterval)
{
    CarrierPhase phase;
    phase.setSampleRate(c_sampleRate);
    for (int i = 0; i < 100000; ++i)
    {
        const double p = phase.advance(i % 2 == 0 ? 12000.0f : 0.1f);
        ASSERT_GE(p, 0.0);
        ASSERT_LT(p, 1.0);
    }
}

}
