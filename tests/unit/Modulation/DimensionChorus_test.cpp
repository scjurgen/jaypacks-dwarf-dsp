#include <algorithm>
#include <array>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <vector>

#include "gtest/gtest.h"

#include "dsp/Modulation/DimensionChorus.h"
#include "dsp/Numbers/Random.h"

namespace jp::test
{

namespace
{
constexpr float c_sampleRate{48000.0f};
const float c_wetGain{std::pow(10.0f, DimensionChorus::c_wetGainDb / 20.0f)};

DimensionChorus make(const float speedHz, const float depthMs, const float sampleRate = c_sampleRate)
{
    DimensionChorus chorus{sampleRate};
    chorus.setSpeedHz(speedHz);
    chorus.setDepthMs(depthMs);
    return chorus;
}

struct Stereo
{
    std::vector<float> left;
    std::vector<float> right;
};

Stereo run(DimensionChorus& chorus, const std::vector<float>& inLeft, const std::vector<float>& inRight)
{
    Stereo out;
    for (size_t i = 0; i < inLeft.size(); ++i)
    {
        const auto [l, r] = chorus.step(inLeft[i], inRight[i]);
        out.left.push_back(l);
        out.right.push_back(r);
    }
    return out;
}

std::vector<float> noise(const size_t length, const uint32_t seed)
{
    Random random{seed};
    std::vector<float> x(length);
    for (float& v : x)
    {
        v = 0.5f * (2.0f * random.uniform() - 1.0f);
    }
    return x;
}

std::vector<float> impulse(const size_t length)
{
    std::vector<float> x(length, 0.0f);
    x[0] = 1.0f;
    return x;
}

double rms(const std::vector<float>& x, const size_t from)
{
    double sum = 0.0;
    for (size_t i = from; i < x.size(); ++i)
    {
        sum += static_cast<double>(x[i]) * static_cast<double>(x[i]);
    }
    return std::sqrt(sum / static_cast<double>(x.size() - from));
}

double correlation(const std::vector<float>& a, const std::vector<float>& b, const size_t from)
{
    double ab = 0.0;
    for (size_t i = from; i < a.size(); ++i)
    {
        ab += static_cast<double>(a[i]) * static_cast<double>(b[i]);
    }
    return ab / (rms(a, from) * rms(b, from) * static_cast<double>(a.size() - from));
}

size_t peakAfterStart(const std::vector<float>& x)
{
    size_t at = 1;
    for (size_t i = 1; i < x.size(); ++i)
    {
        at = std::abs(x[i]) > std::abs(x[at]) ? i : at;
    }
    return at;
}
}

TEST(DimensionChorusTest, DepthZeroIsOffBitForBit)
{
    DimensionChorus chorus = make(1.0f, 0.0f);
    const std::vector<float> left = noise(20000, 3);
    const std::vector<float> right = noise(20000, 4);
    const Stereo out = run(chorus, left, right);
    EXPECT_EQ(out.left, left);
    EXPECT_EQ(out.right, right);
}

TEST(DimensionChorusTest, DelaysFollowOneTriangleInAntiphase)
{
    // 1 Hz, 3 ms: the delay moves 12 ms per second, 0.00025 ms per sample, up on one side and down on the other
    DimensionChorus chorus = make(1.0f, 3.0f);
    std::array<float, 2> low{1e9f, 1e9f};
    std::array<float, 2> high{-1e9f, -1e9f};
    float last = DimensionChorus::c_baseDelayMs[0];
    size_t steep = 0;
    const size_t samples = 4 * static_cast<size_t>(c_sampleRate);
    for (size_t i = 0; i < samples; ++i)
    {
        static_cast<void>(chorus.step(0.0f, 0.0f));
        const float left = chorus.getTapDelayMs(0);
        const float right = chorus.getTapDelayMs(1);
        EXPECT_NEAR((left - DimensionChorus::c_baseDelayMs[0]) + (right - DimensionChorus::c_baseDelayMs[1]), 0.0f,
                    1e-5f);
        steep += std::abs(std::abs(left - last) - 0.00025f) < 0.00001f ? 1 : 0;
        last = left;
        for (size_t side = 0; side < 2; ++side)
        {
            const float d = chorus.getTapDelayMs(side);
            low[side] = std::min(low[side], d);
            high[side] = std::max(high[side], d);
        }
    }
    for (size_t side = 0; side < 2; ++side)
    {
        EXPECT_NEAR(low[side], DimensionChorus::c_baseDelayMs[side] - 3.0f, 0.01f) << side;
        EXPECT_NEAR(high[side], DimensionChorus::c_baseDelayMs[side] + 3.0f, 0.01f) << side;
    }
    EXPECT_GT(steep, samples * 99 / 100); // a triangle: the same slope nearly everywhere
}

TEST(DimensionChorusTest, AnInputArrivesOnItsSideAndInvertedOnTheOther)
{
    for (const size_t side : {0u, 1u})
    {
        DimensionChorus chorus = make(0.0f, 1.0f);
        const std::vector<float> silent(4800, 0.0f);
        const Stereo out = side == 0 ? run(chorus, impulse(4800), silent) : run(chorus, silent, impulse(4800));
        const std::vector<float>& own = side == 0 ? out.left : out.right;
        const std::vector<float>& other = side == 0 ? out.right : out.left;
        const auto delay = static_cast<size_t>(DimensionChorus::c_baseDelayMs[side] * 48.0f);
        EXPECT_EQ(peakAfterStart(own), delay);
        EXPECT_EQ(peakAfterStart(other), delay);
        EXPECT_NEAR(own[delay], c_wetGain, 1e-4f); // as it is
        EXPECT_LT(other[delay], -0.9f * c_wetGain);
        EXPECT_EQ(other[0], 0.0f);
    }
}

TEST(DimensionChorusTest, OnlyTheCrossPathIsHighPassed)
{
    // a constant: its own side adds it at the wet gain, the cross path blocks it
    DimensionChorus chorus = make(0.0f, 1.0f);
    const Stereo out = run(chorus, std::vector<float>(9600, 0.25f), std::vector<float>(9600, 0.0f));
    EXPECT_NEAR(out.left.back(), 0.25f * (1.0f + c_wetGain), 1e-4f);
    EXPECT_NEAR(out.right.back(), 0.0f, 1e-4f);
}

TEST(DimensionChorusTest, NothingGoesBackIntoADelay)
{
    DimensionChorus chorus = make(1.0f, 3.0f);
    const std::vector<float> silent(9600, 0.0f);
    const Stereo out = run(chorus, impulse(9600), silent);
    for (size_t i = 2000; i < 9600; ++i) // past the longest delay and the filter's decay
    {
        EXPECT_NEAR(out.left[i], 0.0f, 1e-6f) << i;
        EXPECT_NEAR(out.right[i], 0.0f, 1e-6f) << i;
    }
}

TEST(DimensionChorusTest, AMonoSourceComesOutWideAndFoldsBackToTheInput)
{
    DimensionChorus chorus = make(0.6f, 3.0f);
    const std::vector<float> in = noise(10 * static_cast<size_t>(c_sampleRate), 9);
    const Stereo out = run(chorus, in, in);
    const auto from = static_cast<size_t>(c_sampleRate);
    EXPECT_LT(correlation(out.left, out.right, from), 0.0);
    std::vector<float> mono(in.size());
    for (size_t i = 0; i < in.size(); ++i)
    {
        mono[i] = 0.5f * (out.left[i] + out.right[i]);
    }
    EXPECT_GT(correlation(mono, in, from), 0.95);
    for (const auto* channel : {&out.left, &out.right})
    {
        const double gainDb = 20.0 * std::log10(rms(*channel, from) / rms(in, from));
        EXPECT_GT(gainDb, 3.0);
        EXPECT_LT(gainDb, 5.0);
    }
}

TEST(DimensionChorusTest, WetLevelRisesOverTheFirstQuarterMillisecond)
{
    const std::vector<float> in = noise(20000, 21);
    const auto wetRms = [&in](const float depthMs)
    {
        DimensionChorus chorus = make(0.0f, depthMs);
        const Stereo out = run(chorus, in, in);
        std::vector<float> wet(in.size());
        for (size_t i = 0; i < in.size(); ++i)
        {
            wet[i] = out.left[i] - in[i];
        }
        return rms(wet, 2000);
    };
    EXPECT_EQ(wetRms(0.0f), 0.0);
    EXPECT_NEAR(wetRms(0.125f) / wetRms(0.25f), 0.5, 0.01);
    EXPECT_NEAR(wetRms(1.0f) / wetRms(0.25f), 1.0, 0.01);
}

TEST(DimensionChorusTest, ResetClearsTheDelayLines)
{
    DimensionChorus chorus = make(1.0f, 3.0f);
    static_cast<void>(run(chorus, noise(9600, 4), noise(9600, 5)));
    chorus.reset();
    for (int i = 0; i < 2000; ++i)
    {
        const auto [l, r] = chorus.step(0.0f, 0.0f);
        EXPECT_EQ(l, 0.0f);
        EXPECT_EQ(r, 0.0f);
    }
}

TEST(DimensionChorusTest, DelaysInMillisecondsHoldAtOtherSampleRates)
{
    for (const float fs : {44100.0f, 96000.0f, 192000.0f})
    {
        DimensionChorus chorus = make(0.0f, 0.25f, fs);
        const auto length = static_cast<size_t>(0.02f * fs);
        const Stereo out = run(chorus, impulse(length), std::vector<float>(length, 0.0f));
        const size_t at = peakAfterStart(out.left);
        EXPECT_NEAR(static_cast<double>(at) / static_cast<double>(fs) * 1000.0, 9.0, 0.05) << fs;
    }
}

TEST(DimensionChorusTest, ParametersAreClamped)
{
    DimensionChorus chorus = make(100.0f, 100.0f);
    for (const float x : noise(5000, 2))
    {
        const auto [l, r] = chorus.step(x, x);
        EXPECT_TRUE(std::isfinite(l) && std::isfinite(r));
        EXPECT_LE(chorus.getTapDelayMs(0), DimensionChorus::c_baseDelayMs[0] + DimensionChorus::c_maxDepthMs + 1e-4f);
    }
}

TEST(DimensionChorusTest, ANewSampleRateKeepsTheSpeedAndClearsTheLines)
{
    DimensionChorus chorus = make(1.0f, 3.0f);
    static_cast<void>(run(chorus, noise(9600, 4), noise(9600, 5)));
    chorus.setSampleRate(96000.0f);
    chorus.setDepthMs(3.0f);
    float highest = 0.0f;
    for (int i = 0; i < 24000; ++i) // a quarter cycle at 1 Hz
    {
        const auto [l, r] = chorus.step(0.0f, 0.0f);
        EXPECT_EQ(l, 0.0f);
        EXPECT_EQ(r, 0.0f);
        highest = std::max(highest, chorus.getTapDelayMs(0));
    }
    EXPECT_NEAR(highest, DimensionChorus::c_baseDelayMs[0] + 3.0f, 0.01f);
}

}
