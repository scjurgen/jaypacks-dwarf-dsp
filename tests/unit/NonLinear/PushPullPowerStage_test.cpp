#include <gtest/gtest.h>

#include <algorithm>
#include <array>
#include <cmath>
#include <vector>

#include "dsp/NonLinear/PushPullPowerStage.h"
#include "dsp/Numbers/Random.h"
#include "tests/unit/TestHelpers.h"

namespace jp::test
{

namespace
{
constexpr float c_sampleRate{48000.f};

// AB763 Twin Reverb: 12AT7 long-tailed pair (82k / 100k plates, 470 + 22k tail on the 47 ohm feedback resistor), 4x
// 6L6GC at -52 V into 2k plate to plate, 4 ohm, 0.1 uF / 220k / 1.5k to the power grids, 820 / 47 ohm feedback.
// Reference numbers: step 1 of the Jays Twin overdrive plan (documentation/JaysTwin/twin_stages.py).
PushPullPowerStageCircuit twin()
{
    return {{Koren::c_12AT7, 450.0, 82e3, 100e3, 470.0, 22e3, 47.0, 129e3},
            {Koren::c_6L6GC, 460.0, 458.0, -52.0, 2000.0, 4.0, 2},
            0.1e-6,
            220e3,
            1.5e3,
            820.0,
            47.0,
            40.0,
            500.0};
}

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

double sineGain(PushPullPowerStage& sut, const double f, const double amplitude)
{
    sut.reset();
    const auto in = sine(24000, f, amplitude);
    std::vector<float> out(in.size());
    sut.processBlock(in.data(), out.data(), in.size());
    return amplitudeAt(out, 12000, 12000, f) / amplitude;
}

// Outputs of the solve as it was first ported (finite-difference slope, two evaluations per step): eight samples,
// one every eighth of the signal from sample 37, and the sum of the squares of all of them. A change of the
// arithmetic of the solve must keep them.
struct Recorded
{
    std::array<float, 8> samples;
    double sumOfSquares;
};

void expectRecorded(const std::vector<float>& in, const Recorded& expected, const bool antialiasing = true)
{
    PushPullPowerStage sut{twin(), c_sampleRate};
    sut.setAntialiasing(antialiasing);
    std::vector<float> out(in.size());
    sut.processBlock(in.data(), out.data(), in.size());
    for (size_t k = 0; k < expected.samples.size(); ++k)
    {
        const size_t n = k * (in.size() / expected.samples.size()) + 37;
        EXPECT_NEAR(out[n], expected.samples[k], 2e-5f) << "sample " << n;
    }
    double sum{0.0};
    for (const float y : out)
    {
        sum += static_cast<double>(y) * static_cast<double>(y);
    }
    EXPECT_NEAR(sum, expected.sumOfSquares, 1e-6 * expected.sumOfSquares);
}

std::vector<float> noise(const size_t length, const float amplitude)
{
    Random random{7u};
    std::vector<float> x(length);
    for (float& v : x)
    {
        v = amplitude * (2.0f * random.uniform() - 1.0f);
    }
    return x;
}
}

TEST(PushPullPowerStageTest, RecordedOutputOfASmallSine)
{
    expectRecorded(sine(2400, 200.0, 0.1), {{0.552588344f, 0.366302818f, -0.575192809f, -0.38598609f, 0.559899747f,
                                             0.372473419f, -0.570024669f, -0.381599814f},
                                            555.567075});
}

TEST(PushPullPowerStageTest, RecordedOutputOfALoudBurstAndTheBiasShiftAfterIt)
{
    auto in = sine(2400, 200.0, 8.0);
    const auto probe = sine(2400, 1000.0, 0.1);
    in.insert(in.end(), probe.begin(), probe.end());
    expectRecorded(in, {{36.6185074f, -35.9289055f, 36.0055466f, -35.7310486f, 0.0625392795f, 0.447515994f,
                         0.140825167f, 0.882145882f},
                        1863633.73});
}

TEST(PushPullPowerStageTest, RecordedOutputOfNoise)
{
    expectRecorded(noise(4800, 4.0f), {{3.97535729f, -3.64438987f, 15.7795591f, 4.84310007f, -6.68061543f, 8.24607563f,
                                        17.4422512f, -0.790764689f},
                                       839781.702});
}

TEST(PushPullPowerStageTest, RecordedOutputOfNoiseWithoutAntialiasing)
{
    expectRecorded(
        noise(4800, 4.0f),
        {{11.1880932f, -25.5635185f, 18.8133316f, -8.64660168f, -13.8207121f, -4.59680319f, 15.560874f, -25.5357704f},
         1576955.17},
        false);
}

TEST(PushPullPowerStageTest, RecordedOutputBeyondTheTables)
{
    // +-60 V on the inverter grid: past the inverter tables, so the bracket and its bisection are used.
    std::vector<float> in(2400);
    for (size_t n = 0; n < in.size(); ++n)
    {
        in[n] = (n % 48) < 24 ? 60.f : -60.f;
    }
    expectRecorded(in, {{-37.6347466f, 36.1753311f, 35.9698448f, -36.0089607f, -35.9339561f, 36.020771f, 35.9514084f,
                         -36.0061836f},
                        2991734.01});
}

TEST(PushPullPowerStageTest, RecordedOutputWithAntialiasingSwitchedOnMidSignal)
{
    const auto in = noise(4800, 4.0f);
    PushPullPowerStage sut{twin(), c_sampleRate};
    sut.setAntialiasing(false);
    std::vector<float> out(in.size());
    sut.processBlock(in.data(), out.data(), 2400);
    sut.setAntialiasing(true);
    sut.processBlock(in.data() + 2400, out.data() + 2400, 2400);
    const std::array<float, 8> expected{11.1880932f, -25.5635185f, 18.8133316f, -8.64660168f,
                                        -8.38132f,   8.50523472f,  17.8620968f, -0.790875196f};
    for (size_t k = 0; k < expected.size(); ++k)
    {
        EXPECT_NEAR(out[k * 600 + 37], expected[k], 2e-5f) << "sample " << k * 600 + 37;
    }
    double sum{0.0};
    for (const float y : out)
    {
        sum += static_cast<double>(y) * static_cast<double>(y);
    }
    EXPECT_NEAR(sum, 1216004.36, 1.3);
}

TEST(PushPullPowerStageTest, StaticGainsOpenAndClosedLoop)
{
    const PushPullPowerStage sut{twin(), c_sampleRate};
    EXPECT_NEAR(sut.feedbackFraction(), 47.0 / 867.0, 1e-12);
    const double open = (sut.staticOutput(0.01, false) - sut.staticOutput(-0.01, false)) / 0.02;
    const double closed = (sut.staticOutput(0.01) - sut.staticOutput(-0.01)) / 0.02;
    EXPECT_NEAR(open, 10.8, 0.1);
    EXPECT_NEAR(closed, 6.82, 0.05);
    EXPECT_NEAR(closed, open / (1.0 + sut.feedbackFraction() * open), 0.01);
}

TEST(PushPullPowerStageTest, StaticDistortionMatchesTheReferenceSolve)
{
    // Step 1 reached 1 % THD at 0.811 V and 10 % at 5.83 V on the inverter grid (its own 0.1 V interpolation table
    // accounts for the few percent between the two).
    const PushPullPowerStage sut{twin(), c_sampleRate};
    const auto staticThd = [&sut](const double amplitude)
    {
        constexpr size_t n{1024};
        std::vector<float> y(n);
        for (size_t i = 0; i < n; ++i)
        {
            y[i] = static_cast<float>(sut.staticOutput(amplitude * std::sin(2.0 * c_pi * i / n)));
        }
        double sum{0.0};
        for (size_t h = 2; h <= 20; ++h)
        {
            sum += std::pow(amplitudeAt(y, 0, n, static_cast<double>(h) * c_sampleRate / n), 2.0);
        }
        return std::sqrt(sum) / amplitudeAt(y, 0, n, c_sampleRate / n);
    };
    EXPECT_NEAR(staticThd(0.811), 0.01, 0.001);
    EXPECT_NEAR(staticThd(5.83), 0.10, 0.01);
}

TEST(PushPullPowerStageTest, OutputSaturatesAtTheStaticMaximum)
{
    const PushPullPowerStage sut{twin(), c_sampleRate};
    EXPECT_NEAR(sut.staticOutput(20.0), 36.9, 0.5);
    EXPECT_NEAR(sut.staticOutput(-20.0), -36.9, 1.5);
    EXPECT_LT(std::abs(sut.staticOutput(40.0) - sut.staticOutput(20.0)), 1.0);
}

TEST(PushPullPowerStageTest, FeedbackWithoutLoopDelayKeepsTheTopOctaveFlat)
{
    PushPullPowerStage sut{twin(), c_sampleRate};
    sut.setAntialiasing(false);
    const double low = sineGain(sut, 500.0, 0.1);
    const double high = sineGain(sut, 12000.0, 0.1);
    EXPECT_NEAR(low, 6.82, 0.05);
    EXPECT_NEAR(20.0 * std::log10(high / low), 0.0, 0.05);
}

TEST(PushPullPowerStageTest, AntialiasingDroopIsReducedByTheFeedback)
{
    // Open loop the two-tap average costs cos(pi f / fs) (-3 dB at 12 kHz); inside the loop much less.
    PushPullPowerStage sut{twin(), c_sampleRate};
    const double low = sineGain(sut, 500.0, 0.1);
    const double high = sineGain(sut, 12000.0, 0.1);
    EXPECT_GT(20.0 * std::log10(high / low), -1.5);
}

TEST(PushPullPowerStageTest, LoudPeaksBiasThePowerGridsColderForTheGridLeakTime)
{
    PushPullPowerStage sut{twin(), c_sampleRate};
    for (const float x : sine(9600, 200.0, 8.0))
    {
        static_cast<void>(sut.process(x));
    }
    const double charged = std::max(sut.capacitorVoltageA(), sut.capacitorVoltageB());
    EXPECT_GT(charged, 10.0);
    // After the burst the small-signal gain is lower (crossover gap) until the capacitors discharged.
    const auto probe = sine(480, 1000.0, 0.1);
    std::vector<float> out(probe.size());
    sut.processBlock(probe.data(), out.data(), probe.size());
    const double gainAfterBurst = amplitudeAt(out, 0, 480, 1000.0) / 0.1;
    EXPECT_LT(gainAfterBurst, 0.8 * 6.82);
    // Discharge through 220k + source: tau ~22 ms; after 200 ms the charge is gone.
    for (size_t n = 0; n < 9600; ++n)
    {
        static_cast<void>(sut.process(0.f));
    }
    EXPECT_LT(std::max(std::abs(sut.capacitorVoltageA()), std::abs(sut.capacitorVoltageB())), 0.01 * charged);
}

TEST(PushPullPowerStageTest, ResetRestoresTheRestState)
{
    PushPullPowerStage sut{twin(), c_sampleRate};
    for (const float x : sine(4800, 200.0, 8.0))
    {
        static_cast<void>(sut.process(x));
    }
    sut.reset();
    EXPECT_EQ(sut.capacitorVoltageA(), 0.0);
    EXPECT_EQ(sut.capacitorVoltageB(), 0.0);
    // the rest values of the tables are subtracted, so silence stays exactly silent (no drift of the states)
    float largest{0.f};
    for (size_t n = 0; n < 48000; ++n)
    {
        largest = std::max(largest, std::abs(sut.process(0.f)));
    }
    EXPECT_EQ(largest, 0.f);
}

}
