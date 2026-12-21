// jp::RotorMotor: ramp times, the angle as the integral of the speed, switch delay and the two ways of stopping.

#include <cmath>
#include <cstddef>
#include <gtest/gtest.h>

#include "dsp/Modulation/RotorMotor.h"
#include "dsp/Numbers/Random.h"

namespace jp::test
{

namespace
{
using Mode = RotorMotor::Mode;
constexpr float c_fs{48000.f};

RotorMotor motor(const Mode mode, const float fs = c_fs)
{
    RotorMotor m;
    m.setSampleRate(fs);
    m.setSlowHz(0.8f);
    m.setFastHz(6.7f);
    m.setAccelSeconds(1.2f);
    m.setBrakeSeconds(1.8f);
    m.setMode(mode);
    m.reset();
    return m;
}

/// Samples until the speed reaches `hz`, at most ten seconds' worth.
size_t samplesUntil(RotorMotor& m, const float hz)
{
    size_t n = 0;
    while (std::abs(m.speedHz() - hz) > 1e-5f && n < 10 * 48000)
    {
        std::ignore = m.step();
        ++n;
    }
    return n;
}

/// Distance between two angles in degrees, the shorter way round.
double degreesApart(const double a, const double b)
{
    const double turns = a - b;
    return std::abs(turns - std::floor(turns + 0.5)) * 360.0;
}

/// Runs until the rotor rests, checking on the way that the angle only moves forwards and never jumps.
void runToRest(RotorMotor& m)
{
    float previous = m.angle();
    for (size_t n = 0; n < 120 * 48000 && !m.isAtRest(); ++n)
    {
        const float angle = m.step();
        const float moved = angle - previous - std::floor(angle - previous);
        // at most one sample at the fast speed (a move of nearly a whole turn would be a step backwards)
        ASSERT_LT(std::min(moved, 1.f - moved), 7.f / c_fs + 1e-6f) << "sample " << n;
        previous = angle;
    }
    ASSERT_TRUE(m.isAtRest());
}
}

TEST(RotorMotor, FullRangeRampsTakeTheSetTimes)
{
    auto m = motor(Mode::Stop);
    m.setMode(Mode::Fast);
    EXPECT_NEAR(static_cast<double>(samplesUntil(m, 6.7f)), 1.2 * 48000.0, 0.01 * 1.2 * 48000.0);
    m.setMode(Mode::Stop);
    EXPECT_NEAR(static_cast<double>(samplesUntil(m, 0.f)), 1.8 * 48000.0, 0.01 * 1.8 * 48000.0);
}

TEST(RotorMotor, SlowToFastUsesTheFullRangeRate)
{
    auto m = motor(Mode::Slow);
    m.setMode(Mode::Fast);
    const double expected = (6.7 - 0.8) / 6.7 * 1.2 * 48000.0;
    EXPECT_NEAR(static_cast<double>(samplesUntil(m, 6.7f)), expected, 0.01 * expected);
}

TEST(RotorMotor, TheAngleIsTheIntegralOfTheSpeed)
{
    auto m = motor(Mode::Fast);
    double turns = 0.0;
    float previous = m.angle();
    for (size_t i = 0; i < 48000; ++i)
    {
        const float angle = m.step();
        turns += static_cast<double>(angle - previous - std::floor(angle - previous));
        previous = angle;
    }
    EXPECT_NEAR(turns, 6.7, 1e-3);
}

TEST(RotorMotor, ResetStartsAtTheSpeedOfTheMode)
{
    EXPECT_FLOAT_EQ(motor(Mode::Fast).speedHz(), 6.7f);
    EXPECT_TRUE(motor(Mode::Stop).isAtRest());
}

TEST(RotorMotor, TheSwitchDelayHoldsTheOldSpeed)
{
    auto m = motor(Mode::Slow);
    m.setSwitchDelaySeconds(0.5f);
    m.setMode(Mode::Fast);
    for (size_t i = 0; i < 24000; ++i)
    {
        std::ignore = m.step();
    }
    EXPECT_FLOAT_EQ(m.speedHz(), 0.8f);
    std::ignore = m.step();
    EXPECT_GT(m.speedHz(), 0.8f);
}

TEST(RotorMotor, ARandomStopRestsWhereItLandsAndStays)
{
    auto m = motor(Mode::Fast);
    m.setStopAngle(0.25f);
    m.setMode(Mode::Stop);
    runToRest(m);
    const float landed = m.angle();
    for (size_t i = 0; i < 48000; ++i)
    {
        ASSERT_EQ(m.step(), landed);
    }
    EXPECT_EQ(m.speedHz(), 0.f);
    EXPECT_GT(degreesApart(landed, 0.25), 1.0) << "no alignment was asked for";
}

TEST(RotorMotor, AnAlignedStopEndsAtTheStopAngleFromAnyState)
{
    Random random(17u);
    for (int trial = 0; trial < 300; ++trial)
    {
        const float fs = 4000.f; // the motion does not depend on the rate; this keeps a thousand stops quick
        auto m = motor(Mode::Stop, fs);
        m.setStopAligned(true);
        m.setStopAngle(random.uniform());
        const float target = random.uniform();
        m.reset();
        m.setMode(random.uniform() < 0.5f ? Mode::Slow : Mode::Fast);
        // from rest, during the ramp or at full speed
        const auto run = static_cast<size_t>(random.uniform() * 3.f * fs);
        for (size_t i = 0; i < run; ++i)
        {
            std::ignore = m.step();
        }
        m.setStopAngle(target);
        m.setMode(Mode::Stop);
        for (size_t i = 0; i < static_cast<size_t>(60.f * fs) && !(m.isAtRest() && i > 0); ++i)
        {
            std::ignore = m.step();
        }
        ASSERT_TRUE(m.isAtRest()) << "trial " << trial;
        if (run > 0)
        {
            ASSERT_LT(degreesApart(m.angle(), target), 0.5) << "trial " << trial << ", " << run << " samples run";
        }
    }
}

TEST(RotorMotor, AnAlignedStopNeverJumpsOrTurnsBack)
{
    auto m = motor(Mode::Fast);
    m.setStopAligned(true);
    m.setStopAngle(0.6f);
    m.setMode(Mode::Stop);
    runToRest(m);
    EXPECT_LT(degreesApart(m.angle(), 0.6), 0.001);
}

TEST(RotorMotor, ASlowDrumStillReachesItsAngle)
{
    RotorMotor m;
    m.setSampleRate(c_fs);
    m.setSlowHz(0.1f);
    m.setFastHz(1.f);
    m.setAccelSeconds(20.f);
    m.setBrakeSeconds(20.f);
    m.setStopAligned(true);
    m.setStopAngle(0.5f);
    m.reset();
    m.setMode(Mode::Stop);
    runToRest(m);
    EXPECT_LT(degreesApart(m.angle(), 0.5), 0.001);
}

TEST(RotorMotor, AtRestAlignedItStartsFromTheStopAngle)
{
    auto m = motor(Mode::Stop);
    m.setStopAligned(true);
    m.setStopAngle(0.25f);
    m.reset();
    EXPECT_FLOAT_EQ(m.angle(), 0.25f);
    m.setMode(Mode::Slow);
    const float first = m.step();
    EXPECT_NEAR(first, 0.25f, 1e-6f);
}

TEST(RotorMotor, AtRestAlignedANewStopAngleMovesTheRotorAtOnce)
{
    auto m = motor(Mode::Stop);
    m.setStopAligned(true);
    m.setStopAngle(0.25f);
    m.reset();
    m.setStopAngle(0.75f);
    EXPECT_FLOAT_EQ(m.angle(), 0.75f);
    EXPECT_FLOAT_EQ(m.step(), 0.75f);
    EXPECT_TRUE(m.isAtRest());
}

TEST(RotorMotor, AtRestRandomANewStopAngleDoesNotMoveTheRotor)
{
    auto m = motor(Mode::Stop);
    m.reset();
    m.setStopAngle(0.75f);
    EXPECT_FLOAT_EQ(m.angle(), 0.f);
}

TEST(RotorMotor, ANewStopAngleDuringAnAlignedStopChangesTheLanding)
{
    auto m = motor(Mode::Fast);
    m.setStopAligned(true);
    m.setStopAngle(0.5f);
    m.setMode(Mode::Stop);
    for (size_t i = 0; i < 24000; ++i)
    {
        std::ignore = m.step();
    }
    m.setStopAngle(0.1f);
    runToRest(m);
    EXPECT_LT(degreesApart(m.angle(), 0.1f), 0.001);
}

TEST(RotorMotor, SlowAgainDuringAnAlignedStopDropsTheAlignment)
{
    auto m = motor(Mode::Fast);
    m.setStopAligned(true);
    m.setStopAngle(0.5f);
    m.setMode(Mode::Stop);
    for (size_t i = 0; i < 24000; ++i)
    {
        std::ignore = m.step();
    }
    m.setMode(Mode::Slow);
    for (size_t i = 0; i < 5 * 48000; ++i)
    {
        std::ignore = m.step();
    }
    EXPECT_NEAR(m.speedHz(), 0.8f, 1e-5f);
}


TEST(RotorMotor, ACurveOfZeroIsTheLinearRamp)
{
    auto m = motor(Mode::Stop);
    m.setCurve(0.f);
    m.setMode(Mode::Fast);
    for (size_t n = 1; n <= 24000; ++n)
    {
        std::ignore = m.step();
        ASSERT_NEAR(static_cast<double>(m.speedHz()), 6.7 / (1.2 * 48000.0) * static_cast<double>(n), 1e-5);
    }
}

TEST(RotorMotor, ALagRampOnlyMovesTowardsTheTargetAndSnapsToIt)
{
    auto m = motor(Mode::Stop);
    m.setCurve(1.f);
    m.setMode(Mode::Fast);
    float previous = 0.f;
    for (size_t n = 1; n <= static_cast<size_t>(1.2 * 48000.0); ++n)
    {
        std::ignore = m.step();
        ASSERT_GE(m.speedHz(), previous) << "sample " << n;
        ASSERT_LE(m.speedHz(), 6.7f);
        previous = m.speedHz();
    }
    // 99.3 percent of the change after the ramp time
    EXPECT_NEAR(m.speedHz(), 6.7f * (1.f - std::exp(-5.f)), 0.01f);
    EXPECT_LT(samplesUntil(m, 6.7f), 48000u) << "the lag snaps to the target within a second more";
    EXPECT_EQ(m.speedHz(), 6.7f);

    m.setMode(Mode::Stop);
    previous = m.speedHz();
    for (size_t n = 0; n < 4 * 48000 && !m.isAtRest(); ++n)
    {
        std::ignore = m.step();
        ASSERT_LE(m.speedHz(), previous);
        previous = m.speedHz();
    }
    EXPECT_TRUE(m.isAtRest());
}

TEST(RotorMotor, ABlendLiesBetweenTheLinearRampAndTheLag)
{
    const auto speedAfter = [](const float curve)
    {
        auto m = motor(Mode::Stop);
        m.setCurve(curve);
        m.setMode(Mode::Fast);
        for (size_t n = 0; n < 12000; ++n)
        {
            std::ignore = m.step();
        }
        return m.speedHz();
    };
    EXPECT_LT(speedAfter(0.f), speedAfter(0.5f));
    EXPECT_LT(speedAfter(0.5f), speedAfter(1.f));
}

TEST(RotorMotor, AnAlignedStopStillLandsOnItsAngleWithACurve)
{
    for (const float curve : {0.5f, 1.f})
    {
        auto m = motor(Mode::Fast);
        m.setCurve(curve);
        m.setStopAligned(true);
        m.setStopAngle(0.3f);
        m.setMode(Mode::Stop);
        runToRest(m);
        EXPECT_LT(degreesApart(m.angle(), 0.3), 0.001) << "curve " << curve;
    }
}

TEST(RotorMotor, TheAngleStaysTheIntegralOfTheSpeedWithACurve)
{
    auto m = motor(Mode::Stop);
    m.setCurve(1.f);
    m.setMode(Mode::Fast);
    double turns = 0.0;
    double integral = 0.0;
    float previous = m.angle();
    for (size_t i = 0; i < 3 * 48000; ++i)
    {
        const float angle = m.step();
        turns += static_cast<double>(angle - previous - std::floor(angle - previous));
        integral += static_cast<double>(m.speedHz()) / 48000.0;
        previous = angle;
    }
    EXPECT_NEAR(turns, integral, 1e-3);
}

}
