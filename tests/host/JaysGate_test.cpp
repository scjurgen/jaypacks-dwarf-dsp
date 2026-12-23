// Integration tests of jaysgate through the built LV2 binary (<build>/lv2/jaypacks-jaysgate.lv2): the TTL agrees with
// the pedal's constants and port layout, and the binary equals the pedal class sample for sample on a signal that opens
// and closes the gate (the generic tests feed it noise that only opens it).

#include <cmath>
#include <gtest/gtest.h>
#include <map>
#include <memory>
#include <string>
#include <vector>

#include "Lv2Host.h"
#include "dsp/Numbers/Random.h"
#include "plugins/jaysgate/JaysGatePedal.h"

namespace jp::host
{

namespace
{
constexpr float c_fs{48000.0f};

/// Noise that is loud for half a second and at -100 dBFS for the next two.
std::vector<float> burst(const size_t length)
{
    Random random(1);
    std::vector<float> out(length);
    for (size_t i = 0; i < length; ++i)
    {
        const float amplitude = i % 120000 < 24000 ? 0.5f : 1.0e-5f;
        out[i] = amplitude * (2.0f * random.uniform() - 1.0f);
    }
    return out;
}
}

class JaysGate : public ::testing::Test
{
  protected:
    static void SetUpTestSuite()
    {
        s_bundle = std::make_unique<BundleInfo>(readBundle(fs::path(JP_LV2_DIR) / "jaypacks-jaysgate.lv2"));
        s_library = std::make_unique<Library>(*s_bundle);
    }

    static void TearDownTestSuite()
    {
        s_library.reset();
        s_bundle.reset();
    }

    static std::unique_ptr<BundleInfo> s_bundle;
    static std::unique_ptr<Library> s_library;
};

std::unique_ptr<BundleInfo> JaysGate::s_bundle;
std::unique_ptr<Library> JaysGate::s_library;

TEST_F(JaysGate, ThePortsAreInTheDocumentedOrder)
{
    const std::vector<std::string> symbols{"in", "out", "threshold", "release"};
    ASSERT_EQ(s_bundle->ports.size(), symbols.size());
    for (size_t i = 0; i < symbols.size(); ++i)
    {
        EXPECT_EQ(s_bundle->ports[i].symbol, symbols[i]) << i;
    }
}

TEST_F(JaysGate, TtlDefaultsAreThePedalDefaults)
{
    const std::map<std::string, float> expected{{"threshold", JaysGatePedal::c_defaultThreshold},
                                                {"release", JaysGatePedal::c_defaultRelease}};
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

TEST_F(JaysGate, TheBinaryEqualsThePedal)
{
    Instance plugin(s_library->descriptor(), *s_bundle, c_fs);
    plugin.setControl("threshold", -55.0f);
    plugin.setControl("release", 200.0f);
    plugin.reactivate();
    const auto in = burst(240000);
    const auto outputs = plugin.processAll({in}, in.size(), 128);
    ASSERT_EQ(outputs.size(), 1u);

    auto pedal = std::make_unique<JaysGatePedal>();
    pedal->setSampleRate(c_fs);
    pedal->setThreshold(-55.0f);
    pedal->setRelease(200.0f);
    pedal->reset();
    std::vector<float> expected(in.size());
    pedal->process(in.data(), expected.data(), in.size());
    EXPECT_EQ(outputs[0], expected);
    // closed again before the second burst: exact silence
    EXPECT_EQ(outputs[0][119999], 0.0f);
}

TEST_F(JaysGate, ThresholdAndReleaseReachTheGate)
{
    const auto in = burst(120000);
    const auto run = [&in](const float threshold, const float release)
    {
        Instance plugin(s_library->descriptor(), *s_bundle, c_fs);
        plugin.setControl("threshold", threshold);
        plugin.setControl("release", release);
        plugin.reactivate();
        return plugin.processAll({in}, in.size(), 128)[0];
    };
    // the burst ends at sample 24000, the hold 4800 samples later; the tail is at -100 dBFS
    const auto shortRelease = run(-70.0f, 20.0f);
    const auto longRelease = run(-70.0f, 4000.0f);
    EXPECT_EQ(shortRelease[40000], 0.0f);
    EXPECT_NE(longRelease[40000], 0.0f);
    // a signal at -100 dBFS never passes; at -90 dB threshold the burst still does
    EXPECT_EQ(run(-90.0f, 20.0f)[12000], in[12000]);
    // noise of amplitude 0.5 has peaks above -20 dB: the highest threshold still opens
    EXPECT_EQ(run(-20.0f, 20.0f)[12000], in[12000]);
}

}
