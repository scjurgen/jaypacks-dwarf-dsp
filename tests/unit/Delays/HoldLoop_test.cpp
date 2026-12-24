#include <gtest/gtest.h>

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <vector>

#include "dsp/Delays/HoldLoop.h"
#include "tests/unit/TestHelpers.h"

namespace jp::test
{

namespace
{
constexpr size_t c_period{100};

/// A loop with a return path of gain 1: the pass-through that Repeats 1:1 without pitch makes.
class Rig
{
  public:
    explicit Rig(const size_t delay = c_period)
        : m_loop(48000)
    {
        m_loop.jumpDelaySamples(delay);
        m_loop.reset();
    }

    float next(const float input)
    {
        const float out = m_loop.output();
        m_loop.step(input, out);
        return out;
    }

    void run(const size_t samples)
    {
        for (size_t n = 0; n < samples; ++n)
        {
            (void) next(0.0f);
        }
    }

    HoldLoop& loop()
    {
        return m_loop;
    }

  private:
    HoldLoop m_loop;
};

/// A signal that is never exactly periodic in a block, below the limiter threshold.
float material(const size_t n)
{
    return 0.4f *
           static_cast<float>(std::sin(0.37 * static_cast<double>(n)) * std::cos(0.011 * static_cast<double>(n)));
}
}

TEST(HoldLoop, ImpulseRepeatsAtTheLoopLengthAndFallsByTheFeedback)
{
    Rig rig;
    rig.loop().setFeedback(0.5f);
    rig.loop().reset();
    std::vector<float> out;
    for (size_t n = 0; n < 5 * c_period + 1; ++n)
    {
        out.push_back(rig.next(n == 0 ? 0.4f : 0.0f));
    }
    EXPECT_EQ(out[0], 0.0f);
    EXPECT_FLOAT_EQ(out[c_period], 0.4f);
    EXPECT_FLOAT_EQ(out[2 * c_period], 0.2f);
    EXPECT_FLOAT_EQ(out[3 * c_period], 0.1f);
    EXPECT_FLOAT_EQ(out[4 * c_period], 0.05f);
    for (size_t n = 1; n < out.size(); ++n)
    {
        if (n % c_period != 0)
        {
            EXPECT_EQ(out[n], 0.0f) << "sample " << n;
        }
    }
}

TEST(HoldLoop, HeldMaterialRepeatsBitForBitAfterAThousandPasses)
{
    constexpr size_t c_pass{480};
    Rig rig(c_pass);
    rig.loop().setFeedback(0.3f);
    rig.loop().setFeed(1.0f);
    rig.loop().setHold(true);
    rig.loop().reset();
    std::vector<float> original;
    for (size_t n = 0; n < c_pass; ++n)
    {
        original.push_back(material(n));
        (void) rig.next(original.back());
    }
    rig.loop().setFeed(0.0f);
    size_t position = c_pass;
    while (!rig.loop().isSettled())
    {
        (void) rig.next(0.0f);
        ++position;
    }
    ASSERT_EQ(rig.loop().feedGain(), 0.0f);
    ASSERT_EQ(rig.loop().feedbackGain(), 1.0f);
    for (size_t pass = 0; pass < 1000; ++pass)
    {
        for (size_t n = 0; n < c_pass; ++n)
        {
            const float out = rig.next(0.0f);
            ASSERT_EQ(out, original[position % c_pass]) << "pass " << pass << " sample " << n;
            ++position;
        }
    }
    std::printf("[ copycat  ] held 480 samples of material: bit exact after 1000 passes (%zu samples settling)\n",
                position - 1000 * c_pass);
}

TEST(HoldLoop, LoudHeldMaterialIsNotWornDownWhileTheFeedRampsToZero)
{
    constexpr size_t c_pass{480};
    Rig rig(c_pass);
    rig.loop().setFeed(1.0f);
    rig.loop().setHold(true);
    rig.loop().reset();
    std::vector<float> original;
    float peak = 0.0f;
    for (size_t n = 0; n < c_pass; ++n)
    {
        const float in = 0.9f * material(n) / 0.4f;
        original.push_back(HoldLoop::softLimit(in));
        peak = std::max(peak, std::abs(original.back()));
        (void) rig.next(in);
    }
    ASSERT_GT(peak, 0.7f);
    rig.loop().setFeed(0.0f);
    ASSERT_TRUE(rig.loop().frozen());
    size_t position = c_pass;
    for (size_t n = 0; n < 40 * c_pass; ++n)
    {
        const float out = rig.next(0.0f);
        ASSERT_EQ(out, original[position % c_pass]) << "sample " << position;
        ++position;
    }
    std::printf("[ copycat  ] held material peaking at %.3f is untouched through the feed ramp (40 passes)\n",
                static_cast<double>(peak));
}

TEST(HoldLoop, FeedZeroIgnoresTheInputWhileHeld)
{
    Rig rig;
    rig.loop().setFeedback(0.9f);
    rig.loop().setFeed(0.0f);
    rig.loop().setHold(true);
    rig.loop().reset();
    float largest = 0.0f;
    for (size_t n = 0; n < 5 * c_period; ++n)
    {
        largest = std::max(largest, std::abs(rig.next(n == 0 ? 0.4f : 0.0f)));
    }
    EXPECT_EQ(largest, 0.0f);
}

TEST(HoldLoop, FeedSetsTheLevelOfWhatEntersWhileHeldAndItRepeatsForever)
{
    Rig rig;
    rig.loop().setFeedback(0.1f);
    rig.loop().setFeed(0.5f);
    rig.loop().setHold(true);
    rig.loop().reset();
    std::vector<float> out;
    for (size_t n = 0; n < 10 * c_period + 1; ++n)
    {
        out.push_back(rig.next(n == 0 ? 0.4f : 0.0f));
    }
    for (size_t pass = 1; pass <= 10; ++pass)
    {
        EXPECT_FLOAT_EQ(out[pass * c_period], 0.2f) << "pass " << pass;
    }
}

TEST(HoldLoop, FeedAboveZeroKeepsAddingAndTheGuardBoundsTheLevel)
{
    Rig rig;
    rig.loop().setFeed(0.5f);
    rig.loop().setHold(true);
    rig.loop().reset();
    float largest = 0.0f;
    for (size_t n = 0; n < 200 * c_period; ++n)
    {
        largest = std::max(largest, std::abs(rig.next(n % c_period == 0 ? 0.4f : 0.0f)));
    }
    std::printf("[ copycat  ] impulse train at feed 0.5 for 200 passes: largest output %.4f\n", largest);
    EXPECT_GT(largest, HoldLoop::c_limiterThreshold);
    EXPECT_LT(largest, 1.0f);
}

TEST(HoldLoop, TheGuardIsTransparentBelowItsThreshold)
{
    for (const float x : {0.0f, 0.1f, -0.3f, 0.5f, -0.5f})
    {
        EXPECT_EQ(HoldLoop::softLimit(x), x);
    }
    EXPECT_GT(HoldLoop::softLimit(0.8f), 0.5f);
    EXPECT_LT(HoldLoop::softLimit(0.8f), 0.8f);
    EXPECT_LT(HoldLoop::softLimit(100.0f), 1.0001f);
    EXPECT_EQ(HoldLoop::softLimit(-0.9f), -HoldLoop::softLimit(0.9f));
}

TEST(HoldLoop, ReleaseGivesTheFeedbackSettingBackWhateverHappenedBefore)
{
    Rig rig;
    rig.loop().setFeedback(0.6f);
    rig.loop().reset();
    // a release before any hold changes nothing
    rig.loop().setHold(false);
    EXPECT_FLOAT_EQ(rig.loop().feedbackTarget(), 0.6f);
    // a second hold does not overwrite what is restored
    rig.loop().setHold(true);
    rig.loop().setHold(true);
    EXPECT_FLOAT_EQ(rig.loop().feedbackTarget(), 1.0f);
    rig.loop().setHold(false);
    EXPECT_FLOAT_EQ(rig.loop().feedbackTarget(), 0.6f);
    EXPECT_FLOAT_EQ(rig.loop().feedTarget(), 1.0f);
}

TEST(HoldLoop, AFeedbackSettingChangedDuringAHoldTakesEffectOnRelease)
{
    Rig rig;
    rig.loop().setFeedback(0.6f);
    rig.loop().setHold(true);
    rig.loop().setFeedback(0.25f);
    EXPECT_FLOAT_EQ(rig.loop().feedbackTarget(), 1.0f);
    rig.loop().setHold(false);
    EXPECT_FLOAT_EQ(rig.loop().feedbackTarget(), 0.25f);
    while (!rig.loop().isSettled())
    {
        (void) rig.next(0.0f);
    }
    std::vector<float> out;
    for (size_t n = 0; n < 3 * c_period + 1; ++n)
    {
        out.push_back(rig.next(n == 0 ? 0.4f : 0.0f));
    }
    EXPECT_FLOAT_EQ(out[2 * c_period] / out[c_period], 0.25f);
    EXPECT_FLOAT_EQ(out[3 * c_period] / out[2 * c_period], 0.25f);
}

TEST(HoldLoop, HoldAndFeedMoveByARampNotByAStep)
{
    Rig rig;
    rig.loop().setFeedback(0.2f);
    rig.loop().setFeed(0.0f);
    rig.loop().reset();
    float previousFeedback = rig.loop().feedbackGain();
    float previousFeed = rig.loop().feedGain();
    rig.loop().setHold(true);
    float largestFeedbackStep = 0.0f;
    float largestFeedStep = 0.0f;
    for (size_t n = 0; n < 4800; ++n)
    {
        (void) rig.next(0.1f);
        largestFeedbackStep = std::max(largestFeedbackStep, std::abs(rig.loop().feedbackGain() - previousFeedback));
        largestFeedStep = std::max(largestFeedStep, std::abs(rig.loop().feedGain() - previousFeed));
        previousFeedback = rig.loop().feedbackGain();
        previousFeed = rig.loop().feedGain();
    }
    std::printf("[ copycat  ] hold on: largest feedback step %.2e (jump 0.8), feed step %.2e (jump 1.0)\n",
                static_cast<double>(largestFeedbackStep), static_cast<double>(largestFeedStep));
    EXPECT_LT(largestFeedbackStep, 1e-3f);
    EXPECT_LT(largestFeedStep, 1.5e-3f);
    EXPECT_GT(rig.loop().feedbackGain(), 0.99f);
}

TEST(HoldLoop, ATimeChangeCrossfadesAndTheNewLoopLengthHolds)
{
    Rig rig(100);
    rig.loop().setFeedback(1.0f);
    rig.loop().reset();
    rig.loop().setDelaySamples(300);
    EXPECT_EQ(rig.loop().delaySamples(), 300u);
    rig.run(3 * MultiTapDelay<1>::c_defaultFadeSamples);
    std::vector<float> out;
    for (size_t n = 0; n < 7 * 300 + 1; ++n)
    {
        out.push_back(rig.next(n == 0 ? 0.4f : 0.0f));
    }
    for (size_t n = 1; n < out.size(); ++n)
    {
        const float expected = n % 300 == 0 ? 0.4f : 0.0f;
        EXPECT_FLOAT_EQ(out[n], expected) << "sample " << n;
    }
}

TEST(HoldLoop, ClearEmptiesTheLine)
{
    Rig rig;
    rig.loop().setFeedback(1.0f);
    rig.loop().reset();
    (void) rig.next(0.4f);
    rig.run(c_period - 1);
    EXPECT_FLOAT_EQ(rig.loop().output(), 0.4f);
    rig.loop().clear();
    EXPECT_EQ(rig.loop().output(), 0.0f);
}

TEST(HoldLoop, AClosedInputTakesNothingNewWhileTheRepeatsDieAway)
{
    Rig rig;
    rig.loop().setFeedback(0.5f);
    rig.loop().reset();
    (void) rig.next(0.4f);
    rig.run(c_period - 1);
    rig.loop().setInputOpen(false);
    rig.loop().reset(); // snaps the gains and empties the line
    for (size_t n = 0; n < 3 * c_period; ++n)
    {
        ASSERT_EQ(rig.next(0.4f), 0.0f) << n;
    }
    EXPECT_EQ(rig.loop().feedGain(), 0.0f);
    EXPECT_EQ(rig.loop().feedbackGain(), 0.5f);

    rig.loop().setInputOpen(true);
    rig.loop().reset();
    (void) rig.next(0.4f);
    rig.loop().setInputOpen(false);
    float largestStep = 0.0f;
    float last = rig.loop().feedGain();
    for (size_t n = 0; n < c_period - 1; ++n)
    {
        (void) rig.next(0.0f);
        largestStep = std::max(largestStep, std::abs(rig.loop().feedGain() - last));
        last = rig.loop().feedGain();
    }
    EXPECT_GT(largestStep, 0.0f);
    EXPECT_LT(largestStep, 2e-3f) << "a ramp, not a step";
    EXPECT_FLOAT_EQ(rig.next(0.0f), 0.4f) << "what was written before the switch comes back";
}

TEST(HoldLoop, TheInputSwitchDoesNotActDuringAHold)
{
    Rig rig;
    rig.loop().setInputOpen(false);
    rig.loop().setFeed(1.0f);
    rig.loop().setHold(true);
    rig.loop().reset();
    (void) rig.next(0.4f);
    rig.run(c_period - 1);
    EXPECT_FLOAT_EQ(rig.loop().output(), 0.4f);
    rig.loop().setHold(false);
    EXPECT_EQ(rig.loop().feedTarget(), 0.0f) << "closed again after the hold";
}

}
