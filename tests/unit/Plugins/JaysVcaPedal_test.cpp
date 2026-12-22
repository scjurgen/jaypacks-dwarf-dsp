#include <algorithm>
#include <cmath>
#include <gtest/gtest.h>
#include <limits>
#include <memory>
#include <vector>

#include "dsp/Numbers/Random.h"
#include "plugins/jaysvca/JaysVcaPedal.h"
#include "tests/unit/TestHelpers.h"

namespace jp::test
{

namespace
{
constexpr size_t c_second{48000};

struct Stereo
{
    std::vector<float> left;
    std::vector<float> right;
};

std::vector<float> noise(const size_t length, const uint32_t seed)
{
    Random random(seed);
    std::vector<float> out(length);
    for (float& x : out)
    {
        x = 2.0f * random.uniform() - 1.0f;
    }
    return out;
}

Stereo run(JaysVcaPedal& pedal, const Stereo& in, const std::vector<float>& cv, const size_t blockSize = 128)
{
    Stereo out{std::vector<float>(cv.size()), std::vector<float>(cv.size())};
    for (size_t at = 0; at < cv.size(); at += blockSize)
    {
        const size_t n = std::min(blockSize, cv.size() - at);
        const float* const inputs[3]{in.left.data() + at, in.right.data() + at, cv.data() + at};
        float* const outputs[2]{out.left.data() + at, out.right.data() + at};
        pedal.process(inputs, outputs, n);
    }
    return out;
}

/// The settled gain in dB of a pedal for a constant CV.
float gainDbAt(JaysVcaPedal& pedal, const float volts)
{
    const std::vector<float> ones(c_second, 1.0f);
    static_cast<void>(run(pedal, {ones, ones}, std::vector<float>(c_second, volts)));
    return pedal.getGainDb();
}
}

TEST(JaysVcaPedal, WithoutACvTheSignalPassesBitForBit)
{
    auto pedal = std::make_unique<JaysVcaPedal>();
    const Stereo in{noise(c_second, 1u), noise(c_second, 2u)};
    const Stereo out = run(*pedal, in, std::vector<float>(c_second, 0.0f));
    EXPECT_EQ(out.left, in.left);
    EXPECT_EQ(out.right, in.right);
}

TEST(JaysVcaPedal, TheDefaultsDropByWhatJaysCompReduces)
{
    auto pedal = std::make_unique<JaysVcaPedal>();
    for (const float volts : {0.0f, 1.0f, 2.5f, 5.0f, 7.5f, 10.0f})
    {
        // Jays Comp's Gain Red: 10 V = 30 dB
        EXPECT_NEAR(gainDbAt(*pedal, volts), -3.0f * volts, 1e-3f) << volts;
    }
    const std::vector<float> ones(c_second, 1.0f);
    const Stereo out = run(*pedal, {ones, ones}, std::vector<float>(c_second, 5.0f));
    EXPECT_NEAR(out.left.back(), std::pow(10.0f, -15.0f / 20.0f), 1e-5f);
    EXPECT_EQ(out.right.back(), out.left.back());
}

TEST(JaysVcaPedal, TheCurveGoesThroughItsThreeGains)
{
    auto pedal = std::make_unique<JaysVcaPedal>();
    pedal->setStart(-40.0f);
    pedal->setMid(-6.0f);
    pedal->setEnd(6.0f);
    pedal->reset();
    EXPECT_NEAR(gainDbAt(*pedal, 0.0f), -40.0f, 1e-3f);
    EXPECT_NEAR(gainDbAt(*pedal, 5.0f), -6.0f, 1e-3f);
    EXPECT_NEAR(gainDbAt(*pedal, 10.0f), 6.0f, 1e-3f);
}

TEST(JaysVcaPedal, TheCvEndsPickTheRangeAndMayBeReversed)
{
    auto pedal = std::make_unique<JaysVcaPedal>();
    pedal->setCvStart(2.0f);
    pedal->setCvEnd(6.0f);
    pedal->reset();
    EXPECT_NEAR(gainDbAt(*pedal, 1.0f), 0.0f, 1e-3f);
    EXPECT_NEAR(gainDbAt(*pedal, 4.0f), -15.0f, 1e-3f);
    EXPECT_NEAR(gainDbAt(*pedal, 9.0f), -30.0f, 1e-3f);
    pedal->setCvStart(10.0f);
    pedal->setCvEnd(0.0f);
    pedal->reset();
    EXPECT_NEAR(gainDbAt(*pedal, 10.0f), 0.0f, 1e-3f);
    EXPECT_NEAR(gainDbAt(*pedal, 0.0f), -30.0f, 1e-3f);
    // equal ends switch between Start and End instead of dividing by 0
    pedal->setCvStart(5.0f);
    pedal->setCvEnd(5.0f);
    pedal->reset();
    EXPECT_NEAR(gainDbAt(*pedal, 4.9f), 0.0f, 1e-3f);
    EXPECT_NEAR(gainDbAt(*pedal, 5.1f), -30.0f, 1e-3f);
}

TEST(JaysVcaPedal, ACvOutsideTheRangeOrNotANumberIsClamped)
{
    auto pedal = std::make_unique<JaysVcaPedal>();
    EXPECT_NEAR(gainDbAt(*pedal, -5.0f), 0.0f, 1e-3f);
    EXPECT_NEAR(gainDbAt(*pedal, 50.0f), -30.0f, 1e-3f);
    EXPECT_NEAR(gainDbAt(*pedal, std::numeric_limits<float>::quiet_NaN()), 0.0f, 1e-3f);
}

TEST(JaysVcaPedal, MinusSixtyIsSilence)
{
    auto pedal = std::make_unique<JaysVcaPedal>();
    pedal->setStart(-60.0f);
    pedal->reset();
    const Stereo in{noise(c_second, 1u), noise(c_second, 2u)};
    const Stereo out = run(*pedal, in, std::vector<float>(c_second, 0.0f));
    EXPECT_EQ(out.left, std::vector<float>(c_second, 0.0f));
    EXPECT_EQ(out.right, std::vector<float>(c_second, 0.0f));
}

TEST(JaysVcaPedal, SmoothIsTheTimeConstantOfTheGainBothWays)
{
    auto pedal = std::make_unique<JaysVcaPedal>();
    pedal->setSmooth(100.0f);
    pedal->reset();
    const std::vector<float> ones(4800, 1.0f);
    static_cast<void>(run(*pedal, {ones, ones}, std::vector<float>(4800, 10.0f)));
    // after one time constant 1 - 1/e of the 30 dB
    EXPECT_NEAR(pedal->getGainDb(), -30.0f * (1.0f - std::exp(-1.0f)), 0.05f);
    static_cast<void>(gainDbAt(*pedal, 10.0f));
    static_cast<void>(run(*pedal, {ones, ones}, std::vector<float>(4800, 0.0f)));
    EXPECT_NEAR(pedal->getGainDb(), -30.0f * std::exp(-1.0f), 0.05f);
}

TEST(JaysVcaPedal, KnobJumpsDoNotStep)
{
    auto pedal = std::make_unique<JaysVcaPedal>();
    const std::vector<float> ones(c_second / 2, 1.0f);
    const std::vector<float> cv(c_second / 2, 5.0f);
    float previous = run(*pedal, {ones, ones}, cv).left.back();
    for (const auto& jump : {+[](JaysVcaPedal& p) { p.setMid(0.0f); }, +[](JaysVcaPedal& p) { p.setStart(-60.0f); },
                             +[](JaysVcaPedal& p) { p.setEnd(12.0f); }, +[](JaysVcaPedal& p) { p.setCvStart(4.5f); },
                             +[](JaysVcaPedal& p) { p.setCvEnd(5.5f); }})
    {
        jump(*pedal);
        for (const float y : run(*pedal, {ones, ones}, cv).left)
        {
            EXPECT_LT(std::abs(y - previous), 0.02f);
            previous = y;
        }
    }
}

TEST(JaysVcaPedal, TheOutputDoesNotDependOnTheBlockSizeAndWorksInPlace)
{
    const Stereo in{noise(c_second, 1u), noise(c_second, 2u)};
    std::vector<float> cv = noise(c_second, 3u);
    for (float& volts : cv)
    {
        volts = 5.0f + 5.0f * volts;
    }
    auto whole = std::make_unique<JaysVcaPedal>();
    auto small = std::make_unique<JaysVcaPedal>();
    const Stereo reference = run(*whole, in, cv, c_second);
    EXPECT_EQ(run(*small, in, cv, 7).left, reference.left);
    auto inPlace = std::make_unique<JaysVcaPedal>();
    Stereo buffer = in;
    const float* const inputs[3]{buffer.left.data(), buffer.right.data(), cv.data()};
    float* const outputs[2]{buffer.left.data(), buffer.right.data()};
    inPlace->process(inputs, outputs, c_second);
    EXPECT_EQ(buffer.left, reference.left);
    EXPECT_EQ(buffer.right, reference.right);
}

}
