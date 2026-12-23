#include <algorithm>
#include <cmath>
#include <cstdio>
#include <gtest/gtest.h>
#include <vector>

#include "dsp/Dynamics/NoiseGate.h"
#include "tests/unit/TestHelpers.h"

namespace jp::test
{

namespace
{
constexpr float c_fs{48000.0f};
constexpr size_t c_ms{48};
constexpr size_t c_holdSamples{4800};

float level(const float db)
{
    return std::pow(10.0f, db / 20.0f);
}

/// Feeds a constant magnitude for n samples; returns the gain after the last one.
float feed(NoiseGate& gate, const float value, const size_t n)
{
    for (size_t i = 0; i < n; ++i)
    {
        static_cast<void>(gate.process(value));
    }
    return gate.getGain();
}

NoiseGate gateAt(const float thresholdDb, const float releaseMs = 500.0f)
{
    NoiseGate gate;
    gate.setSampleRate(c_fs);
    gate.setThresholdDb(thresholdDb);
    gate.setReleaseMs(releaseMs);
    gate.reset();
    return gate;
}
}

TEST(NoiseGate, StaysShutBelowTheThresholdWithExactZero)
{
    NoiseGate gate = gateAt(-40.0f);
    for (size_t i = 0; i < 48000; ++i)
    {
        const float x = (i % 2 == 0 ? 1.0f : -1.0f) * level(-40.1f);
        ASSERT_EQ(gate.process(x), 0.0f) << i;
    }
    EXPECT_FALSE(gate.isOpen());
}

TEST(NoiseGate, OpensAboveTheThresholdWithinTheAttackTime)
{
    NoiseGate gate = gateAt(-40.0f);
    const float x = level(-39.9f);
    EXPECT_NEAR(gate.process(x), 1.0f / 48.0f, 1e-6f);
    EXPECT_TRUE(gate.isOpen());
    EXPECT_NEAR(feed(gate, x, c_ms / 2 - 1), 0.5f, 1e-5f);
    EXPECT_EQ(feed(gate, x, c_ms / 2 + 1), 1.0f);
}

TEST(NoiseGate, ANegativeSampleOpensToo)
{
    NoiseGate gate = gateAt(-40.0f);
    EXPECT_GT(gate.process(-level(-20.0f)), 0.0f);
}

TEST(NoiseGate, HoldsForItsHoldTimeAfterTheLastLoudSample)
{
    NoiseGate gate = gateAt(-40.0f);
    feed(gate, level(-20.0f), c_ms * 10);
    EXPECT_EQ(feed(gate, 0.0f, c_holdSamples - 1), 1.0f);
    EXPECT_TRUE(gate.isOpen());
    EXPECT_LT(gate.process(0.0f), 1.0f);
    EXPECT_FALSE(gate.isOpen());
}

TEST(NoiseGate, ClosesSixDecibelsBelowTheThreshold)
{
    NoiseGate above = gateAt(-40.0f);
    feed(above, level(-20.0f), c_ms * 10);
    EXPECT_EQ(feed(above, level(-45.9f), 48000), 1.0f);

    NoiseGate below = gateAt(-40.0f);
    feed(below, level(-20.0f), c_ms * 10);
    EXPECT_LT(feed(below, level(-46.1f), 48000), 0.1f);
}

TEST(NoiseGate, AClosingGateNeedsTheThresholdToReopen)
{
    NoiseGate gate = gateAt(-40.0f);
    feed(gate, level(-20.0f), c_ms * 10);
    feed(gate, 0.0f, c_holdSamples + c_ms * 100);
    ASSERT_FALSE(gate.isOpen());
    const float before = gate.getGain();
    // between the two levels: the release goes on
    EXPECT_LT(gate.process(level(-43.0f)), before);
    EXPECT_FALSE(gate.isOpen());
    // above the threshold: it rises from where it is, without a jump
    const float closing = gate.getGain();
    EXPECT_NEAR(gate.process(level(-39.0f)), closing + 1.0f / 48.0f, 1e-5f);
}

TEST(NoiseGate, ReleaseFallsSixtyDecibelsInTheReleaseTimeAndEndsAtExactZero)
{
    for (const float releaseMs : {20.0f, 500.0f, 4000.0f})
    {
        NoiseGate gate = gateAt(-40.0f, releaseMs);
        feed(gate, level(-20.0f), c_ms * 10);
        feed(gate, 0.0f, c_holdSamples - 1);
        ASSERT_EQ(gate.getGain(), 1.0f);
        const auto release = static_cast<size_t>(releaseMs * static_cast<float>(c_ms));
        const float half = feed(gate, 0.0f, release / 2);
        const float full = feed(gate, 0.0f, release - release / 2);
        std::printf("[ gate     ] release %g ms: %.2f dB at half, %.2f dB at the full time\n", releaseMs, toDb(half),
                    toDb(full));
        EXPECT_NEAR(toDb(half), -30.0, 0.1) << releaseMs;
        EXPECT_NEAR(toDb(full), -60.0, 0.2) << releaseMs;
        EXPECT_GT(feed(gate, 0.0f, release * 49 / 100), 0.0f) << releaseMs;
        EXPECT_EQ(feed(gate, 0.0f, release / 50), 0.0f) << releaseMs;
    }
}

TEST(NoiseGate, ALowNoteJustAboveTheThresholdDoesNotChatter)
{
    NoiseGate gate = gateAt(-40.0f);
    const double omega = 2.0 * c_pi * 30.0 / c_fs;
    float lowest = 1.0f;
    for (size_t i = 0; i < 48000; ++i)
    {
        const auto x = static_cast<float>(level(-38.0f) * std::sin(omega * static_cast<double>(i)));
        const float gain = gate.process(x);
        if (i > 4800)
        {
            lowest = std::min(lowest, gain);
        }
    }
    EXPECT_EQ(lowest, 1.0f);
}

TEST(NoiseGate, ADecayingNoteClosesItOnce)
{
    NoiseGate gate = gateAt(-40.0f);
    const double omega = 2.0 * c_pi * 110.0 / c_fs;
    int openings = 0;
    bool wasOpen = false;
    for (size_t i = 0; i < 4 * 48000; ++i)
    {
        // 20 dB per second from -20 dB
        const double amplitude = std::pow(10.0, (-20.0 - 20.0 * static_cast<double>(i) / c_fs) / 20.0);
        static_cast<void>(gate.process(static_cast<float>(amplitude * std::sin(omega * static_cast<double>(i)))));
        openings += gate.isOpen() && !wasOpen ? 1 : 0;
        wasOpen = gate.isOpen();
    }
    EXPECT_EQ(openings, 1);
    EXPECT_FALSE(gate.isOpen());
    EXPECT_EQ(gate.getGain(), 0.0f);
}

TEST(NoiseGate, TheTimesFollowTheSampleRate)
{
    NoiseGate gate = gateAt(-40.0f);
    gate.setSampleRate(96000.0f);
    feed(gate, level(-20.0f), 96);
    EXPECT_EQ(gate.getGain(), 1.0f);
    EXPECT_EQ(feed(gate, 0.0f, 2 * c_holdSamples - 1), 1.0f);
    // 500 ms release: half of it is -30 dB
    EXPECT_NEAR(toDb(feed(gate, 0.0f, 24000)), -30.0, 0.1);
}

TEST(NoiseGate, ResetShutsIt)
{
    NoiseGate gate = gateAt(-40.0f);
    feed(gate, level(-20.0f), c_ms * 10);
    gate.reset();
    EXPECT_EQ(gate.getGain(), 0.0f);
    EXPECT_FALSE(gate.isOpen());
}

}
