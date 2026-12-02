#include <cmath>
#include <gtest/gtest.h>
#include <iostream>
#include <vector>

#include "plugins/jaysbman/JaysBmanPedal.h"
#include "tests/unit/TestHelpers.h"

namespace jp::test
{

namespace
{
constexpr double c_fs{48000.0};

struct Knobs
{
    float bass{JaysBmanPedal::c_defaultBass};
    float mid{JaysBmanPedal::c_defaultMid};
    float treble{JaysBmanPedal::c_defaultTreble};
    float gain{JaysBmanPedal::c_defaultGain};
    float level{JaysBmanPedal::c_defaultLevel};
};

void apply(JaysBmanPedal& pedal, const Knobs& k)
{
    pedal.setBass(k.bass);
    pedal.setMid(k.mid);
    pedal.setTreble(k.treble);
    pedal.setGain(k.gain);
    pedal.setLevel(k.level);
}

/// The designed linear chain of a pedal: makeup x tone stack x small-signal drive gain x cabinet
/// x level x output trim.
double designedDb(const JaysBmanPedal& pedal, const double f, const float levelDb)
{
    const double chain = std::abs(pedal.getToneStack().response(f) * pedal.getCabinet().response(f, c_fs));
    return toDb(chain) + static_cast<double>(JaysBmanPedal::c_toneStackMakeupDb) +
           toDb(static_cast<double>(pedal.getDrive().getSmallSignalGain())) +
           static_cast<double>(levelDb + JaysBmanPedal::c_outputDb);
}
}

TEST(JaysBmanPedal, SmallSignalsFollowTheDesignedChain)
{
    // at an amplitude of 1e-4 the atan is linear within 0.01 dB even at gain 10 (d x < 0.07)
    for (const Knobs k : {Knobs{}, Knobs{2.0f, 8.0f, 7.0f, 0.0f, 3.0f}, Knobs{10.0f, 0.0f, 0.0f, 10.0f, -6.0f}})
    {
        JaysBmanPedal pedal;
        apply(pedal, k);
        pedal.reset();
        for (const double f : {41.0, 82.0, 250.0, 1000.0, 2700.0, 5000.0})
        {
            pedal.reset();
            const double measured = toDb(measureSineGain(
                [&pedal](const float x)
                {
                    float y = 0.0f;
                    pedal.process(&x, &y, 1);
                    return y;
                },
                f, c_fs, 1e-4, 0.5, 0.5));
            EXPECT_NEAR(measured, designedDb(pedal, f, k.level), 0.02)
                << "bass " << k.bass << " gain " << k.gain << " at " << f << " Hz";
        }
    }
}

TEST(JaysBmanPedal, MakeupPutsTheToneStackMaximumAtZeroDecibels)
{
    JaysBmanPedal pedal;
    double peak = -1e9;
    for (double f = 20.0; f < 20000.0; f *= 1.01)
    {
        peak = std::max(peak, toDb(std::abs(pedal.getToneStack().response(f))));
    }
    std::cout << "[ bman     ] tone stack maximum at 5/5/5 with makeup: "
              << peak + static_cast<double>(JaysBmanPedal::c_toneStackMakeupDb) << " dB\n";
    EXPECT_NEAR(peak + static_cast<double>(JaysBmanPedal::c_toneStackMakeupDb), 0.0, 0.1);
}

TEST(JaysBmanPedal, PotsFollowTheAmp)
{
    // knobs at 5: the bass pot at its audio taper (10 % at mid travel), mid and treble at half the
    // pot (linear), with the amp's source and load
    JaysBmanPedal pedal;
    const ToneStackAnalog expected = toneStackAnalog(c_toneStackBassman5F6A, 0.5, 0.5, 0.1);
    const ToneStackAnalog& actual = pedal.getToneStack().getAnalog();
    for (const double f : {40.0, 400.0, 4000.0})
    {
        EXPECT_NEAR(toDb(std::abs(toneStackAnalogResponse(actual, f))),
                    toDb(std::abs(toneStackAnalogResponse(expected, f))), 1e-9)
            << f;
    }
    EXPECT_DOUBLE_EQ(JaysBmanPedal::bassFraction(0.0), 0.0);
    EXPECT_DOUBLE_EQ(JaysBmanPedal::bassFraction(1.0), 1.0);
    EXPECT_NEAR(JaysBmanPedal::bassFraction(0.5), 0.1, 1e-12);
    // mid and treble: a knob at 2.5 is a quarter of the pot, not 5 % of it
    JaysBmanPedal quarter;
    quarter.setMid(2.5f);
    quarter.setTreble(2.5f);
    quarter.reset();
    const ToneStackAnalog linear = toneStackAnalog(c_toneStackBassman5F6A, 0.25, 0.25, 0.1);
    EXPECT_NEAR(toDb(std::abs(toneStackAnalogResponse(quarter.getToneStack().getAnalog(), 700.0))),
                toDb(std::abs(toneStackAnalogResponse(linear, 700.0))), 1e-9);
}

TEST(JaysBmanPedal, LevelIsExactInDecibels)
{
    std::vector<float> input(4800);
    for (size_t i = 0; i < input.size(); ++i)
    {
        input[i] = 0.3f * std::sin(0.03f * static_cast<float>(i));
    }
    std::vector<float> reference(input.size());
    std::vector<float> louder(input.size());
    JaysBmanPedal a;
    JaysBmanPedal b;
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

TEST(JaysBmanPedal, DriveRangeAndMapping)
{
    EXPECT_FLOAT_EQ(JaysBmanPedal::driveForGain(0.0f), 1.0f);
    EXPECT_NEAR(JaysBmanPedal::driveForGain(10.0f), std::pow(10.0f, 36.0f / 20.0f), 1e-3f);
    EXPECT_NEAR(JaysBmanPedal::driveForGain(5.0f), std::pow(10.0f, 18.0f / 20.0f), 1e-4f);
    EXPECT_FLOAT_EQ(JaysBmanPedal::driveForGain(-3.0f), 1.0f);
    // the knob ends at 10
    EXPECT_FLOAT_EQ(JaysBmanPedal::driveForGain(11.0f), JaysBmanPedal::driveForGain(10.0f));
    JaysBmanPedal pedal;
    EXPECT_NEAR(pedal.getDrive().getDrive(), JaysBmanPedal::driveForGain(JaysBmanPedal::c_defaultGain), 1e-5f);
}

TEST(JaysBmanPedal, BlockSplitDoesNotChangeTheOutputWhileKnobsMove)
{
    std::vector<float> input(24000);
    for (size_t i = 0; i < input.size(); ++i)
    {
        input[i] = 0.4f * std::sin(0.0054f * static_cast<float>(i)) + 0.1f * std::sin(0.31f * static_cast<float>(i));
    }
    const auto run = [&input](const size_t block)
    {
        JaysBmanPedal pedal;
        std::vector<float> out(input.size());
        for (size_t start = 0; start < input.size(); start += block)
        {
            if (start >= 4000 && start < 4000 + block)
            {
                pedal.setTreble(10.0f);
                pedal.setGain(8.0f);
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

TEST(JaysBmanPedal, ResetClearsTheFilters)
{
    JaysBmanPedal pedal;
    std::vector<float> noise(4800);
    for (size_t i = 0; i < noise.size(); ++i)
    {
        noise[i] = (i % 3 == 0) ? 0.9f : -0.4f;
    }
    pedal.process(noise.data(), noise.data(), noise.size());
    pedal.reset();
    std::vector<float> silence(256, 0.0f);
    pedal.process(silence.data(), silence.data(), silence.size());
    for (const float y : silence)
    {
        EXPECT_EQ(y, 0.0f);
    }
}

}
