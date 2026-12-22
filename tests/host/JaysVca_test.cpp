// Integration tests of jaysvca through the built LV2 binary (<build>/lv2/jaypacks-jaysvca.lv2): the TTL agrees
// with the pedal's constants and port layout (two audio inputs, two audio outputs, one CV input), the binary equals the
// pedal class sample for sample, and the CV input (which the generic test feeds no signal) ducks.

#include <algorithm>
#include <cmath>
#include <gtest/gtest.h>
#include <map>
#include <memory>
#include <string>
#include <vector>

#include "Lv2Host.h"
#include "dsp/Numbers/Random.h"
#include "plugins/jaysvca/JaysVcaPedal.h"
#include "tests/unit/TestHelpers.h"

namespace jp::host
{

namespace
{
constexpr float c_fs{48000.0f};
using Settings = std::map<std::string, float>;

std::vector<float> noise(const size_t length, const uint32_t seed, const float amplitude = 0.5f,
                         const float offset = 0.0f)
{
    Random random(seed);
    std::vector<float> out(length);
    for (float& x : out)
    {
        x = offset + amplitude * (2.0f * random.uniform() - 1.0f);
    }
    return out;
}
}

class JaysVca : public ::testing::Test
{
  protected:
    static void SetUpTestSuite()
    {
        s_bundle = std::make_unique<BundleInfo>(readBundle(fs::path(JP_LV2_DIR) / "jaypacks-jaysvca.lv2"));
        s_library = std::make_unique<Library>(*s_bundle);
    }

    static void TearDownTestSuite()
    {
        s_library.reset();
        s_bundle.reset();
    }

    /// A fresh instance with these settings, activated as a host does after setting the ports.
    static std::unique_ptr<Instance> instance(const Settings& settings)
    {
        auto plugin = std::make_unique<Instance>(s_library->descriptor(), *s_bundle, c_fs);
        for (const auto& [symbol, value] : settings)
        {
            plugin->setControl(symbol, value);
        }
        plugin->reactivate();
        return plugin;
    }

    static std::unique_ptr<BundleInfo> s_bundle;
    static std::unique_ptr<Library> s_library;
};

std::unique_ptr<BundleInfo> JaysVca::s_bundle;
std::unique_ptr<Library> JaysVca::s_library;

TEST_F(JaysVca, ThePortsAreInTheDocumentedOrder)
{
    const std::vector<std::string> symbols{"inL", "inR", "outL",   "outR",    "cv",   "start",
                                           "mid", "end", "smooth", "cvStart", "cvEnd"};
    ASSERT_EQ(s_bundle->ports.size(), symbols.size());
    for (size_t i = 0; i < symbols.size(); ++i)
    {
        EXPECT_EQ(s_bundle->ports[i].symbol, symbols[i]) << i;
    }
}

TEST_F(JaysVca, TtlDefaultsAreThePedalDefaults)
{
    using P = JaysVcaPedal;
    const std::map<std::string, float> expected{{"start", P::c_defaultStart},     {"mid", P::c_defaultMid},
                                                {"end", P::c_defaultEnd},         {"smooth", P::c_defaultSmooth},
                                                {"cvStart", P::c_defaultCvStart}, {"cvEnd", P::c_defaultCvEnd}};
    size_t controls = 0;
    for (const PortInfo& port : s_bundle->ports)
    {
        if (port.audio || port.cv || !port.input)
        {
            continue;
        }
        ++controls;
        const auto it = expected.find(port.symbol);
        ASSERT_NE(it, expected.end()) << port.symbol;
        EXPECT_FLOAT_EQ(port.defaultValue, it->second) << port.symbol;
    }
    EXPECT_EQ(controls, expected.size());
}

TEST_F(JaysVca, TheBinaryEqualsThePedal)
{
    const Settings settings{{"start", 3.0f},   {"mid", -9.0f},    {"end", -48.0f},
                            {"smooth", 40.0f}, {"cvStart", 1.0f}, {"cvEnd", 8.0f}};
    const auto left = noise(48000, 1);
    const auto right = noise(48000, 2);
    const auto cv = noise(48000, 3, 5.0f, 5.0f);
    const auto outputs = instance(settings)->processAll({left, right, cv}, left.size(), 128);
    ASSERT_EQ(outputs.size(), 2u);

    auto pedal = std::make_unique<JaysVcaPedal>();
    pedal->setSampleRate(c_fs);
    pedal->setStart(3.0f);
    pedal->setMid(-9.0f);
    pedal->setEnd(-48.0f);
    pedal->setSmooth(40.0f);
    pedal->setCvStart(1.0f);
    pedal->setCvEnd(8.0f);
    pedal->reset();
    std::vector<std::vector<float>> expected(2, std::vector<float>(left.size()));
    const float* const in[]{left.data(), right.data(), cv.data()};
    float* const out[]{expected[0].data(), expected[1].data()};
    pedal->process(in, out, left.size());
    for (size_t channel = 0; channel < 2; ++channel)
    {
        EXPECT_EQ(outputs[channel], expected[channel]) << channel;
    }
}

TEST_F(JaysVca, TheControlVoltageDucks)
{
    const auto left = noise(48000, 1);
    const auto right = noise(48000, 2);
    // no voltage: the input bit for bit
    const auto open = instance({})->processAll({left, right, std::vector<float>(left.size(), 0.0f)}, left.size(), 128);
    EXPECT_EQ(open[0], left);
    EXPECT_EQ(open[1], right);
    // 10 V: -30 dB with the defaults
    const auto ducked =
        instance({})->processAll({left, right, std::vector<float>(left.size(), 10.0f)}, left.size(), 128);
    EXPECT_NEAR(ducked[0].back(), left.back() * std::pow(10.0f, -1.5f), 1e-6f);
    EXPECT_NEAR(ducked[1].back(), right.back() * std::pow(10.0f, -1.5f), 1e-6f);
}

}
