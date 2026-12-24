#include <gtest/gtest.h>

#include <algorithm>
#include <cmath>
#include <cstddef>
#include <cstdio>
#include <vector>

#include "dsp/Sampler/RoundRobinVoices.h"

namespace jp::test
{

namespace
{
StereoSound constant(const float value, const size_t frames = 48000, const float rate = 48000.0f)
{
    return StereoSound{rate, std::vector<float>(frames, value), std::vector<float>(frames, -value)};
}

struct Output
{
    std::vector<float> left;
    std::vector<float> right;
};

template <typename Player>
Output render(Player& player, const size_t count)
{
    Output out{std::vector<float>(count, 0.0f), std::vector<float>(count, 0.0f)};
    for (size_t i = 0; i < count; ++i)
    {
        player.process(out.left[i], out.right[i]);
    }
    return out;
}

/// The first sample of a fresh take.
template <typename Player>
float hit(Player& player, const size_t bank)
{
    player.clear();
    player.trigger(bank, 1.0f);
    return render(player, 1).left[0];
}
}

TEST(RoundRobinVoices, TheTakesOfABankComeInTurn)
{
    RoundRobinVoices<2, 4> player;
    player.setSampleRate(48000.0f);
    for (const float value : {0.1f, 0.2f, 0.3f, 0.4f})
    {
        player.addTake(0, constant(value));
        player.addTake(1, constant(-value));
    }
    for (const float expected : {0.1f, 0.2f, 0.3f, 0.4f, 0.1f})
    {
        EXPECT_EQ(hit(player, 0), expected);
    }
    // every bank counts for itself
    EXPECT_EQ(hit(player, 1), -0.1f);
    EXPECT_EQ(hit(player, 0), 0.2f);
    player.restartOrder();
    EXPECT_EQ(hit(player, 0), 0.1f);
}

TEST(RoundRobinVoices, AtTheSameRateEverySampleIsUnchanged)
{
    StereoSound ramp{48000.0f, {}, {}};
    for (int i = 0; i < 1000; ++i)
    {
        ramp.left.push_back(0.001f * static_cast<float>(i) - 0.5f);
        ramp.right.push_back(std::sin(0.3f * static_cast<float>(i)));
    }
    const StereoSound expected = ramp;
    RoundRobinVoices<1, 4> player;
    player.setSampleRate(48000.0f);
    player.addTake(0, ramp);
    player.trigger(0, 1.0f);
    const Output out = render(player, 1100);
    for (size_t i = 0; i < 1100; ++i)
    {
        ASSERT_EQ(out.left[i], i < 1000 ? expected.left[i] : 0.0f) << i;
        ASSERT_EQ(out.right[i], i < 1000 ? expected.right[i] : 0.0f) << i;
    }
    EXPECT_EQ(player.sounding(), 0u);
}

TEST(RoundRobinVoices, AnotherRateKeepsPitchAndLength)
{
    for (const float rate : {44100.0f, 96000.0f})
    {
        StereoSound sine{48000.0f, {}, {}};
        for (int i = 0; i < 4800; ++i)
        {
            sine.left.push_back(static_cast<float>(std::sin(2.0 * M_PI * 500.0 * i / 48000.0)));
        }
        sine.right = sine.left;
        RoundRobinVoices<1, 4> player;
        player.setSampleRate(rate);
        player.addTake(0, sine);
        player.trigger(0, 1.0f);
        const Output out = render(player, static_cast<size_t>(0.2f * rate));
        const auto length = static_cast<size_t>(std::ceil(0.1 * static_cast<double>(rate)));
        float worst = 0.0f;
        for (size_t i = 2; i + 4 < length; ++i)
        {
            const auto ideal = static_cast<float>(std::sin(2.0 * M_PI * 500.0 * static_cast<double>(i) / rate));
            worst = std::max(worst, std::abs(out.left[i] - ideal));
        }
        std::printf("[ voices   ] 500 Hz sine played at %.0f Hz: at most %.2e off\n", rate, worst);
        EXPECT_LT(worst, 2e-4f);
        for (size_t i = length + 1; i < out.left.size(); ++i)
        {
            ASSERT_EQ(out.left[i], 0.0f) << i;
        }
    }
}

TEST(RoundRobinVoices, TakesRingOutOverEachOther)
{
    RoundRobinVoices<1, 4> player;
    player.setSampleRate(48000.0f);
    player.addTake(0, constant(0.1f, 100));
    player.trigger(0, 1.0f);
    render(player, 50);
    player.trigger(0, 0.5f);
    const Output out = render(player, 120);
    EXPECT_FLOAT_EQ(out.left[0], 0.15f);
    EXPECT_FLOAT_EQ(out.left[60], 0.05f);
    EXPECT_EQ(out.left[110], 0.0f);
}

TEST(RoundRobinVoices, OneTooManyFadesTheOldestWithoutAStep)
{
    RoundRobinVoices<1, 2> player;
    player.setSampleRate(48000.0f);
    player.addTake(0, constant(1.0f));
    player.trigger(0, 0.1f);
    player.trigger(0, 0.2f);
    render(player, 100);
    player.trigger(0, 0.4f);
    const Output out = render(player, 300);
    EXPECT_FLOAT_EQ(out.left[0], 0.7f); // the old one still at full level
    for (size_t i = 1; i < out.left.size(); ++i)
    {
        EXPECT_LE(std::abs(out.left[i] - out.left[i - 1]), 0.1f / 96.0f + 1e-6f) << i;
    }
    EXPECT_FLOAT_EQ(out.left[200], 0.6f);
    EXPECT_EQ(player.sounding(), 2u);
}

TEST(RoundRobinVoices, TriggersFasterThanTheFadeStayWithinTheSpares)
{
    RoundRobinVoices<1, 2> player;
    player.setSampleRate(48000.0f);
    player.addTake(0, constant(0.1f));
    for (int i = 0; i < 100; ++i)
    {
        player.trigger(0, 1.0f);
        const Output out = render(player, 1);
        EXPECT_LE(out.left[0], 0.4f + 1e-6f);
    }
    EXPECT_LE(player.sounding(), 4u);
}

TEST(RoundRobinVoices, AnEmptyOrUnknownBankIsSilent)
{
    RoundRobinVoices<2, 2> player;
    player.setSampleRate(48000.0f);
    player.addTake(0, constant(0.5f));
    player.trigger(1, 1.0f);
    player.trigger(7, 1.0f);
    EXPECT_EQ(player.sounding(), 0u);
    player.trigger(0, 1.0f);
    player.clear();
    EXPECT_EQ(render(player, 10).left[0], 0.0f);
}

}
