#include <gtest/gtest.h>

#include <array>
#include <cmath>
#include <cstdio>
#include <vector>

#include "dsp/Filters/TapeRepeat.h"
#include "tests/unit/TestHelpers.h"

namespace jp::test
{

namespace
{
constexpr double c_rate{48000.0};

/// Gain of a small sine through `passes` stages in a row, as a loop's repeat number `passes` sees it.
double cascadeGain(const float age, const size_t passes, const double frequencyHz)
{
    std::vector<TapeRepeat> stages(passes);
    for (auto& stage : stages)
    {
        stage.setSampleRate(static_cast<float>(c_rate));
        stage.setAge(age);
    }
    return measureSineGain(
        [&stages](float x)
        {
            for (auto& stage : stages)
            {
                x = stage.process(x);
            }
            return x;
        },
        frequencyHz, c_rate);
}
}

TEST(TapeRepeat, SmallSignalsFollowTheTransferFunctionAtEveryAge)
{
    for (const float age : {0.0f, 0.5f, 1.0f})
    {
        TapeRepeat stage;
        stage.setSampleRate(static_cast<float>(c_rate));
        stage.setAge(age);
        for (const double frequency : {50.0, 100.0, 500.0, 2000.0, 8000.0, 15000.0})
        {
            const double measured = cascadeGain(age, 1, frequency);
            const double theory = std::abs(stage.response(frequency));
            EXPECT_NEAR(toDb(measured), toDb(theory), 0.02) << "age " << age << " at " << frequency << " Hz";
        }
    }
}

TEST(TapeRepeat, TheNthRepeatIsTheTransferFunctionToTheNthPower)
{
    TapeRepeat stage;
    stage.setSampleRate(static_cast<float>(c_rate));
    stage.setAge(0.7f);
    for (const size_t passes : {2u, 4u, 8u})
    {
        for (const double frequency : {80.0, 400.0, 4000.0, 9000.0})
        {
            const double measured = cascadeGain(0.7f, passes, frequency);
            const double theory = std::pow(std::abs(stage.response(frequency)), static_cast<double>(passes));
            EXPECT_NEAR(toDb(measured), toDb(theory), 0.05 * static_cast<double>(passes))
                << passes << " passes at " << frequency << " Hz";
        }
    }
    std::printf("[ copycat  ] age 0.7 at 9 kHz: %.2f dB per pass, after 8 passes %.1f dB\n",
                toDb(std::abs(stage.response(9000.0))), toDb(cascadeGain(0.7f, 8, 9000.0)));
}

TEST(TapeRepeat, AgeMovesTheCornersAndTheDriveMonotonically)
{
    float highpass = 0.0f;
    float lowpass = 1e9f;
    float drive = 0.0f;
    for (int step = 0; step <= 10; ++step)
    {
        TapeRepeat stage;
        stage.setAge(static_cast<float>(step) / 10.0f);
        EXPECT_GT(stage.highpassHz(), highpass);
        EXPECT_LT(stage.lowpassHz(), lowpass);
        EXPECT_GE(stage.drive(), drive);
        highpass = stage.highpassHz();
        lowpass = stage.lowpassHz();
        drive = stage.drive();
    }
    TapeRepeat free;
    free.setAge(0.0f);
    TapeRepeat worn;
    worn.setAge(1.0f);
    EXPECT_FLOAT_EQ(free.highpassHz(), TapeRepeat::c_highpassFreeHz);
    EXPECT_FLOAT_EQ(free.lowpassHz(), TapeRepeat::c_lowpassFreeHz);
    EXPECT_NEAR(worn.highpassHz(), TapeRepeat::c_highpassAgedHz, 0.01f);
    EXPECT_NEAR(worn.lowpassHz(), TapeRepeat::c_lowpassAgedHz, 0.01f);
    EXPECT_FLOAT_EQ(worn.drive(), TapeRepeat::c_agedDrive);
}

TEST(TapeRepeat, AgeIsClamped)
{
    TapeRepeat stage;
    stage.setAge(-3.0f);
    EXPECT_EQ(stage.age(), 0.0f);
    stage.setAge(7.0f);
    EXPECT_EQ(stage.age(), 1.0f);
}

TEST(TapeRepeat, TheMidBandHasUnityGainAtAgeZero)
{
    EXPECT_NEAR(toDb(cascadeGain(0.0f, 1, 1000.0)), 0.0, 0.1);
    EXPECT_NEAR(toDb(cascadeGain(0.0f, 1, 4000.0)), 0.0, 0.5);
}

TEST(TapeRepeat, TheSaturationCompressesPeaksAndLeavesSmallSignalsAlone)
{
    TapeRepeat worn;
    worn.setSampleRate(static_cast<float>(c_rate));
    worn.setAge(1.0f);
    const double small = measureSineGain([&worn](const float x) { return worn.process(x); }, 700.0, c_rate, 0.001);
    const double loud = measureSineGain([&worn](const float x) { return worn.process(x); }, 700.0, c_rate, 0.9);
    const double linear = std::abs(worn.response(700.0));
    std::printf("[ copycat  ] age 1 at 700 Hz: small %.3f, 0.9 peak %.3f, linear %.3f\n", small, loud, linear);
    EXPECT_NEAR(small, linear, 0.002);
    EXPECT_LT(loud, 0.8 * linear);
}

TEST(TapeRepeat, AgeZeroLeavesALoudSignalWithinTheFilters)
{
    TapeRepeat stage;
    stage.setSampleRate(static_cast<float>(c_rate));
    stage.setAge(0.0f);
    const double loud = measureSineGain([&stage](const float x) { return stage.process(x); }, 700.0, c_rate, 0.9);
    EXPECT_NEAR(loud, std::abs(stage.response(700.0)), 1e-3);
}

TEST(TapeRepeat, ABurstDiesAwayAndStaysFinite)
{
    TapeRepeat stage;
    stage.setSampleRate(static_cast<float>(c_rate));
    stage.setAge(1.0f);
    float last = 0.0f;
    for (size_t n = 0; n < 48000; ++n)
    {
        last = stage.process(n < 64 ? 0.9f : 0.0f);
        ASSERT_TRUE(std::isfinite(last));
    }
    EXPECT_LT(std::abs(last), 1e-6f);
}

}
