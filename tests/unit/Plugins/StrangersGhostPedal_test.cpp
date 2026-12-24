#include <algorithm>
#include <array>
#include <cmath>
#include <gtest/gtest.h>
#include <memory>
#include <numeric>
#include <vector>

#include "tests/unit/TestHelpers.h"
#include "dsp/Numbers/Random.h"
#include "plugins/strangersghost/StrangersGhostPedal.h"

namespace jp::test
{

namespace
{
constexpr float c_fs{48000.0f};
using Pedal = StrangersGhostPedal;

struct Stereo
{
    std::vector<float> left;
    std::vector<float> right;

    bool operator==(const Stereo& other) const
    {
        return left == other.left && right == other.right;
    }
};

std::unique_ptr<Pedal> wetOnly()
{
    auto pedal = std::make_unique<Pedal>();
    pedal->setDry(Pedal::c_muteDb);
    pedal->setWet(0.0f);
    return pedal;
}

/// Resets the pedal (as activate() does), then runs it; `before` is called ahead of every block.
template <typename Before>
Stereo run(Pedal& pedal, const std::vector<float>& left, const std::vector<float>& right, const std::vector<float>& aux,
           Before&& before)
{
    constexpr size_t block{128};
    Stereo out{std::vector<float>(left.size()), std::vector<float>(left.size())};
    pedal.reset();
    for (size_t pos = 0; pos < left.size(); pos += block)
    {
        before(pos / block);
        const float* in[3] = {left.data() + pos, right.data() + pos, aux.data() + pos};
        float* outs[2] = {out.left.data() + pos, out.right.data() + pos};
        pedal.process(in, outs, std::min(block, left.size() - pos));
    }
    return out;
}

Stereo run(Pedal& pedal, const std::vector<float>& left, const std::vector<float>& right, const std::vector<float>& aux)
{
    return run(pedal, left, right, aux, [](size_t) {});
}

std::vector<float> noise(const size_t length, const uint64_t seed = 1)
{
    Random random(seed);
    std::vector<float> out(length);
    for (auto& x : out)
    {
        x = 0.5f * (2.0f * random.uniform() - 1.0f);
    }
    return out;
}

std::vector<float> impulse(const size_t length)
{
    std::vector<float> out(length, 0.0f);
    out[0] = 1.0f;
    return out;
}

long firstSound(const std::vector<float>& x)
{
    return static_cast<long>(std::find_if(x.begin(), x.end(), [](const float y) { return y != 0.0f; }) - x.begin());
}

constexpr size_t c_length{24000};
const std::vector<float> c_silent(c_length, 0.0f);
}

TEST(StrangersGhostPedal, AuxIsNeverInTheDrySignal)
{
    auto pedal = std::make_unique<Pedal>();
    pedal->setWet(Pedal::c_muteDb);
    for (const int point : {Pedal::c_auxPredelay, Pedal::c_auxDiffuser, Pedal::c_auxTank})
    {
        pedal->setAuxInto(static_cast<float>(point));
        const auto out = run(*pedal, c_silent, c_silent, noise(c_length));
        EXPECT_EQ(out.left, c_silent) << point;
        EXPECT_EQ(out.right, c_silent) << point;
    }
}

TEST(StrangersGhostPedal, AuxBeforeThePredelayIsTheFeed)
{
    const auto x = noise(c_length);
    auto pedal = wetOnly();
    EXPECT_TRUE(run(*pedal, c_silent, c_silent, x) == run(*pedal, x, x, c_silent));
}

TEST(StrangersGhostPedal, AuxBeforeTheDiffuserSkipsThePredelay)
{
    const auto x = noise(c_length);
    auto aux = wetOnly();
    aux->setPredelay(200.0f);
    aux->setAuxInto(Pedal::c_auxDiffuser);
    auto feed = wetOnly();
    feed->setPredelay(0.0f);
    EXPECT_TRUE(run(*aux, c_silent, c_silent, x) == run(*feed, x, x, c_silent));
}

TEST(StrangersGhostPedal, AuxIntoTheTankSkipsTheDiffuserToo)
{
    // at diffusion 0 the diffuser is a pure delay of its summed stage lengths
    const auto click = impulse(c_length);
    auto pedal = wetOnly();
    pedal->setDiffusion(0.0f);
    pedal->setPredelay(50.0f);
    pedal->setAuxInto(Pedal::c_auxDiffuser);
    const long diffused = firstSound(run(*pedal, c_silent, c_silent, click).left);
    pedal->setAuxInto(Pedal::c_auxTank);
    const long direct = firstSound(run(*pedal, c_silent, c_silent, click).left);
    size_t stages = 0;
    for (size_t i = 0; i < Pedal::c_diffuserStages; ++i)
    {
        stages += pedal->getDiffuserStageSize(i);
    }
    EXPECT_LT(direct, static_cast<long>(c_length));
    EXPECT_EQ(diffused - direct, static_cast<long>(stages));
}

TEST(StrangersGhostPedal, AuxLevelScalesAndMutes)
{
    const auto x = noise(c_length);
    for (const int point : {Pedal::c_auxPredelay, Pedal::c_auxDiffuser, Pedal::c_auxTank})
    {
        auto pedal = wetOnly();
        pedal->setAuxInto(static_cast<float>(point));
        const auto full = run(*pedal, c_silent, c_silent, x);
        pedal->setAuxLevel(-6.0f);
        const auto less = run(*pedal, c_silent, c_silent, x);
        pedal->setAuxLevel(Pedal::c_muteDb);
        EXPECT_EQ(run(*pedal, c_silent, c_silent, x).left, c_silent) << point;
        const float gain = std::pow(10.0f, -6.0f / 20.0f);
        for (size_t i = 0; i < c_length; ++i)
        {
            ASSERT_NEAR(less.left[i], gain * full.left[i], 1e-5f) << point << " " << i;
        }
    }
}

TEST(StrangersGhostPedal, AuxDoesNotDependOnInputAndFeed)
{
    const auto x = noise(c_length);
    auto pedal = wetOnly();
    const auto reference = run(*pedal, c_silent, c_silent, x);
    pedal->setInput(1.0f);
    for (const int feed : {Pedal::c_feedBoth, Pedal::c_feedLeft, Pedal::c_feedRight})
    {
        pedal->setFeed(static_cast<float>(feed));
        EXPECT_TRUE(run(*pedal, c_silent, c_silent, x) == reference) << feed;
    }
}

TEST(StrangersGhostPedal, ASilentAuxChangesNothing)
{
    const auto x = noise(c_length);
    auto pedal = wetOnly();
    const auto reference = run(*pedal, x, x, c_silent);
    for (const int point : {Pedal::c_auxDiffuser, Pedal::c_auxTank})
    {
        pedal->setAuxInto(static_cast<float>(point));
        pedal->setAuxLevel(12.0f);
        EXPECT_TRUE(run(*pedal, x, x, c_silent) == reference) << point;
    }
}

TEST(StrangersGhostPedal, ChangingTheAuxPointHasNoClick)
{
    constexpr size_t length{48000 * 3};
    constexpr size_t window{65536};
    constexpr size_t start{48000};
    std::vector<float> tone(length);
    for (size_t i = 0; i < length; ++i)
    {
        tone[i] = static_cast<float>(0.5 * std::sin(2.0 * c_pi * 237.0 * static_cast<double>(i) / c_fs));
    }
    const std::vector<float> silent(length, 0.0f);
    auto pedal = wetOnly();
    const auto out = run(*pedal, silent, silent, tone,
                         [&pedal](const size_t block)
                         {
                             if (block % 40 == 0)
                             {
                                 pedal->setAuxInto(static_cast<float>((block / 40) % 3));
                             }
                         });
    const std::vector<float> part(out.left.begin() + start, out.left.begin() + start + window);
    EXPECT_LT(highBandEnergyDb(part, 5000.0, c_fs), -70.0);
}

TEST(StrangersGhostPedal, ReverbInOffClosesTheFeedAndTheAuxAtEveryEntry)
{
    constexpr size_t length{48000};
    constexpr size_t switchBlock{40};
    constexpr size_t second{28800};
    const auto burst = noise(4800);
    std::vector<float> first(length, 0.0f);
    std::copy(burst.begin(), burst.end(), first.begin());
    auto both = first;
    std::copy(burst.begin(), burst.end(), both.begin() + second);
    std::vector<float> aux(length, 0.0f);
    std::copy(burst.begin(), burst.end(), aux.begin() + second);
    const std::vector<float> silent(length, 0.0f);

    for (const int point : {Pedal::c_auxPredelay, Pedal::c_auxDiffuser, Pedal::c_auxTank})
    {
        auto reference = wetOnly();
        reference->setAuxInto(static_cast<float>(point));
        const auto expected = run(*reference, first, first, silent);

        auto pedal = wetOnly();
        pedal->setAuxInto(static_cast<float>(point));
        const auto out = run(*pedal, both, both, aux,
                             [&](const size_t block)
                             {
                                 if (block == switchBlock)
                                 {
                                     pedal->setReverbIn(0.0f);
                                 }
                             });
        EXPECT_TRUE(out == expected) << point;
    }
}

}
