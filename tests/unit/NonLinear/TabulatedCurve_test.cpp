#include <gtest/gtest.h>

#include <cmath>
#include <vector>

#include "dsp/NonLinear/TabulatedCurve.h"

namespace jp::test
{

TEST(TabulatedCurveTest, LinearFunctionIsReproducedWithItsExactIntegral)
{
    TabulatedCurve sut;
    sut.build([](const double x) { return 3.0 * x - 1.0; }, -2.0, 2.0, 17);
    EXPECT_NEAR(sut.value(0.37), 3.0 * 0.37 - 1.0, 1e-12);
    // F(x) from lo: 1.5 (x^2 - lo^2) - (x - lo)
    const auto f = [](const double x) { return 1.5 * (x * x - 4.0) - (x + 2.0); };
    EXPECT_NEAR(sut.antiderivative(0.37), f(0.37), 1e-12);
    EXPECT_NEAR(sut.average(-0.5, 1.25), (f(1.25) - f(-0.5)) / 1.75, 1e-12);
}

TEST(TabulatedCurveTest, BuildSamplesEveryPointOnceInAscendingOrder)
{
    std::vector<double> seen;
    TabulatedCurve sut;
    sut.build(
        [&seen](const double x)
        {
            seen.push_back(x);
            return x;
        },
        -1.0, 1.0, 5);
    EXPECT_EQ(seen, (std::vector<double>{-1.0, -0.5, 0.0, 0.5, 1.0}));
}

TEST(TabulatedCurveTest, AverageOfACornerIsExactForTheInterpolant)
{
    TabulatedCurve sut;
    sut.build([](const double x) { return std::abs(x); }, -1.0, 1.0, 101);
    // Mean of |x| over [-0.3, 0.5]: (0.045 + 0.125) / 0.8
    EXPECT_NEAR(sut.average(-0.3, 0.5), 0.17 / 0.8, 1e-12);
    EXPECT_NEAR(sut.average(0.5, -0.3), 0.17 / 0.8, 1e-12);
    // Closer than a tenth of a step: the midpoint value.
    EXPECT_NEAR(sut.average(0.4, 0.4001), 0.40005, 1e-12);
}

TEST(TabulatedCurveTest, EndsAreHeldAndTheIntegralContinuesLinearly)
{
    TabulatedCurve sut;
    sut.build([](const double x) { return x; }, 0.0, 1.0, 11);
    EXPECT_EQ(sut.value(-5.0), 0.0);
    EXPECT_EQ(sut.value(5.0), 1.0);
    EXPECT_NEAR(sut.antiderivative(3.0), 0.5 + 2.0, 1e-12);
    EXPECT_NEAR(sut.antiderivative(-1.0), 0.0, 1e-12);
}

TEST(TabulatedCurveTest, AKnotBecomesATablePoint)
{
    // Corner at 0.013, between the points of an unshifted grid on [-1, 1] with step 0.02.
    const auto corner = [](const double x) { return x < 0.013 ? 0.0 : x - 0.013; };
    TabulatedCurve plain;
    plain.build(corner, -1.0, 1.0, 101);
    TabulatedCurve knotted;
    knotted.build(corner, -1.0, 1.0, 101, 0.013);
    EXPECT_GT(plain.value(0.013), 1e-3);
    EXPECT_NEAR(knotted.value(0.013), 0.0, 1e-15);
    EXPECT_NEAR(knotted.value(0.5), 0.487, 1e-12);
    EXPECT_NEAR(knotted.hi() - knotted.lo(), 2.0, 1e-12);
    EXPECT_LE(knotted.lo(), -1.0 + 1e-12);
    EXPECT_GT(knotted.lo(), -1.02);
}

}
