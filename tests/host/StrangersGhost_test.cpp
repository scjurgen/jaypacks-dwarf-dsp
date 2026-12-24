// Integration tests of strangersghost through the built LV2 binary (<build>/lv2/jaypacks-strangersghost.lv2): the TTL
// agrees with the pedal's constants, the aux ports reach the reverb, and the aux alone wakes the silence gate. What
// the reverb does is tested on the pedal (tests/unit/Plugins/StrangersGhostPedal_test.cpp).

#include <algorithm>
#include <cmath>
#include <gtest/gtest.h>
#include <iostream>
#include <map>
#include <memory>
#include <string>
#include <vector>

#include "Lv2Host.h"
#include "dsp/Numbers/Random.h"
#include "plugins/strangersghost/StrangersGhostPedal.h"

namespace jp::host
{

namespace
{
constexpr float c_fs{48000.0f};

std::vector<float> burst(const size_t length, const size_t from, const size_t count)
{
    Random random(3);
    std::vector<float> out(length, 0.0f);
    for (size_t i = from; i < from + count; ++i)
    {
        out[i] = 0.5f * (2.0f * random.uniform() - 1.0f);
    }
    return out;
}

float peak(const std::vector<float>& x, const size_t from, const size_t to)
{
    float value = 0.0f;
    for (size_t i = from; i < to; ++i)
    {
        value = std::max(value, std::abs(x[i]));
    }
    return value;
}
}

class StrangersGhost : public ::testing::Test
{
  protected:
    void SetUp() override
    {
        m_bundle = readBundle(fs::path(JP_LV2_DIR) / "jaypacks-strangersghost.lv2");
        m_library = std::make_unique<Library>(m_bundle);
    }

    std::unique_ptr<Instance> instance(const std::map<std::string, float>& settings)
    {
        auto plugin = std::make_unique<Instance>(m_library->descriptor(), m_bundle, c_fs);
        for (const auto& [symbol, value] : settings)
        {
            plugin->setControl(symbol, value);
        }
        plugin->reactivate();
        return plugin;
    }

    BundleInfo m_bundle;
    std::unique_ptr<Library> m_library;
};

TEST_F(StrangersGhost, TtlDefaultsAreThePedalDefaults)
{
    using P = StrangersGhostPedal;
    const std::map<std::string, float> expected{{"decay", P::c_defaultDecay},
                                                {"dry", P::c_defaultDry},
                                                {"wet", P::c_defaultWet},
                                                {"size", P::c_defaultSize},
                                                {"predelay", P::c_defaultPredelay},
                                                {"diffusion", P::c_defaultDiffusion},
                                                {"diffuserSize", P::c_defaultDiffuserSize},
                                                {"spread", P::c_defaultSpread},
                                                {"bulge", P::c_defaultBulge},
                                                {"damping", P::c_defaultDamping},
                                                {"lowCut", P::c_defaultLowCut},
                                                {"modDepth", P::c_defaultModDepth},
                                                {"width", P::c_defaultWidth},
                                                {"input", P::c_defaultInput},
                                                {"feed", P::c_defaultFeed},
                                                {"auxLevel", P::c_defaultAuxLevel},
                                                {"auxInto", P::c_defaultAuxInto},
                                                {"reverbIn", P::c_defaultReverbIn}};
    size_t controls = 0;
    size_t audioInputs = 0;
    for (const PortInfo& port : m_bundle.ports)
    {
        audioInputs += port.audio && port.input ? 1 : 0;
        if (port.audio || !port.input)
        {
            continue;
        }
        ++controls;
        const auto it = expected.find(port.symbol);
        ASSERT_NE(it, expected.end()) << port.symbol;
        EXPECT_FLOAT_EQ(port.defaultValue, it->second) << port.symbol;
    }
    EXPECT_EQ(controls, expected.size());
    EXPECT_EQ(audioInputs, 3u);
}

TEST_F(StrangersGhost, TheAuxAloneWakesTheGatedReverb)
{
    // 3 s of silence close the silence gate, then a burst on the aux only
    constexpr size_t length{48000 * 4};
    constexpr size_t from{48000 * 3};
    const std::vector<float> silent(length, 0.0f);
    const std::vector<std::vector<float>> inputs{silent, silent, burst(length, from, 4800)};
    for (const float point : {0.0f, 1.0f, 2.0f})
    {
        const auto out = instance({{"wet", 0.0f}, {"auxInto", point}})->processAll(inputs, length, 128);
        EXPECT_EQ(peak(out[0], 0, from), 0.0f) << point;
        EXPECT_GT(peak(out[0], from, length), 0.01f) << point;
    }
}

TEST_F(StrangersGhost, AuxPortsReachTheReverb)
{
    constexpr size_t length{24000};
    const std::vector<float> silent(length, 0.0f);
    const std::vector<std::vector<float>> inputs{silent, silent, burst(length, 0, 4800)};
    const auto at = [&](const std::map<std::string, float>& settings)
    { return instance(settings)->processAll(inputs, length, 128)[0]; };
    EXPECT_NE(at({{"auxInto", 0.0f}}), at({{"auxInto", 1.0f}}));
    EXPECT_NE(at({{"auxInto", 1.0f}}), at({{"auxInto", 2.0f}}));
    EXPECT_EQ(at({{"auxLevel", -60.0f}}), silent);
}

}
