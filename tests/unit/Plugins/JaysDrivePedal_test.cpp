#include <gtest/gtest.h>

#include <algorithm>
#include <array>
#include <cmath>
#include <complex>
#include <memory>
#include <vector>

#include "plugins/jaysdrive/JaysDrivePedal.h"

namespace jp::test
{

namespace
{
constexpr float c_fs{48000.0f};
constexpr double c_pi{3.14159265358979323846};

struct Pots
{
    float gain{5.0f};
    float treble{5.0f};
    float output{5.0f};
};

std::unique_ptr<JaysDrivePedal> pedalAt(const Pots& pots)
{
    auto pedal = std::make_unique<JaysDrivePedal>();
    pedal->setSampleRate(c_fs);
    pedal->setGain(pots.gain);
    pedal->setTreble(pots.treble);
    pedal->setOutput(pots.output);
    pedal->reset();
    return pedal;
}

std::vector<float> sine(const double hz, const double amplitude, const size_t length)
{
    std::vector<float> x(length);
    for (size_t n = 0; n < length; ++n)
    {
        x[n] = static_cast<float>(amplitude * std::sin(2.0 * c_pi * hz * static_cast<double>(n) / c_fs));
    }
    return x;
}

std::vector<float> render(const Pots& pots, std::vector<float> x)
{
    pedalAt(pots)->process(x.data(), x.data(), x.size());
    return x;
}

/// Volts of the circuit at hz over the input's sine, from the last 0.1 s of 1.5 s.
std::complex<double> volts(const std::vector<float>& y, const double hz)
{
    const auto length = static_cast<size_t>(c_fs / 10.0f);
    std::complex<double> sum{};
    for (size_t n = y.size() - length; n < y.size(); ++n)
    {
        const double angle = 2.0 * c_pi * hz * static_cast<double>(n) / c_fs;
        sum += static_cast<double>(y[n]) * std::complex<double>{std::sin(angle), std::cos(angle)};
    }
    return sum * (2.0 * JaysDrivePedal::c_outputVolts / static_cast<double>(length));
}

double db(const double x)
{
    return 20.0 * std::log10(x);
}

// documentation/JaysDrive/reference.py, "Test values" in generated/summary.txt: the whole schematic solved at
// 768 kHz. Pot positions here are the port values.
struct SmallSignal
{
    Pots pots;
    std::array<double, 5> gainDb; ///< at 100, 400, 1000, 3000 and 8000 Hz
    double phaseAt1k;             ///< degrees
};

struct Driven
{
    double hz;
    float gain;
    std::array<double, 4> harmonicDbv; ///< harmonics 1, 3, 5, 7 of a 0.2 V sine
};
}

TEST(JaysDrivePedalTest, SmallSignalsFollowTheReference)
{
    const std::array<SmallSignal, 6> expected{{
        {{0, 5, 5}, {7.377, 7.150, 7.479, 7.624, 3.707}, 0.0},
        {{5, 5, 5}, {11.624, 18.072, 19.607, 11.863, 0.117}, 0.0},
        {{10, 5, 5}, {22.244, 36.305, 41.624, 32.565, 16.978}, 0.0},
        {{5, 0, 5}, {11.465, 16.001, 13.482, 2.292, -10.258}, 0.0},
        {{5, 10, 5}, {11.772, 19.905, 25.147, 23.108, 13.905}, 0.0},
        {{5, 5, 10}, {18.011, 24.491, 26.033, 18.310, 6.620}, 0.0},
    }};
    constexpr std::array<double, 5> hz{100.0, 400.0, 1000.0, 3000.0, 8000.0};
    // the trapezoidal rule reads filters at a warped frequency: the tone stage at 48 kHz (+0.05 dB at 3 kHz with
    // full Treble) and, above that, the lowpasses before it at 192 kHz
    constexpr std::array<double, 5> tolerance{0.02, 0.02, 0.02, 0.06, 0.12};
    constexpr double amplitude{1e-5};
    for (const auto& e : expected)
    {
        for (size_t i = 0; i < hz.size(); ++i)
        {
            const auto y = render(e.pots, sine(hz[i], amplitude, static_cast<size_t>(1.5f * c_fs)));
            EXPECT_NEAR(db(std::abs(volts(y, hz[i])) / amplitude), e.gainDb[i], tolerance[i])
                << e.pots.gain << " " << e.pots.treble << " " << e.pots.output << " at " << hz[i] << " Hz";
        }
    }
}

TEST(JaysDrivePedalTest, ThePhaseIsTheCircuitsAfterAWholeNumberOfSamples)
{
    // the reference's phases; a filter delay off by half a sample would turn 1 kHz by 3.75 degrees
    const std::array<SmallSignal, 6> expected{{
        {{0, 5, 5}, {}, -2.558},
        {{5, 5, 5}, {}, -26.421},
        {{10, 5, 5}, {}, -14.877},
        {{5, 0, 5}, {}, -58.635},
        {{5, 10, 5}, {}, 13.137},
        {{5, 5, 10}, {}, -26.475},
    }};
    constexpr double hz{1000.0};
    constexpr double amplitude{1e-5};
    const double delayDegrees = 360.0 * hz * static_cast<double>(JaysDrivePedal::c_latencySamples) / c_fs;
    for (const auto& e : expected)
    {
        const auto y = render(e.pots, sine(hz, amplitude, static_cast<size_t>(1.5f * c_fs)));
        const double phase = std::arg(volts(y, hz)) * 180.0 / c_pi + delayDegrees;
        EXPECT_NEAR(std::remainder(phase - e.phaseAt1k, 360.0), 0.0, 1.0)
            << e.pots.gain << " " << e.pots.treble << " " << e.pots.output;
    }
}

TEST(JaysDrivePedalTest, HarmonicsOfADrivenSineFollowTheReference)
{
    const std::array<Driven, 6> expected{{
        {200.0, 2.5f, {-3.14, -35.27, -67.44, -77.76}},
        {200.0, 7.5f, {-0.60, -19.52, -32.63, -45.25}},
        {200.0, 10.0f, {0.79, -13.33, -22.47, -29.67}},
        {1000.0, 2.5f, {-2.03, -23.76, -37.34, -49.61}},
        {1000.0, 7.5f, {-0.95, -18.65, -28.52, -36.09}},
        {1000.0, 10.0f, {-1.34, -19.36, -28.67, -35.27}},
    }};
    constexpr std::array<double, 4> tolerance{0.05, 0.1, 0.2, 0.3};
    for (const auto& e : expected)
    {
        const auto y = render({e.gain, 5.0f, 5.0f}, sine(e.hz, 0.2, static_cast<size_t>(c_fs)));
        for (size_t i = 0; i < tolerance.size(); ++i)
        {
            const double harmonic = static_cast<double>(2 * i + 1) * e.hz;
            EXPECT_NEAR(db(std::abs(volts(y, harmonic))), e.harmonicDbv[i], tolerance[i])
                << e.hz << " Hz, gain " << e.gain << ", harmonic " << 2 * i + 1;
        }
    }
}

TEST(JaysDrivePedalTest, AHighNoteAtFullGainAliasesLittle)
{
    // 1310 Hz fits 0.1 s a whole number of times and its aliases fall between its harmonics: what is left of the
    // power without them is aliasing
    constexpr double hz{1310.0};
    constexpr size_t length{4800};
    const auto y = render({10.0f, 5.0f, 5.0f}, sine(hz, 0.2, static_cast<size_t>(1.5f * c_fs)));
    const std::vector<float> tail(y.end() - static_cast<std::ptrdiff_t>(length), y.end());
    double mean = 0.0;
    double power = 0.0;
    for (const float v : tail)
    {
        mean += static_cast<double>(v) / static_cast<double>(length);
        power += static_cast<double>(v) * static_cast<double>(v) / static_cast<double>(length);
    }
    double alias = power - mean * mean;
    double fundamental = 0.0;
    for (int harmonic = 1; harmonic * hz < 0.5 * c_fs; ++harmonic)
    {
        const double own =
            std::norm(volts(y, harmonic * hz) / static_cast<double>(JaysDrivePedal::c_outputVolts)) / 2.0;
        alias -= own;
        fundamental = harmonic == 1 ? own : fundamental;
    }
    EXPECT_LT(10.0 * std::log10(alias / fundamental), -60.0);
}

TEST(JaysDrivePedalTest, AtTheDefaultKnobsAFullScaleSineStaysWithinFullScale)
{
    for (const double hz : {30.0, 100.0, 200.0, 400.0, 1000.0, 3000.0, 8000.0})
    {
        for (const float v : render({}, sine(hz, 1.0, 14400)))
        {
            ASSERT_LE(std::abs(v), 1.0f) << hz << " Hz";
        }
    }
}

TEST(JaysDrivePedalTest, AtOutputTenTheOutputPeaksAboveTheInput)
{
    for (const float gain : {0.0f, 5.0f, 10.0f})
    {
        for (const float inputPeak : {0.1f, 0.5f, 1.0f})
        {
            float peak = 0.0f;
            for (const float v : render({gain, 5.0f, 10.0f}, sine(220.0, inputPeak, 14400)))
            {
                peak = std::max(peak, std::abs(v));
            }
            EXPECT_GT(peak, 1.2f * inputPeak) << "gain " << gain;
        }
    }
}

TEST(JaysDrivePedalTest, TheLoudestSettingIsTheCircuitsVoltage)
{
    // reference.py: Gain 0 with full Treble and Output, 1.5 kHz of 1 V, the tone stage at its limit
    float loudest = 0.0f;
    for (const float v : render({0.0f, 10.0f, 10.0f}, sine(1500.0, 1.0, 14400)))
    {
        loudest = std::max(loudest, std::abs(v));
    }
    EXPECT_NEAR(loudest * JaysDrivePedal::c_outputVolts, 10.87f, 0.1f);
}

TEST(JaysDrivePedalTest, OutputAtZeroIsSilent)
{
    for (const float v : render({10.0f, 10.0f, 0.0f}, sine(1000.0, 0.5, 9600)))
    {
        ASSERT_LT(std::abs(v), 1e-3f);
    }
}

TEST(JaysDrivePedalTest, ValuesOutsideTheRangeAreClamped)
{
    const auto input = sine(440.0, 0.3, 4800);
    EXPECT_EQ(render({20.0f, -3.0f, 11.0f}, input), render({10.0f, 0.0f, 10.0f}, input));
}

TEST(JaysDrivePedalTest, BlocksDoNotChangeTheOutputWhileAKnobMoves)
{
    const auto input = sine(237.0, 0.4, 9600);
    const auto run = [&input](const size_t block)
    {
        auto pedal = pedalAt({});
        std::vector<float> out(input.size());
        for (size_t at = 0; at < input.size(); at += block)
        {
            if (at == 2048)
            {
                pedal->setGain(9.0f);
                pedal->setTreble(1.0f);
                pedal->setOutput(8.0f);
            }
            pedal->process(input.data() + at, out.data() + at, std::min(block, input.size() - at));
        }
        return out;
    };
    const auto reference = run(64);
    EXPECT_EQ(run(1), reference);
    EXPECT_EQ(run(512), reference);
}

TEST(JaysDrivePedalTest, ResetGivesTheSameOutputAgain)
{
    const auto input = sine(196.0, 0.5, 4800);
    auto pedal = pedalAt({8, 3, 6});
    std::vector<float> first(input.size());
    std::vector<float> second(input.size());
    pedal->process(input.data(), first.data(), input.size());
    pedal->reset();
    pedal->process(input.data(), second.data(), input.size());
    EXPECT_EQ(first, second);
}

}
