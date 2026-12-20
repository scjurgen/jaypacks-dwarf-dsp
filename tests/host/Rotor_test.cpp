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

TEST(RotorMotorPlugin, TheRampCurveSpeedsUpTheStartOfARamp)
{
    const Plugin motor("rotormotor");
    const auto turnsInFirstHalfSecond = [&motor](const float curve)
    {
        Instance instance(motor.library.descriptor(), motor.bundle, 48000.0);
        instance.setControl("speed", 0.f);
        instance.setControl("rampCurve", curve);
        instance.reactivate();
        instance.setControl("speed", 2.f);
        return turnsOf(instance.processAll({}, 24000, 128)[0]);
    };
    const double linear = turnsInFirstHalfSecond(0.f);
    EXPECT_NEAR(linear, 0.5 * (6.7 / 1.2) * 0.25, 0.01);
    EXPECT_GT(turnsInFirstHalfSecond(1.f), 1.5 * linear);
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

TEST(RotorHornPlugin, TheAngleFilterDarkensAHornTurnedAwayAndIsOffByDefault)
{
    const Plugin horn("rotorhorn");
    const auto tone = sine(8000.0);
    // mics at -0.25 and +0.25 turns; 10 V per turn: 7.5 V puts the horn at 0.75 turns, facing the left mic and
    // directly away from the right one
    const std::vector<float> turned(c_length, 7.5f);
    const auto render = [&](const float amount)
    {
        Instance instance(horn.library.descriptor(), horn.bundle, 48000.0);
        instance.setControl("depth", 0.f);
        instance.setControl("micAngle", 180.f);
        instance.setControl("crosstalk", 0.f);
        instance.setControl("angleFilter", amount);
        instance.reactivate();
        return instance.processAll({tone, turned}, c_length, 128);
    };
    const Audio off = render(0.f);
    const Audio on = render(1.f);
    EXPECT_LT(largest(on[1], 24000), 0.5f * largest(off[1], 24000));
    EXPECT_NEAR(largest(on[0], 24000), largest(off[0], 24000), 0.1f * largest(off[0], 24000));
}

TEST(RotorHornPlugin, TheReflectionsSettingAddsTheCabinetAndIsOffByDefault)
{
    const Plugin horn("rotorhorn");
    std::vector<float> impulse(c_length, 0.f);
    impulse[0] = 1.f;
    const std::vector<float> front(c_length, 2.5f);
    const auto render = [&](const float reflections)
    {
        Instance instance(horn.library.descriptor(), horn.bundle, 48000.0);
        instance.setControl("depth", 0.f);
        instance.setControl("reflections", reflections);
        instance.reactivate();
        return instance.processAll({impulse, front}, c_length, 128)[0];
    };
    const auto off = render(0.f);
    const auto on = render(1.f);
    float late = 0.f;
    float lateOff = 0.f;
    for (size_t i = 130; i < 400; ++i)
    {
        late = std::max(late, std::abs(on[i]));
        lateOff = std::max(lateOff, std::abs(off[i]));
    }
    EXPECT_EQ(lateOff, 0.f);
    EXPECT_GT(late, 0.01f);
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

TEST(RotorDrumPlugin, TheDopplerSettingBendsTheToneOfATurningDrum)
{
    const Plugin drum("rotordrum");
    const auto tone = sine(1000.0);
    std::vector<float> cv(c_length);
    for (size_t i = 0; i < c_length; ++i)
    {
        const double turns = 5.7 * static_cast<double>(i) / 48000.0;
        cv[i] = static_cast<float>(10.0 * (turns - std::floor(turns)));
    }
    const auto render = [&](const float dopplerMs)
    {
        Instance instance(drum.library.descriptor(), drum.bundle, 48000.0);
        instance.setControl("depth", 0.f);
        instance.setControl("doppler", dopplerMs);
        instance.reactivate();
        return instance.processAll({tone, cv}, c_length, 128)[0];
    };
    const auto plain = render(0.f);
    const auto bent = render(0.75f);
    float difference = 0.f;
    for (size_t i = 24000; i < c_length; ++i)
    {
        difference = std::max(difference, std::abs(plain[i] - bent[i]));
    }
    EXPECT_GT(difference, 0.05f);
    EXPECT_EQ(render(0.f), plain) << "the default is a setting of 0";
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
