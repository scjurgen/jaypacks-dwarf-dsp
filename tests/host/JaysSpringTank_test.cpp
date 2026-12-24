// Integration tests of jaysspringtank through the built LV2 binary (<build>/lv2/jaypacks-jaysspringtank.lv2): the TTL
// agrees with the pedal's constants, Tone, Reverb, Dwell and Wet level swept and jumped have no clicks on either
// output, Reverb 0 and quality Off pass the input exactly on Out, Wet is Out minus In at Reverb 10 and stays with the
// reverb at Reverb 0, quality Off leaves Wet silent, Econ is as loud as High, and no subnormal output in a decaying
// reverb tail.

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
                                               {"quality", P::c_defaultQuality},
                                               {"wetLevel", P::c_defaultWetLevel},
                                               {"reverbIn", P::c_defaultReverbIn}});
}

TEST_F(JaysSpringTank, ToneReverbDwellAndWetLevelSweepsHaveNoClicks)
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
    const std::vector<Knob> knobs{
        {"tone", 0.0f, 10.0f}, {"reverb", 0.0f, 10.0f}, {"dwell", -24.0f, 24.0f}, {"wetLevel", -24.0f, 24.0f}};
    const char* const outputs[] = {"out", "wet"};
    for (const Knob& knob : knobs)
    {
        const twin::Settings base{{"reverb", 10.0f}};
        const auto steps = twin::knobSteps(*s_plugin, knob.symbol, knob.low, knob.high,
                                           knob.symbol == "reverb" ? twin::Settings{} : base, input);
        ASSERT_EQ(steps.step.size(), 2u);
        for (size_t c = 0; c < 2; ++c)
        {
            std::cout << "[ tank     ] " << knob.symbol << " sweep and jumps, " << outputs[c] << ": largest step "
                      << steps.step[c] << ", steady over the range at most " << steps.bound[c] << "\n";
            EXPECT_LT(steps.step[c], 1.3 * steps.bound[c]) << knob.symbol << " " << outputs[c];
        }
    }
}

TEST_F(JaysSpringTank, ReverbZeroAndQualityOffPassTheInput)
{
    const auto input = test::twin::chord(48000 * 2, 0.5);
    EXPECT_EQ(s_plugin->instance({{"reverb", 0.0f}, {"dwell", 24.0f}, {"tone", 0.0f}})->process(input, 128), input);
    EXPECT_EQ(s_plugin->instance({{"reverb", 10.0f}, {"quality", 0.0f}})->process(input, 128), input);
    EXPECT_EQ(s_plugin->instance({{"reverb", 0.0f}})->process(input, 128, true), input);
}

TEST_F(JaysSpringTank, WetIsTheReverbAloneWhateverTheReverbKnob)
{
    const auto input = test::twin::chord(48000 * 2, 0.5);
    const auto full = s_plugin->instance({{"reverb", 10.0f}})->processAll({input}, input.size(), 128);
    double worst = 0.0;
    for (size_t i = 0; i < input.size(); ++i)
    {
        worst = std::max(worst, static_cast<double>(std::abs(full[1][i] - (full[0][i] - input[i]))));
    }
    const double wetDb = test::twin::rmsDb(full[1], 48000, input.size());
    std::cout << "[ tank     ] reverb 10: Wet against Out - In, largest difference " << worst << ", Wet " << wetDb
              << " dBFS rms\n";
    EXPECT_LT(worst, 1e-6);
    EXPECT_GT(wetDb, -60.0);
    const auto dry = s_plugin->instance({{"reverb", 0.0f}})->processAll({input}, input.size(), 128, true);
    EXPECT_EQ(dry[0], input);
    EXPECT_EQ(dry[1], full[1]);
    const auto off = s_plugin->instance({{"reverb", 10.0f}, {"quality", 0.0f}})->processAll({input}, input.size(), 128);
    EXPECT_EQ(off[1], std::vector<float>(input.size(), 0.0f));
}

TEST_F(JaysSpringTank, WetLevelSetsTheWetOutputOnly)
{
    const auto input = test::twin::chord(48000 * 2, 0.5);
    const auto unity = s_plugin->instance({{"reverb", 10.0f}})->processAll({input}, input.size(), 128);
    for (const float db : {-24.0f, 24.0f})
    {
        const auto y =
            s_plugin->instance({{"reverb", 10.0f}, {"wetLevel", db}})->processAll({input}, input.size(), 128);
        EXPECT_EQ(y[0], unity[0]) << db;
        const double gainDb =
            test::twin::rmsDb(y[1], 48000, input.size()) - test::twin::rmsDb(unity[1], 48000, input.size());
        std::cout << "[ tank     ] wet level " << db << " dB: Wet " << gainDb << " dB against 0 dB\n";
        EXPECT_NEAR(gainDb, db, 1e-3) << db;
    }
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
