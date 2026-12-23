#include <gtest/gtest.h>

#include <algorithm>
#include <cmath>
#include <complex>

#include "plugins/jaysdrive/JaysDriveCircuit.h"

namespace jp::test
{

namespace
{
constexpr double c_rate{96000.0};
constexpr double c_pi{3.14159265358979323846};
using Complex = std::complex<double>;

/// The s at which the analog circuit responds as its trapezoidal model does at hz.
Complex warped(const double hz)
{
    return {0.0, 2.0 * c_rate * std::tan(c_pi * hz / c_rate)};
}

/// Response of a settled stage to a sine of hz, amplitude volts; hz divides c_rate.
template <typename Stage>
Complex response(Stage& stage, const double hz, const double volts)
{
    const auto period = static_cast<int>(c_rate / hz);
    const int settle = static_cast<int>(c_rate / 2.0) / period * period;
    Complex sum{};
    for (int n = 0; n < settle + period; ++n)
    {
        const double angle = 2.0 * c_pi * hz * n / c_rate;
        const double out = stage.process(volts * std::sin(angle));
        if (n >= settle)
        {
            sum += out * Complex{std::sin(angle), std::cos(angle)};
        }
    }
    return sum * 2.0 / (volts * period);
}

void expectResponse(const Complex measured, const Complex theory)
{
    EXPECT_NEAR(std::abs(measured - theory), 0.0, 1e-6 * std::abs(theory)) << std::abs(theory);
}
}

TEST(JaysDriveCircuitTest, GermaniumDiodeHasItsVoltageAtItsCurrent)
{
    const Diode diode = germaniumDiode(0.35, 5e-3);
    EXPECT_NEAR(diode.saturationCurrent * std::expm1(0.35 / diode.emissionVolts), 5e-3, 1e-12);
    // within the D9E data sheet: at most 1 V at 30 mA
    EXPECT_LT(diode.emissionVolts * std::log1p(30e-3 / diode.saturationCurrent), 1.0);
}

TEST(JaysDriveCircuitTest, GainStageIsTheNonInvertingAmplifier)
{
    const JaysDriveValues v;
    for (const double position : {0.0, 0.5, 1.0})
    {
        for (const double hz : {100.0, 1000.0, 8000.0})
        {
            DriveGainStage sut;
            sut.setValues(v);
            sut.setSampleRate(c_rate);
            sut.setGain(position);
            const Complex s = warped(hz);
            const double series = v.r10 + std::max((1.0 - position) * v.gainPot, 1.0);
            const Complex ground = series + v.r11 / (1.0 + s * v.c7 * v.r11);
            const Complex feedback = v.r12 / (1.0 + s * v.c8 * v.r12);
            expectResponse(response(sut, hz, 1e-3), 1.0 + feedback / ground);
        }
    }
}

TEST(JaysDriveCircuitTest, GainStageAtItsLimitsChargesAsTheCircuit)
{
    // the ideal op-amp within its limits: minus = clamp(plus + v8, limits) - v8, integrated much finer
    const JaysDriveValues v;
    constexpr int oversample{64};
    constexpr double hz{500.0};
    DriveGainStage sut;
    sut.setValues(v);
    sut.setSampleRate(c_rate);
    sut.setGain(1.0);
    const double series = v.r10 + 1.0;
    const double step = 1.0 / (c_rate * oversample);
    const auto plus = [](const double t) { return 0.5 * std::sin(2.0 * c_pi * hz * t); };
    double v7 = 0.0;
    double v8 = 0.0;
    double t = 0.0;
    double worst = 0.0;
    int atLimit = 0;
    for (int n = 1; n < 4000; ++n)
    {
        double minus = 0.0;
        for (int k = 0; k < oversample; ++k)
        {
            t += step;
            minus = std::clamp(plus(t) + v8, v.gainLow, v.gainHigh) - v8;
            const double current = (minus - v7) / series;
            v7 += step * (current - v7 / v.r11) / v.c7;
            v8 += step * (current - v8 / v.r12) / v.c8;
        }
        const double out = sut.process(plus(n / c_rate));
        ASSERT_LE(std::abs(out), 3.0);
        atLimit += std::abs(out) == 3.0 ? 1 : 0;
        worst = std::max(worst, std::abs(out - (minus + v8)));
    }
    EXPECT_GT(atLimit, 1000);
    // the edges of a hard clipped wave differ most: 0.023 V measured, 0.4 % of the swing
    EXPECT_LT(worst, 0.05);
}

TEST(JaysDriveCircuitTest, SummingStageIsAnInvertingLowpass)
{
    const JaysDriveValues v;
    for (const double hz : {100.0, 500.0, 8000.0})
    {
        DriveSummingStage sut;
        sut.setValues(v);
        sut.setSampleRate(c_rate);
        const Complex theory = -v.r20 / (1.0 + warped(hz) * v.r20 * v.c13);
        expectResponse(response(sut, hz, 1e-6), theory);
    }
}

TEST(JaysDriveCircuitTest, ToneStageIsTheShelfOfTheSchematic)
{
    const JaysDriveValues v;
    for (const double treble : {0.0, 0.5, 1.0})
    {
        for (const double hz : {100.0, 1000.0, 8000.0})
        {
            DriveToneStage sut;
            sut.setValues(v);
            sut.setSampleRate(c_rate);
            sut.setTreble(treble);
            const double g = 1.0 / v.r22;
            const double ga = 1.0 / (v.r21 + (1.0 - treble) * v.treblePot);
            const double gb = 1.0 / (v.r23 + treble * v.treblePot);
            const Complex s = warped(hz);
            const Complex theory = -(g * (ga + gb) + s * v.c14 * (g + ga)) / (g * (ga + gb) + s * v.c14 * (g + gb));
            expectResponse(response(sut, hz, 1e-3), theory);
        }
    }
}

TEST(JaysDriveCircuitTest, SummingAndToneStayWithinTheSupply)
{
    const JaysDriveValues v;
    DriveSummingStage summing;
    summing.setValues(v);
    summing.setSampleRate(c_rate);
    DriveToneStage tone;
    tone.setValues(v);
    tone.setSampleRate(c_rate);
    tone.setTreble(1.0);
    for (int n = 0; n < 2000; ++n)
    {
        const double square = (n / 24) % 2 == 0 ? 1.0 : -1.0;
        const double summed = summing.process(1e-2 * square);
        const double toned = tone.process(10.0 * square);
        ASSERT_GE(summed, v.sumLow);
        ASSERT_LE(summed, v.sumHigh);
        ASSERT_GE(toned, v.sumLow);
        ASSERT_LE(toned, v.sumHigh);
    }
}

TEST(JaysDriveCircuitTest, ClipperKeepsToTheReferenceSolve)
{
    // notes and jumps, quiet to far into the diodes, over the Gain pot
    const JaysDriveValues v;
    for (const double position : {0.0, 0.5, 1.0})
    {
        DriveClipper sut;
        BasicDriveClipper<DriveReferenceSolve> reference;
        const auto prepare = [&](auto& clipper)
        {
            clipper.setValues(v);
            clipper.setSampleRate(4.0 * 48000.0);
            clipper.setGain(position);
            clipper.update();
        };
        prepare(sut);
        prepare(reference);
        for (const double volts : {1e-4, 0.05, 1.0, 4.0})
        {
            double worst = 0.0;
            double largest = 0.0;
            for (int n = 0; n < 4000; ++n)
            {
                const double sine = volts * std::sin(2.0 * c_pi * 440.0 * n / c_rate);
                const double jump = (n / 97) % 2 == 0 ? volts : -volts;
                const double in = n < 3000 ? sine : jump;
                const double expected = reference.process(in, 3.0 * in);
                worst = std::max(worst, std::abs(sut.process(in, 3.0 * in) - expected));
                largest = std::max(largest, std::abs(expected));
            }
            // below 0.1 mV the table's chords make the pair a weak rectifier: measured 1e-5 of the clipper's current,
            // and 5e-5 at full Gain, where that current is smallest
            const double allowed = volts < 1e-3 ? 1e-4 : 2e-6;
            EXPECT_LT(worst, allowed * largest) << "position " << position << " volts " << volts;
        }
    }
}

}
