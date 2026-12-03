#include <gtest/gtest.h>

#include <cmath>

#include "dsp/NonLinear/GridCoupling.h"

namespace jp::test
{

namespace
{
constexpr double c_sampleRate{48000.0};
// A plate (38k) through 22 nF into 1M, grid stopper 1.5k, RGI 2k.
const GridCouplingCircuit c_circuit{38e3, 22e-9, 1e6, 1.5e3, 2e3};
}

TEST(GridCouplingTest, RestStateGivesTheBias)
{
    const GridCoupling sut{c_circuit, c_sampleRate};
    for (const double threshold : {0.5, 2.0, 52.0})
    {
        EXPECT_NEAR(sut.gridCathode(sut.z(0.0, threshold)), -threshold, 1e-12);
    }
}

TEST(GridCouplingTest, SlopesBelowAndAboveTheOnsetOfGridCurrent)
{
    const GridCoupling sut{c_circuit, c_sampleRate};
    const double tOverC = 1.0 / (c_sampleRate * 22e-9);
    const double series = 38e3 + tOverC;
    EXPECT_NEAR(sut.divider(), 1e6 / (series + 1e6), 1e-12);
    EXPECT_NEAR(sut.gridCathode(-1.0), -sut.divider(), 1e-12);
    // Above: the junction is held by Rg || (stopper + RGI), the grid sees the RGI share of it.
    const double k2 = 1.0 / (1.0 + series * (1.0 / 1e6 + 1.0 / 3.5e3));
    EXPECT_NEAR(sut.gridCathode(1.0), k2 * 2.0 / 3.5, 1e-12);
    EXPECT_EQ(sut.gridCathode(0.0), 0.0);
}

TEST(GridCouplingTest, ConstantSourceChargesTheCapacitorThroughTheGridLeak)
{
    // Below the onset a step charges the capacitor with tau = C (Rs + Rg); backward Euler per sample 1 / (1 + T / tau).
    GridCoupling sut{c_circuit, c_sampleRate};
    const double tau = 22e-9 * (38e3 + 1e6);
    const double source = -1.0;
    constexpr int steps{1000};
    for (int n = 0; n < steps; ++n)
    {
        sut.advance(source, 2.0, sut.z(source, 2.0));
    }
    const double expected = source * (1.0 - std::pow(1.0 / (1.0 + 1.0 / (c_sampleRate * tau)), steps));
    EXPECT_NEAR(sut.capacitorVoltage(), expected, 1e-9);
}

TEST(GridCouplingTest, GridCurrentChargesMuchFasterThanTheLeakDischarges)
{
    GridCoupling sut{c_circuit, c_sampleRate};
    constexpr int steps{48};
    for (int n = 0; n < steps; ++n)
    {
        sut.advance(20.0, 2.0, sut.z(20.0, 2.0));
    }
    const double charged = sut.capacitorVoltage();
    // 1 ms of 20 V: through Rs + RGI + stopper (tau ~ 0.9 ms) the capacitor takes most of the 18 V above the onset.
    EXPECT_GT(charged, 10.0);
    for (int n = 0; n < steps; ++n)
    {
        sut.advance(0.0, 2.0, sut.z(0.0, 2.0));
    }
    // 1 ms of discharge through Rs + Rg (tau 22.8 ms): about 4 % lost.
    EXPECT_NEAR(sut.capacitorVoltage() / charged, std::exp(-1e-3 / (22e-9 * 1.038e6)), 0.002);
    sut.reset();
    EXPECT_EQ(sut.capacitorVoltage(), 0.0);
}

}
