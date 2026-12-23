#include <gtest/gtest.h>

#include <cmath>
#include <limits>

#include "dsp/Numbers/FastExp.h"

namespace jp::test
{

namespace
{
/// The largest relative error of fn against std::exp over [low, high].
template <typename Fn>
double worstRelative(Fn&& fn, const double low, const double high)
{
    double worst = 0.0;
    constexpr int points{200001};
    for (int n = 0; n < points; ++n)
    {
        const double x = low + (high - low) * n / (points - 1);
        worst = std::max(worst, std::abs(fn(x) / std::exp(x) - 1.0));
    }
    return worst;
}
}

TEST(FastExpTest, IsCloseToTheMathLibrary)
{
    EXPECT_LT(worstRelative(fastExp, -30.0, 30.0), 1e-7);
    EXPECT_LT(worstRelative(fastExp, -700.0, 700.0), 1e-7);
    EXPECT_LT(worstRelative(tableExp, -30.0, 30.0), 1e-6);
    EXPECT_LT(worstRelative(tableExp, -700.0, 700.0), 1e-6);
}

TEST(FastExpTest, IsOneAtZeroAndHasNoStepBetweenOctaves)
{
    EXPECT_EQ(fastExp(0.0), 1.0);
    EXPECT_EQ(tableExp(0.0), 1.0);
    const double ln2 = std::log(2.0);
    for (const double octave : {-10.5, -0.5, 0.5, 7.5})
    {
        const double x = octave * ln2;
        const double here = std::exp(x);
        EXPECT_NEAR(fastExp(x - 1e-12), fastExp(x + 1e-12), 1e-9 * here) << octave;
        EXPECT_NEAR(tableExp(x - 1e-12), tableExp(x + 1e-12), 1e-9 * here) << octave;
    }
}

TEST(FastExpTest, HoldsAtTheEnds)
{
    for (auto* fn : {&fastExp, &tableExp})
    {
        EXPECT_TRUE(std::isfinite((*fn)(1e9)));
        EXPECT_GT((*fn)(1e9), 1e300);
        EXPECT_LT((*fn)(-1e9), 1e-300);
        EXPECT_LT((*fn)(std::numeric_limits<double>::quiet_NaN()), 1e-300);
    }
}

TEST(FastExpTest, LogIsCloseToTheMathLibrary)
{
    EXPECT_EQ(fastLog(1.0), 0.0);
    double worst = 0.0;
    for (int n = -30000; n <= 30000; ++n)
    {
        const double x = std::pow(10.0, n / 100.0);
        worst = std::max(worst, std::abs(fastLog(x) - std::log(x)));
    }
    for (int n = 0; n <= 100000; ++n)
    {
        const double x = 0.5 + 1.5 * n / 100000.0;
        worst = std::max(worst, std::abs(fastLog(x) - std::log(x)));
    }
    EXPECT_LT(worst, 5e-8);
}

}
