// Integration tests of JP Rotary through the built LV2 binary: the combined rotary speaker, its rotors inside.

#include <algorithm>
#include <cmath>
#include <cstddef>
#include <gtest/gtest.h>
#include <string>
#include <vector>

#include "Lv2Host.h"

namespace jp::host
{

namespace
{
using Audio = std::vector<std::vector<float>>;
constexpr double c_pi{3.14159265358979323846};
constexpr size_t c_length{96000};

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

std::vector<float> sine(const double hz)
{
    std::vector<float> x(c_length);
    for (size_t i = 0; i < c_length; ++i)
    {
        x[i] = static_cast<float>(0.25 * std::sin(2.0 * c_pi * hz * static_cast<double>(i) / 48000.0));
    }
    return x;
}

/// The peak of each 240-sample window after the first 0.1 s.
std::vector<float> envelope(const std::vector<float>& x)
{
    std::vector<float> peaks;
    for (size_t i = 4800; i + 240 <= x.size(); i += 240)
    {
        float p = 0.f;
        for (size_t k = i; k < i + 240; ++k)
        {
            p = std::max(p, std::abs(x[k]));
        }
        peaks.push_back(p);
    }
    return peaks;
}

float spread(const std::vector<float>& x)
{
    const auto e = envelope(x);
    return *std::max_element(e.begin(), e.end()) - *std::min_element(e.begin(), e.end());
}

/// Rising crossings of the envelope's mean: the turns of the rotor, counted over the render.
int turnsOf(const std::vector<float>& x)
{
    const auto e = envelope(x);
    float mean = 0.f;
    for (const float v : e)
    {
        mean += v;
    }
    mean /= static_cast<float>(e.size());
    int crossings = 0;
    for (size_t i = 1; i < e.size(); ++i)
    {
        crossings += (e[i - 1] < mean && e[i] >= mean) ? 1 : 0;
    }
    return crossings;
}

Audio render(const Plugin& plugin, const std::vector<float>& in,
             const std::vector<std::pair<std::string, float>>& settings)
{
    Instance instance(plugin.library.descriptor(), plugin.bundle, 48000.0);
    for (const auto& [symbol, value] : settings)
    {
        instance.setControl(symbol, value);
    }
    instance.reactivate();
    return instance.processAll({in}, in.size(), 128);
}
}

TEST(RotaryPlugin, TheHornTurnsAtTheFastSpeedAndStandsStillAtStop)
{
    const Plugin rotary("rotary");
    const auto tone = sine(4000.0);
    const Audio fast = render(rotary, tone, {{"speed", 2.f}, {"hornDepth", 1.f}, {"crosstalk", 0.f}});
    ASSERT_EQ(fast.size(), 2u);
    EXPECT_NEAR(turnsOf(fast[0]), 2 * 6.7, 2.0);
    EXPECT_GT(spread(fast[0]), 0.1f);
    const Audio stopped = render(rotary, tone, {{"speed", 0.f}, {"hornDepth", 1.f}, {"crosstalk", 0.f}});
    EXPECT_LT(spread(stopped[0]), 0.01f);
}

TEST(RotaryPlugin, TheDrumTurnsAtItsOwnSpeed)
{
    const Plugin rotary("rotary");
    const Audio out = render(rotary, sine(100.0), {{"speed", 2.f}, {"drumDepth", 1.f}, {"crosstalk", 0.f}});
    EXPECT_NEAR(turnsOf(out[0]), 2 * 5.7, 2.0);
}

TEST(RotaryPlugin, ALevelOfMinusSixtyIsSilent)
{
    const Plugin rotary("rotary");
    const Audio out = render(rotary, sine(1000.0), {{"level", -60.f}});
    for (const auto& channel : out)
    {
        EXPECT_EQ(*std::max_element(channel.begin(), channel.end()), 0.f);
        EXPECT_EQ(*std::min_element(channel.begin(), channel.end()), 0.f);
    }
}

TEST(RotaryPlugin, ReflectionsAreOnAndDrumDopplerIsOffByDefault)
{
    const Plugin rotary("rotary");
    const auto tone = sine(1500.0);
    const Audio base = render(rotary, tone, {{"speed", 0.f}});
    const Audio explicitDefaults = render(rotary, tone, {{"speed", 0.f}, {"reflections", 1.f}, {"doppler", 0.f}});
    EXPECT_EQ(base[0], explicitDefaults[0]);
    const Audio unreflected = render(rotary, tone, {{"speed", 0.f}, {"reflections", 0.f}});
    EXPECT_NE(base[0], unreflected[0]);
    const Audio bent = render(rotary, sine(100.0), {{"speed", 2.f}, {"doppler", 0.75f}});
    const Audio flat = render(rotary, sine(100.0), {{"speed", 2.f}});
    EXPECT_NE(bent[0], flat[0]);
}

}
