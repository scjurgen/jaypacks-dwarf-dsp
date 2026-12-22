#include <gtest/gtest.h>

#include <cmath>
#include <cstddef>
#include <iostream>
#include <vector>

#include "plugins/jaystwincab/JaysTwinCabPedal.h"
#include "tests/unit/Plugins/TwinTestSignals.h"

namespace jp::test
{

namespace
{
struct Stereo
{
    std::vector<float> left;
    std::vector<float> right;
};

Stereo run(const std::vector<float>& inLeft, const std::vector<float>& inRight, const float spread,
           const float cabinet = 0.0f)
{
    JaysTwinCabPedal pedal;
    pedal.setSpread(spread);
    pedal.setCabinet(cabinet);
    pedal.reset();
    Stereo out{std::vector<float>(inLeft.size()), std::vector<float>(inLeft.size())};
    const float* ins[] = {inLeft.data(), inRight.data()};
    float* outs[] = {out.left.data(), out.right.data()};
    pedal.process(ins, outs, inLeft.size());
    return out;
}
}

TEST(JaysTwinCabPedalTest, SpreadZeroGivesEqualChannels)
{
    const auto in = twin::chord(48000, 0.25);
    const Stereo out = run(in, in, 0.0f);
    EXPECT_EQ(out.left, out.right);
}

TEST(JaysTwinCabPedalTest, TheRightSideWithCopiedTablesEqualsOneThatSolvedItsOwn)
{
    const auto in = twin::chord(4800, 0.25);
    for (const float rate : {48000.0f, 44100.0f})
    {
        JaysTwinCabPedal pedal;
        pedal.setSampleRate(rate);
        pedal.reset();
        TwinPowerCabBlock own{TwinCabinetSide::Right};
        own.setSampleRate(rate);
        own.setSpread(JaysTwinCabPedal::c_defaultSpread);
        own.reset();
        std::vector<float> left(in.size());
        std::vector<float> right(in.size());
        const float* ins[] = {in.data(), in.data()};
        float* outs[] = {left.data(), right.data()};
        pedal.process(ins, outs, in.size());
        EXPECT_EQ(pedal.getRight().getSide(), TwinCabinetSide::Right);
        for (size_t i = 0; i < in.size(); ++i)
        {
            ASSERT_EQ(right[i], own.process(in[i] * TwinCircuit::c_lineVolts)) << rate << " " << i;
        }
    }
}

TEST(JaysTwinCabPedalTest, TheSpeakersDifferButKeepTheLevel)
{
    const auto in = twin::chord(96000, 0.25);
    for (const float cabinet : {0.0f, 1.0f})
    {
        const Stereo centre = run(in, in, 0.0f, cabinet);
        const Stereo out = run(in, in, 1.0f, cabinet);
        double difference = 0.0;
        double energy = 0.0;
        for (size_t i = 48000; i < in.size(); ++i)
        {
            const double d = static_cast<double>(out.left[i] - out.right[i]);
            difference += d * d;
            energy += static_cast<double>(out.left[i]) * out.left[i];
        }
        const double centreDb = twin::rmsDb(centre.left, 48000, in.size());
        const double leftDb = twin::rmsDb(out.left, 48000, in.size()) - centreDb;
        const double rightDb = twin::rmsDb(out.right, 48000, in.size()) - centreDb;
        const double differenceDb = 10.0 * std::log10(difference / energy);
        std::cout << "[ cab      ] cabinet " << cabinet << ", spread 1: left " << leftDb << " dB, right " << rightDb
                  << " dB against spread 0, left minus right " << differenceDb << " dB\n";
        EXPECT_GT(differenceDb, -40.0) << cabinet;
        EXPECT_NEAR(leftDb, 0.0, 0.3) << cabinet;
        EXPECT_NEAR(rightDb, 0.0, 0.3) << cabinet;
    }
}

TEST(JaysTwinCabPedalTest, TheChannelsStayApart)
{
    const auto in = twin::chord(48000, 0.25);
    const std::vector<float> silence(in.size(), 0.0f);
    const Stereo leftOnly = run(in, silence, 1.0f);
    const Stereo rightOnly = run(silence, in, 1.0f);
    const Stereo both = run(in, in, 1.0f);
    for (size_t i = 0; i < in.size(); ++i)
    {
        ASSERT_LT(std::abs(leftOnly.right[i]), 1e-9f) << i;
        ASSERT_LT(std::abs(rightOnly.left[i]), 1e-9f) << i;
    }
    EXPECT_EQ(leftOnly.left, both.left);
    EXPECT_EQ(rightOnly.right, both.right);
}

TEST(JaysTwinCabPedalTest, InPlaceAndCrossedBuffersEqualSeparateOnes)
{
    const auto left = twin::chord(4800, 0.25);
    auto right = twin::chord(4800, 0.1);
    std::reverse(right.begin(), right.end());
    const Stereo separate = run(left, right, 1.0f);
    // in place
    {
        JaysTwinCabPedal pedal;
        std::vector<float> l = left;
        std::vector<float> r = right;
        const float* ins[] = {l.data(), r.data()};
        float* outs[] = {l.data(), r.data()};
        pedal.process(ins, outs, l.size());
        EXPECT_EQ(l, separate.left);
        EXPECT_EQ(r, separate.right);
    }
    // crossed: each output written into the other input's buffer
    {
        JaysTwinCabPedal pedal;
        std::vector<float> l = left;
        std::vector<float> r = right;
        const float* ins[] = {l.data(), r.data()};
        float* outs[] = {r.data(), l.data()};
        pedal.process(ins, outs, l.size());
        EXPECT_EQ(r, separate.left);
        EXPECT_EQ(l, separate.right);
    }
}

}
