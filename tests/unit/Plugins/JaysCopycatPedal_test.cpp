#include <algorithm>
#include <cmath>
#include <cstdint>
#include <gtest/gtest.h>
#include <vector>

#include "dsp/Numbers/Random.h"
#include "plugins/jayscopycat/JaysCopycatPedal.h"
#include "tests/unit/TestHelpers.h"

namespace jp::test
{

namespace
{
using Pedal = JaysCopycatPedal;

struct Out
{
    std::vector<float> left;
    std::vector<float> right;
    std::vector<float> send;
};

Out makeOut(const size_t length)
{
    return {std::vector<float>(length), std::vector<float>(length), std::vector<float>(length)};
}

/// Runs the pedal over input and returnIn in blocks.
Out run(Pedal& pedal, const std::vector<float>& input, const std::vector<float>& returnIn, const size_t blockSize = 128)
{
    Out out = makeOut(input.size());
    for (size_t pos = 0; pos < input.size(); pos += blockSize)
    {
        const size_t n = std::min(blockSize, input.size() - pos);
        const float* in[2] = {input.data() + pos, returnIn.data() + pos};
        float* outs[3] = {out.left.data() + pos, out.right.data() + pos, out.send.data() + pos};
        pedal.process(in, outs, n);
    }
    return out;
}

Out run(Pedal& pedal, const std::vector<float>& input, const size_t blockSize = 128)
{
    return run(pedal, input, std::vector<float>(input.size(), 0.0f), blockSize);
}

/// One sample per call, the Return being the Send of the sample before, times gain (an external effect that costs
/// one sample).
Out runPatched(Pedal& pedal, const std::vector<float>& input, const float gain)
{
    Out out = makeOut(input.size());
    float previousSend = 0.0f;
    for (size_t i = 0; i < input.size(); ++i)
    {
        const float ret = gain * previousSend;
        const float* in[2] = {input.data() + i, &ret};
        float* outs[3] = {out.left.data() + i, out.right.data() + i, out.send.data() + i};
        pedal.process(in, outs, 1);
        previousSend = out.send[i];
    }
    return out;
}

std::vector<float> impulse(const size_t length, const float height = 0.5f, const size_t at = 0)
{
    std::vector<float> out(length, 0.0f);
    out[at] = height;
    return out;
}

std::vector<float> burst(const size_t length, const size_t burstLength, const float amplitude)
{
    Random random(7);
    std::vector<float> out(length, 0.0f);
    for (size_t i = 0; i < burstLength; ++i)
    {
        out[i] = amplitude * (2.0f * random.uniform() - 1.0f);
    }
    return out;
}

/// Wet only, both channels the same.
void wetOnly(Pedal& pedal)
{
    pedal.setMix(100.0f);
    pedal.setWidth(0.0f);
}

size_t peakIndex(const std::vector<float>& x, const size_t from, const size_t to)
{
    size_t best = from;
    for (size_t i = from; i < to; ++i)
    {
        if (std::abs(x[i]) > std::abs(x[best]))
        {
            best = i;
        }
    }
    return best;
}
}

TEST(JaysCopycatPedal, TheFirstRepeatComesAtTimeAndTheFeedbackScalesTheNext)
{
    Pedal pedal;
    wetOnly(pedal);
    pedal.setTime(100.0f);
    pedal.setFeedback(40.0f);
    pedal.reset();
    const auto out = run(pedal, impulse(20000));
    const size_t n = 4800;
    EXPECT_EQ(peakIndex(out.left, 1, 9000), n);
    EXPECT_NEAR(out.left[n], 0.5f, 1e-6f);
    EXPECT_NEAR(out.left[2 * n], 0.2f, 1e-6f);
    EXPECT_EQ(out.left, out.right);
}

TEST(JaysCopycatPedal, TheSendCarriesTheRepeatInEveryMode)
{
    for (const float mode : {0.0f, 1.0f, 2.0f})
    {
        Pedal pedal;
        wetOnly(pedal);
        pedal.setTime(100.0f);
        pedal.setLoopFx(mode);
        pedal.reset();
        const auto out = run(pedal, impulse(6000));
        EXPECT_NEAR(out.send[4800], 0.5f, 1e-6f) << "mode " << mode;
        EXPECT_EQ(out.send[4799], 0.0f);
    }
}

TEST(JaysCopycatPedal, AHeldOneToOneLoopRepeatsBitForBitAfterManyPasses)
{
    Pedal pedal;
    wetOnly(pedal);
    pedal.setTime(100.0f);
    pedal.setFeedback(40.0f);
    pedal.setFeed(100.0f);
    pedal.setHold(1.0f);
    pedal.setRepeats(0.0f);
    pedal.reset();
    const size_t n = 4800;
    run(pedal, burst(n * 3, 480, 0.3f));
    pedal.setFeed(0.0f);
    const auto settle = run(pedal, std::vector<float>(n * 8, 0.0f));
    const auto held = run(pedal, std::vector<float>(n * 40, 0.0f));
    ASSERT_GT(*std::max_element(settle.left.begin(), settle.left.end()), 0.0f);
    for (size_t pass = 1; pass < 40; ++pass)
    {
        for (size_t i = 0; i < 480; ++i)
        {
            ASSERT_EQ(held.left[i], held.left[pass * n + i]) << "pass " << pass << " sample " << i;
        }
    }
    float peak = 0.0f;
    for (size_t i = 0; i < 480; ++i)
    {
        peak = std::max(peak, std::abs(held.left[i]));
    }
    EXPECT_GT(peak, 0.2f);
}

TEST(JaysCopycatPedal, FeedZeroFreezesTheLoopAndFeedAboveZeroLayersOver)
{
    for (const float feed : {0.0f, 100.0f})
    {
        Pedal pedal;
        wetOnly(pedal);
        pedal.setTime(100.0f);
        pedal.setFeed(feed);
        pedal.setRepeats(0.0f);
        pedal.reset();
        pedal.setHold(1.0f);
        const size_t n = 4800;
        run(pedal, std::vector<float>(n * 6, 0.0f));
        const auto out = run(pedal, impulse(n * 3, 0.25f, 100));
        const float repeat = out.left[n + 100];
        if (feed == 0.0f)
        {
            EXPECT_EQ(repeat, 0.0f);
        }
        else
        {
            EXPECT_NEAR(repeat, 0.25f, 1e-6f);
            EXPECT_NEAR(out.left[2 * n + 100], 0.25f, 1e-6f) << "held at unity: layered material keeps repeating";
        }
    }
}

TEST(JaysCopycatPedal, AgeActsOnlyWithAnalogRepeats)
{
    const auto input = burst(24000, 480, 0.3f);
    auto render = [&](const float repeats, const float age)
    {
        Pedal pedal;
        wetOnly(pedal);
        pedal.setTime(100.0f);
        pedal.setFeedback(70.0f);
        pedal.setRepeats(repeats);
        pedal.setAge(age);
        pedal.reset();
        return run(pedal, input).left;
    };
    EXPECT_EQ(render(0.0f, 0.0f), render(0.0f, 100.0f));
    EXPECT_NE(render(1.0f, 0.0f), render(1.0f, 100.0f));
    EXPECT_NE(render(0.0f, 100.0f), render(1.0f, 100.0f));
}

TEST(JaysCopycatPedal, AnalogRepeatsLoseLevelOnEveryPass)
{
    Pedal pedal;
    wetOnly(pedal);
    pedal.setTime(100.0f);
    pedal.setFeedback(100.0f);
    pedal.setRepeats(1.0f);
    pedal.setAge(100.0f);
    pedal.reset();
    const auto out = run(pedal, burst(4800 * 9, 480, 0.3f));
    auto energy = [&](const size_t pass)
    {
        float sum = 0.0f;
        for (size_t i = 0; i < 480; ++i)
        {
            sum += out.left[pass * 4800 + i] * out.left[pass * 4800 + i];
        }
        return sum;
    };
    EXPECT_LT(energy(2), energy(1));
    EXPECT_LT(energy(4), energy(2));
    EXPECT_LT(energy(8), 0.5f * energy(1));
}

TEST(JaysCopycatPedal, LoopFxNoneIgnoresTheReturn)
{
    const auto input = burst(12000, 480, 0.3f);
    Pedal a;
    Pedal b;
    for (auto* pedal : {&a, &b})
    {
        wetOnly(*pedal);
        pedal->setTime(100.0f);
        pedal->reset();
    }
    const auto without = run(a, input);
    const auto with = run(b, input, burst(12000, 12000, 0.4f));
    EXPECT_EQ(without.left, with.left);
}

TEST(JaysCopycatPedal, SerialPutsTheExternalEffectInTheLoopAndItsLatencyOnTop)
{
    Pedal pedal;
    wetOnly(pedal);
    pedal.setTime(100.0f);
    pedal.setFeedback(100.0f);
    pedal.setLoopFx(1.0f);
    pedal.reset();
    const auto out = runPatched(pedal, impulse(20000), 1.0f);
    const size_t first = peakIndex(out.left, 1, 4900 + 100);
    const size_t second = peakIndex(out.left, first + 100, first + 5200);
    EXPECT_EQ(first, 4801u);
    EXPECT_EQ(second - first, 4801u) << "the loop is Time plus the one sample of the external effect";
}

TEST(JaysCopycatPedal, SerialWithAnEffectOfGainHalfHalvesEveryPass)
{
    Pedal pedal;
    wetOnly(pedal);
    pedal.setTime(100.0f);
    pedal.setFeedback(100.0f);
    pedal.setLoopFx(1.0f);
    pedal.reset();
    const auto out = runPatched(pedal, impulse(20000), 0.5f);
    const size_t first = peakIndex(out.left, 1, 5000);
    EXPECT_NEAR(out.left[first], 0.25f, 1e-6f);
    EXPECT_NEAR(out.left[first + 4801], 0.125f, 1e-6f);
}

TEST(JaysCopycatPedal, AnUnpatchedReturnEmptiesTheLoopInSerial)
{
    Pedal pedal;
    wetOnly(pedal);
    pedal.setTime(100.0f);
    pedal.setLoopFx(1.0f);
    pedal.reset();
    const auto out = run(pedal, impulse(12000));
    EXPECT_EQ(*std::max_element(out.left.begin() + 2, out.left.end()), 0.0f);
}

TEST(JaysCopycatPedal, ParallelAddsTheReturnAndTheLoopKeepsItsLength)
{
    Pedal pedal;
    wetOnly(pedal);
    pedal.setTime(100.0f);
    pedal.setFeedback(100.0f);
    pedal.setLoopFx(2.0f);
    pedal.reset();
    const size_t n = 4800;
    const auto out = run(pedal, std::vector<float>(n * 3, 0.0f), impulse(n * 3, 0.25f, 1000));
    EXPECT_NEAR(out.left[1000], 0.25f, 1e-6f) << "the injected signal is heard at once";
    EXPECT_NEAR(out.left[1000 + n], 0.25f, 1e-6f) << "and repeats at the loop time";
    EXPECT_NEAR(out.left[1000 + 2 * n], 0.25f, 1e-6f);
}

TEST(JaysCopycatPedal, ParallelWithAnEffectCanRunAwayAndTheGuardBoundsIt)
{
    Pedal pedal;
    wetOnly(pedal);
    pedal.setTime(20.0f);
    pedal.setFeedback(100.0f);
    pedal.setLoopFx(2.0f);
    pedal.reset();
    const auto out = runPatched(pedal, impulse(96000, 0.1f), 1.0f);
    float peak = 0.0f;
    for (const float x : out.left)
    {
        ASSERT_TRUE(std::isfinite(x));
        peak = std::max(peak, std::abs(x));
    }
    EXPECT_GT(peak, 0.5f) << "it builds up past the guard's knee";
    EXPECT_LT(peak, 2.0f) << "and the soft limiter bounds it";
}

TEST(JaysCopycatPedal, TheDiffusedInputSpreadsTheFirstRepeat)
{
    auto render = [](const float diffusion)
    {
        Pedal pedal;
        wetOnly(pedal);
        pedal.setTime(100.0f);
        pedal.setDiffusion(diffusion);
        pedal.reset();
        return run(pedal, impulse(8000)).left;
    };
    const auto plain = render(0.0f);
    const auto smeared = render(100.0f);
    EXPECT_NEAR(plain[4800], 0.5f, 1e-6f);
    EXPECT_LT(std::abs(smeared[4800]), 0.5f);
    float spread = 0.0f;
    for (size_t i = 4801; i < 6500; ++i)
    {
        spread += smeared[i] * smeared[i];
    }
    EXPECT_GT(spread, 0.01f);
}

TEST(JaysCopycatPedal, WidthZeroGivesTheSameWetOnBothSidesAndWidthOneDecorrelatesThem)
{
    auto render = [](const float width)
    {
        Pedal pedal;
        pedal.setMix(100.0f);
        pedal.setTime(100.0f);
        pedal.setWidth(width);
        pedal.reset();
        return run(pedal, burst(8000, 480, 0.3f));
    };
    const auto mono = render(0.0f);
    const auto wide = render(100.0f);
    EXPECT_EQ(mono.left, mono.right);
    EXPECT_NE(wide.left, wide.right);
    double power = 0.0;
    double powerMono = 0.0;
    for (size_t i = 0; i < 8000; ++i)
    {
        power += static_cast<double>(wide.left[i]) * wide.left[i];
        powerMono += static_cast<double>(mono.left[i]) * mono.left[i];
    }
    EXPECT_NEAR(power / powerMono, 1.0, 0.02) << "the decorrelator is an allpass chain: the power stays";
}

TEST(JaysCopycatPedal, MixZeroIsTheInputBitForBit)
{
    Pedal pedal;
    pedal.setMix(0.0f);
    pedal.reset();
    const auto input = burst(2000, 2000, 0.4f);
    const auto out = run(pedal, input);
    for (size_t i = 0; i < input.size(); ++i)
    {
        ASSERT_NEAR(out.left[i], input[i], 1e-7f);
        ASSERT_EQ(out.left[i], out.right[i]);
    }
}

TEST(JaysCopycatPedal, TimeInMillisecondsAndNoteValuesAtTheBoardTempo)
{
    Pedal pedal;
    pedal.setTime(250.0f);
    EXPECT_EQ(pedal.delaySamples(), 12000u);
    pedal.setSync(1.0f);
    pedal.setTempo(120.0f);
    pedal.setNote(10.0f); // 1/4
    EXPECT_EQ(pedal.delaySamples(), 24000u);
    pedal.setNote(9.0f); // 1/8 D
    EXPECT_EQ(pedal.delaySamples(), 18000u);
    pedal.setTempo(60.0f);
    EXPECT_EQ(pedal.delaySamples(), 36000u);
    pedal.setSync(0.0f);
    EXPECT_EQ(pedal.delaySamples(), 12000u);
}

TEST(JaysCopycatPedal, BarsAreBeatsPerBarAtTheBoardTempo)
{
    Pedal pedal;
    pedal.setSync(2.0f);
    pedal.setTempo(120.0f);
    pedal.setBeatsPerBar(4.0f);
    pedal.setBars(1.0f); // 1 bar of 4 beats at 120 bpm is 2 s
    EXPECT_EQ(pedal.delaySamples(), 96000u);
    pedal.setBars(0.0f); // half a bar
    EXPECT_EQ(pedal.delaySamples(), 48000u);
    pedal.setBars(2.0f); // 2 bars: 4 s
    EXPECT_EQ(pedal.delaySamples(), 192000u);
    pedal.setBeatsPerBar(3.0f); // 2 bars of 3 beats: 3 s
    EXPECT_EQ(pedal.delaySamples(), 144000u);
    pedal.setTempo(60.0f); // 2 bars of 3 beats at 60 bpm: 6 s
    EXPECT_EQ(pedal.delaySamples(), 288000u);
    pedal.setSync(0.0f);
    pedal.setTime(250.0f);
    EXPECT_EQ(pedal.delaySamples(), 12000u);
}

TEST(JaysCopycatPedal, ABarCountThatDoesNotFitFallsBackToTheLongestThatDoes)
{
    Pedal pedal;
    pedal.setSync(2.0f);
    pedal.setTempo(120.0f);
    pedal.setBeatsPerBar(4.0f);
    pedal.setBars(4.0f); // 8 bars: 16 s, 4 bars: 8 s
    EXPECT_EQ(pedal.delaySamples(), 384000u);
    pedal.setTempo(60.0f); // 4 bars would be 16 s, 2 bars 8 s
    EXPECT_EQ(pedal.delaySamples(), 384000u);
    pedal.setBeatsPerBar(16.0f); // a bar is 16 s, only half a bar (8 s) fits
    EXPECT_EQ(pedal.delaySamples(), 384000u);
    pedal.setBeatsPerBar(1.0f);
    pedal.setBars(3.0f); // 4 bars of 1 beat at 60 bpm: 4 s
    EXPECT_EQ(pedal.delaySamples(), 192000u);
    pedal.setBeatsPerBar(100.0f); // clamped to 16
    pedal.setBars(0.0f);
    EXPECT_EQ(pedal.delaySamples(), 384000u);
    pedal.setBeatsPerBar(0.0f); // clamped to 1: half a bar at 60 bpm is 0.5 s
    EXPECT_EQ(pedal.delaySamples(), 24000u);
}

TEST(JaysCopycatPedal, TheFirstRepeatInBarsArrivesAtTheBarTime)
{
    Pedal pedal;
    wetOnly(pedal);
    pedal.setSync(2.0f);
    pedal.setTempo(240.0f);
    pedal.setBeatsPerBar(2.0f);
    pedal.setBars(1.0f); // 1 bar of 2 beats at 240 bpm: 0.5 s
    pedal.setFeedback(0.0f);
    pedal.reset();
    const auto out = run(pedal, impulse(48000));
    EXPECT_EQ(peakIndex(out.send, 100, 48000), 24000u);
}

TEST(JaysCopycatPedal, TheLoopIsLimitedToEightSecondsAndTwentyMilliseconds)
{
    Pedal pedal;
    pedal.setSync(1.0f);
    pedal.setTempo(40.0f);
    pedal.setNote(19.0f); // 2/1 is 12 s at 40 bpm
    EXPECT_EQ(pedal.delaySamples(), 384000u);
    pedal.setSync(0.0f);
    pedal.setTime(1.0f);
    EXPECT_EQ(pedal.delaySamples(), 960u);
    pedal.setTime(100000.0f);
    EXPECT_EQ(pedal.delaySamples(), 384000u);
}

TEST(JaysCopycatPedal, TheSilenceTailIsTheLoopTimePlusAMargin)
{
    Pedal pedal;
    pedal.setTime(500.0f);
    EXPECT_NEAR(pedal.silenceTail(), 0.6f, 1e-5f);
    pedal.setTime(8000.0f);
    EXPECT_NEAR(pedal.silenceTail(), 8.1f, 1e-5f);
}

TEST(JaysCopycatPedal, TheBlockSizeDoesNotChangeTheOutput)
{
    const auto input = burst(30000, 3000, 0.4f);
    auto render = [&](const size_t blockSize)
    {
        Pedal pedal;
        pedal.setTime(100.0f);
        pedal.setFeedback(60.0f);
        pedal.setDiffusion(50.0f);
        pedal.setRepeats(1.0f);
        pedal.setAge(80.0f);
        pedal.reset();
        return run(pedal, input, blockSize);
    };
    const auto a = render(1);
    const auto b = render(64);
    const auto c = render(128);
    EXPECT_EQ(a.left, b.left);
    EXPECT_EQ(a.right, c.right);
    EXPECT_EQ(a.send, c.send);
}

TEST(JaysCopycatPedal, ASwitchOfRepeatsOrLoopFxMovesByARampNotByAStep)
{
    Pedal pedal;
    wetOnly(pedal);
    pedal.setTime(100.0f);
    pedal.setFeedback(100.0f);
    pedal.setAge(100.0f);
    pedal.reset();
    const auto first = run(pedal, burst(9600, 4800, 0.3f));
    pedal.setRepeats(1.0f);
    const auto second = run(pedal, std::vector<float>(9600, 0.0f));
    float largest = 0.0f;
    for (size_t i = 1; i < second.left.size(); ++i)
    {
        largest = std::max(largest, std::abs(second.left[i] - second.left[i - 1]));
    }
    float largestBefore = 0.0f;
    for (size_t i = 1; i < first.left.size(); ++i)
    {
        largestBefore = std::max(largestBefore, std::abs(first.left[i] - first.left[i - 1]));
    }
    EXPECT_LT(largest, 2.0f * largestBefore + 0.05f);
    for (const float x : second.left)
    {
        ASSERT_TRUE(std::isfinite(x));
    }
}

TEST(JaysCopycatPedal, EverySampleRateBuildsAWorkingLoop)
{
    for (const float rate : {44100.0f, 48000.0f, 96000.0f})
    {
        Pedal pedal;
        pedal.setSampleRate(rate);
        wetOnly(pedal);
        pedal.setTime(100.0f);
        pedal.reset();
        const auto out = run(pedal, impulse(static_cast<size_t>(rate * 0.3f)));
        const auto expected = static_cast<size_t>(std::lround(0.1f * rate));
        EXPECT_EQ(peakIndex(out.left, 1, expected + 500), expected) << rate;
    }
}

TEST(JaysCopycatPedal, EchoInOffLetsTheRepeatsRingOutAndTakesNothingNew)
{
    constexpr size_t length{48000};
    constexpr size_t switched{12000};
    constexpr size_t second{36000};
    const auto first = burst(length, 2400, 0.3f);
    auto both = first;
    std::copy_n(first.begin(), 2400, both.begin() + second);

    const auto setUp = [](Pedal& pedal)
    {
        wetOnly(pedal);
        pedal.setTime(100.0f);
        pedal.setFeedback(60.0f);
        pedal.reset();
    };
    Pedal reference;
    setUp(reference);
    const auto expected = run(reference, first);

    Pedal pedal;
    setUp(pedal);
    const std::vector<float> head(both.begin(), both.begin() + switched);
    const std::vector<float> tail(both.begin() + switched, both.end());
    const auto before = run(pedal, head);
    pedal.setEchoIn(0.0f);
    const auto after = run(pedal, tail);
    auto send = before.send;
    send.insert(send.end(), after.send.begin(), after.send.end());
    EXPECT_EQ(send, expected.send) << "the repeats of the first burst, and nothing of the second";

    // a new rate builds a new loop, the switch stays
    pedal.setSampleRate(44100.0f);
    const auto closed = run(pedal, both);
    EXPECT_EQ(closed.send, std::vector<float>(length, 0.0f));

    pedal.setEchoIn(1.0f);
    pedal.reset();
    const auto open = run(pedal, both);
    EXPECT_GT(std::abs(open.send[peakIndex(open.send, 0, 9600)]), 0.1f);
}

TEST(JaysCopycatPedal, FeedInOffIsFeedZeroAndOnIsTheFeedSetting)
{
    constexpr size_t part{24000};
    const auto input = burst(part, part, 0.3f);
    const auto setUp = [](Pedal& pedal)
    {
        pedal.setTime(100.0f);
        pedal.setHold(1.0f);
        pedal.setFeed(70.0f);
        pedal.reset();
    };
    Pedal byKnob;
    Pedal bySwitch;
    setUp(byKnob);
    setUp(bySwitch);
    EXPECT_EQ(run(bySwitch, input).send, run(byKnob, input).send);

    byKnob.setFeed(0.0f);
    bySwitch.setFeedIn(0.0f);
    bySwitch.setFeed(70.0f); // turning the knob while the switch is off changes nothing
    const auto frozenByKnob = run(byKnob, input);
    const auto frozenBySwitch = run(bySwitch, input);
    EXPECT_EQ(frozenBySwitch.left, frozenByKnob.left);
    EXPECT_EQ(frozenBySwitch.send, frozenByKnob.send);

    byKnob.setFeed(70.0f);
    bySwitch.setFeedIn(1.0f);
    EXPECT_EQ(run(bySwitch, input).send, run(byKnob, input).send);
}

TEST(JaysCopycatPedal, TheSwitchesLeaveTheDrySignalAlone)
{
    Pedal pedal;
    pedal.setMix(0.0f);
    pedal.setEchoIn(0.0f);
    pedal.setFeedIn(0.0f);
    pedal.reset();
    const auto input = burst(4800, 4800, 0.3f);
    const auto out = run(pedal, input);
    EXPECT_EQ(out.left, input);
    EXPECT_EQ(out.right, input);
}

}
