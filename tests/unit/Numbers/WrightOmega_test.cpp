#include <gtest/gtest.h>

#include <algorithm>
#include <cmath>

#include "dsp/Numbers/WrightOmega.h"

namespace jp::test
{

namespace
{
/// omega by Newton's method with the math library, to compare with.
double iterated(const double y)
{
    double w = y > 1.0 ? y - std::log(y) : std::exp(y);
    for (int i = 0; i < 100; ++i)
    {
        w = w * (1.0 + y - std::log(w)) / (1.0 + w);
    }
    return w;
}
}

TEST(WrightOmegaTest, SolvesItsEquation)
{
    double worst = 0.0;
    for (int n = -40000; n <= 300000; ++n)
    {
        const double y = n / 1000.0;
        worst = std::max(worst, std::abs(wrightOmega(y) / iterated(y) - 1.0));
    }
    EXPECT_LT(worst, 2e-7);
}

TEST(WrightOmegaTest, KnownValuesAndRise)
{
    EXPECT_NEAR(wrightOmega(1.0), 1.0, 1e-7);
    EXPECT_NEAR(wrightOmega(0.0), 0.5671432904097838, 1e-7);
    double last = 0.0;
    for (int n = -5000; n <= 10000; ++n)
    {
        const double w = wrightOmega(n / 100.0);
        ASSERT_GE(w, last) << n;
        last = w;
    }
}

}
