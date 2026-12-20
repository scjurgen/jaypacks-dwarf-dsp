// Integration tests of JP LR4 through the built LV2 binary (<build>/lv2/jaypacks-jplr4.lv2): what a host sets on the
// ports comes out of the low and high outputs.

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
constexpr double c_pi{3.14159265358979323846};
constexpr size_t c_length{48000};
constexpr size_t c_settled{24000};

std::vector<float> sine(const double hz, const size_t length = c_length)
{
    std::vector<float> x(length);
    for (size_t i = 0; i < length; ++i)
    {
        x[i] = static_cast<float>(0.25 * std::sin(2.0 * c_pi * hz * static_cast<double>(i) / 48000.0));
    }
    return x;
}

double levelDb(const std::vector<float>& x)
{
    double sum = 0.0;
    for (size_t i = c_settled; i < x.size(); ++i)
    {
        sum += static_cast<double>(x[i]) * static_cast<double>(x[i]);
    }
    return 10.0 * std::log10(sum / static_cast<double>(x.size() - c_settled) + 1e-30);
}

std::vector<float> added(const Audio& out)
{
    std::vector<float> sum(out[0].size());
    for (size_t i = 0; i < sum.size(); ++i)
    {
        sum[i] = out[0][i] + out[1][i];
    }
    return sum;
}

float largestStep(const std::vector<float>& x, const size_t from)
{
    float step = 0.f;
    for (size_t i = from; i < x.size(); ++i)
    {
        step = std::max(step, std::abs(x[i] - x[i - 1]));
    }
    return step;
}
}

class JpLr4 : public ::testing::Test
{
  protected:
    static void SetUpTestSuite()
    {
        s_bundle = std::make_unique<BundleInfo>(readBundle(fs::path(JP_LV2_DIR) / "jaypacks-jplr4.lv2"));
        s_library = std::make_unique<Library>(*s_bundle);
    }

    static void TearDownTestSuite()
    {
        s_library.reset();
        s_bundle.reset();
    }

    static std::unique_ptr<Instance> instance(const Settings& settings)
    {
        auto plugin = std::make_unique<Instance>(s_library->descriptor(), *s_bundle, 48000.0);
        for (const auto& [symbol, value] : settings)
        {
            plugin->setControl(symbol, value);
        }
        plugin->reactivate();
        return plugin;
    }

    static Audio run(const Settings& settings, const std::vector<float>& in)
    {
        return instance(settings)->processAll({in}, in.size(), 128);
    }

    static std::unique_ptr<BundleInfo> s_bundle;
    static std::unique_ptr<Library> s_library;
};

std::unique_ptr<BundleInfo> JpLr4::s_bundle;
std::unique_ptr<Library> JpLr4::s_library;

TEST_F(JpLr4, TheBandsAreSeparatedAtTheCutoff)
{
    const auto bass = run({}, sine(50.0));
    const auto treble = run({}, sine(5000.0));
    EXPECT_NEAR(levelDb(bass[0]), levelDb(sine(50.0)), 0.05);
    EXPECT_LT(levelDb(bass[1]), levelDb(sine(50.0)) - 70.0);
    EXPECT_NEAR(levelDb(treble[1]), levelDb(sine(5000.0)), 0.05);
    EXPECT_LT(levelDb(treble[0]), levelDb(sine(5000.0)) - 70.0);
}

TEST_F(JpLr4, LowPlusHighIsFlatInBothSlopes)
{
    for (const float slope : {0.f, 1.f})
    {
        for (const double hz : {100.0, 500.0, 2000.0})
        {
            const auto out = run({{"slope", slope}}, sine(hz));
            EXPECT_NEAR(levelDb(added(out)), levelDb(sine(hz)), 0.05) << slope << " " << hz;
        }
    }
}

TEST_F(JpLr4, InvertHighFlipsTheHighOutputOnly)
{
    const auto in = sine(500.0);
    const auto normal = run({}, in);
    const auto inverted = run({{"invertHigh", 1.f}}, in);
    EXPECT_EQ(inverted[0], normal[0]);
    for (size_t i = 0; i < in.size(); ++i)
    {
        ASSERT_EQ(inverted[1][i], -normal[1][i]) << i;
    }
    EXPECT_LT(levelDb(added(inverted)), levelDb(in) - 60.0);
}

TEST_F(JpLr4, LevelsScaleTheirOutputAndMinusSixtyIsSilent)
{
    const auto in = sine(500.0);
    const auto normal = run({}, in);
    const auto loud = run({{"lowLevel", 12.f}}, in);
    EXPECT_NEAR(levelDb(loud[0]) - levelDb(normal[0]), 12.0, 0.01);
    EXPECT_EQ(loud[1], normal[1]);
    const std::vector<float> silent(in.size(), 0.f);
    const auto off = run({{"lowLevel", -60.f}, {"highLevel", -60.f}}, in);
    EXPECT_EQ(off[0], silent);
    EXPECT_EQ(off[1], silent);
}

TEST_F(JpLr4, EachDelayShiftsItsOutputByWholeSamples)
{
    Random random{1};
    std::vector<float> in(9600);
    for (float& v : in)
    {
        v = random.uniform() - 0.5f;
    }
    const auto plain = run({}, in);
    // 10 ms and 50 ms at 48 kHz
    const auto delayed = run({{"lowDelay", 10.f}, {"highDelay", 50.f}}, in);
    for (size_t i = 2400; i < in.size(); ++i)
    {
        ASSERT_EQ(delayed[0][i], plain[0][i - 480]) << i;
        ASSERT_EQ(delayed[1][i], plain[1][i - 2400]) << i;
    }
}

TEST_F(JpLr4, ChangesWhilePlayingDoNotClick)
{
    const std::vector<Settings> changes{{{"cutoff", 40.f}},   {{"cutoff", 8000.f}},  {{"slope", 0.f}},
                                        {{"lowDelay", 7.f}},  {{"highDelay", 3.f}},  {{"invertHigh", 1.f}},
                                        {{"lowLevel", 12.f}}, {{"highLevel", -60.f}}};
    const auto in = sine(237.0);
    for (const auto& change : changes)
    {
        const auto plugin = instance({});
        const auto out = plugin->processAll({in}, in.size(), 128, false,
                                            [&](const size_t pos)
                                            {
                                                if (pos == 128 * 100)
                                                {
                                                    for (const auto& [symbol, value] : change)
                                                    {
                                                        plugin->setControl(symbol, value);
                                                    }
                                                }
                                            });
        for (const auto& output : out)
        {
            // the largest step of a steady sine at the largest output level, with some room
            float peak = 0.f;
            for (const float v : output)
            {
                peak = std::max(peak, std::abs(v));
            }
            const auto limit = static_cast<float>(1.3 * 2.0 * std::sin(c_pi * 237.0 / 48000.0)) * std::max(peak, 0.25f);
            EXPECT_LT(largestStep(output, 4800), limit) << change.begin()->first << " " << change.begin()->second;
        }
    }
}

TEST_F(JpLr4, TheCutoffJumpingBetweenItsEndsDoesNotZipper)
{
    const auto in = sine(237.0, 192000);
    const auto plugin = instance({});
    const auto out = plugin->processAll({in}, in.size(), 128, false,
                                        [&](const size_t pos)
                                        {
                                            // every 19 blocks, about 50 ms
                                            if (pos % (128 * 19) == 0)
                                            {
                                                const bool up = (pos / (128 * 19)) % 2 == 0;
                                                plugin->setControl("cutoff", up ? 8000.f : 40.f);
                                            }
                                        });
    const float steady = largestStep(in, 1);
    EXPECT_LT(largestStep(out[0], 4800), 1.3f * steady);
    EXPECT_LT(largestStep(out[1], 4800), 1.3f * steady);
}

}
