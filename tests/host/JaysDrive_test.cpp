// Integration tests of jaysdrive through the built LV2 binary (<build>/lv2/jaypacks-jaysdrive.lv2): the TTL agrees
// with the pedal's constants, and knob sweeps and jumps have no clicks.

#include <gtest/gtest.h>
#include <iostream>
#include <memory>
#include <string>
#include <vector>

#include "TwinHostHelpers.h"
#include "plugins/jaysdrive/JaysDrivePedal.h"

namespace jp::host
{

class JaysDrive : public ::testing::Test
{
  protected:
    static void SetUpTestSuite()
    {
        s_plugin = std::make_unique<twin::LoadedBundle>("jaysdrive");
    }

    static void TearDownTestSuite()
    {
        s_plugin.reset();
    }

    static std::unique_ptr<twin::LoadedBundle> s_plugin;
};

std::unique_ptr<twin::LoadedBundle> JaysDrive::s_plugin;

TEST_F(JaysDrive, TtlDefaultsAreThePedalDefaults)
{
    using P = JaysDrivePedal;
    twin::expectTtlDefaults(
        s_plugin->bundle, {{"gain", P::c_defaultGain}, {"treble", P::c_defaultTreble}, {"output", P::c_defaultOutput}});
}

TEST_F(JaysDrive, KnobSweepsAndJumpsHaveNoClicks)
{
    const std::vector<std::vector<float>> input{twin::sine(237.0, 0.25, 48000 * 3)};
    for (const std::string knob : {"gain", "treble", "output"})
    {
        const auto steps = twin::knobSteps(*s_plugin, knob, 0.0f, 10.0f, {}, input);
        std::cout << "[ drive    ] " << knob << " sweep and jumps: largest step " << steps.step[0]
                  << ", steady over the range at most " << steps.bound[0] << "\n";
        EXPECT_LT(steps.step[0], 1.3 * steps.bound[0]) << knob;
    }
}

}
