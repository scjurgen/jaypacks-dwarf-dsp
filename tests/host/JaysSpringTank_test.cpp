// Integration tests of jaysspringtank through the built LV2 binary (<build>/lv2/jaypacks-jaysspringtank.lv2): the TTL
// agrees with the pedal's constants, Tone, Reverb and Dwell swept and jumped have no clicks, Reverb 0 and quality Off
// pass the input exactly, Econ is as loud as High, and no subnormal output in a decaying reverb tail.

#include <algorithm>
#include <cmath>
#include <gtest/gtest.h>
#include <iostream>
#include <memory>
#include <string>
#include <vector>

#include "TwinHostHelpers.h"
#include "plugins/jaysspringtank/JaysSpringTankPedal.h"
#include "tests/unit/Plugins/TwinTestSignals.h"

namespace jp::host
{

class JaysSpringTank : public ::testing::Test
{
  protected:
    static void SetUpTestSuite()
    {
        s_plugin = std::make_unique<twin::LoadedBundle>("jaysspringtank");
    }

    static void TearDownTestSuite()
    {
        s_plugin.reset();
    }

    static std::unique_ptr<twin::LoadedBundle> s_plugin;
};

std::unique_ptr<twin::LoadedBundle> JaysSpringTank::s_plugin;

TEST_F(JaysSpringTank, TtlDefaultsAreThePedalDefaults)
{
    using P = JaysSpringTankPedal;
    twin::expectTtlDefaults(s_plugin->bundle, {{"dwell", P::c_defaultDwell},
                                               {"tone", P::c_defaultTone},
                                               {"reverb", P::c_defaultReverb},
                                               {"spring", P::c_defaultSpring},
                                               {"decay", P::c_defaultDecay},
                                               {"length", P::c_defaultLength},
                                               {"quality", P::c_defaultQuality}});
}

TEST_F(JaysSpringTank, ToneReverbAndDwellSweepsHaveNoClicks)
{
    // the line level of a 237 Hz sine at -12 dBFS (a quarter of what Jays TwinPreamp gives at its defaults); Spring,
    // Length and quality clear the tank on purpose and are not swept
    const std::vector<std::vector<float>> input{twin::sine(237.0, 0.25, 48000 * 3)};
    struct Knob
    {
        std::string symbol;
        float low;
        float high;
    };
    const std::vector<Knob> knobs{{"tone", 0.0f, 10.0f}, {"reverb", 0.0f, 10.0f}, {"dwell", -24.0f, 24.0f}};
    for (const Knob& knob : knobs)
    {
        const twin::Settings base{{"reverb", 10.0f}};
        const auto steps = twin::knobSteps(*s_plugin, knob.symbol, knob.low, knob.high,
                                           knob.symbol == "reverb" ? twin::Settings{} : base, input);
        std::cout << "[ tank     ] " << knob.symbol << " sweep and jumps: largest step " << steps.step[0]
                  << ", steady over the range at most " << steps.bound[0] << "\n";
        EXPECT_LT(steps.step[0], 1.3 * steps.bound[0]) << knob.symbol;
    }
}

TEST_F(JaysSpringTank, ReverbZeroAndQualityOffPassTheInput)
{
    const auto input = test::twin::chord(48000 * 2, 0.5);
    EXPECT_EQ(s_plugin->instance({{"reverb", 0.0f}, {"dwell", 24.0f}, {"tone", 0.0f}})->process(input, 128), input);
    EXPECT_EQ(s_plugin->instance({{"reverb", 10.0f}, {"quality", 0.0f}})->process(input, 128), input);
    EXPECT_EQ(s_plugin->instance({{"reverb", 0.0f}})->process(input, 128, true), input);
}

TEST_F(JaysSpringTank, EconIsAsLoudAsHigh)
{
    const auto input = test::twin::chord(48000 * 4, 0.25);
    const auto level = [&](const twin::Settings& settings)
    { return test::twin::rmsDb(s_plugin->instance(settings)->process(input, 128), 2 * 48000, input.size()); };
    const double high = level({{"reverb", 10.0f}});
    const double econ = level({{"reverb", 10.0f}, {"quality", 1.0f}});
    std::cout << "[ tank     ] chord at reverb 10: high " << high << " dBFS rms, econ " << econ << " dBFS rms\n";
    EXPECT_NEAR(econ, high, 0.5);
}

TEST_F(JaysSpringTank, ReverbTailHasNoSubnormals)
{
    // the shortest decay, 1 s of a loud chord, then 11 s of silence; High and Econ, the longest springs
    std::vector<float> input = test::twin::chord(48000 * 12, 1.0);
    std::fill(input.begin() + 48000, input.end(), 0.0f);
    for (const float quality : {2.0f, 1.0f})
    {
        const auto out =
            s_plugin
                ->instance(
                    {{"reverb", 10.0f}, {"dwell", 24.0f}, {"decay", 0.5f}, {"length", 100.0f}, {"quality", quality}})
                ->process(input, 128);
        size_t subnormals = 0;
        for (const float y : out)
        {
            subnormals += std::fpclassify(y) == FP_SUBNORMAL ? 1u : 0u;
        }
        std::cout << "[ tank     ] quality " << quality << ", reverb tail after 11 s: " << std::abs(out.back()) << "\n";
        EXPECT_EQ(subnormals, 0u) << quality;
        EXPECT_LT(std::abs(out.back()), 1e-12f) << quality;
    }
}

}
