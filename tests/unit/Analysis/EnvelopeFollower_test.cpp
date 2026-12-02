#include <cmath>
#include <gtest/gtest.h>
#include <iostream>

#include "dsp/Analysis/EnvelopeFollower.h"

namespace jp::test
{

namespace
{
/// Samples a step to 1 needs until the envelope is within `rangeDb` of it (the distance has shrunk to
/// 10^(-rangeDb / 20)), counted from the first sample of the step.
template <size_t DBRange>
size_t stepSamples(PeakEnvelopeFollower<DBRange>& follower, const double rangeDb)
{
    const double goal = 1.0 - std::pow(10.0, -rangeDb / 20.0);
    for (size_t n = 1; n < 1000000; ++n)
    {
        if (static_cast<double>(follower.process(1.0f)) >= goal)
        {
            return n;
        }
    }
    return 0;
}
}

TEST(PeakEnvelopeFollower, AttackIsTheTimeToCloseTheRangeInDecibels)
{
    for (const float sampleRate : {44100.0f, 48000.0f, 96000.0f})
    {
        PeakEnvelopeFollower<12> follower;
        follower.setSampleRate(sampleRate);
        follower.setAttackMs(20.0f);
        const auto samples = static_cast<double>(stepSamples(follower, 12.0));
        const double expected = 20.0 * sampleRate / 1000.0;
        std::cout << "[ envelope ] attack 20 ms at " << sampleRate << " Hz: " << samples << " samples (expected "
                  << expected << ")\n";
        EXPECT_NEAR(samples, expected, 1.0);
    }
}

TEST(PeakEnvelopeFollower, ReleaseIsTheTimeToFallByTheRange)
{
    for (const float releaseMs : {50.0f, 200.0f})
    {
        PeakEnvelopeFollower<12> follower;
        follower.setSampleRate(48000.0f);
        follower.setReleaseMs(releaseMs);
        follower.setAttackMs(1.0f);
        for (size_t i = 0; i < 4800; ++i)
        {
            static_cast<void>(follower.process(1.0f));
        }
        EXPECT_NEAR(follower.getEnvelope(), 1.0f, 2e-6f);
        // falling toward silence: fallen by 12 dB (to 0.251) after the release time
        size_t samples = 0;
        while (follower.process(0.0f) > std::pow(10.0f, -12.0f / 20.0f) && samples < 1000000)
        {
            ++samples;
        }
        // float arithmetic in the factor and the state: within 3 samples of 2400 or 9600
        EXPECT_NEAR(static_cast<double>(samples + 1), static_cast<double>(releaseMs) * 48.0, 3.0) << releaseMs;
    }
}

TEST(PeakEnvelopeFollower, TheRangeSetsTheTimeConstant)
{
    // the same time means a slower exponential for a smaller range: 60 dB in 100 ms is 12 dB in 20 ms
    PeakEnvelopeFollower<60> wide;
    PeakEnvelopeFollower<12> narrow;
    wide.setAttackMs(100.0f);
    narrow.setAttackMs(20.0f);
    EXPECT_NEAR(wide.getAttackFactor(), narrow.getAttackFactor(), 1e-6f);
}

TEST(PeakEnvelopeFollower, NeverOvershootsAndFollowsTheMagnitude)
{
    PeakEnvelopeFollower<12> follower;
    follower.setAttackMs(5.0f);
    follower.setReleaseMs(50.0f);
    float peak = 0.0f;
    for (size_t i = 0; i < 48000; ++i)
    {
        const float x = 0.5f * std::sin(0.05f * static_cast<float>(i));
        const float e = follower.process(x);
        peak = std::max(peak, e);
        EXPECT_GE(e, 0.0f);
    }
    EXPECT_LE(peak, 0.5f);
    EXPECT_GT(peak, 0.4f);
    follower.reset();
    EXPECT_EQ(follower.getEnvelope(), 0.0f);
}

TEST(PeakEnvelopeFollower, TimesBelowOneSampleAreClamped)
{
    PeakEnvelopeFollower<12> follower;
    follower.setAttackMs(0.0f);
    follower.setReleaseMs(-3.0f);
    EXPECT_TRUE(std::isfinite(follower.getAttackFactor()));
    EXPECT_NEAR(follower.getAttackFactor(), std::pow(10.0f, -12.0f / 20.0f), 1e-6f);
    EXPECT_NEAR(follower.getReleaseFactor(), follower.getAttackFactor(), 1e-6f);
}

}
