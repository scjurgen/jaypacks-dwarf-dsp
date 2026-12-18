// Integration tests of Jays Chorus through the built LV2 binary (<build>/lv2/jaypacks-jayschorus.lv2): what a host
// sets on the ports comes out of the audio (both outputs).

#include <algorithm>
#include <cmath>
#include <cstddef>
#include <gtest/gtest.h>
#include <map>
#include <memory>
#include <string>
#include <vector>

#include "Lv2Host.h"
#include "dsp/Numbers/Random.h"

namespace jp::host
{

namespace
{
using Settings = std::map<std::string, float>;
using Audio = std::vector<std::vector<float>>;

std::vector<float> noise(const size_t length, const uint32_t seed)
{
    Random random{seed};
    std::vector<float> x(length);
    for (float& v : x)
    {
        v = 0.5f * (2.0f * random.uniform() - 1.0f);
    }
    return x;
}

float largestDifference(const std::vector<float>& a, const std::vector<float>& b, const size_t from = 0)
{
    float largest = 0.f;
    for (size_t i = from; i < a.size(); ++i)
    {
        largest = std::max(largest, std::abs(a[i] - b[i]));
    }
    return largest;
}
}

class JaysChorus : public ::testing::Test
{
  protected:
    static void SetUpTestSuite()
    {
        s_bundle = std::make_unique<BundleInfo>(readBundle(fs::path(JP_LV2_DIR) / "jaypacks-jayschorus.lv2"));
        s_library = std::make_unique<Library>(*s_bundle);
    }

    static void TearDownTestSuite()
    {
        s_library.reset();
        s_bundle.reset();
    }

    static std::unique_ptr<Instance> instance(const Settings& settings, const double rate = 48000.0)
    {
        auto plugin = std::make_unique<Instance>(s_library->descriptor(), *s_bundle, rate);
        for (const auto& [symbol, value] : settings)
        {
            plugin->setControl(symbol, value);
        }
        plugin->reactivate();
        return plugin;
    }

    static Audio run(const Settings& settings, const std::vector<float>& left, const std::vector<float>& right)
    {
        return instance(settings)->processAll({left, right}, left.size(), 128);
    }

    static std::unique_ptr<BundleInfo> s_bundle;
    static std::unique_ptr<Library> s_library;
};

std::unique_ptr<BundleInfo> JaysChorus::s_bundle;
std::unique_ptr<Library> JaysChorus::s_library;

TEST_F(JaysChorus, DepthZeroPassesBothInputsExactly)
{
    const auto left = noise(9600, 1);
    const auto right = noise(9600, 2);
    const auto out = run({{"depth", 0.f}}, left, right);
    EXPECT_EQ(out[0], left);
    EXPECT_EQ(out[1], right);
}

TEST_F(JaysChorus, DefaultChangesBothSidesDifferently)
{
    const auto in = noise(48000, 3);
    const auto out = run({}, in, in);
    EXPECT_GT(largestDifference(out[0], in, 2000), 0.1f);
    EXPECT_GT(largestDifference(out[1], in, 2000), 0.1f);
    EXPECT_GT(largestDifference(out[0], out[1], 2000), 0.1f);
}

TEST_F(JaysChorus, ALeftInputCrossesToTheRightInStereo)
{
    const auto in = noise(48000, 4);
    const std::vector<float> silent(in.size(), 0.f);
    const auto out = run({}, in, silent);
    EXPECT_GT(largestDifference(out[1], silent), 0.1f);
}

TEST_F(JaysChorus, MonoFeedsBothSidesFromTheLeftInput)
{
    const auto left = noise(48000, 5);
    const auto right = noise(48000, 6);
    const auto mono = run({{"input", 1.f}}, left, right);
    const auto fed = run({}, left, left);
    EXPECT_EQ(mono[0], fed[0]);
    EXPECT_EQ(mono[1], fed[1]);
}

TEST_F(JaysChorus, SpeedAndDepthChangeTheSound)
{
    const auto in = noise(96000, 7);
    const auto reference = run({}, in, in);
    EXPECT_GT(largestDifference(run({{"speed", 10.f}}, in, in)[0], reference[0]), 0.1f);
    EXPECT_GT(largestDifference(run({{"depth", 10.f}}, in, in)[0], reference[0]), 0.1f);
}

TEST_F(JaysChorus, ADepthChangeGlidesAndZeroEndsInTheExactInput)
{
    // a slow sine: a jump of the delay would show as a step far above the sine's own
    std::vector<float> in(96000);
    for (size_t i = 0; i < in.size(); ++i)
    {
        in[i] = static_cast<float>(0.5 * std::sin(2.0 * 3.14159265358979 * 110.0 * static_cast<double>(i) / 48000.0));
    }
    const auto plugin = instance({});
    const auto first =
        plugin->processAll({{in.begin(), in.begin() + 24000}, {in.begin(), in.begin() + 24000}}, 24000, 128);
    plugin->setControl("depth", 0.f);
    const auto rest = plugin->processAll({{in.begin() + 24000, in.end()}, {in.begin() + 24000, in.end()}}, 72000, 128);
    float step = 0.f;
    for (size_t i = 1; i < rest[0].size(); ++i)
    {
        step = std::max(step, std::abs(rest[0][i] - rest[0][i - 1]));
    }
    EXPECT_LT(step, 0.05f);
    for (size_t i = 48000; i < rest[0].size(); ++i)
    {
        ASSERT_EQ(rest[0][i], in[24000 + i]) << i;
    }
}

}
