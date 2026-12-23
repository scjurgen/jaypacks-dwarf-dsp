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

TEST(TabulatedCurveTest, ValueAndAntiderivativeHandOutTheirDerivatives)
{
    TabulatedCurve sut;
    sut.build([](const double x) { return x * x; }, -1.0, 1.0, 21);
    double slope{};
    double curve{};
    // Inside a table step: the derivative of the interpolant, the straight line between 0.3^2 and 0.4^2.
    EXPECT_NEAR(sut.value(0.33, slope), sut.value(0.33), 1e-15);
    EXPECT_NEAR(slope, (0.16 - 0.09) / 0.1, 1e-12);
    EXPECT_NEAR(sut.antiderivative(0.33, curve), sut.antiderivative(0.33), 1e-15);
    EXPECT_NEAR(curve, sut.value(0.33), 1e-15);
    // Held ends: no slope, the curve's end value.
    static_cast<void>(sut.value(1.5, slope));
    EXPECT_EQ(slope, 0.0);
    static_cast<void>(sut.value(-1.5, slope));
    EXPECT_EQ(slope, 0.0);
    static_cast<void>(sut.antiderivative(1.5, curve));
    EXPECT_NEAR(curve, 1.0, 1e-12);
    static_cast<void>(sut.antiderivative(-1.5, curve));
    EXPECT_NEAR(curve, 1.0, 1e-12);
}

TEST(TabulatedCurveTest, AverageFromAKeptIntegralMatchesAndItsSlopeIsTheDerivative)
{
    TabulatedCurve sut;
    sut.build([](const double x) { return std::tanh(3.0 * x); }, -1.0, 1.0, 201);
    constexpr double h{1e-7};
    // end of the interval: far from the start, below a tenth of a step (midpoint), and beyond the table
    for (const double x1 : {0.4137, -0.7712, 0.2003, 1.7, -1.3})
    {
        constexpr double x0{0.2};
        const double integral0 = sut.antiderivative(x0);
        const TabulatedCurve::Mean mean = sut.average(x0, integral0, x1);
        EXPECT_NEAR(mean.value, sut.average(x0, x1), 1e-12) << x1;
        EXPECT_NEAR(mean.integral, sut.antiderivative(x1), 1e-15) << x1;
        const double difference = (sut.average(x0, x1 + h) - sut.average(x0, x1 - h)) / (2.0 * h);
        EXPECT_NEAR(mean.slope, difference, 1e-5) << x1;
    }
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
