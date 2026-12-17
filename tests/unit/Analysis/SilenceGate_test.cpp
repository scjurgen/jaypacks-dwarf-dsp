#include <algorithm>
#include <array>
#include <cmath>
#include <gtest/gtest.h>
#include <limits>
#include <vector>

#include "dsp/Analysis/SilenceGate.h"

namespace jp::test
{

namespace
{
constexpr float c_rate{1000.0f};
constexpr size_t c_hold{10}; // samples at 1 kHz for 10 ms

SilenceGate makeGate(const float holdSeconds = 0.01f)
{
    SilenceGate gate;
    gate.setSampleRate(c_rate);
    gate.setHoldSeconds(holdSeconds);
    return gate;
}

size_t quietOf(const std::vector<float>& block)
{
    const float* channel = block.data();
    return SilenceGate::trailingQuiet(&channel, 1, block.size());
}
}

TEST(SilenceGate, ThresholdIsMinus80DbAsAmplitude)
{
    EXPECT_NEAR(SilenceGate::c_threshold, std::pow(10.0f, SilenceGate::c_thresholdDb / 20.0f), 1.0e-9f);
}

TEST(SilenceGate, HoldIsRoundedUpToWholeSamples)
{
    EXPECT_EQ(makeGate(0.01f).holdSamples(), 10u);
    EXPECT_EQ(makeGate(0.0101f).holdSamples(), 11u);
    EXPECT_EQ(makeGate(0.0f).holdSamples(), 0u);
}

TEST(SilenceGate, TrailingQuietCountsBackFromTheLastFrame)
{
    EXPECT_EQ(quietOf(std::vector<float>(16, 0.0f)), 16u);
    std::vector<float> block(16, 0.0f);
    block[5] = 0.5f;
    EXPECT_EQ(quietOf(block), 10u);
    block[15] = -0.5f;
    EXPECT_EQ(quietOf(block), 0u);
}

TEST(SilenceGate, ThresholdItselfIsQuietAndAboveIsLoud)
{
    std::vector<float> block(8, 0.0f);
    block[7] = SilenceGate::c_threshold;
    EXPECT_EQ(quietOf(block), 8u);
    block[7] = -SilenceGate::c_threshold;
    EXPECT_EQ(quietOf(block), 8u);
    block[7] = std::nextafter(SilenceGate::c_threshold, 1.0f);
    EXPECT_EQ(quietOf(block), 0u);
}

TEST(SilenceGate, NanAndInfinityAreLoud)
{
    std::vector<float> block(8, 0.0f);
    block[6] = std::numeric_limits<float>::quiet_NaN();
    EXPECT_EQ(quietOf(block), 1u);
    block[6] = std::numeric_limits<float>::infinity();
    EXPECT_EQ(quietOf(block), 1u);
}

TEST(SilenceGate, TrailingQuietIsTheShortestRunOverAllChannels)
{
    std::vector<float> left(16, 0.0f);
    std::vector<float> right(16, 0.0f);
    left[3] = 0.1f;
    right[11] = 0.1f;
    const std::array<const float*, 2> channels{left.data(), right.data()};
    EXPECT_EQ(SilenceGate::trailingQuiet(channels.data(), 2, 16), 4u);
    EXPECT_EQ(SilenceGate::trailingQuiet(channels.data(), 0, 16), 16u) << "no channel measured: all quiet";
}

TEST(SilenceGate, FirstLoudIsTheEarliestFrameOverAllChannels)
{
    std::vector<float> left(16, 0.0f);
    std::vector<float> right(16, 0.0f);
    const std::array<const float*, 2> channels{left.data(), right.data()};
    EXPECT_EQ(SilenceGate::firstLoud(channels.data(), 2, 16), 16u);
    left[9] = 0.2f;
    EXPECT_EQ(SilenceGate::firstLoud(channels.data(), 2, 16), 9u);
    right[4] = -0.2f;
    EXPECT_EQ(SilenceGate::firstLoud(channels.data(), 2, 16), 4u);
    right[0] = std::numeric_limits<float>::quiet_NaN();
    EXPECT_EQ(SilenceGate::firstLoud(channels.data(), 2, 16), 0u);
}

TEST(SilenceGate, ClosesOnlyAfterTheFullHoldOfQuietBlocks)
{
    SilenceGate gate = makeGate();
    gate.update(4, 4);
    gate.update(4, 4);
    EXPECT_FALSE(gate.isClosed()) << "8 of 10 samples";
    gate.update(4, 4);
    EXPECT_TRUE(gate.isClosed()) << "12 of 10 samples: closes at the end of the block that reaches the hold";
}

TEST(SilenceGate, ASoundAtTheEndOfABlockRestartsTheCount)
{
    SilenceGate gate = makeGate();
    gate.update(8, 8);
    gate.update(8, 0);
    EXPECT_FALSE(gate.isClosed());
    gate.update(8, 8);
    EXPECT_FALSE(gate.isClosed()) << "only 8 quiet samples since the sound";
    gate.update(8, 8);
    EXPECT_TRUE(gate.isClosed());
}

TEST(SilenceGate, AQuietRunInsideTheBlockCountsFromItsEnd)
{
    SilenceGate gate = makeGate();
    gate.update(32, 9);
    EXPECT_FALSE(gate.isClosed());
    gate.update(32, 10);
    EXPECT_TRUE(gate.isClosed());
}

TEST(SilenceGate, OutputSoundHoldsTheGateOpenWhileTheInputIsQuiet)
{
    // a reverb tail: input quiet for the whole block, output loud in the last frame
    std::vector<float> in(16, 0.0f);
    std::vector<float> out(16, 0.0f);
    out[15] = 0.01f;
    SilenceGate gate = makeGate();
    for (int block = 0; block < 5; ++block)
    {
        gate.update(16, std::min(quietOf(in), quietOf(out)));
    }
    EXPECT_FALSE(gate.isClosed());
    out[15] = 0.0f;
    gate.update(16, std::min(quietOf(in), quietOf(out)));
    EXPECT_TRUE(gate.isClosed());
}

TEST(SilenceGate, OpenRestartsTheCount)
{
    SilenceGate gate = makeGate();
    gate.update(16, 16);
    ASSERT_TRUE(gate.isClosed());
    gate.open();
    EXPECT_FALSE(gate.isClosed());
    gate.update(6, 6);
    EXPECT_FALSE(gate.isClosed()) << "the count starts again at 0";
}

TEST(SilenceGate, ZeroHoldNeverCloses)
{
    SilenceGate gate = makeGate(0.0f);
    for (int block = 0; block < 100; ++block)
    {
        gate.update(64, 64);
    }
    EXPECT_FALSE(gate.isClosed());
}

TEST(SilenceGate, DisablingTheHoldOpensAClosedGate)
{
    SilenceGate gate = makeGate();
    gate.update(16, 16);
    ASSERT_TRUE(gate.isClosed());
    gate.setHoldSeconds(0.0f);
    EXPECT_FALSE(gate.isClosed());
}

TEST(SilenceGate, ALongerHoldAppliesToTheRunningCount)
{
    SilenceGate gate = makeGate(0.05f);
    gate.update(30, 30);
    gate.setHoldSeconds(0.02f);
    gate.update(1, 1);
    EXPECT_TRUE(gate.isClosed()) << "31 quiet samples against a hold of 20";
}

TEST(SilenceGate, ASampleRateChangeRecomputesTheHold)
{
    SilenceGate gate = makeGate(0.01f);
    gate.setSampleRate(2000.0f);
    EXPECT_EQ(gate.holdSamples(), 20u);
}

TEST(SilenceGate, SilenceThenBurstThenSilenceCyclesThroughTheGate)
{
    // block-wise simulation of the owner's loop with a burst in the middle of a block
    SilenceGate gate = makeGate();
    std::vector<float> in(32, 0.0f);
    size_t processed = 0;
    auto run = [&](const std::vector<float>& block)
    {
        const float* channel = block.data();
        size_t start = 0;
        if (gate.isClosed())
        {
            start = SilenceGate::firstLoud(&channel, 1, block.size());
            if (start == block.size())
            {
                return;
            }
            gate.open();
        }
        processed += block.size() - start;
        gate.update(block.size() - start, SilenceGate::trailingQuiet(&channel, 1, block.size()));
    };
    run(in);
    ASSERT_TRUE(gate.isClosed());
    run(in);
    EXPECT_EQ(processed, 32u) << "a closed gate processes nothing";
    in[25] = 0.3f;
    run(in);
    EXPECT_FALSE(gate.isClosed());
    EXPECT_EQ(processed, 32u + 7u) << "processing starts at the first loud frame";
}

}
