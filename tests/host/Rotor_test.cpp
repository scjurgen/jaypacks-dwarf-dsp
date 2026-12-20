// Integration tests of JP Rotor Motor, Horn and Drum through the built LV2 binaries: the motor's control voltages, and
// what horn and drum do with them.

#include <algorithm>
#include <cmath>
#include <cstddef>
#include <gtest/gtest.h>
#include <memory>
#include <string>
#include <vector>

#include "Lv2Host.h"

namespace jp::host
{

namespace
{
using Audio = std::vector<std::vector<float>>;
constexpr double c_pi{3.14159265358979323846};
constexpr size_t c_length{48000};

struct Plugin
{
    explicit Plugin(const std::string& name)
        : bundle(readBundle(fs::path(JP_LV2_DIR) / ("jaypacks-" + name + ".lv2")))
        , library(bundle)
    {
    }

    BundleInfo bundle;
    Library library;
};

/// Full turns the control voltage (10 V per turn) makes from the first sample to the last.
double turnsOf(const std::vector<float>& cv)
{
    double turns = 0.0;
    for (size_t i = 1; i < cv.size(); ++i)
    {
        const double step = 0.1 * static_cast<double>(cv[i] - cv[i - 1]);
        turns += step - std::floor(step + 0.5);
    }
    return turns;
}

std::vector<float> sine(const double hz)
{
    std::vector<float> x(c_length);
    for (size_t i = 0; i < c_length; ++i)
    {
        x[i] = static_cast<float>(0.25 * std::sin(2.0 * c_pi * hz * static_cast<double>(i) / 48000.0));
    }
    return x;
}

float largest(const std::vector<float>& x, const size_t from)
{
    float peak = 0.f;
    for (size_t i = from; i < x.size(); ++i)
    {
        peak = std::max(peak, std::abs(x[i]));
    }
    return peak;
}
}

TEST(RotorMotorPlugin, TheOutputsTurnAtTheSetSpeeds)
{
    const Plugin motor("rotormotor");
    Instance instance(motor.library.descriptor(), motor.bundle, 48000.0);
    instance.setControl("speed", 2.f);
    instance.reactivate();
    const Audio out = instance.processAll({}, c_length, 128);
    ASSERT_EQ(out.size(), 2u);
    EXPECT_NEAR(turnsOf(out[0]), 6.7, 0.01);
    EXPECT_NEAR(turnsOf(out[1]), 5.7, 0.01);
    for (const auto& channel : out)
    {
        EXPECT_GE(*std::min_element(channel.begin(), channel.end()), 0.f);
        EXPECT_LE(*std::max_element(channel.begin(), channel.end()), 10.f);
    }
}

TEST(RotorMotorPlugin, AnAlignedStopHoldsTheStopAngles)
{
    const Plugin motor("rotormotor");
    Instance instance(motor.library.descriptor(), motor.bundle, 48000.0);
    instance.setControl("stopMode", 1.f);
    instance.setControl("hornStopAngle", 90.f);
    instance.setControl("drumStopAngle", 180.f);
    instance.reactivate();
    instance.setControl("speed", 0.f);
    const Audio out = instance.processAll({}, 20 * 48000, 128);
    EXPECT_NEAR(out[0].back(), 2.5f, 0.001f);
    EXPECT_NEAR(out[1].back(), 5.f, 0.001f);
    EXPECT_EQ(out[0].back(), out[0][out[0].size() - 48000]);
}

TEST(RotorHornPlugin, ACvOfMinusFiveToFiveVoltsTurnsLikeZeroToTen)
{
    const Plugin horn("rotorhorn");
    Instance a(horn.library.descriptor(), horn.bundle, 48000.0);
    Instance b(horn.library.descriptor(), horn.bundle, 48000.0);
    const auto tone = sine(1000.0);
    std::vector<float> unipolar(c_length);
    std::vector<float> bipolar(c_length);
    for (size_t i = 0; i < c_length; ++i)
    {
        unipolar[i] = static_cast<float>(i % 4800) / 480.f;
        bipolar[i] = unipolar[i] >= 5.f ? unipolar[i] - 10.f : unipolar[i];
    }
    const Audio first = a.processAll({tone, unipolar}, c_length, 128);
    const Audio second = b.processAll({tone, bipolar}, c_length, 128);
    for (size_t channel = 0; channel < 2; ++channel)
    {
        for (size_t i = 0; i < c_length; ++i)
        {
            ASSERT_NEAR(first[channel][i], second[channel][i], 1e-5f) << channel << " at " << i;
        }
    }
}

TEST(RotorHornPlugin, AWrapOfTheCvDoesNotClick)
{
    const Plugin motor("rotormotor");
    const Plugin horn("rotorhorn");
    Instance source(motor.library.descriptor(), motor.bundle, 48000.0);
    source.setControl("speed", 2.f);
    source.reactivate();
    const Audio cv = source.processAll({}, c_length, 128);
    Instance instance(horn.library.descriptor(), horn.bundle, 48000.0);
    const auto tone = sine(200.0);
    const Audio out = instance.processAll({tone, cv[0]}, c_length, 128);
    for (const auto& channel : out)
    {
        for (size_t i = 200; i < c_length; ++i)
        {
            ASSERT_LT(std::abs(channel[i] - channel[i - 1]), 0.02f) << i;
        }
    }
}

TEST(RotorHornPlugin, AnUnconnectedPhaseIsAHornAtTheFrontAndLevelOffIsSilent)
{
    const Plugin horn("rotorhorn");
    Instance instance(horn.library.descriptor(), horn.bundle, 48000.0);
    const auto tone = sine(1000.0);
    const std::vector<float> none(c_length, 0.f);
    const Audio out = instance.processAll({tone, none}, c_length, 128);
    EXPECT_EQ(out[0], out[1]) << "both mics hear a horn at the front alike";
    EXPECT_GT(largest(out[0], 24000), 0.1f);
    instance.setControl("level", -60.f);
    const Audio silent = instance.processAll({tone, none}, c_length, 128);
    EXPECT_EQ(largest(silent[0], 24000), 0.f);
}

TEST(RotorDrumPlugin, TheDefaultLevelPutsItAtFourTenths)
{
    const Plugin drum("rotordrum");
    Instance instance(drum.library.descriptor(), drum.bundle, 48000.0);
    instance.setControl("depth", 0.f);
    instance.setControl("crosstalk", 0.f);
    instance.reactivate();
    const Audio out = instance.processAll({sine(100.0), std::vector<float>(c_length, 0.f)}, c_length, 128);
    EXPECT_NEAR(largest(out[0], 24000), 0.25f * 0.398f, 0.001f);
}

}
