#include <algorithm>
#include <cmath>
#include <gtest/gtest.h>
#include <iostream>
#include <memory>
#include <vector>

#include "dsp/Numbers/Random.h"
#include "plugins/jayscomp/JaysCompPedal.h"
#include "tests/unit/TestHelpers.h"

namespace jp::test
{

namespace
{
constexpr double c_fs{48000.0};

struct Signals
{
    std::vector<float> audio;
    std::vector<float> envelope;
    std::vector<float> reduction;
};

Signals run(JaysCompPedal& pedal, const std::vector<float>& input, const std::vector<float>& side,
            const size_t blockSize = 128)
{
    Signals out;
    out.audio.resize(input.size());
    out.envelope.resize(input.size());
    out.reduction.resize(input.size());
    for (size_t start = 0; start < input.size(); start += blockSize)
    {
        const size_t n = std::min(blockSize, input.size() - start);
        const float* const in[2]{input.data() + start, side.data() + start};
        float* const outs[3]{out.audio.data() + start, out.envelope.data() + start, out.reduction.data() + start};
        pedal.process(in, outs, n);
    }
    return out;
}

std::vector<float> sine(const double frequency, const double peakDb, const double seconds)
{
    std::vector<float> out(static_cast<size_t>(seconds * c_fs));
    const double amplitude = std::pow(10.0, peakDb / 20.0);
    for (size_t i = 0; i < out.size(); ++i)
    {
        out[i] = static_cast<float>(amplitude * std::sin(2.0 * c_pi * frequency * static_cast<double>(i) / c_fs));
    }
    return out;
}

std::vector<float> noise(const size_t length, const uint32_t seed)
{
    Random random(seed);
    std::vector<float> out(length);
    for (float& x : out)
    {
        x = 0.5f * (2.0f * random.uniform() - 1.0f);
    }
    return out;
}

/// Level of the last quarter of a signal, in dB of its peak.
double tailPeakDb(const std::vector<float>& signal)
{
    float peak = 0.0f;
    for (size_t i = signal.size() - signal.size() / 4; i < signal.size(); ++i)
    {
        peak = std::max(peak, std::abs(signal[i]));
    }
    return toDb(static_cast<double>(peak));
}

/// Gain of the pedal for a settled 1 kHz sine of the given peak level, in dB.
double gainAtDb(JaysCompPedal& pedal, const double peakDb)
{
    pedal.reset();
    const auto input = sine(1000.0, peakDb, 1.0);
    return tailPeakDb(run(pedal, input, input).audio) - peakDb;
}

std::unique_ptr<JaysCompPedal> makePedal()
{
    auto pedal = std::make_unique<JaysCompPedal>();
    pedal->setRelease(1000.0f); // a slow release: the gain of a sine holds still
    pedal->setAttack(1.0f);
    return pedal;
}
}

TEST(JaysCompPedal, BlendZeroAndLevelZeroAreTheInputBitForBit)
{
    auto pedal = makePedal();
    pedal->setBlend(0.0f);
    pedal->reset();
    const auto input = noise(48000, 3);
    const auto out = run(*pedal, input, input);
    for (size_t i = 0; i < input.size(); ++i)
    {
        ASSERT_EQ(out.audio[i], input[i]) << i;
    }
    // the CVs still work: the detector does not depend on the blend
    EXPECT_GT(out.envelope.back(), 1.0f);
    EXPECT_GT(out.reduction.back(), 1.0f);
}

TEST(JaysCompPedal, WithoutAutoGainTheGainFollowsTheCurve)
{
    auto pedal = makePedal();
    pedal->setAutoGain(0.0f);
    for (const double peakDb : {-50.0, -20.0, -6.0})
    {
        const double measured = gainAtDb(*pedal, peakDb);
        // the detector reads a sine between its RMS level and its peak (window of 1 ms at 1 kHz: the RMS)
        const double expected =
            static_cast<double>(compressorGainDb(static_cast<float>(peakDb) - 3.01f, JaysCompPedal::c_defaultThreshold,
                                                 JaysCompPedal::c_defaultRatio, JaysCompPedal::c_defaultKnee));
        std::cout << "[ jayscomp ] sine " << peakDb << " dBFS: gain " << measured << " dB (curve " << expected << ")\n";
        EXPECT_NEAR(measured, expected, 0.3) << peakDb;
    }
}

TEST(JaysCompPedal, AutoGainGivesBackWhatTheReferenceLevelLoses)
{
    auto with = makePedal();
    auto without = makePedal();
    without->setAutoGain(0.0f);
    for (const float threshold : {-30.0f, -50.0f})
    {
        with->setThreshold(threshold);
        without->setThreshold(threshold);
        const double difference = gainAtDb(*with, -12.0) - gainAtDb(*without, -12.0);
        const double expected =
            static_cast<double>(-compressorGainDb(JaysCompPedal::c_autoGainReferenceDb, threshold, 4.0f, 6.0f));
        EXPECT_NEAR(difference, expected, 0.01) << threshold;
        EXPECT_NEAR(static_cast<double>(with->getAutoGainDb()), expected, 1e-4);
        EXPECT_EQ(without->getAutoGainDb(), 0.0f);
    }
}

TEST(JaysCompPedal, BlendIsALinearMixOfDryAndCompressed)
{
    const auto input = sine(1000.0, -6.0, 0.5);
    std::vector<std::vector<float>> outputs;
    for (const float blend : {0.0f, 50.0f, 100.0f})
    {
        auto pedal = makePedal();
        pedal->setBlend(blend);
        pedal->reset();
        outputs.push_back(run(*pedal, input, input).audio);
    }
    for (size_t i = 0; i < input.size(); i += 17)
    {
        EXPECT_NEAR(outputs[1][i], 0.5f * (outputs[0][i] + outputs[2][i]), 1e-6f) << i;
    }
}

TEST(JaysCompPedal, TheSideChainDrivesTheGainOnlyWhenItIsSelected)
{
    const auto input = sine(1000.0, -40.0, 1.0);
    const auto loud = sine(200.0, -6.0, 1.0);
    const std::vector<float> silent(input.size(), 0.0f);
    auto pedal = makePedal();
    pedal->setAutoGain(0.0f);
    pedal->reset();
    const auto ignored = run(*pedal, input, loud);
    EXPECT_NEAR(tailPeakDb(ignored.audio), -40.0, 0.05);
    EXPECT_EQ(ignored.reduction.back(), 0.0f);

    pedal->setSource(1.0f);
    pedal->reset();
    const auto ducked = run(*pedal, input, loud);
    EXPECT_LT(tailPeakDb(ducked.audio), -55.0);
    EXPECT_GT(ducked.reduction.back(), 4.0f);

    // nothing connected: no compression, both CVs at rest
    pedal->reset();
    const auto unplugged = run(*pedal, input, silent);
    EXPECT_NEAR(tailPeakDb(unplugged.audio), -40.0, 0.05);
    EXPECT_EQ(unplugged.reduction.back(), 0.0f);
    EXPECT_EQ(unplugged.envelope.back(), 0.0f);
}

TEST(JaysCompPedal, TheEnvelopeCvIsTheDetectorLevelFromMinusSixtyToZeroDecibels)
{
    auto pedal = makePedal();
    for (const float level : {-70.0f, -60.0f, -45.0f, -30.0f, -6.0f, 0.0f})
    {
        pedal->reset();
        // a constant input: the detector reads its value
        const std::vector<float> input(48000, std::pow(10.0f, level / 20.0f));
        const float volts = run(*pedal, input, input).envelope.back();
        const float expected = std::clamp(10.0f * (level + 60.0f) / 60.0f, 0.0f, 10.0f);
        EXPECT_NEAR(volts, expected, 0.01f) << level;
    }
}

TEST(JaysCompPedal, TheReductionCvAndTheMeterFollowTheGainReduction)
{
    auto pedal = makePedal();
    pedal->setThreshold(-40.0f);
    pedal->setRatio(20.0f);
    pedal->reset();
    const std::vector<float> input(48000, std::pow(10.0f, -10.0f / 20.0f));
    const auto out = run(*pedal, input, input);
    const float reduction = -compressorGainDb(-10.0f, -40.0f, 20.0f, 6.0f); // 28.5 dB
    EXPECT_NEAR(out.reduction.back(), 10.0f * reduction / 30.0f, 0.01f);
    EXPECT_NEAR(pedal->getGainReduction(), reduction, 0.02f);

    // ratio 1: no reduction, but the envelope still runs
    pedal->setRatio(1.0f);
    pedal->reset();
    const auto open = run(*pedal, input, input);
    EXPECT_EQ(open.reduction.back(), 0.0f);
    EXPECT_EQ(pedal->getGainReduction(), 0.0f);
    EXPECT_NEAR(open.envelope.back(), 10.0f * 50.0f / 60.0f, 0.01f);
}

TEST(JaysCompPedal, TheMeterFallsAtAFixedRate)
{
    JaysCompPedal pedal;
    pedal.setThreshold(-40.0f);
    pedal.setRatio(20.0f);
    pedal.setAttack(0.5f);
    pedal.setRelease(20.0f);
    pedal.reset();
    const std::vector<float> loud(9600, 0.3f);
    static_cast<void>(run(pedal, loud, loud));
    const float held = pedal.getGainReduction();
    ASSERT_GT(held, 20.0f);
    const std::vector<float> silent(4800, 0.0f); // 100 ms: the release is over long before
    static_cast<void>(run(pedal, silent, silent));
    EXPECT_NEAR(pedal.getGainReduction(), held - 0.1f * JaysCompPedal::c_meterFallDbPerSecond, 0.5f);
}

TEST(JaysCompPedal, TheLowCutKeepsLowNotesOutOfTheDetector)
{
    const auto low = sine(82.41, -12.0, 1.0);
    const auto high = sine(1000.0, -12.0, 1.0);
    auto pedal = makePedal();
    const auto reduction = [&pedal](const std::vector<float>& input)
    {
        pedal->reset();
        return run(*pedal, input, input).reduction.back();
    };
    const float lowOpen = reduction(low);
    const float highOpen = reduction(high);
    pedal->setLowCut(330.0f);
    const float lowCut = reduction(low);
    const float highCut = reduction(high);
    std::cout << "[ jayscomp ] reduction CV at 82 Hz " << lowOpen << " -> " << lowCut << " V, at 1 kHz " << highOpen
              << " -> " << highCut << " V with the low cut at 330 Hz\n";
    // two octaves below a second order highpass: 24 dB less key, the sine falls below the threshold
    EXPECT_GT(lowOpen, 3.0f);
    EXPECT_LT(lowCut, 0.2f);
    EXPECT_NEAR(highCut, highOpen, 0.15f);
}

TEST(JaysCompPedal, TheOutputDoesNotDependOnTheBlockSizeOrOnProcessingInPlace)
{
    const auto input = noise(20000, 5);
    const auto side = noise(20000, 9);
    const auto move = [](JaysCompPedal& pedal)
    {
        pedal.setThreshold(-45.0f);
        pedal.setRatio(8.0f);
        pedal.setKnee(12.0f);
        pedal.setLowCut(200.0f);
        pedal.setBlend(70.0f);
        pedal.setLevel(-3.0f);
        pedal.setSource(1.0f);
        pedal.setAutoGain(0.0f);
    };
    JaysCompPedal reference;
    move(reference);
    const auto expected = run(reference, input, side, 1);
    for (const size_t blockSize : {7u, 128u, 1024u})
    {
        JaysCompPedal pedal;
        move(pedal);
        const auto out = run(pedal, input, side, blockSize);
        EXPECT_EQ(out.audio, expected.audio) << blockSize;
        EXPECT_EQ(out.envelope, expected.envelope) << blockSize;
        EXPECT_EQ(out.reduction, expected.reduction) << blockSize;
    }
    // in place: the output buffer is the input buffer, then the side chain buffer
    for (const bool overSide : {false, true})
    {
        JaysCompPedal pedal;
        move(pedal);
        std::vector<float> a = input;
        std::vector<float> b = side;
        std::vector<float> envelope(input.size());
        std::vector<float> reduction(input.size());
        const float* const in[2]{a.data(), b.data()};
        float* const out[3]{overSide ? b.data() : a.data(), envelope.data(), reduction.data()};
        pedal.process(in, out, input.size());
        EXPECT_EQ(overSide ? b : a, expected.audio) << overSide;
    }
}

TEST(JaysCompPedal, KnobAndSwitchJumpsDoNotStep)
{
    // a 237 Hz sine: the largest step of the output stays near the sine's own while the settings jump
    const auto input = sine(237.0, -12.0, 0.25);
    const auto largestStep = [](const std::vector<float>& x)
    {
        float step = 0.0f;
        for (size_t i = 1; i < x.size(); ++i)
        {
            step = std::max(step, std::abs(x[i] - x[i - 1]));
        }
        return step;
    };
    JaysCompPedal pedal;
    const auto before = run(pedal, input, input);
    pedal.setThreshold(-50.0f);
    pedal.setRatio(20.0f);
    pedal.setKnee(0.0f);
    pedal.setBlend(40.0f);
    pedal.setLevel(6.0f);
    pedal.setSource(1.0f);
    pedal.setLowCut(500.0f);
    pedal.setAutoGain(0.0f);
    const auto after = run(pedal, input, input);
    const float bound = 2.5f * std::max(largestStep(before.audio), largestStep(input));
    EXPECT_LT(largestStep(after.audio), bound);
}

}
