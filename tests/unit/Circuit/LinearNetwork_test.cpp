#include <gtest/gtest.h>

#include <array>
#include <cmath>

#include "dsp/Circuit/LinearNetwork.h"
#include "dsp/Numbers/Random.h"

namespace jp::test
{

namespace
{
constexpr double c_sampleRate{48000.0};
constexpr double c_ohm{10e3};
constexpr double c_farad{10e-9};

/// Uniform in [-1, 1).
double bipolar(Random& random)
{
    return 2.0 * random.uniformDouble() - 1.0;
}

using Single = LinearNetwork<1, 1, 1, 1, 1>;

/// Two inputs, three nodes, the port between two of them; resistor 4 is free for a load across the port.
using Loaded = LinearNetwork<3, 5, 3, 2, 3>;

Loaded loadedNetwork()
{
    Loaded sut;
    sut.resistor(0, Loaded::inputNode(0), 0, 1e3);
    sut.resistor(1, 1, Loaded::c_ground, 47e3);
    sut.resistor(2, Loaded::inputNode(1), 2, 5.1e3);
    sut.resistor(3, 2, Loaded::c_ground, 22e3);
    sut.capacitor(0, 0, 1, 1e-6);
    sut.capacitor(1, 2, 0, 2.2e-9);
    sut.capacitor(2, Loaded::inputNode(1), 1, 68e-9);
    sut.voltageOutput(0, 0, 1);
    sut.voltageOutput(1, 2);
    sut.currentOutput(2, 1);
    sut.port(0, 2);
    sut.setSampleRate(c_sampleRate);
    return sut;
}
}

TEST(LinearNetworkTest, LowpassIsTheBilinearTransformSampleBySample)
{
    Single sut;
    sut.resistor(0, Single::inputNode(0), 0, c_ohm);
    sut.capacitor(0, 0, Single::c_ground, c_farad);
    sut.voltageOutput(0, 0);
    sut.setSampleRate(c_sampleRate);
    ASSERT_TRUE(sut.update());

    const double k = 2.0 * c_sampleRate * c_ohm * c_farad;
    Random random{1};
    std::array<double, 1> out{};
    double x1 = 0.0;
    double y1 = 0.0;
    for (int n = 0; n < 500; ++n)
    {
        const double x = bipolar(random);
        sut.process({x}, 0.0, out);
        const double y = (x + x1 - (1.0 - k) * y1) / (1.0 + k);
        ASSERT_NEAR(out[0], y, 1e-12) << n;
        x1 = x;
        y1 = y;
    }
}

TEST(LinearNetworkTest, HighpassReadByTheCurrentOfItsResistor)
{
    Single sut;
    sut.capacitor(0, Single::inputNode(0), 0, c_farad);
    sut.resistor(0, 0, Single::c_ground, c_ohm);
    sut.currentOutput(0, 0);
    sut.setSampleRate(c_sampleRate);
    ASSERT_TRUE(sut.update());

    const double k = 2.0 * c_sampleRate * c_ohm * c_farad;
    Random random{2};
    std::array<double, 1> out{};
    double x1 = 0.0;
    double y1 = 0.0;
    for (int n = 0; n < 500; ++n)
    {
        const double x = bipolar(random);
        sut.process({x}, 0.0, out);
        const double y = (k * (x - x1) - (1.0 - k) * y1) / (1.0 + k);
        ASSERT_NEAR(out[0] * c_ohm, y, 1e-12) << n;
        x1 = x;
        y1 = y;
    }
}

TEST(LinearNetworkTest, TwoInputsAddByTheirConductances)
{
    LinearNetwork<1, 3, 0, 2, 1> sut;
    sut.resistor(0, sut.inputNode(0), 0, 1e3);
    sut.resistor(1, sut.inputNode(1), 0, 2e3);
    sut.resistor(2, 0, sut.c_ground, 4e3);
    sut.voltageOutput(0, 0);
    ASSERT_TRUE(sut.update());
    std::array<double, 1> out{};
    sut.process({1.0, 3.0}, 0.0, out);
    EXPECT_NEAR(out[0], (1.0 / 1e3 + 3.0 / 2e3) / (1.0 / 1e3 + 1.0 / 2e3 + 1.0 / 4e3), 1e-12);
}

TEST(LinearNetworkTest, PortSeesTheTheveninEquivalent)
{
    LinearNetwork<1, 2, 1, 1, 1> sut;
    sut.resistor(0, sut.inputNode(0), 0, 1e3);
    sut.resistor(1, 0, sut.c_ground, 3e3);
    sut.capacitor(0, 0, sut.c_ground, c_farad);
    sut.port(0, sut.c_ground);
    sut.setSampleRate(c_sampleRate);
    ASSERT_TRUE(sut.update());
    const double conductance = 1.0 / 1e3 + 1.0 / 3e3 + 2.0 * c_farad * c_sampleRate;
    EXPECT_NEAR(sut.portResistance(), 1.0 / conductance, 1e-9);
    EXPECT_NEAR(sut.openCircuitVolts({2.0}), 2.0 / 1e3 / conductance, 1e-12);
}

TEST(LinearNetworkTest, APortCurrentIsTheSameAsALoadInTheNetwork)
{
    constexpr double load{3.3e3};
    Loaded open = loadedNetwork();
    Loaded closed = loadedNetwork();
    closed.resistor(4, 0, 2, load);
    ASSERT_TRUE(open.update());
    ASSERT_TRUE(closed.update());

    Random random{3};
    std::array<double, 3> a{};
    std::array<double, 3> b{};
    for (int n = 0; n < 500; ++n)
    {
        const std::array<double, 2> in{bipolar(random), bipolar(random)};
        const double current = open.openCircuitVolts(in) / (open.portResistance() + load);
        open.process(in, current, a);
        closed.process(in, 0.0, b);
        for (size_t o = 0; o < a.size(); ++o)
        {
            ASSERT_NEAR(a[o], b[o], 1e-11) << "output " << o << " sample " << n;
        }
    }
}

TEST(LinearNetworkTest, AChangedResistanceKeepsTheCharge)
{
    Single sut;
    sut.resistor(0, Single::inputNode(0), 0, c_ohm);
    sut.capacitor(0, 0, Single::c_ground, c_farad);
    sut.voltageOutput(0, 0);
    sut.setSampleRate(c_sampleRate);
    ASSERT_TRUE(sut.update());
    std::array<double, 1> out{};
    for (int n = 0; n < 200; ++n)
    {
        sut.process({1.0}, 0.0, out);
    }
    ASSERT_NEAR(out[0], 1.0, 1e-9);

    constexpr double slow{1e6};
    sut.setResistance(0, slow);
    ASSERT_TRUE(sut.update());
    const double k = 2.0 * c_sampleRate * slow * c_farad;
    sut.process({0.0}, 0.0, out);
    // one step from the charged capacitor, then the decay of the new time constant
    EXPECT_NEAR(out[0], (k - 0.0) / (k + 1.0), 1e-3);
    const double first = out[0];
    sut.process({0.0}, 0.0, out);
    EXPECT_NEAR(out[0] / first, (k - 1.0) / (k + 1.0), 1e-9);
}

TEST(LinearNetworkTest, ResetDischarges)
{
    Loaded sut = loadedNetwork();
    ASSERT_TRUE(sut.update());
    std::array<double, 3> out{};
    sut.process({1.0, -1.0}, 0.0, out);
    sut.reset();
    EXPECT_EQ(sut.openCircuitVolts({0.0, 0.0}), 0.0);
    sut.process({0.0, 0.0}, 0.0, out);
    EXPECT_EQ(out[0], 0.0);
}

TEST(LinearNetworkTest, AFloatingNodeIsRejected)
{
    LinearNetwork<2, 1, 0, 1, 1> sut;
    sut.resistor(0, sut.inputNode(0), 0, c_ohm);
    sut.voltageOutput(0, 0);
    EXPECT_FALSE(sut.update());
    std::array<double, 1> out{1.0};
    sut.process({1.0}, 0.0, out);
    EXPECT_EQ(out[0], 0.0);
}

}
