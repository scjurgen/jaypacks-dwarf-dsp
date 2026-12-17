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
                pedal.setThreshold(-30.0f);
                pedal.setRatio(4.0f);
                pedal.setMakeup(6.0f);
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

namespace
{
/// Output of a pedal for a sine of amplitude 1e-3 at 1 kHz (linear in the atan), settled for one
/// second, as the RMS of the next 0.5 s in dB.
double smallSineDb(JaysBmanPedal& pedal)
{
    pedal.reset();
    double sum = 0.0;
    const size_t settle = 48000;
    const size_t measure = 24000;
    for (size_t i = 0; i < settle + measure; ++i)
    {
        const auto x = static_cast<float>(1e-3 * std::sin(2.0 * c_pi * 1000.0 * static_cast<double>(i) / c_fs));
        float y = 0.0f;
        pedal.process(&x, &y, 1);
        if (i >= settle)
        {
            sum += static_cast<double>(y) * static_cast<double>(y);
        }
    }
    return 10.0 * std::log10(sum / static_cast<double>(measure));
}
}

TEST(JaysBmanPedal, CompressorDefaultsAreTransparentBitForBit)
{
    std::vector<float> input(24000);
    for (size_t i = 0; i < input.size(); ++i)
    {
        input[i] = 0.7f * std::sin(0.013f * static_cast<float>(i)) + 0.2f * std::sin(0.77f * static_cast<float>(i));
    }
    const auto run = [&input](const float threshold)
    {
        JaysBmanPedal pedal;
        pedal.setThreshold(threshold);
        pedal.reset();
        std::vector<float> out(input.size());
        pedal.process(input.data(), out.data(), input.size());
        return out;
    };
    // ratio 1 (the default): the threshold does nothing
    EXPECT_EQ(run(0.0f), run(-60.0f));
    EXPECT_EQ(run(0.0f), run(-12.0f));
}

TEST(JaysBmanPedal, CompressorLowersTheLevelAndMakeupGivesItBack)
{
    JaysBmanPedal pedal;
    const double plain = smallSineDb(pedal);
    // -63 dBFS rms against threshold -75 dB, ratio 4, knee 6 dB: 12 dB over, 9 dB of gain reduction
    pedal.setThreshold(-75.0f);
    pedal.setRatio(4.0f);
    const double compressed = smallSineDb(pedal);
    std::cout << "[ bman     ] small sine: " << plain << " dB plain, " << compressed - plain
              << " dB compressed (threshold -75, ratio 4), gain change of the compressor "
              << pedal.getCompressor().getGainDb() << " dB\n";
    EXPECT_NEAR(compressed - plain, -9.0, 0.1);
    pedal.setMakeup(9.0f);
    EXPECT_NEAR(smallSineDb(pedal) - plain, 0.0, 0.1);
}

TEST(JaysBmanPedal, MakeupAddsItsDecibelsInFrontOfTheToneStack)
{
    JaysBmanPedal pedal;
    const double plain = smallSineDb(pedal);
    for (const float makeup : {3.0f, 12.0f, 24.0f})
    {
        pedal.setMakeup(makeup);
        // 1e-3 times 16 (24 dB) is 0.016: still linear in the atan within 0.01 dB at gain 3
        EXPECT_NEAR(smallSineDb(pedal) - plain, static_cast<double>(makeup), 0.05) << makeup;
    }
}

TEST(JaysBmanPedal, AttackAndReleaseReachTheDetector)
{
    JaysBmanPedal pedal;
    pedal.setThreshold(-30.0f);
    pedal.setRatio(4.0f);
    const auto reduction = [&pedal](const float attackMs)
    {
        pedal.setAttack(attackMs);
        pedal.reset();
        for (size_t i = 0; i < 2400; ++i)
        {
            const float x = 0.25f * std::sin(0.3f * static_cast<float>(i));
            float y = 0.0f;
            pedal.process(&x, &y, 1);
        }
        return pedal.getCompressor().getGainDb();
    };
    // 50 ms after the start a fast attack has gone further than a slow one
    EXPECT_LT(reduction(5.0f), reduction(100.0f) - 1.0f);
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


TEST(JaysBmanPedal, SilenceTailFollowsTheCompressorRelease)
{
    // the gain error of a compressor that stops falls by 12 dB per release time (documentation/SilenceGate), so the
    // time before processing may stop is a floor of 100 ms plus nine release times
    JaysBmanPedal pedal;
    pedal.setSampleRate(48000.0f);
    pedal.setRelease(1000.0f);
    EXPECT_NEAR(pedal.silenceTail(), 9.1f, 1.0e-4f);
    pedal.setRelease(50.0f);
    EXPECT_NEAR(pedal.silenceTail(), 0.55f, 1.0e-4f);
    pedal.setRelease(JaysBmanPedal::c_defaultRelease);
    EXPECT_NEAR(pedal.silenceTail(), 1.0f, 1.0e-4f);
}

}
