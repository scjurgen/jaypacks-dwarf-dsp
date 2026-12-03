#include <gtest/gtest.h>

#include <algorithm>
#include <array>
#include <cmath>
#include <complex>
#include <iostream>
#include <vector>

#include "plugins/jaystwin/JaysTwinPedal.h"
#include "tests/unit/TestHelpers.h"

namespace jp::test
{

namespace
{
constexpr double c_fs{48000.0};

struct Knobs
{
    float bass{JaysTwinPedal::c_defaultBass};
    float mid{JaysTwinPedal::c_defaultMid};
    float treble{JaysTwinPedal::c_defaultTreble};
    float gain{JaysTwinPedal::c_defaultGain};
    float level{JaysTwinPedal::c_defaultLevel};
    float bright{JaysTwinPedal::c_defaultBright};
};

void apply(JaysTwinPedal& pedal, const Knobs& k)
{
    pedal.setBass(k.bass);
    pedal.setMid(k.mid);
    pedal.setTreble(k.treble);
    pedal.setGain(k.gain);
    pedal.setLevel(k.level);
    pedal.setBright(k.bright);
}

double highpassResponse(const OnePoleHighpass& filter, const double f)
{
    const std::complex<double> z = std::polar(1.0, -2.0 * c_pi * f / c_fs);
    const auto p = static_cast<double>(filter.getPole());
    return std::abs(0.5 * (1.0 + p) * (1.0 - z) / (1.0 - p * z));
}

/// The linear chain of a pedal at rest: stage gains x volume x tone stack x bright x inverter divider and highpass
/// x cabinet x level x output trim, plus the two-tap mean (cos(pi f / fs)) of the three triodes' ADAA.
double designedDb(const JaysTwinPedal& pedal, const double f, const Knobs& k)
{
    const JaysTwinPedal::Stages& s = pedal.getStages();
    const double power = (s.power.staticOutput(1e-3) - s.power.staticOutput(-1e-3)) / 2e-3;
    const double stages = s.v2a.smallSignalGain() * s.v2b.smallSignalGain() * s.v4b.smallSignalGain() * power *
                          static_cast<double>(pedal.getInverterDivider() * JaysTwinPedal::volumeForGain(k.gain));
    const double filters = std::abs(pedal.getToneStack().response(f) * pedal.getBright().response(f) *
                                    pedal.getCabinet().response(f, c_fs)) *
                           highpassResponse(pedal.getInverterHighpass(), f);
    const double adaa = std::pow(std::cos(c_pi * f / c_fs), 3.0);
    return toDb(std::abs(stages) * filters * adaa) + static_cast<double>(k.level + JaysTwinPedal::c_outputDb);
}

double measuredDb(JaysTwinPedal& pedal, const double f)
{
    pedal.reset();
    return toDb(measureSineGain(
        [&pedal](const float x)
        {
            float y = 0.0f;
            pedal.process(&x, &y, 1);
            return y;
        },
        f, c_fs, 1e-5, 0.5, 0.5));
}

/// THD of a 440 Hz tone (110 periods after 0.5 s), harmonics up to Nyquist.
double thd(const std::vector<float>& x)
{
    const std::vector<float> tail(x.begin() + 24000, x.begin() + 36000);
    const double fundamental = std::abs(toneAmplitude(tail, 440.0, c_fs));
    double sum = 0.0;
    for (int h = 2; h * 440 < 24000; ++h)
    {
        sum += std::pow(std::abs(toneAmplitude(tail, 440.0 * h, c_fs)), 2.0);
    }
    return 100.0 * std::sqrt(sum) / fundamental;
}
}

TEST(JaysTwinPedalTest, SmallSignalsFollowTheLinearChain)
{
    // 10 uV at the jack keeps every stage on its rest slope; below 2 kHz the coupling and cathode capacitors
    // (corners below 10 Hz) and the ADAA of the power stage inside its feedback loop stay below 0.1 dB
    for (const Knobs k :
         {Knobs{}, Knobs{2.0f, 8.0f, 7.0f, 0.0f, 3.0f, 1.0f}, Knobs{10.0f, 0.0f, 0.0f, 11.0f, -6.0f, 1.0f}})
    {
        JaysTwinPedal pedal;
        apply(pedal, k);
        for (const double f : {250.0, 1000.0})
        {
            EXPECT_NEAR(measuredDb(pedal, f), designedDb(pedal, f, k), 0.1)
                << "bass " << k.bass << " gain " << k.gain << " bright " << k.bright << " at " << f << " Hz";
        }
    }
}

TEST(JaysTwinPedalTest, AntialiasingCostsTrebleLikeThreeToFourTwoTapMeans)
{
    // first-order ADAA averages the curve over a sample: for small signals the two-tap mean (1 + z^-1) / 2 per
    // stage, three triodes plus the power stage, the latter partly undone by its feedback
    JaysTwinPedal pedal;
    const Knobs k{};
    const double f = 5000.0;
    const double loss = measuredDb(pedal, f) - designedDb(pedal, f, k) + 3.0 * toDb(std::cos(c_pi * f / c_fs));
    const double perMean = toDb(std::cos(c_pi * f / c_fs));
    std::cout << "[ twin     ] treble loss of the ADAA at 5 kHz: " << loss << " dB (" << loss / perMean
              << " two-tap means)\n";
    EXPECT_LT(loss, 3.0 * perMean);
    EXPECT_GT(loss, 4.0 * perMean);
}

TEST(JaysTwinPedalTest, VolumeIsThePotFromOneAndAHalfToTenAndBeyond)
{
    EXPECT_NEAR(JaysTwinPedal::potForGain(0.0f), 0.5f / 9.0f, 1e-7f);
    EXPECT_FLOAT_EQ(JaysTwinPedal::potForGain(10.0f), 1.0f);
    EXPECT_FLOAT_EQ(JaysTwinPedal::potForGain(11.0f), 1.0f);
    EXPECT_FLOAT_EQ(JaysTwinPedal::potForGain(-2.0f), JaysTwinPedal::potForGain(0.0f));
    EXPECT_NEAR(JaysTwinPedal::volumeForGain(5.0f),
                static_cast<float>(audioTaper(static_cast<double>(JaysTwinPedal::potForGain(5.0f)))), 1e-7f);
    EXPECT_FLOAT_EQ(JaysTwinPedal::volumeForGain(10.0f), 1.0f);
    EXPECT_FLOAT_EQ(JaysTwinPedal::volumeForGain(11.0f), 1.5f);
    EXPECT_FLOAT_EQ(JaysTwinPedal::volumeForGain(12.0f), 1.5f);
    // the knob's 0 is the amp's 1.5: quiet but not silent
    std::cout << "[ twin     ] volume at gain 0: " << toDb(static_cast<double>(JaysTwinPedal::volumeForGain(0.0f)))
              << " dB\n";
    EXPECT_GT(JaysTwinPedal::volumeForGain(0.0f), 0.003f);
    for (float g = 0.0f; g < 11.0f; g += 0.5f)
    {
        EXPECT_LT(JaysTwinPedal::volumeForGain(g), JaysTwinPedal::volumeForGain(g + 0.5f)) << g;
    }
}

TEST(JaysTwinPedalTest, PowerTubesBreakUpFirst)
{
    // the order of step 1: for 250 mV at the jack the power section reaches 10 % THD between gain 5 and 6, while
    // V4B and V2B stay below 2 %. The stages are copies of the pedal's own, run in its order.
    const auto run = [](const float gain)
    {
        JaysTwinPedal pedal;
        pedal.setGain(gain);
        pedal.reset();
        JaysTwinPedal::Stages s = pedal.getStages();
        FenderToneStack stack = pedal.getToneStack();
        VolumeBright bright = pedal.getBright();
        OnePoleHighpass highpass = pedal.getInverterHighpass();
        std::vector<float> v2b(36000);
        std::vector<float> v4b(36000);
        std::vector<float> power(36000);
        const float volume = JaysTwinPedal::volumeForGain(gain);
        for (size_t i = 0; i < power.size(); ++i)
        {
            const auto x = static_cast<float>(0.25 * std::sin(2.0 * c_pi * 440.0 * static_cast<double>(i) / c_fs));
            v2b[i] = s.v2b.process(bright.process(stack.process(s.v2a.process(x))) * volume);
            v4b[i] = s.v4b.process(v2b[i]);
            power[i] = s.power.process(highpass.process(v4b[i] * pedal.getInverterDivider()));
        }
        std::cout << "[ twin     ] 250 mV, gain " << gain << ": THD V2B " << thd(v2b) << " %, V4B " << thd(v4b)
                  << " %, power " << thd(power) << " %\n";
        return std::array<double, 3>{thd(v2b), thd(v4b), thd(power)};
    };
    const auto five = run(5.0f);
    const auto six = run(6.0f);
    EXPECT_LT(five[2], 10.0);
    EXPECT_GT(six[2], 10.0);
    EXPECT_LT(six[0], 2.0);
    EXPECT_LT(six[1], 2.0);
}

TEST(JaysTwinPedalTest, ALoudBurstLeavesTheProbeQuieterForAWhile)
{
    // power-grid bias shift: grid current charges the 0.1 uF during the burst, 220k discharges it (22 ms)
    JaysTwinPedal pedal;
    pedal.setGain(5.0f);
    pedal.reset();
    const size_t start = 24000;
    const size_t end = start + 9600;
    std::vector<float> x(start + 48000);
    for (size_t i = 0; i < x.size(); ++i)
    {
        const auto t = static_cast<double>(i) / c_fs;
        x[i] = static_cast<float>(i >= start && i < end ? 0.8 * std::sin(2.0 * c_pi * 110.0 * t)
                                                        : 0.01 * std::sin(2.0 * c_pi * 1000.0 * t));
    }
    std::vector<float> y(x.size());
    pedal.process(x.data(), y.data(), x.size());
    const auto probe = [&y](const size_t from)
    {
        const std::vector<float> w(y.begin() + static_cast<long>(from), y.begin() + static_cast<long>(from + 480));
        return std::abs(toneAmplitude(w, 1000.0, c_fs));
    };
    const double before = probe(start - 960);
    const double after10 = toDb(probe(end + 480) / before);
    const double after200 = toDb(probe(end + 9600) / before);
    std::cout << "[ twin     ] probe after the burst: " << after10 << " dB after 10 ms, " << after200
              << " dB after 200 ms\n";
    EXPECT_LT(after10, -6.0);
    EXPECT_NEAR(after200, 0.0, 0.2);
}

TEST(JaysTwinPedalTest, ElevenIsLouderThanTen)
{
    const auto at = [](const float gain, const double amplitude)
    {
        JaysTwinPedal pedal;
        pedal.setGain(gain);
        pedal.reset();
        std::vector<float> x(24000);
        for (size_t i = 0; i < x.size(); ++i)
        {
            x[i] = static_cast<float>(amplitude * std::sin(2.0 * c_pi * 220.0 * static_cast<double>(i) / c_fs));
        }
        pedal.process(x.data(), x.data(), x.size());
        const std::vector<float> tail(x.begin() + 12000, x.end());
        return std::abs(toneAmplitude(tail, 220.0, c_fs));
    };
    // small signals: exactly the 1.5 of the volume; driven: still louder, much less
    EXPECT_NEAR(at(11.0f, 1e-5) / at(10.0f, 1e-5), 1.5, 0.003);
    EXPECT_GT(at(11.0f, 0.25), at(10.0f, 0.25));
}

TEST(JaysTwinPedalTest, LevelIsExactInDecibels)
{
    std::vector<float> input(4800);
    for (size_t i = 0; i < input.size(); ++i)
    {
        input[i] = 0.3f * std::sin(0.03f * static_cast<float>(i));
    }
    std::vector<float> reference(input.size());
    std::vector<float> louder(input.size());
    JaysTwinPedal a;
    JaysTwinPedal b;
    b.setLevel(6.0f);
    b.reset();
    a.process(input.data(), reference.data(), input.size());
    b.process(input.data(), louder.data(), input.size());
    const float ratio = std::pow(10.0f, 6.0f / 20.0f);
    for (size_t i = 100; i < input.size(); ++i)
    {
        EXPECT_NEAR(louder[i], reference[i] * ratio, 1e-6f + 1e-5f * std::abs(louder[i])) << i;
    }
}

TEST(JaysTwinPedalTest, BrightLiftsTheTrebleAtLowGainOnly)
{
    const auto at = [](const float gain, const float bright, const double f)
    {
        JaysTwinPedal pedal;
        pedal.setGain(gain);
        pedal.setBright(bright);
        pedal.reset();
        return toDb(std::abs(pedal.getBright().response(f)));
    };
    std::cout << "[ twin     ] bright lift at 3 kHz: gain 2 " << at(2.0f, 1.0f, 3000.0) << " dB, gain 10 "
              << at(10.0f, 1.0f, 3000.0) << " dB\n";
    EXPECT_GT(at(2.0f, 1.0f, 3000.0), 6.0);
    EXPECT_LT(at(10.0f, 1.0f, 3000.0), 0.01);
    EXPECT_EQ(at(11.0f, 1.0f, 3000.0), at(10.0f, 1.0f, 3000.0));
    EXPECT_NEAR(at(2.0f, 0.0f, 3000.0), 0.0, 1e-12);
}

TEST(JaysTwinPedalTest, BlockSplitDoesNotChangeTheOutputWhileKnobsMove)
{
    std::vector<float> input(24000);
    for (size_t i = 0; i < input.size(); ++i)
    {
        input[i] = 0.4f * std::sin(0.021f * static_cast<float>(i)) + 0.1f * std::sin(0.31f * static_cast<float>(i));
    }
    const auto run = [&input](const size_t block)
    {
        JaysTwinPedal pedal;
        std::vector<float> out(input.size());
        for (size_t start = 0; start < input.size(); start += block)
        {
            if (start >= 4000 && start < 4000 + block)
            {
                pedal.setTreble(10.0f);
                pedal.setGain(8.0f);
                pedal.setBright(1.0f);
            }
            if (start >= 9000 && start < 9000 + block)
            {
                pedal.setBass(0.0f);
                pedal.setMid(10.0f);
            }
            const size_t n = std::min(block, input.size() - start);
            pedal.process(input.data() + start, out.data() + start, n);
        }
        return out;
    };
    // the knobs change at the first block boundary at or after the sample, so compare blocks
    // that divide 4000 and 9000 alike
    const auto reference = run(1);
    EXPECT_EQ(run(1000), reference);
    EXPECT_EQ(run(40), reference);
}

TEST(JaysTwinPedalTest, ResetGivesTheRestState)
{
    JaysTwinPedal pedal;
    pedal.setGain(11.0f);
    std::vector<float> noise(4800);
    for (size_t i = 0; i < noise.size(); ++i)
    {
        noise[i] = (i % 3 == 0) ? 0.9f : -0.4f;
    }
    pedal.process(noise.data(), noise.data(), noise.size());
    pedal.reset();
    EXPECT_EQ(pedal.getStages().power.capacitorVoltageA(), 0.0);
    EXPECT_EQ(pedal.getStages().v4b.capacitorVoltage(), 0.0);
    std::vector<float> silence(4800, 0.0f);
    pedal.process(silence.data(), silence.data(), silence.size());
    for (const float y : silence)
    {
        EXPECT_EQ(y, 0.0f);
    }
}

}
