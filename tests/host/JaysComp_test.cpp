// Integration tests of jayscomp through the built LV2 binary (<build>/lv2/jaypacks-jayscomp.lv2): the TTL agrees
// with the pedal's constants and port layout (two audio inputs, one audio output, two CV outputs, the reduction as a
// control output), the binary equals the pedal class sample for sample, the Detector switch and the side chain (which
// the generic test cannot see: it feeds both inputs the same noise), and the CV outputs and the meter output.

#include <algorithm>
#include <cmath>
#include <gtest/gtest.h>
#include <map>
#include <memory>
#include <string>
#include <vector>

#include "Lv2Host.h"
#include "dsp/Numbers/Random.h"
#include "plugins/jayscomp/JaysCompPedal.h"
#include "tests/unit/TestHelpers.h"

namespace jp::host
{

namespace
{
constexpr float c_fs{48000.0f};
using Settings = std::map<std::string, float>;

std::vector<float> sine(const double frequency, const double amplitude, const size_t length)
{
    std::vector<float> out(length);
    for (size_t i = 0; i < length; ++i)
    {
        out[i] = static_cast<float>(amplitude * std::sin(2.0 * test::c_pi * frequency * static_cast<double>(i) / c_fs));
    }
    return out;
}

std::vector<float> noise(const size_t length, const uint32_t seed)
{
    Random random(seed);
    std::vector<float> out(length);
    for (float& x : out)
    {
        x = 0.5f * (2.0f * random.uniform() - 1.0f);
    }
    return out;
}
}

class JaysComp : public ::testing::Test
{
  protected:
    static void SetUpTestSuite()
    {
        s_bundle = std::make_unique<BundleInfo>(readBundle(fs::path(JP_LV2_DIR) / "jaypacks-jayscomp.lv2"));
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

std::unique_ptr<BundleInfo> JaysComp::s_bundle;
std::unique_ptr<Library> JaysComp::s_library;

TEST_F(JaysComp, ThePortsAreInTheDocumentedOrder)
{
    const std::vector<std::string> symbols{"in",       "key",    "out",     "cvEnv",        "cvGain", "threshold",
                                           "ratio",    "attack", "release", "blend",        "level",  "knee",
                                           "autoGain", "lowCut", "source",  "gainReduction"};
    ASSERT_EQ(s_bundle->ports.size(), symbols.size());
    for (size_t i = 0; i < symbols.size(); ++i)
    {
        EXPECT_EQ(s_bundle->ports[i].symbol, symbols[i]) << i;
    }
}

TEST_F(JaysComp, TtlDefaultsAreThePedalDefaults)
{
    using P = JaysCompPedal;
    const std::map<std::string, float> expected{
        {"threshold", P::c_defaultThreshold}, {"ratio", P::c_defaultRatio},       {"attack", P::c_defaultAttack},
        {"release", P::c_defaultRelease},     {"blend", P::c_defaultBlend},       {"level", P::c_defaultLevel},
        {"knee", P::c_defaultKnee},           {"autoGain", P::c_defaultAutoGain}, {"lowCut", P::c_defaultLowCut},
        {"source", P::c_defaultSource}};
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

TEST_F(JaysComp, TheBinaryEqualsThePedal)
{
    const Settings settings{{"threshold", -42.0f}, {"ratio", 7.0f}, {"attack", 2.0f}, {"release", 80.0f},
                            {"blend", 65.0f},      {"level", 4.0f}, {"knee", 12.0f},  {"autoGain", 1.0f},
                            {"lowCut", 180.0f},    {"source", 1.0f}};
    const auto input = noise(48000, 1);
    const auto side = noise(48000, 2);
    const auto outputs = instance(settings)->processAll({input, side}, input.size(), 128);
    ASSERT_EQ(outputs.size(), 3u);

    JaysCompPedal pedal;
    pedal.setSampleRate(c_fs);
    pedal.setThreshold(-42.0f);
    pedal.setRatio(7.0f);
    pedal.setAttack(2.0f);
    pedal.setRelease(80.0f);
    pedal.setBlend(65.0f);
    pedal.setLevel(4.0f);
    pedal.setKnee(12.0f);
    pedal.setAutoGain(1.0f);
    pedal.setLowCut(180.0f);
    pedal.setSource(1.0f);
    pedal.reset();
    std::vector<std::vector<float>> expected(3, std::vector<float>(input.size()));
    const float* const in[2]{input.data(), side.data()};
    float* const out[3]{expected[0].data(), expected[1].data(), expected[2].data()};
    pedal.process(in, out, input.size());
    for (size_t channel = 0; channel < 3; ++channel)
    {
        EXPECT_EQ(outputs[channel], expected[channel]) << channel;
    }
}

TEST_F(JaysComp, TheDetectorSwitchPicksTheSideChain)
{
    const auto input = sine(1000.0, 0.01, 48000);
    const auto loud = sine(200.0, 0.5, 48000);
    const auto onInput = instance({{"autoGain", 0.0f}})->processAll({input, loud}, input.size(), 128);
    const auto onSide = instance({{"autoGain", 0.0f}, {"source", 1.0f}})->processAll({input, loud}, input.size(), 128);
    // -40 dB input is below the threshold: untouched with Detector Input, ducked by the loud side chain
    EXPECT_EQ(onInput[0], input);
    EXPECT_EQ(onInput[2].back(), 0.0f);
    const float peak = *std::max_element(onSide[0].end() - 4800, onSide[0].end());
    EXPECT_LT(peak, 0.0025f);
    EXPECT_GT(onSide[2].back(), 5.0f);
    // the envelope belongs to the side chain: -6 dB peak, read a little below by the detector
    EXPECT_NEAR(onSide[1].back(), 10.0f * (60.0f - 8.0f) / 60.0f, 0.4f);
}

TEST_F(JaysComp, TheReductionOutputFollowsTheCompression)
{
    const auto input = sine(220.0, 0.5, 48000);
    auto plugin = instance({{"threshold", -40.0f}});
    static_cast<void>(plugin->processAll({input, input}, input.size(), 128));
    const float reduction = plugin->output("gainReduction");
    EXPECT_GT(reduction, 15.0f);
    EXPECT_LE(reduction, 30.0f);
    // silence: the meter falls back to 0
    const std::vector<float> silent(96000, 0.0f);
    static_cast<void>(plugin->processAll({silent, silent}, silent.size(), 128));
    EXPECT_EQ(plugin->output("gainReduction"), 0.0f);
}

}
