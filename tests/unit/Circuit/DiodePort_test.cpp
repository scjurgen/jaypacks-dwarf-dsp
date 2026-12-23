#include <gtest/gtest.h>

#include <algorithm>
#include <array>
#include <cmath>

#include "dsp/Circuit/DiodeClosedForm.h"
#include "dsp/Circuit/DiodePort.h"
#include "dsp/Circuit/LinearNetwork.h"
#include "dsp/Numbers/Random.h"

namespace jp::test
{

namespace
{
constexpr double c_vt{0.02585};
const Diode c_germanium{1.06e-6, 1.6 * c_vt};
const Diode c_leaky{15e-6, c_vt};
const Diode c_silicon{2.5e-9, 1.75 * c_vt};
const Diode c_led{1e-19, 2.0 * c_vt};

const std::array<DiodePair, 5> c_pairs{DiodePair::symmetric(c_germanium), DiodePair::symmetric(c_leaky),
                                       DiodePair::symmetric(c_silicon), DiodePair{c_germanium, c_led},
                                       DiodePair{c_led, c_leaky}};

/// Uniform in [-1, 1).
double bipolar(Random& random)
{
    return 2.0 * random.uniformDouble() - 1.0;
}

double currentOf(const DiodePair& pair, const double v)
{
    double current = 0.0;
    double conductance = 0.0;
    pair.evaluate(v, current, conductance);
    return current;
}

/// The root of v + ohm i(v) = p by bisection, to compare with.
double bisected(const DiodePair& pair, const double p, const double ohm)
{
    double low = std::min(0.0, p);
    double high = std::max(0.0, p);
    for (int i = 0; i < 200; ++i)
    {
        const double mid = 0.5 * (low + high);
        (mid + ohm * currentOf(pair, mid) - p > 0.0 ? high : low) = mid;
    }
    return 0.5 * (low + high);
}

/// The largest distance from the bisected root, over pairs, resistances and voltages of both signs.
template <typename Math, typename Port, typename Law = BasicDiodePair<Math>>
double worstVolts()
{
    Random random{9};
    double worst = 0.0;
    for (const auto& exact : c_pairs)
    {
        const Law pair{BasicDiodePair<Math>{exact.forward, exact.backward}};
        for (const double ohm : {1.0, 1e3, 47e3, 10e6})
        {
            Port sut;
            for (int n = 0; n < 400; ++n)
            {
                const double magnitude = std::pow(10.0, -9.0 + 10.0 * random.uniformDouble());
                const double p = bipolar(random) < 0.0 ? -magnitude : magnitude;
                std::ignore = sut.solve(pair, p, ohm);
                worst = std::max(worst, std::abs(sut.volts() - bisected(exact, p, ohm)));
            }
        }
    }
    return worst;
}
}

TEST(DiodePortTest, SymmetricPairIsAHyperbolicSine)
{
    const auto pair = DiodePair::symmetric(c_germanium);
    for (const double v : {-0.4, -0.05, 0.0, 0.001, 0.3})
    {
        double current = 0.0;
        double conductance = 0.0;
        pair.evaluate(v, current, conductance);
        const double x = v / c_germanium.emissionVolts;
        EXPECT_NEAR(current, 2.0 * c_germanium.saturationCurrent * std::sinh(x), 1e-12 * (1.0 + std::abs(current)));
        EXPECT_NEAR(conductance, 2.0 * c_germanium.saturationCurrent / c_germanium.emissionVolts * std::cosh(x),
                    1e-12 * conductance);
    }
}

TEST(DiodePortTest, SolvesForEveryVoltageAndResistance)
{
    for (size_t law = 0; law < c_pairs.size(); ++law)
    {
        for (const double ohm : {1.0, 1e3, 47e3, 10e6})
        {
            DiodePort sut;
            for (const double magnitude : {1e-9, 1e-4, 0.05, 0.3, 1.0, 5.0, 100.0})
            {
                for (const double p : {magnitude, -magnitude})
                {
                    const double current = sut.solve(c_pairs[law], p, ohm);
                    ASSERT_NEAR(sut.volts(), bisected(c_pairs[law], p, ohm), 2e-9)
                        << "law " << law << " ohm " << ohm << " p " << p;
                    ASSERT_EQ(current, (p - sut.volts()) / ohm);
                    ASSERT_LT(sut.iterations(), DiodePort::c_maxIterations);
                }
            }
        }
    }
}

TEST(DiodePortTest, TheStartDoesNotChangeTheSolution)
{
    Random random{4};
    for (size_t law = 0; law < c_pairs.size(); ++law)
    {
        for (int n = 0; n < 2000; ++n)
        {
            DiodePort sut;
            const double ohm = std::pow(10.0, 1.0 + 5.0 * random.uniformDouble());
            std::ignore = sut.solve(c_pairs[law], 20.0 * bipolar(random), ohm);
            const double p = 20.0 * bipolar(random);
            std::ignore = sut.solve(c_pairs[law], p, ohm);
            ASSERT_NEAR(sut.volts(), bisected(c_pairs[law], p, ohm), 2e-9) << "law " << law << " p " << p;
            ASSERT_LT(sut.iterations(), DiodePort::c_maxIterations);
        }
    }
}

TEST(DiodePortTest, ZeroStaysAtRest)
{
    DiodePort sut;
    std::ignore = sut.solve(c_pairs[0], 2.0, 1e3);
    EXPECT_EQ(sut.solve(c_pairs[0], 0.0, 1e3), 0.0);
    EXPECT_EQ(sut.volts(), 0.0);
}

TEST(DiodePortTest, AudioTakesFewSteps)
{
    // 1 kHz and 5 kHz at 96 kHz through the drive's kind of resistance: the warm start is close.
    constexpr double rate{96000.0};
    constexpr double pi{3.14159265358979323846};
    for (const double hz : {1000.0, 5000.0})
    {
        for (size_t law = 0; law < 3; ++law)
        {
            DiodePort sut;
            int most = 0;
            double sum = 0.0;
            constexpr int samples{9600};
            for (int n = 0; n < samples; ++n)
            {
                std::ignore = sut.solve(c_pairs[law], 4.0 * std::sin(2.0 * pi * hz * n / rate), 1e3);
                most = std::max(most, sut.iterations());
                sum += sut.iterations();
            }
            EXPECT_LE(most, 8) << "law " << law << " " << hz << " Hz";
            EXPECT_LE(sum / samples, 4.5) << "law " << law << " " << hz << " Hz";
        }
    }
}

TEST(DiodePortTest, ClipperWithACapacitorFollowsItsDifferentialEquation)
{
    // source -> 1k -> node, 100 nF and the pair to ground: C dv/dt = (u - v) / R - i(v)
    constexpr double rate{96000.0};
    constexpr double ohm{1e3};
    constexpr double farad{100e-9};
    constexpr double hz{200.0};
    constexpr double pi{3.14159265358979323846};
    const auto& pair = c_pairs[0];

    LinearNetwork<1, 1, 1, 1, 1> network;
    network.resistor(0, network.inputNode(0), 0, ohm);
    network.capacitor(0, 0, network.c_ground, farad);
    network.port(0, network.c_ground);
    network.voltageOutput(0, 0);
    network.setSampleRate(rate);
    ASSERT_TRUE(network.update());

    const auto source = [](const double t) { return 3.0 * std::sin(2.0 * pi * hz * t); };
    const auto slope = [&](const double t, const double v)
    { return ((source(t) - v) / ohm - currentOf(pair, v)) / farad; };

    constexpr int oversample{64};
    const double step = 1.0 / (rate * oversample);
    double v = 0.0;
    double t = 0.0;
    DiodePort port;
    std::array<double, 1> out{};
    double worst = 0.0;
    for (int n = 1; n < 2000; ++n)
    {
        for (int k = 0; k < oversample; ++k)
        {
            const double k1 = slope(t, v);
            const double k2 = slope(t + 0.5 * step, v + 0.5 * step * k1);
            const double k3 = slope(t + 0.5 * step, v + 0.5 * step * k2);
            const double k4 = slope(t + step, v + step * k3);
            v += step / 6.0 * (k1 + 2.0 * k2 + 2.0 * k3 + k4);
            t += step;
        }
        const std::array<double, 1> in{source(n / rate)};
        const double current = port.solve(pair, network.openCircuitVolts(in), network.portResistance());
        network.process(in, current, out);
        ASSERT_NEAR(out[0], port.volts(), 1e-12);
        worst = std::max(worst, std::abs(out[0] - v));
    }
    // the clipped voltage is about 0.3 V; the trapezoidal rule at this rate stays within 1 mV of it
    EXPECT_LT(worst, 1e-3);
}

TEST(DiodePortTest, EveryMathAndPolicyFindsTheSameRoot)
{
    // the math library is exact to the stop step; the cheaper exp moves the root by its error times n Vt
    EXPECT_LT((worstVolts<LibmMath, DiodePort>()), 2e-9);
    EXPECT_LT((worstVolts<PolynomialMath, DiodePort>()), 2e-8);
    EXPECT_LT((worstVolts<TableMath, DiodePort>()), 2e-7);
    EXPECT_LT((worstVolts<PolynomialMath, BasicDiodePort<NewtonFewerSteps>>()), 1e-6);
}

TEST(DiodePortTest, APreparedPairFindsTheSameRoot)
{
    EXPECT_LT((worstVolts<LibmMath, DiodePort, PreparedDiodePair<LibmMath>>()), 2e-9);
    EXPECT_LT((worstVolts<TableMath, BasicDiodePort<NewtonFewerSteps>, PreparedDiodePair<TableMath>>()), 1e-6);
}

TEST(DiodePortTest, APreparedPairIsTheSameLaw)
{
    for (const auto& pair : c_pairs)
    {
        const PreparedDiodePair<LibmMath> sut{pair};
        for (const double v : {-0.45, -0.02, 0.0, 1e-6, 0.3, 0.5})
        {
            double current = 0.0;
            double conductance = 0.0;
            double expected = 0.0;
            double slope = 0.0;
            sut.evaluate(v, current, conductance);
            pair.evaluate(v, expected, slope);
            EXPECT_NEAR(current, expected, 1e-12 * std::abs(expected) + 1e-18) << v;
            EXPECT_NEAR(conductance, slope, 1e-12 * slope) << v;
        }
        for (const double sign : {1.0, -1.0})
        {
            EXPECT_NEAR(sut.voltageBound(sign, 0.01), pair.voltageBound(sign, 0.01), 1e-12);
        }
    }
}

TEST(DiodeClosedFormTest, FitsTheRootAtLowResistance)
{
    Random random{5};
    const auto pair = DiodePair::symmetric(c_germanium);
    DiodeClosedForm sut;
    for (const double ohm : {1.0, 100.0, 1e3})
    {
        for (int n = 0; n < 4000; ++n)
        {
            const double p = 10.0 * bipolar(random);
            const double current = sut.solve(pair, p, ohm);
            const double root = bisected(pair, p, ohm);
            ASSERT_NEAR(sut.volts(), root, 1e-7 + 5e-5 * std::abs(root)) << "ohm " << ohm << " p " << p;
            ASSERT_NEAR(current, (p - sut.volts()) / ohm, 1e-12 / ohm);
        }
    }
    EXPECT_EQ(sut.solve(pair, 0.0, 1e3), 0.0);
    EXPECT_EQ(sut.volts(), 0.0);
}

TEST(DiodeClosedFormTest, IsNotForAHighResistance)
{
    // the blocking diode is approximated: at 30 kohm the small signal comes out about 10 % off
    const auto pair = DiodePair::symmetric(c_germanium);
    DiodeClosedForm sut;
    std::ignore = sut.solve(pair, 0.01, 30e3);
    EXPECT_GT(std::abs(sut.volts() / bisected(pair, 0.01, 30e3) - 1.0), 0.05);
}

TEST(DiodeClosedFormTest, TakesTheConductingDiodeOfAnUnequalPair)
{
    const DiodePair pair{c_germanium, c_led};
    DiodeClosedForm sut;
    for (const double p : {3.0, -3.0, 0.8, -0.8})
    {
        std::ignore = sut.solve(pair, p, 1e3);
        // the formula takes the blocking diode to be like the conducting one: at most R times the larger Is
        const double larger = std::max(pair.forward.saturationCurrent, pair.backward.saturationCurrent);
        EXPECT_NEAR(sut.volts(), bisected(pair, p, 1e3), 1e3 * larger) << p;
    }
}

}
