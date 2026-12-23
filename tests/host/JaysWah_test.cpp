// Integration tests of jayswah through the built LV2 binary (<build>/lv2/jaypacks-jayswah.lv2): the TTL agrees
// with the pedal's constants and port layout (one audio input, one audio output, one CV input), the binary equals the
// pedal class sample for sample, and the CV input, Sweep and the Control switch (which the generic test cannot see).

#include <algorithm>
#include <cmath>
#include <gtest/gtest.h>
#include <map>
#include <memory>
#include <string>
#include <vector>

#include "Lv2Host.h"
#include "dsp/Numbers/Random.h"
#include "plugins/jayswah/JaysWahPedal.h"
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

class JaysWah : public ::testing::Test
{
  protected:
    static void SetUpTestSuite()
    {
        s_bundle = std::make_unique<BundleInfo>(readBundle(fs::path(JP_LV2_DIR) / "jaypacks-jayswah.lv2"));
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

std::unique_ptr<BundleInfo> JaysWah::s_bundle;
std::unique_ptr<Library> JaysWah::s_library;

TEST_F(JaysWah, ThePortsAreInTheDocumentedOrder)
{
    const std::vector<std::string> symbols{"in",        "out",     "cvCutoff", "start",        "stop",
                                           "resonance", "sweep",   "level",    "source",       "taper",
                                           "type",      "cvStart", "cvStop",   "sweepPosition"};
    ASSERT_EQ(s_bundle->ports.size(), symbols.size());
    for (size_t i = 0; i < symbols.size(); ++i)
    {
        EXPECT_EQ(s_bundle->ports[i].symbol, symbols[i]) << i;
    }
}

TEST_F(JaysWah, TtlDefaultsAreThePedalDefaults)
{
    using P = JaysWahPedal;
    const std::map<std::string, float> expected{{"start", P::c_defaultStart},         {"stop", P::c_defaultStop},
                                                {"resonance", P::c_defaultResonance}, {"sweep", P::c_defaultSweep},
                                                {"level", P::c_defaultLevel},         {"source", P::c_defaultSource},
                                                {"taper", P::c_defaultTaper},         {"type", P::c_defaultType},
                                                {"cvStart", P::c_defaultCvStart},     {"cvStop", P::c_defaultCvStop}};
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

TEST_F(JaysWah, TheBinaryEqualsThePedal)
{
    const Settings settings{{"start", 180.0f}, {"stop", 3000.0f}, {"resonance", 85.0f}, {"sweep", 40.0f},
                            {"level", -3.0f},  {"source", 0.0f},  {"taper", 4.0f},      {"type", 4.0f},
                            {"cvStart", 2.0f}, {"cvStop", 9.0f}};
    const auto input = noise(48000, 1, 0.2f);
    const auto cv = noise(48000, 3, 5.0f, 5.0f);
    const auto outputs = instance(settings)->processAll({input, cv}, input.size(), 128);
    ASSERT_EQ(outputs.size(), 1u);

    auto pedal = std::make_unique<JaysWahPedal>();
    pedal->setSampleRate(c_fs);
    pedal->setStart(180.0f);
    pedal->setStop(3000.0f);
    pedal->setResonance(85.0f);
    pedal->setSweep(40.0f);
    pedal->setLevel(-3.0f);
    pedal->setSource(0.0f);
    pedal->setTaper(4.0f);
    pedal->setType(4.0f);
    pedal->setCvStart(2.0f);
    pedal->setCvStop(9.0f);
    pedal->reset();
    std::vector<std::vector<float>> expected(1, std::vector<float>(input.size()));
    const float* const in[]{input.data(), cv.data()};
    float* const out[]{expected[0].data()};
    pedal->process(in, out, input.size());
    for (size_t channel = 0; channel < 1; ++channel)
    {
        EXPECT_EQ(outputs[channel], expected[channel]) << channel;
    }
}

TEST_F(JaysWah, TheSweepPositionIsAControlOutput)
{
    const std::vector<float> input(48000, 0.0f);
    // the default CV ends are 3 and 7 V
    for (const auto& [volts, percent] : {std::pair{0.0f, 0.0f}, {5.0f, 50.0f}, {10.0f, 100.0f}})
    {
        auto plugin = instance({});
        static_cast<void>(plugin->processAll({input, std::vector<float>(input.size(), volts)}, input.size(), 128));
        EXPECT_NEAR(plugin->output("sweepPosition"), percent, 0.01f) << volts;
    }
}

TEST_F(JaysWah, TheControlVoltageSweepsAndTheSwitchHandsOverToSweep)
{
    const auto input = noise(48000, 1, 0.1f);
    const auto run = [&input](const Settings& settings, const float volts)
    { return instance(settings)->processAll({input, std::vector<float>(input.size(), volts)}, input.size(), 128)[0]; };
    // the CV ends at 3 and 7 V: at rest below, open above
    EXPECT_EQ(run({}, 0.0f), run({}, 3.0f));
    EXPECT_NE(run({}, 0.0f), run({}, 7.0f));
    EXPECT_EQ(run({}, 7.0f), run({}, 10.0f));
    // Control Sweep: the CV no longer matters, 127 equals a CV at Stop
    EXPECT_EQ(run({{"source", 1.0f}}, 0.0f), run({{"source", 1.0f}}, 10.0f));
    // a CV is not known at the start: the pedal begins where 0 V puts it, so compare after it has settled
    const auto swept = run({{"source", 1.0f}, {"sweep", 127.0f}}, 0.0f);
    const auto driven = run({}, 7.0f);
    for (size_t i = input.size() / 2; i < input.size(); ++i)
    {
        ASSERT_NEAR(swept[i], driven[i], 1e-5f) << i;
    }
    // the taper bends the way between the ends
    EXPECT_NE(run({}, 5.0f), run({{"taper", 0.0f}}, 5.0f));
    EXPECT_NE(run({}, 7.0f), run({{"stop", 4000.0f}}, 7.0f));
}

}
