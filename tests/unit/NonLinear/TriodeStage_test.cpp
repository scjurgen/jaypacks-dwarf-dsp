#include <gtest/gtest.h>

#include <algorithm>
#include <cmath>
#include <vector>

#include "dsp/NonLinear/TriodeStage.h"
#include "tests/unit/TestHelpers.h"

namespace jp::test
{

namespace
{
constexpr float c_sampleRate{48000.f};

// V4B of the AB763 Twin Reverb: dry path 3.3M (plus V2B's output resistance) into 220k || 470k, 22 nF coupling,
// 820 ohm shared with the second triode, 25 uF bypass, AC load 81k (step 1 of the Jays Twin overdrive plan).
TriodeStageCircuit v4b()
{
    return {{Koren::c_12AX7, 410.0, 100e3, 820.0, 2, 81e3}, 25e-6, {3.3e6 + 32.2e3, 22e-9, 149.9e3, 0.0, 0.0}, 400.0};
}

/// Amplitude of the component at frequency f over a whole number of periods (projection on sine and cosine).
double amplitudeAt(const std::vector<float>& x, const size_t start, const size_t length, const double f)
{
    double s{0.0};
    double c{0.0};
    for (size_t n = 0; n < length; ++n)
    {
        const double phase = 2.0 * c_pi * f * static_cast<double>(n) / c_sampleRate;
        s += x[start + n] * std::sin(phase);
        c += x[start + n] * std::cos(phase);
    }
    return 2.0 * std::hypot(s, c) / static_cast<double>(length);
}

std::vector<float> sine(const size_t length, const double f, const double amplitude)
{
    std::vector<float> x(length);
    for (size_t n = 0; n < length; ++n)
    {
        x[n] = static_cast<float>(amplitude * std::sin(2.0 * c_pi * f * static_cast<double>(n) / c_sampleRate));
    }
    return x;
}
}

TEST(TriodeStageTest, SmallSignalGainIsLoadLineGainTimesDivider)
{
    const TriodeStage sut{v4b(), c_sampleRate};
    EXPECT_NEAR(sut.operatingPoint().current * 1e3, 1.2947, 0.0005);
    const double divider = 149.9e3 / (3.3e6 + 32.2e3 + 149.9e3 + 1.0 / (48000.0 * 22e-9));
    EXPECT_NEAR(sut.smallSignalGain() / divider, -57.3, 0.2);
}

TEST(TriodeStageTest, SineGainMatchesStaticGainAboveTheHighpass)
{
    TriodeStage sut{v4b(), c_sampleRate};
    const auto in = sine(48000, 750.0, 0.5);
    std::vector<float> out(in.size());
    sut.processBlock(in.data(), out.data(), in.size());
    const double gain = amplitudeAt(out, 24000, 9600, 750.0) / 0.5;
    // ADAA's two-tap average costs cos(pi f / fs), 0.02 dB at 750 Hz.
    EXPECT_NEAR(gain, std::abs(sut.smallSignalGain()), 0.01 * std::abs(sut.smallSignalGain()));
}

TEST(TriodeStageTest, GridCurrentChargesTheCouplingCapacitorAndTheGridLeakDischargesIt)
{
    // Fed from a plate (38k) through 22 nF into 1M: grid current clamps the positive peaks near the cathode, so the
    // capacitor charges towards the grid peak minus the bias (19.3 V - 2.1 V here).
    auto circuit = v4b();
    circuit.input = {38e3, 22e-9, 1e6, 0.0, 0.0};
    TriodeStage sut{circuit, c_sampleRate};
    const auto burst = sine(9600, 200.0, 20.0);
    double meanLastPeriod{0.0};
    for (size_t n = 0; n < burst.size(); ++n)
    {
        static_cast<void>(sut.process(burst[n]));
        if (n >= burst.size() - 240)
        {
            meanLastPeriod += sut.capacitorVoltage() / 240.0;
        }
    }
    EXPECT_GT(meanLastPeriod, 0.5 * (19.3 - 2.1));
    // With the input gone the grid stays below the cathode: a single pole through Rs + Rg, tau 22.8 ms.
    const double tau = 22e-9 * (38e3 + 1e6);
    const auto tauSamples = static_cast<size_t>(tau * c_sampleRate);
    for (size_t n = 0; n < 480; ++n)
    {
        static_cast<void>(sut.process(0.f));
    }
    const double start = sut.capacitorVoltage();
    EXPECT_GT(start, 0.0);
    for (size_t n = 0; n < tauSamples; ++n)
    {
        static_cast<void>(sut.process(0.f));
    }
    EXPECT_NEAR(sut.capacitorVoltage() / start, std::exp(-static_cast<double>(tauSamples) / (tau * c_sampleRate)),
                0.005);
}

TEST(TriodeStageTest, ALargeSeriesResistorKeepsTheBiasShiftSmall)
{
    // Same 200 ms burst at the same grid peak (19.3 V): V4B's 3.3M feed lets only a small grid current through, so
    // its bias shift relative to the grid peak stays well below that of the plate-fed stage.
    const auto relativeShift = [](const TriodeStageCircuit& circuit, const double gridPeak)
    {
        TriodeStage sut{circuit, c_sampleRate};
        const double divider = circuit.input.gridLeak / (circuit.input.sourceResistance + circuit.input.gridLeak);
        const auto burst = sine(9600, 200.0, gridPeak / divider);
        double meanLastPeriod{0.0};
        for (size_t n = 0; n < burst.size(); ++n)
        {
            static_cast<void>(sut.process(burst[n]));
            if (n >= burst.size() - 240)
            {
                meanLastPeriod += sut.capacitorVoltage() / 240.0;
            }
        }
        return meanLastPeriod / gridPeak;
    };
    auto plateFed = v4b();
    plateFed.input = {38e3, 22e-9, 1e6, 0.0, 0.0};
    const double reference = relativeShift(plateFed, 19.3);
    const double seriesFed = relativeShift(v4b(), 19.3);
    EXPECT_GT(seriesFed, 0.0);
    EXPECT_LT(seriesFed, 0.5 * reference);
}

TEST(TriodeStageTest, CathodeRisesUnderAsymmetricDriveAndSettles)
{
    TriodeStage sut{v4b(), c_sampleRate};
    for (const float x : sine(9600, 200.0, 150.0))
    {
        static_cast<void>(sut.process(x));
    }
    EXPECT_GT(std::abs(sut.cathodeShift()), 0.01);
    for (size_t n = 0; n < 48000; ++n)
    {
        static_cast<void>(sut.process(0.f));
    }
    EXPECT_NEAR(sut.cathodeShift(), 0.0, 1e-4);
}

TEST(TriodeStageTest, AntialiasingLowersTheFoldedHarmonics)
{
    // 2902 Hz does not divide 48 kHz, so harmonics above Nyquist fold between the harmonics; alias power is what
    // remains of the output power after DC and the harmonics below Nyquist (all on exact 2 Hz bins of 0.5 s).
    const auto in = sine(48000, 2902.0, 120.0);
    const auto aliasRatio = [&in](const bool antialiasing)
    {
        TriodeStage sut{v4b(), c_sampleRate};
        sut.setAntialiasing(antialiasing);
        std::vector<float> out(in.size());
        sut.processBlock(in.data(), out.data(), in.size());
        constexpr size_t start{24000};
        constexpr size_t length{24000};
        double mean{0.0};
        for (size_t n = 0; n < length; ++n)
        {
            mean += out[start + n];
        }
        mean /= static_cast<double>(length);
        double total{0.0};
        for (size_t n = 0; n < length; ++n)
        {
            total += std::pow(out[start + n] - mean, 2.0);
        }
        total /= static_cast<double>(length);
        double harmonics{0.0};
        for (double f = 2902.0; f < 24000.0; f += 2902.0)
        {
            harmonics += 0.5 * std::pow(amplitudeAt(out, start, length, f), 2.0);
        }
        return std::sqrt(std::max(total - harmonics, 0.0) / harmonics);
    };
    const double plain = aliasRatio(false);
    const double adaa = aliasRatio(true);
    EXPECT_GT(plain, 1e-3);
    EXPECT_LT(adaa, 0.5 * plain);
}

TEST(TriodeStageTest, ResetRestoresTheRestState)
{
    TriodeStage sut{v4b(), c_sampleRate};
    for (const float x : sine(4800, 200.0, 150.0))
    {
        static_cast<void>(sut.process(x));
    }
    sut.reset();
    EXPECT_EQ(sut.capacitorVoltage(), 0.0);
    EXPECT_EQ(sut.cathodeShift(), 0.0);
    // the rest values of the tables are subtracted, so silence stays exactly silent (no drift of the states)
    float largest{0.f};
    for (size_t n = 0; n < 48000; ++n)
    {
        largest = std::max(largest, std::abs(sut.process(0.f)));
    }
    EXPECT_EQ(largest, 0.f);
}

}
