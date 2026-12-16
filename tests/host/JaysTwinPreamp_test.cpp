// Integration tests of jaystwinpreamp through the built LV2 binary (<build>/lv2/jaypacks-jaystwinpreamp.lv2): the
// TTL agrees with the pedal's constants, knob sweeps and jumps have no clicks, the defaults are as loud as the input
// and Level is a gain in dB, and no subnormal output in a decaying tail.

#include <algorithm>
#include <cmath>
#include <gtest/gtest.h>
#include <iostream>
#include <memory>
#include <string>
#include <vector>

#include "TwinHostHelpers.h"
#include "plugins/jaystwinpreamp/JaysTwinPreampPedal.h"
#include "tests/unit/Plugins/TwinTestSignals.h"

namespace jp::host
{

class JaysTwinPreamp : public ::testing::Test
{
  protected:
    static void SetUpTestSuite()
    {
        s_plugin = std::make_unique<twin::LoadedBundle>("jaystwinpreamp");
    }

    static void TearDownTestSuite()
    {
        s_plugin.reset();
    }

    static std::unique_ptr<twin::LoadedBundle> s_plugin;
};

std::unique_ptr<twin::LoadedBundle> JaysTwinPreamp::s_plugin;

TEST_F(JaysTwinPreamp, TtlDefaultsAreThePedalDefaults)
{
    using P = JaysTwinPreampPedal;
    twin::expectTtlDefaults(s_plugin->bundle, {{"bass", P::c_defaultBass},
                                               {"mid", P::c_defaultMid},
                                               {"treble", P::c_defaultTreble},
                                               {"gain", P::c_defaultGain},
                                               {"level", P::c_defaultLevel},
                                               {"bright", P::c_defaultBright}});
}

TEST_F(JaysTwinPreamp, KnobSweepsAndJumpsHaveNoClicks)
{
    // as JaysTwin_test.cpp: a tone change of a driven signal overshoots the steady steps a little (up to 1.17 times
    // there)
    const std::vector<std::vector<float>> input{twin::sine(237.0, 0.25, 48000 * 3)};
    struct Knob
    {
        std::string symbol;
        float low;
        float high;
        twin::Settings base;
    };
    const std::vector<Knob> knobs{{"bass", 0.0f, 10.0f, {}},
                                  {"mid", 0.0f, 10.0f, {}},
                                  {"treble", 0.0f, 10.0f, {}},
                                  {"gain", 0.0f, 11.0f, {}},
                                  {"gain", 0.0f, 11.0f, {{"bright", 1.0f}}},
                                  {"level", -30.0f, 12.0f, {}}};
    for (const Knob& knob : knobs)
    {
        const auto steps = twin::knobSteps(*s_plugin, knob.symbol, knob.low, knob.high, knob.base, input);
        std::cout << "[ preamp   ] " << knob.symbol << (knob.base.empty() ? "" : " (bright)")
                  << " sweep and jumps: largest step " << steps.step[0] << ", steady over the range at most "
                  << steps.bound[0] << "\n";
        EXPECT_LT(steps.step[0], 1.3 * steps.bound[0]) << knob.symbol;
    }
}

TEST_F(JaysTwinPreamp, DefaultsMatchTheInputAndLevelIsInDecibels)
{
    const auto input = test::twin::chord(96000, 0.25);
    const double inputDb = test::twin::rmsDb(input, 48000, input.size());
    const double defaults = test::twin::rmsDb(s_plugin->instance({})->process(input, 128), 48000, input.size());
    std::cout << "[ preamp   ] defaults: " << defaults - inputDb << " dB against the input\n";
    EXPECT_NEAR(defaults, inputDb, 0.5);
    for (const float level : {-30.0f, -12.0f, 12.0f})
    {
        const double db =
            test::twin::rmsDb(s_plugin->instance({{"level", level}})->process(input, 128), 48000, input.size());
        EXPECT_NEAR(db - defaults, static_cast<double>(level), 1e-3) << level;
    }
}

TEST_F(JaysTwinPreamp, DecayingTailHasNoSubnormals)
{
    std::vector<float> input = test::twin::chord(48000 * 6, 0.25);
    std::fill(input.begin() + 48000, input.end(), 0.0f);
    const auto out = s_plugin->instance({{"gain", 11.0f}, {"bass", 10.0f}})->process(input, 128);
    size_t subnormals = 0;
    for (const float y : out)
    {
        subnormals += std::fpclassify(y) == FP_SUBNORMAL ? 1u : 0u;
    }
    EXPECT_EQ(subnormals, 0u);
    // the tail settles to a constant at -145 dBFS (5.45e-8; silence from the start gives exactly 0): a recursive
    // state stuck one rounding step from rest, a float deadband. In Jays Twin and after Jays TwinCab the inverter's
    // highpass removes it; here it is bounded
    EXPECT_LT(std::abs(out.back()), 1e-6f);
    EXPECT_EQ(out[out.size() - 48000], out.back());
}

}
