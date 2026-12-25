#include <array>
#include <cmath>

#include <gtest/gtest.h>

#include "dsp/Generators/PercussionDecay.h"

namespace jp
{

namespace
{
constexpr float c_sampleRate{48000.0f};

float decibel(const float gain)
{
    return 20.0f * std::log10(gain);
}
}

TEST(PercussionDecayTest, SilentUntilTriggered)
{
    PercussionDecay decay{c_sampleRate};
    EXPECT_FALSE(decay.isActive());
    EXPECT_EQ(decay.advance(16), 0.0f);
    decay.trigger();
    EXPECT_TRUE(decay.isActive());
    EXPECT_EQ(decay.gain(), 1.0f);
}

TEST(PercussionDecayTest, FollowsTheRecordedDecay)
{
    // Gains of the recorded slow decay, 15 ms after the key as the reference.
    struct Point
    {
        float seconds;
        float gain;
    };
    constexpr std::array<Point, 4> c_recorded{{{0.102f, 0.87f}, {0.189f, 0.67f}, {0.277f, 0.45f}, {0.321f, 0.34f}}};
    for (const auto& [seconds, gain] : c_recorded)
    {
        PercussionDecay decay{c_sampleRate};
        decay.setTime(PercussionDecay::c_slowSeconds);
        decay.trigger();
        EXPECT_NEAR(decay.advance(static_cast<size_t>(seconds * c_sampleRate)), gain, 0.02f) << seconds;
    }
}

TEST(PercussionDecayTest, TimeIsTheFallToOneOverE)
{
    for (const float seconds : {0.05f, 0.1f, 0.31f, 1.0f})
    {
        PercussionDecay decay{c_sampleRate};
        decay.setTime(seconds);
        decay.trigger();
        const auto samples = static_cast<size_t>(std::lround(seconds * c_sampleRate));
        EXPECT_NEAR(decay.advance(samples), std::exp(-1.0f), 1e-3f) << seconds;
        EXPECT_NEAR(decibel(decay.advance(2 * samples)), -59.4f, 0.1f) << seconds;
    }
}

TEST(PercussionDecayTest, FallsFasterAndFasterAndEndsAtZero)
{
    PercussionDecay decay{c_sampleRate};
    decay.trigger();
    float before = 0.0f;
    float slope = 0.0f;
    size_t blocks = 0;
    while (decay.advance(480) > 0.0f)
    {
        const float level = decibel(decay.gain());
        EXPECT_LT(level - before, slope);
        slope = level - before;
        before = level;
        ASSERT_LT(++blocks, 100u);
    }
    EXPECT_FALSE(decay.isActive());
    EXPECT_EQ(decay.gain(), 0.0f);
}

TEST(PercussionDecayTest, StepSizeDoesNotMatter)
{
    PercussionDecay fine{c_sampleRate};
    PercussionDecay coarse{c_sampleRate};
    fine.trigger();
    coarse.trigger();
    for (size_t i = 0; i < 100; ++i)
    {
        for (size_t j = 0; j < 8; ++j)
        {
            static_cast<void>(fine.advance(16));
        }
        EXPECT_NEAR(fine.gain(), coarse.advance(128), 1e-5f);
    }
}

TEST(PercussionDecayTest, NewTimeContinuesFromTheGain)
{
    PercussionDecay decay{c_sampleRate};
    decay.setTime(0.1f);
    decay.trigger();
    const float before = decay.advance(4800);
    decay.setTime(1.0f);
    EXPECT_NEAR(decay.advance(1), before, 1e-4f);
}

TEST(PercussionDecayTest, TriggerRestartsAndResetSilences)
{
    PercussionDecay decay{c_sampleRate};
    decay.trigger();
    static_cast<void>(decay.advance(4800));
    decay.trigger();
    EXPECT_EQ(decay.gain(), 1.0f);
    decay.reset();
    EXPECT_FALSE(decay.isActive());
    EXPECT_EQ(decay.advance(16), 0.0f);
}

TEST(PercussionDecayTest, AnyTimeIsSafe)
{
    for (const float seconds : {-1.0f, 0.0f, 1e6f})
    {
        PercussionDecay decay{c_sampleRate};
        decay.setTime(seconds);
        decay.trigger();
        const float gain = decay.advance(16);
        EXPECT_TRUE(std::isfinite(gain));
        EXPECT_GE(gain, 0.0f);
        EXPECT_LE(gain, 1.0f);
    }
}

}
