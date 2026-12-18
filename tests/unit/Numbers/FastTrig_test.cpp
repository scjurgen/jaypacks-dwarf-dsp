#include <algorithm>
#include <cmath>
#include <gtest/gtest.h>

#include "dsp/Numbers/FastTrig.h"
#include "tests/unit/TestHelpers.h"

TEST(FastTrig, SineAndCosineOverTheCircle)
{
    float worst = 0.f;
    for (int i = -100000; i <= 100000; ++i)
    {
        const float angle = static_cast<float>(jp::test::c_pi * i / 100000.0);
        const jp::SinCos fast = jp::fastSinCos(angle);
        worst = std::max({worst, std::abs(fast.sine - std::sin(angle)), std::abs(fast.cosine - std::cos(angle))});
    }
    EXPECT_LT(worst, 1e-6f);
}

TEST(FastTrig, ArctangentInEveryQuadrant)
{
    float worst = 0.f;
    for (int i = -20000; i <= 20000; ++i)
    {
        const double angle = jp::test::c_pi * i / 20001.0;
        for (const double radius : {1e-12, 1.0, 1e6})
        {
            const auto x = static_cast<float>(radius * std::cos(angle));
            const auto y = static_cast<float>(radius * std::sin(angle));
            worst = std::max(worst, std::abs(jp::fastAtan2(y, x) - std::atan2(y, x)));
        }
    }
    EXPECT_LT(worst, 1e-6f);
    EXPECT_EQ(jp::fastAtan2(0.f, 0.f), 0.f);
}
