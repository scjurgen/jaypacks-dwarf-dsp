#include <cmath>
#include <gtest/gtest.h>

#include "dsp/Numbers/Taper.h"

namespace jp::test
{

namespace
{
constexpr Taper c_tapers[]{Taper::Linear, Taper::Log,    Taper::LogSlowStart, Taper::LogFastStart,
                           Taper::LogS,   Taper::Square, Taper::SquareRoot};
}

TEST(Taper, EveryTaperGivesExactlyItsEndsAndIsMonotonicBothWays)
{
    static_assert(std::size(c_tapers) == c_taperCount);
    for (const Taper taper : c_tapers)
    {
        for (const auto [start, stop] : {std::pair{300.0f, 2500.0f}, std::pair{2500.0f, 300.0f}})
        {
            EXPECT_EQ(taperedFrequency(taper, start, stop, 0.0f), start);
            EXPECT_EQ(taperedFrequency(taper, start, stop, 1.0f), stop);
            EXPECT_EQ(taperedFrequency(taper, start, stop, -0.5f), start);
            EXPECT_EQ(taperedFrequency(taper, start, stop, 1.5f), stop);
            float previous = start;
            for (int i = 1; i <= 1000; ++i)
            {
                const float f = taperedFrequency(taper, start, stop, static_cast<float>(i) / 1000.0f);
                EXPECT_GE((f - previous) * (stop - start), 0.0f) << static_cast<int>(taper) << " " << i;
                previous = f;
            }
        }
    }
}

TEST(Taper, TheMiddlePositionOfEveryTaper)
{
    const auto middle = [](const Taper taper) { return taperedFrequency(taper, 100.0f, 1600.0f, 0.5f); };
    EXPECT_FLOAT_EQ(middle(Taper::Linear), 850.0f);
    EXPECT_NEAR(middle(Taper::Log), 400.0f, 1e-3f);          // 100 * 16^0.5
    EXPECT_NEAR(middle(Taper::LogSlowStart), 200.0f, 1e-3f); // 100 * 16^0.25
    EXPECT_NEAR(middle(Taper::LogFastStart), 100.0f * std::pow(16.0f, std::sqrt(0.5f)), 1e-2f);
    EXPECT_NEAR(middle(Taper::LogS), 400.0f, 1e-3f); // smoothstep keeps the middle
    EXPECT_FLOAT_EQ(middle(Taper::Square), 475.0f);  // 100 + 1500 / 4
    EXPECT_NEAR(middle(Taper::SquareRoot), 100.0f + 1500.0f * std::sqrt(0.5f), 1e-2f);
}

TEST(Taper, TheSweepControlKeepsItsEndsAndItsCentre)
{
    EXPECT_EQ(sweepPosition(0.0f), 0.0f);
    EXPECT_EQ(sweepPosition(64.0f), 0.5f);
    EXPECT_EQ(sweepPosition(127.0f), 1.0f);
    EXPECT_EQ(sweepPosition(-3.0f), 0.0f);
    EXPECT_EQ(sweepPosition(200.0f), 1.0f);
    EXPECT_EQ(sweepPosition(std::nanf("")), 0.0f);
    float previous = 0.0f;
    for (int value = 1; value <= 127; ++value)
    {
        const float t = sweepPosition(static_cast<float>(value));
        EXPECT_GT(t, previous) << value;
        previous = t;
    }
}

}
