#include <gtest/gtest.h>

#include <cmath>
#include <utility>

#include "dsp/NonLinear/KorenTube.h"

namespace jp::test
{

// Reference values: documentation/JaysTwin/twin_stages.py (independent Python bisection solve of
// the same Koren equations, AB763 Twin Reverb values).

namespace
{
const Koren::CommonCathode v2a{Koren::c_12AX7, 410.0, 100e3, 1.5e3, 1, 50471.0};
const Koren::CommonCathode v2b{Koren::c_12AX7, 410.0, 100e3, 820.0, 2, 88e3};
}

TEST(KorenTubeTest, TriodePlateCurrentFollowsTheEquation)
{
    // Ip = 2 E1^EX / KG1 at Vpk 250, Vgk -2 by hand: E1 = 250/600 ln(1 + exp(600 (0.01 - 2 / sqrt(300 + 62500))))
    const double e1 = 250.0 / 600.0 * std::log1p(std::exp(600.0 * (0.01 - 2.0 / std::sqrt(300.0 + 62500.0))));
    EXPECT_NEAR(Koren::plateCurrent(Koren::c_12AX7, 250.0, -2.0), 2.0 * std::pow(e1, 1.4) / 1060.0, 1e-12);
    EXPECT_EQ(Koren::plateCurrent(Koren::c_12AX7, 0.0, 0.0), 0.0);
    EXPECT_LT(Koren::plateCurrent(Koren::c_12AX7, 250.0, -10.0), 1e-9);
}

TEST(KorenTubeTest, PentodeCurrentSaturatesWithPlateVoltage)
{
    const double knee = Koren::plateCurrent(Koren::c_6L6GC, 50.0, -30.0, 450.0);
    const double flat = Koren::plateCurrent(Koren::c_6L6GC, 400.0, -30.0, 450.0);
    EXPECT_GT(flat, knee);
    EXPECT_LT(flat / knee, 1.25);
}

TEST(KorenTubeTest, CommonCathodeOperatingPoints)
{
    const auto a = Koren::operatingPoint(v2a);
    EXPECT_NEAR(a.current * 1e3, 1.353, 0.001);
    EXPECT_NEAR(a.plate, 274.7, 0.1);
    EXPECT_NEAR(a.cathode, 2.03, 0.005);
    EXPECT_NEAR(Koren::plateResistance(v2a.tube, a.plate - a.cathode, -a.cathode), 46311.0, 50.0);

    const auto b = Koren::operatingPoint(v2b);
    EXPECT_NEAR(b.current * 1e3, 1.2947, 0.0005);
    EXPECT_NEAR(b.cathode, 2.123, 0.005);
}

TEST(KorenTubeTest, LoadLineGainAndSwings)
{
    const auto a = Koren::operatingPoint(v2a);
    const auto swing = [&a](const double vd) { return Koren::loadLinePlate(v2a, a, -a.cathode + vd) - a.plate; };
    EXPECT_NEAR((swing(1e-3) - swing(-1e-3)) / 2e-3, -47.69, 0.05);
    EXPECT_NEAR(swing(-3.0), 67.547, 0.01);
    EXPECT_NEAR(swing(-1.0), 40.357, 0.01);
    EXPECT_NEAR(swing(1.0), -52.743, 0.01);
    EXPECT_NEAR(Koren::loadLineCurrent(v2a, a, -a.cathode), a.current, 1e-9);

    const auto b = Koren::operatingPoint(v2b);
    const auto swingB = [&b](const double vd) { return Koren::loadLinePlate(v2b, b, -b.cathode + vd) - b.plate; };
    EXPECT_NEAR((swingB(1e-3) - swingB(-1e-3)) / 2e-3, -59.00, 0.05);
    EXPECT_NEAR(swingB(-3.0), 108.509, 0.01);
    EXPECT_NEAR(swingB(1.0), -63.535, 0.01);
}

TEST(KorenTubeTest, LongTailedPairOperatingPoint)
{
    const Koren::LongTailedPair pi{Koren::c_12AT7, 450.0, 82e3, 100e3, 470.0, 22e3, 47.0, 129e3};
    const auto op = Koren::operatingPoint(pi);
    EXPECT_NEAR(op.currentA * 1e3, 2.406, 0.001);
    EXPECT_NEAR(op.currentB * 1e3, 2.029, 0.001);
    EXPECT_NEAR(op.plateA, 252.7, 0.1);
    EXPECT_NEAR(op.plateB, 247.1, 0.1);
    EXPECT_NEAR(op.cathode, 99.9, 0.1);
    EXPECT_NEAR(op.gridCathode, -2.08, 0.01);
    const auto rest = Koren::longTailedPairSwing(pi, op, 0.0, pi.plateA, pi.plateB);
    EXPECT_NEAR(rest.a, 0.0, 1e-6);
    EXPECT_NEAR(rest.b, 0.0, 1e-6);
    const auto up = Koren::longTailedPairSwing(pi, op, 0.1, pi.plateA, pi.plateB);
    EXPECT_LT(up.a, 0.0);
    EXPECT_GT(up.b, 0.0);
    // Linearised circuit: per side i = (mu vgk + vpk) / rp, plates loaded by their resistors, common tail to ground.
    const double vpkA = op.plateA - op.cathode;
    const double vpkB = op.plateB - op.cathode;
    const auto smallSignal = [&pi, &op](const double vpk)
    {
        constexpr double h{1e-4};
        const double rp = Koren::plateResistance(pi.tube, vpk, op.gridCathode);
        const double gm = (Koren::plateCurrent(pi.tube, vpk, op.gridCathode + h) -
                           Koren::plateCurrent(pi.tube, vpk, op.gridCathode - h)) /
                          (2.0 * h);
        return std::pair{gm * rp, rp};
    };
    const auto [muA, rpA] = smallSignal(vpkA);
    const auto [muB, rpB] = smallSignal(vpkB);
    const double rt = pi.cathodeResistor + pi.tailResistor + pi.bottomResistor;
    // ia = (muA (d - vk) - vk) / (rpA + Ra), ib = (-muB vk - vk) / (rpB + Rb), vk = rt (ia + ib)
    const double ga = 1.0 / (rpA + pi.plateA);
    const double gb = 1.0 / (rpB + pi.plateB);
    const double d = 0.1;
    const double vk = rt * ga * muA * d / (1.0 + rt * (ga * (muA + 1.0) + gb * (muB + 1.0)));
    const double ia = ga * (muA * (d - vk) - vk);
    const double ib = -gb * (muB + 1.0) * vk;
    EXPECT_NEAR(up.a, -ia * pi.plateA, 0.002 * std::abs(up.a));
    EXPECT_NEAR(up.b, -ib * pi.plateB, 0.002 * std::abs(up.b));
}

TEST(KorenTubeTest, PushPullHalvesAddUpWhereOneIsCutOff)
{
    const Koren::PushPullOutput out{Koren::c_6L6GC, 460.0, 458.0, -52.0, 2000.0, 4.0, 2};
    EXPECT_NEAR(Koren::secondaryPerAmpere(out), std::sqrt(8000.0) / 2.0, 1e-12);
    // Side 2 driven far into cutoff (at -150 V its soft-plus tail still carries 3e-8 A): the pair reduces to side 1
    // alone on a quarter of the primary.
    const double both = Koren::pushPullDifference(out, -10.0, -300.0);
    EXPECT_NEAR(both, Koren::pushPullHalf(out, -10.0), 1e-9);
    EXPECT_NEAR(Koren::pushPullDifference(out, -52.0, -52.0), 0.0, 1e-9);
}

TEST(KorenTubeTest, SolveIncreasingFindsRootsAndClampsAtEnds)
{
    EXPECT_NEAR(Koren::solveIncreasing([](const double x) { return x * x * x - 2.0; }, 0.0, 2.0), std::cbrt(2.0),
                1e-10);
    EXPECT_EQ(Koren::solveIncreasing([](const double x) { return x + 1.0; }, 0.0, 1.0), 0.0);
    EXPECT_EQ(Koren::solveIncreasing([](const double x) { return x - 5.0; }, 0.0, 1.0), 1.0);
}

}
