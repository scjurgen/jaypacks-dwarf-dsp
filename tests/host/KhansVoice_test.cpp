// Integration tests of Khans Voice through the built LV2 binary (<build>/lv2/jaypacks-khansvoice.lv2): what a
// host sets on the ports comes out of the audio (both outputs).

#include <algorithm>
#include <cmath>
#include <gtest/gtest.h>
#include <iostream>
#include <map>
#include <memory>
#include <string>
#include <vector>

#include "Lv2Host.h"
#include "dsp/Analysis/ToneFit.h"
#include "tests/unit/TestHelpers.h"

namespace jp::host
{

namespace
{
using Settings = std::map<std::string, float>;
using Stereo = std::vector<std::vector<float>>;

std::vector<float> sine(const double hz, const size_t length, const double rate = 48000.0)
{
    std::vector<float> out(length);
    for (size_t i = 0; i < length; ++i)
    {
        out[i] = static_cast<float>(0.5 * std::sin(2.0 * test::c_pi * hz * static_cast<double>(i) / rate));
    }
    return out;
}

/// Level of a sine at hz against the 0.5 input, dB, from sample `from` on.
double levelDb(const std::vector<float>& x, const double hz, const size_t from = 24000, const double rate = 48000.0)
{
    ToneFit tone(hz, rate);
    tone.add(x.data() + from, x.size() - from);
    return test::toDb(tone.result().amplitude / 0.5);
}
}

class KhansVoice : public ::testing::Test
{
  protected:
    static void SetUpTestSuite()
    {
        s_bundle = std::make_unique<BundleInfo>(readBundle(fs::path(JP_LV2_DIR) / "jaypacks-khansvoice.lv2"));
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

    static Stereo run(const Settings& settings, const std::vector<float>& input, const double rate = 48000.0)
    {
        return instance(settings, rate)->processAll({input}, input.size(), 128);
    }

    static std::unique_ptr<BundleInfo> s_bundle;
    static std::unique_ptr<Library> s_library;
};

std::unique_ptr<BundleInfo> KhansVoice::s_bundle;
std::unique_ptr<Library> KhansVoice::s_library;

/// Settings with only voice n (1 to 4) sounding, hard left, at 0 dB, and no dry signal.
Settings only(const int n)
{
    Settings settings{{"dry", -60.f}};
    for (int v = 1; v <= 4; ++v)
    {
        settings["on" + std::to_string(v)] = v == n ? 1.f : 0.f;
    }
    settings["wet" + std::to_string(n)] = 0.f;
    settings["pan" + std::to_string(n)] = -100.f;
    return settings;
}

TEST_F(KhansVoice, DefaultIsFourVoicesBelowTheInput)
{
    const auto out = run({}, sine(440.0, 72000));
    for (const double semitones : {0.0, -3.0, -5.0, -8.0, -10.0})
    {
        const double hz = 440.0 * std::exp2(semitones / 12.0);
        const double left = std::pow(10.0, levelDb(out[0], hz) / 20.0);
        const double right = std::pow(10.0, levelDb(out[1], hz) / 20.0);
        const double power = std::sqrt(left * left + right * right);
        // dry at 0 dB, each voice at -6 dB
        EXPECT_NEAR(power, semitones == 0.0 ? 1.0 : std::pow(10.0, -6.0 / 20.0), 0.02) << semitones;
    }
}

TEST_F(KhansVoice, EveryVoiceHasItsOwnPitch)
{
    for (int n = 1; n <= 4; ++n)
    {
        Settings settings = only(n);
        settings["pitch" + std::to_string(n)] = static_cast<float>(3 * n - 7);
        const auto out = run(settings, sine(440.0, 72000));
        EXPECT_NEAR(levelDb(out[0], 440.0 * std::exp2((3 * n - 7) / 12.0)), 0.0, 0.2) << n;
    }
}

TEST_F(KhansVoice, TheDryLevelCountsOnce)
{
    const auto input = sine(440.0, 4800);
    const auto out = run({{"dry", 0.f}, {"wet1", -60.f}, {"wet2", -60.f}, {"wet3", -60.f}, {"wet4", -60.f}}, input);
    for (size_t i = 0; i < input.size(); ++i)
    {
        ASSERT_NEAR(out[0][i], std::sqrt(0.5f) * input[i], 1e-6f) << i;
        ASSERT_NEAR(out[1][i], std::sqrt(0.5f) * input[i], 1e-6f) << i;
    }
}

TEST_F(KhansVoice, SwitchingAVoiceFadesItOutAndInAgain)
{
    const auto input = sine(440.0, 48000);
    Settings settings = only(2);
    settings["pitch2"] = -5.f;
    settings["delay2"] = 200.f;
    auto plugin = instance(settings);
    const std::vector<float> part(input.begin(), input.begin() + 24000);
    std::vector<float> out = plugin->processAll({part}, part.size(), 128)[0];
    const auto more = [&](const float on)
    {
        plugin->setControl("on2", on);
        const auto block = plugin->processAll({part}, part.size(), 128)[0];
        out.insert(out.end(), block.begin(), block.end());
    };
    more(0.f);
    more(1.f);
    float step = 0.f;
    for (size_t i = 1; i < out.size(); ++i)
    {
        step = std::max(step, std::abs(out[i] - out[i - 1]));
    }
    std::cout << "[ khans    ] largest step with voice switches " << step << "\n";
    EXPECT_LT(step, 0.03f);
    for (size_t i = 25000; i < 48000; ++i)
    {
        ASSERT_NEAR(out[i], 0.f, 1e-6f) << i; // off
    }
    // up to the delay: the line holds 200 ms less the latency
    for (size_t i = 48000; i < 48000 + 8000; ++i)
    {
        ASSERT_NEAR(out[i], 0.f, 1e-6f) << i; // on again: nothing from before comes out of the 200 ms delay
    }
    EXPECT_NEAR(levelDb({out.end() - 9600, out.end()}, 440.0 * std::exp2(-5.0 / 12.0), 0), 0.0, 0.2);
}

TEST_F(KhansVoice, SyncGivesTheNoteValueAtTheTempo)
{
    std::vector<float> input(96000, 0.f);
    const auto burst = sine(440.0, 4800);
    std::copy(burst.begin(), burst.end(), input.begin());
    struct Case
    {
        float sync;
        float tempo;
        size_t samples;
    };
    // 11 is 1/4, 17 is 1/1
    for (const Case c : {Case{11.f, 120.f, 24000}, Case{11.f, 90.f, 32000}, Case{17.f, 160.f, 72000}})
    {
        Settings settings = only(1);
        settings["pitch1"] = 0.f;
        settings["sync1"] = c.sync;
        settings["tempo"] = c.tempo;
        const auto out = run(settings, input);
        const auto peakFrom = [&out](const size_t from, const size_t to)
        {
            float peak = 0.f;
            for (size_t i = from; i < to; ++i)
            {
                peak = std::max(peak, std::abs(out[0][i]));
            }
            return peak;
        };
        EXPECT_LT(peakFrom(0, c.samples - 1280), 1e-4f) << c.sync << " " << c.tempo;
        EXPECT_GT(peakFrom(c.samples + 1000, c.samples + 3000), 0.45f) << c.sync << " " << c.tempo;
        EXPECT_LT(peakFrom(c.samples + 4800 + 1280, c.samples + 9600), 1e-4f) << c.sync << " " << c.tempo;
    }
}

}
