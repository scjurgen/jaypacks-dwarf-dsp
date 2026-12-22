#include <algorithm>
#include <cmath>
#include <gtest/gtest.h>

#include "dsp/Numbers/Random.h"
#include "dsp/Numbers/ThreePointCurve.h"

namespace jp::test
{

namespace
{
ThreePointCurve curveOfPoints(const float start, const float mid, const float end)
{
    ThreePointCurve curve;
    curve.setPoints(start, mid, end);
    return curve;
}
}

TEST(ThreePointCurve, PassesThroughItsPointsExactlyAndHoldsThemOutsideTheRange)
{
    const ThreePointCurve curve = curveOfPoints(-7.25f, 3.5f, -41.0f);
    EXPECT_EQ(curve.value(0.0f), -7.25f);
    EXPECT_EQ(curve.value(0.5f), 3.5f);
    EXPECT_EQ(curve.value(1.0f), -41.0f);
    EXPECT_EQ(curve.value(-1.0f), -7.25f);
    EXPECT_EQ(curve.value(2.0f), -41.0f);
}

TEST(ThreePointCurve, ThreePointsOnALineGiveTheLine)
{
    const ThreePointCurve curve = curveOfPoints(0.0f, -15.0f, -30.0f);
    for (int i = 0; i <= 1000; ++i)
    {
        const float t = static_cast<float>(i) / 1000.0f;
        EXPECT_NEAR(curve.value(t), -30.0f * t, 1e-4f) << t;
    }
}

TEST(ThreePointCurve, AFlatHalfStaysFlat)
{
    const ThreePointCurve late = curveOfPoints(0.0f, 0.0f, -30.0f);
    const ThreePointCurve early = curveOfPoints(-30.0f, 0.0f, 0.0f);
    for (int i = 0; i <= 500; ++i)
    {
        const float t = static_cast<float>(i) / 1000.0f;
        EXPECT_EQ(late.value(t), 0.0f) << t;
        EXPECT_EQ(early.value(0.5f + t), 0.0f) << t;
    }
}

TEST(ThreePointCurve, NeverLeavesTheRangeOfTheTwoPointsOfASegment)
{
    Random random(5u);
    const auto level = [&random] { return -60.0f + 72.0f * random.uniform(); };
    for (int set = 0; set < 2000; ++set)
    {
        const float points[3]{level(), level(), level()};
        const ThreePointCurve curve = curveOfPoints(points[0], points[1], points[2]);
        for (int segment = 0; segment < 2; ++segment)
        {
            const float from = points[segment];
            const float to = points[segment + 1];
            float previous = from;
            for (int i = 0; i <= 200; ++i)
            {
                const float t = 0.5f * static_cast<float>(segment) + static_cast<float>(i) / 400.0f;
                const float value = curve.value(t);
                EXPECT_GE(value, std::min(from, to) - 1e-4f) << set << " " << t;
                EXPECT_LE(value, std::max(from, to) + 1e-4f) << set << " " << t;
                // monotonic towards the segment's end point
                EXPECT_GE((value - previous) * (to - from), -1e-3f) << set << " " << t;
                previous = value;
            }
        }
    }
}

TEST(ThreePointCurve, IsSmoothAtTheMiddlePoint)
{
    const ThreePointCurve curve = curveOfPoints(0.0f, -6.0f, -30.0f);
    constexpr float step{1e-3f};
    const float left = (curve.value(0.5f) - curve.value(0.5f - step)) / step;
    const float right = (curve.value(0.5f + step) - curve.value(0.5f)) / step;
    // chords -12 and -48 per unit: their harmonic mean is -19.2
    EXPECT_NEAR(left, -19.2f, 0.5f);
    EXPECT_NEAR(right, -19.2f, 0.5f);
}

}
