#include <gtest/gtest.h>

#include <cmath>
#include <cstddef>
#include <iostream>
#include <vector>

#include "plugins/jaystwinpreamp/JaysTwinPreampPedal.h"
#include "tests/unit/Plugins/TwinTestSignals.h"

namespace jp::test
{

namespace
{
std::vector<float> run(const std::vector<float>& in, const float gain, const float level)
{
    JaysTwinPreampPedal pedal;
    pedal.setGain(gain);
    pedal.setLevel(level);
    pedal.reset();
    std::vector<float> out(in.size());
    pedal.process(in.data(), out.data(), in.size());
    return out;
}
}

TEST(JaysTwinPreampPedalTest, DefaultsAreAsLoudAsTheInput)
{
    const auto in = twin::chord(96000, 0.25);
    const auto out = run(in, JaysTwinPreampPedal::c_defaultGain, JaysTwinPreampPedal::c_defaultLevel);
    const double difference = twin::rmsDb(out, 48000, out.size()) - twin::rmsDb(in, 48000, in.size());
    std::cout << "[ preamp   ] defaults against the input: " << difference << " dB\n";
    EXPECT_NEAR(difference, 0.0, 0.5);
}

TEST(JaysTwinPreampPedalTest, GainRaisesTheOutputByAboutThirtyDecibels)
{
    const auto in = twin::chord(96000, 0.25);
    const double defaults = twin::rmsDb(run(in, 3.0f, 0.0f), 48000, in.size());
    double previous = -1e9;
    for (float gain = 0.0f; gain <= 11.0f; gain += 1.0f)
    {
        const double db = twin::rmsDb(run(in, gain, 0.0f), 48000, in.size()) - defaults;
        std::cout << "[ preamp   ] gain " << gain << ": " << db << " dB against the defaults\n";
        EXPECT_GT(db, previous) << gain;
        previous = db;
    }
    // step 1 of the split: -22 dB at Gain 0, +31 dB at Gain 11
    EXPECT_NEAR(twin::rmsDb(run(in, 0.0f, 0.0f), 48000, in.size()) - defaults, -21.9, 0.3);
    EXPECT_NEAR(previous, 30.8, 0.3);
}

TEST(JaysTwinPreampPedalTest, LevelIsAnExactGainAfterTheStages)
{
    const auto in = twin::chord(48000, 0.25);
    const auto full = run(in, 7.0f, 0.0f);
    const auto lower = run(in, 7.0f, -12.0f);
    const float factor = std::pow(10.0f, -12.0f / 20.0f);
    double worst = 0.0;
    for (size_t i = 0; i < in.size(); ++i)
    {
        worst = std::max(worst, static_cast<double>(std::abs(lower[i] - full[i] * factor)));
    }
    EXPECT_LT(worst, 1e-6);
}

}
