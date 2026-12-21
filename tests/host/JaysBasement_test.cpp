// Integration tests of Jays Basement through the built LV2 binary (<build>/lv2/jaypacks-jaysbasement.lv2): what a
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

class JaysBasement : public ::testing::Test
{
  protected:
    static void SetUpTestSuite()
    {
        s_bundle = std::make_unique<BundleInfo>(readBundle(fs::path(JP_LV2_DIR) / "jaypacks-jaysbasement.lv2"));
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

std::unique_ptr<BundleInfo> JaysBasement::s_bundle;
std::unique_ptr<Library> JaysBasement::s_library;

TEST_F(JaysBasement, DefaultIsAnOctaveDownOnBothSides)
{
    const auto out = run({}, sine(440.0, 72000));
    EXPECT_NEAR(levelDb(out[0], 220.0), -3.01, 0.1);
    EXPECT_NEAR(levelDb(out[1], 220.0), -3.01, 0.1);
    EXPECT_LT(levelDb(out[0], 440.0), -40.0);
}

TEST_F(JaysBasement, PitchSetsTheIntervalWithFractions)
{
    for (const float pitch : {-5.f, -7.f, -0.1f, -11.99f, 0.1f, 5.f, 7.f, 12.f})
    {
        const auto out = run({{"pitch1", pitch}, {"pan1", -100.f}}, sine(440.0, 72000));
        const double hz = 440.0 * std::exp2(pitch / 12.0);
        const double level = levelDb(out[0], hz);
        std::cout << "[ basement ] pitch " << pitch << ": " << level << " dB at " << hz << " Hz\n";
        EXPECT_NEAR(level, 0.0, 0.2) << pitch;
    }
}

TEST_F(JaysBasement, DryIsNotDelayedStaysInTheCentreAndIsInDb)
{
    const auto input = sine(440.0, 4800);
    const auto gain = static_cast<float>(std::pow(10.0, -6.0 / 20.0) * std::sqrt(0.5));
    for (const float pan : {-100.f, 0.f, 100.f})
    {
        const auto out = run({{"dry", -6.f}, {"wet1", -60.f}, {"pan1", pan}}, input);
        for (size_t i = 0; i < input.size(); ++i)
        {
            ASSERT_NEAR(out[0][i], gain * input[i], 1e-6f) << pan << " " << i;
            ASSERT_NEAR(out[1][i], gain * input[i], 1e-6f) << pan << " " << i;
        }
    }
}

TEST_F(JaysBasement, WetOutputIsTheShiftedSignalAloneAtTheWetLevelUnpanned)
{
    const auto input = sine(440.0, 72000);
    for (const float wet : {0.f, -6.f, 6.f})
    {
        for (const float pan : {-100.f, 0.f, 100.f})
        {
            const auto out = run({{"dry", 0.f}, {"wet1", wet}, {"pan1", pan}}, input);
            ASSERT_EQ(out.size(), 3u);
            EXPECT_NEAR(levelDb(out[2], 220.0), static_cast<double>(wet), 0.2) << wet << " " << pan;
            EXPECT_LT(levelDb(out[2], 440.0), -40.0) << "no dry in the wet output";
        }
    }
    const auto muted = run({{"dry", 0.f}, {"wet1", -60.f}}, input);
    for (const float sample : muted[2])
    {
        ASSERT_EQ(sample, 0.f);
    }
}

TEST_F(JaysBasement, PanPlacesTheShiftedSignalAtConstantPower)
{
    const auto input = sine(440.0, 72000);
    for (const float pan : {-100.f, 0.f, 50.f, 100.f})
    {
        const auto out = run({{"pan1", pan}}, input);
        const double angle = test::c_pi / 4.0 * (pan / 100.0 + 1.0);
        const double left = std::pow(10.0, levelDb(out[0], 220.0) / 20.0);
        const double right = std::pow(10.0, levelDb(out[1], 220.0) / 20.0);
        EXPECT_NEAR(left, std::cos(angle), 0.01) << pan;
        EXPECT_NEAR(right, std::sin(angle), 0.01) << pan;
    }
}

TEST_F(JaysBasement, TheDelayIsTheTotalAndNoLessThanTheLatency)
{
    // at pitch 0 the vocoder is a pure delay
    std::vector<float> input(96000);
    unsigned state = 1;
    for (float& x : input)
    {
        state = state * 1103515245u + 12345u;
        x = static_cast<float>(state >> 16 & 0x7fff) / 32768.f - 0.5f;
    }
    const std::vector<std::pair<float, size_t>> latencies{{0.f, 1280}, {1.f, 1024}};
    for (const auto& [economy, latency] : latencies)
    {
        for (const float delayMs : {0.f, 10.f, 100.f})
        {
            const auto out = run({{"pitch1", 0.f}, {"economy", economy}, {"delay1", delayMs}, {"pan1", -100.f}}, input);
            size_t best = 0;
            double bestSum = 0.0;
            for (size_t lag = 0; lag < 6000; ++lag)
            {
                double sum = 0.0;
                for (size_t i = 8000; i < 40000; ++i)
                {
                    sum += static_cast<double>(out[0][i + lag]) * input[i];
                }
                if (sum > bestSum)
                {
                    bestSum = sum;
                    best = lag;
                }
            }
            EXPECT_EQ(best, std::max(latency, static_cast<size_t>(delayMs * 48.f))) << economy << " " << delayMs;
        }
    }
}

TEST_F(JaysBasement, OneSecondOfDelayAt96kHz)
{
    const double rate = 96000.0;
    std::vector<float> input = sine(440.0, 96000 + 48000, rate);
    std::fill(input.begin() + 9600, input.end(), 0.f);
    const auto out = run({{"pitch1", 0.f}, {"delay1", 1000.f}, {"pan1", -100.f}}, input, rate);
    const auto energy = [&out](const size_t from, const size_t to)
    {
        double sum = 0.0;
        for (size_t i = from; i < to; ++i)
        {
            sum += static_cast<double>(out[0][i]) * out[0][i];
        }
        return sum;
    };
    // the second includes the vocoder's latency; its window smears a little of the onset up to that far ahead
    EXPECT_LT(energy(0, 96000 - 1280), 1e-9);
    EXPECT_LT(energy(96000 - 1280, 96000), 1.0);
    EXPECT_GT(energy(96000, 96000 + 9600), 100.0);
}

TEST_F(JaysBasement, SwitchingEconomyDoesNotClick)
{
    const auto input = sine(440.0, 48000);
    auto plugin = instance({{"pitch1", -5.f}, {"pan1", -100.f}});
    std::vector<float> out;
    int number = 0;
    for (size_t at = 0; at < input.size(); at += 9600)
    {
        plugin->setControl("economy", static_cast<float>(number++ % 2));
        const std::vector<float> part(input.begin() + static_cast<long>(at),
                                      input.begin() + static_cast<long>(at + 9600));
        const auto block = plugin->processAll({part}, part.size(), 128);
        out.insert(out.end(), block[0].begin(), block[0].end());
    }
    float step = 0.f;
    for (size_t i = 1; i < out.size(); ++i)
    {
        step = std::max(step, std::abs(out[i] - out[i - 1]));
    }
    // the steepest step of the shifted sine (330 Hz at 0.5) is 0.0216
    std::cout << "[ basement ] largest step with Economy switches " << step << "\n";
    EXPECT_LT(step, 0.03f);
    EXPECT_NEAR(levelDb(out, 440.0 * std::exp2(-5.0 / 12.0), 43200), 0.0, 0.2);
}

TEST_F(JaysBasement, ThePitchFollowsTheKnobWithin25Ms)
{
    const auto input = sine(1000.0, 96000);
    auto plugin = instance({{"pitch1", -12.f}, {"pan1", -100.f}});
    const std::vector<float> first(input.begin(), input.begin() + 48000);
    const std::vector<float> second(input.begin() + 48000, input.end());
    plugin->processAll({first}, first.size(), 128);
    plugin->setControl("pitch1", 0.f);
    const auto out = plugin->processAll({second}, second.size(), 128)[0];
    // frequency from the rising zero crossings in the 5 ms after 25 ms
    double begin = -1.0;
    double end = 0.0;
    int periods = 0;
    for (size_t i = 1200; i < 1440; ++i)
    {
        if (out[i] <= 0.f && out[i + 1] > 0.f)
        {
            end = static_cast<double>(i) + out[i] / (out[i] - out[i + 1]);
            periods += begin < 0.0 ? 0 : 1;
            begin = begin < 0.0 ? end : begin;
        }
    }
    ASSERT_GT(periods, 0);
    const double semitones = 12.0 * std::log2(48000.0 * periods / (end - begin) / 1000.0);
    std::cout << "[ basement ] 25 ms after the step from -12 to 0: " << semitones << " st\n";
    EXPECT_GT(semitones, -1.2);
}

}
