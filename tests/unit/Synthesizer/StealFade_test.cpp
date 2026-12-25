#include <algorithm>
#include <array>
#include <cmath>
#include <gtest/gtest.h>
#include <vector>

#include "dsp/Synthesizer/StealFade.h"

namespace jp::test
{

namespace
{
constexpr size_t c_block{16};
constexpr size_t c_fade{64};
using Fade = StealFade<c_block, c_fade>;

/// A voice that plays a constant on both sides.
void addConstant(Fade& fade, const float left, const float right)
{
    fade.add(
        [left, right](float* l, float* r)
        {
            std::fill_n(l, c_block, left);
            std::fill_n(r, c_block, right);
        });
}

struct Stereo
{
    std::vector<float> left;
    std::vector<float> right;
};

Stereo play(Fade& fade, const size_t blocks)
{
    Stereo out{std::vector<float>(blocks * c_block), std::vector<float>(blocks * c_block)};
    for (size_t block = 0; block < blocks; ++block)
    {
        fade.play(out.left.data() + block * c_block, out.right.data() + block * c_block);
    }
    return out;
}
}

TEST(StealFade, StartsAtFullLevelAndFallsSmoothlyToZero)
{
    Fade fade;
    EXPECT_FALSE(fade.isActive());
    addConstant(fade, 1.0f, -0.5f);
    EXPECT_TRUE(fade.isActive());
    const auto out = play(fade, 6);
    EXPECT_FALSE(fade.isActive());
    EXPECT_FLOAT_EQ(out.left[0], 1.0f);
    EXPECT_FLOAT_EQ(out.right[0], -0.5f);
    EXPECT_NEAR(out.left[c_fade / 2], 0.5f, 1e-6f);
    EXPECT_LT(out.left[c_fade - 1], 1e-3f);
    for (size_t i = 1; i < c_fade; ++i)
    {
        EXPECT_LE(out.left[i], out.left[i - 1]) << i;
        EXPECT_FLOAT_EQ(out.right[i], -0.5f * out.left[i]) << i;
    }
    EXPECT_TRUE(std::all_of(out.left.begin() + c_fade, out.left.end(), [](const float v) { return v == 0.0f; }));
}

TEST(StealFade, TakesTheBlocksOfTheVoiceInOrder)
{
    Fade fade;
    float counter = 0.0f;
    fade.add(
        [&counter](float* l, float* r)
        {
            for (size_t i = 0; i < c_block; ++i)
            {
                l[i] = r[i] = ++counter;
            }
        });
    EXPECT_FLOAT_EQ(counter, static_cast<float>(c_fade));
    Fade unity;
    addConstant(unity, 1.0f, 1.0f);
    const auto out = play(fade, 4);
    const auto gain = play(unity, 4);
    for (size_t i = 0; i < c_fade; ++i)
    {
        EXPECT_NEAR(out.left[i], static_cast<float>(i + 1) * gain.left[i], 1e-5f) << i;
    }
}

TEST(StealFade, FadesThatOverlapAddUpAlsoAroundTheEndOfTheBuffer)
{
    Fade single;
    addConstant(single, 1.0f, 1.0f);
    const auto one = play(single, 4);
    for (const size_t offset : {0u, 1u, 3u})
    {
        Fade fade;
        addConstant(fade, 1.0f, 1.0f);
        std::vector<float> out = play(fade, offset).left;
        addConstant(fade, 0.25f, 0.25f);
        const auto rest = play(fade, 5).left;
        out.insert(out.end(), rest.begin(), rest.end());
        for (size_t i = 0; i < out.size(); ++i)
        {
            const size_t second = offset * c_block;
            const float expected = (i < c_fade ? one.left[i] : 0.0f) +
                                   (i >= second && i < second + c_fade ? 0.25f * one.left[i - second] : 0.0f);
            EXPECT_NEAR(out[i], expected, 1e-6f) << "offset " << offset << ", sample " << i;
        }
        EXPECT_FALSE(fade.isActive());
    }
}

TEST(StealFade, AddsToWhatIsThereAndResetForgetsTheFade)
{
    Fade fade;
    addConstant(fade, 1.0f, 1.0f);
    std::array<float, c_block> left;
    std::array<float, c_block> right;
    left.fill(2.0f);
    right.fill(3.0f);
    fade.play(left.data(), right.data());
    EXPECT_FLOAT_EQ(left[0], 3.0f);
    EXPECT_FLOAT_EQ(right[0], 4.0f);
    fade.reset();
    EXPECT_FALSE(fade.isActive());
    const auto out = play(fade, 5);
    EXPECT_TRUE(std::all_of(out.left.begin(), out.left.end(), [](const float v) { return v == 0.0f; }));
}

}
