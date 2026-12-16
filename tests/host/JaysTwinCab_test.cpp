// Integration tests of jaystwincab through the built LV2 binary (<build>/lv2/jaypacks-jaystwincab.lv2): the TTL
// agrees with the pedal's constants, Level and Spread swept and jumped have no clicks on either channel, the two
// channels stay apart (also with the host's in-place buffers), Spread 0 gives equal channels, and no subnormal output
// in a decaying tail.

#include <algorithm>
#include <cmath>
#include <gtest/gtest.h>
#include <iostream>
#include <memory>
#include <string>
#include <utility>
#include <vector>

#include "TwinHostHelpers.h"
#include "plugins/jaystwincab/JaysTwinCabPedal.h"
#include "tests/unit/Plugins/TwinTestSignals.h"

namespace jp::host
{

class JaysTwinCab : public ::testing::Test
{
  protected:
    static void SetUpTestSuite()
    {
        s_plugin = std::make_unique<twin::LoadedBundle>("jaystwincab");
    }

    static void TearDownTestSuite()
    {
        s_plugin.reset();
    }

    static std::unique_ptr<twin::LoadedBundle> s_plugin;
};

std::unique_ptr<twin::LoadedBundle> JaysTwinCab::s_plugin;

TEST_F(JaysTwinCab, TtlDefaultsAreThePedalDefaults)
{
    using P = JaysTwinCabPedal;
    twin::expectTtlDefaults(
        s_plugin->bundle,
        {{"level", P::c_defaultLevel}, {"cabinet", P::c_defaultCabinet}, {"spread", P::c_defaultSpread}});
}

TEST_F(JaysTwinCab, LevelAndSpreadSweepsHaveNoClicks)
{
    // a 237 Hz sine at the line level of Jays TwinPreamp's defaults, a quieter one on the right
    const std::vector<std::vector<float>> input{twin::sine(237.0, 0.25, 48000 * 3), twin::sine(237.0, 0.1, 48000 * 3)};
    for (const auto& [knob, range] : std::vector<std::pair<std::string, std::pair<float, float>>>{
             {"level", {-30.0f, 12.0f}}, {"spread", {0.0f, 2.0f}}})
    {
        const auto steps = twin::knobSteps(*s_plugin, knob, range.first, range.second, {}, input);
        ASSERT_EQ(steps.step.size(), 2u);
        for (size_t c = 0; c < 2; ++c)
        {
            std::cout << "[ cab      ] " << knob << (c == 0 ? " left" : " right") << " sweep and jumps: largest step "
                      << steps.step[c] << ", steady over the range at most " << steps.bound[c] << "\n";
            EXPECT_LT(steps.step[c], 1.3 * steps.bound[c]) << knob << " " << c;
        }
    }
}

TEST_F(JaysTwinCab, TheChannelsStayApart)
{
    const auto chord = test::twin::chord(48000, 0.25);
    const std::vector<float> silence(chord.size(), 0.0f);
    for (const bool inPlace : {false, true})
    {
        const auto leftOnly = s_plugin->instance({})->processAll({chord, silence}, chord.size(), 128, inPlace);
        const auto rightOnly = s_plugin->instance({})->processAll({silence, chord}, chord.size(), 128, inPlace);
        const auto both = s_plugin->instance({})->processAll({chord, chord}, chord.size(), 128, inPlace);
        EXPECT_EQ(leftOnly[1], silence) << inPlace;
        EXPECT_EQ(rightOnly[0], silence) << inPlace;
        EXPECT_EQ(leftOnly[0], both[0]) << inPlace;
        EXPECT_EQ(rightOnly[1], both[1]) << inPlace;
        EXPECT_NE(both[0], both[1]) << inPlace;
    }
}

TEST_F(JaysTwinCab, SpreadZeroGivesEqualChannels)
{
    const auto chord = test::twin::chord(48000, 0.25);
    for (const float cabinet : {0.0f, 1.0f})
    {
        const auto outs =
            s_plugin->instance({{"spread", 0.0f}, {"cabinet", cabinet}})->processAll({chord, chord}, chord.size(), 128);
        EXPECT_EQ(outs[0], outs[1]) << cabinet;
    }
}

TEST_F(JaysTwinCab, DecayingTailHasNoSubnormals)
{
    std::vector<float> input = test::twin::chord(48000 * 6, 1.0);
    std::fill(input.begin() + 48000, input.end(), 0.0f);
    const auto outs = s_plugin->instance({{"spread", 2.0f}})->processAll({input, input}, input.size(), 128);
    for (const auto& out : outs)
    {
        size_t subnormals = 0;
        for (const float y : out)
        {
            subnormals += std::fpclassify(y) == FP_SUBNORMAL ? 1u : 0u;
        }
        EXPECT_EQ(subnormals, 0u);
        EXPECT_LT(std::abs(out.back()), 1e-20f);
    }
}

}
