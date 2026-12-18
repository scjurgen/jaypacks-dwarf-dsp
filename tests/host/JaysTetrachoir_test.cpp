// Integration tests of Jays Tetrachoir through the built LV2 binary (<build>/lv2/jaypacks-jaystetrachoir.lv2):
// the intervals that come out of the audio for the notes that go in.

#include <algorithm>
#include <array>
#include <cmath>
#include <gtest/gtest.h>
#include <iostream>
#include <map>
#include <memory>
#include <string>
#include <utility>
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

class Tetrachoir : public ::testing::Test
{
  protected:
    static void SetUpTestSuite()
    {
        s_bundle = std::make_unique<BundleInfo>(readBundle(fs::path(JP_LV2_DIR) / "jaypacks-jaystetrachoir.lv2"));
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

std::unique_ptr<BundleInfo> Tetrachoir::s_bundle;
std::unique_ptr<Library> Tetrachoir::s_library;

double noteHz(const double note)
{
    return 440.0 * std::exp2((note - 69.0) / 12.0);
}

/// Only voice 1, hard left, 0 dB, no dry signal.
Settings lead(const float key, const float scale, const int steps)
{
    return {
        {"dry", -60.f}, {"on1", 1.f},     {"on2", 0.f}, {"on3", 0.f},     {"on4", 0.f},
        {"wet1", 0.f},  {"pan1", -100.f}, {"key", key}, {"scale", scale}, {"interval1", static_cast<float>(7 + steps)}};
}

/// The level of the voice at the note `shift` semitones from the played one, after it has settled.
double voiceDb(const Settings& settings, const Stereo& out, const int note, const double shift)
{
    static_cast<void>(settings);
    return levelDb(out[0], noteHz(note + shift));
}

TEST_F(Tetrachoir, EachNoteOfCMajorGetsItsThirdAndFifth)
{
    const std::array<int, 7> played{60, 62, 64, 65, 67, 69, 71};
    const std::array<int, 7> third{4, 3, 3, 4, 4, 3, 3};
    const std::array<int, 7> fifth{7, 7, 7, 7, 7, 7, 6};
    for (size_t i = 0; i < played.size(); ++i)
    {
        for (const auto& [steps, shift] : {std::pair{2, third[i]}, {4, fifth[i]}})
        {
            const Settings settings = lead(0.f, 0.f, steps);
            const auto out = run(settings, sine(noteHz(played[i]), 72000));
            EXPECT_NEAR(voiceDb(settings, out, played[i], shift), 0.0, 0.3) << played[i] << " " << steps;
        }
    }
}

TEST_F(Tetrachoir, KeyAndScaleChooseTheInterval)
{
    // C has a minor third in C natural minor (scale 1) and in Bb major (key 10)
    EXPECT_NEAR(levelDb(run(lead(0.f, 1.f, 2), sine(noteHz(60), 72000))[0], noteHz(63)), 0.0, 0.3);
    EXPECT_NEAR(levelDb(run(lead(10.f, 0.f, 2), sine(noteHz(60), 72000))[0], noteHz(63)), 0.0, 0.3);
}

TEST_F(Tetrachoir, JustTunesThePureInterval)
{
    Settings settings = lead(0.f, 0.f, 2);
    settings["just"] = 1.f;
    const auto out = run(settings, sine(noteHz(60), 96000));
    EXPECT_NEAR(levelDb(out[0], noteHz(60) * 5.0 / 4.0, 48000), 0.0, 0.3);
}

TEST_F(Tetrachoir, ANoteOutsideTheScaleKeepsTheShift)
{
    // D: a minor third; then C#, which is not in C major
    auto input = sine(noteHz(62), 48000);
    const auto outside = sine(noteHz(61), 48000);
    input.insert(input.end(), outside.begin(), outside.end());
    const auto out = run(lead(0.f, 0.f, 2), input);
    EXPECT_NEAR(levelDb(out[0], noteHz(64), 72000), 0.0, 0.3);
}

TEST_F(Tetrachoir, TheShiftFollowsANewNote)
{
    auto input = sine(noteHz(62), 48000);
    const auto next = sine(noteHz(65), 48000);
    input.insert(input.end(), next.begin(), next.end());
    const auto out = run(lead(0.f, 0.f, 2), input);
    EXPECT_NEAR(levelDb({out[0].begin(), out[0].begin() + 48000}, noteHz(65), 24000), 0.0, 0.3);
    EXPECT_NEAR(levelDb(out[0], noteHz(69), 72000), 0.0, 0.3);
}

TEST_F(Tetrachoir, DefaultsAreAThirdAFifthAndAnOctaveBelow)
{
    const auto out = run({}, sine(noteHz(60), 72000));
    for (const int shift : {0, 4, 7, -12})
    {
        const double left = std::pow(10.0, levelDb(out[0], noteHz(60 + shift)) / 20.0);
        const double right = std::pow(10.0, levelDb(out[1], noteHz(60 + shift)) / 20.0);
        EXPECT_NEAR(std::sqrt(left * left + right * right), shift == 0 ? 1.0 : std::pow(10.0, -6.0 / 20.0), 0.03)
            << shift;
    }
}

TEST_F(Tetrachoir, TheFourthVoiceHasItsInterval)
{
    Settings settings = lead(0.f, 0.f, 2);
    settings["on1"] = 0.f;
    settings["on4"] = 1.f;
    settings["wet4"] = 0.f;
    settings["pan4"] = -100.f;
    settings["interval4"] = 4.f; // -4th: C to G below
    EXPECT_NEAR(levelDb(run(settings, sine(noteHz(60), 72000))[0], noteHz(55)), 0.0, 0.3);
}

TEST_F(Tetrachoir, SilenceStaysSilent)
{
    const auto out = run({}, std::vector<float>(48000, 0.f));
    for (const auto& channel : out)
    {
        for (const float v : channel)
        {
            ASSERT_EQ(v, 0.f);
        }
    }
}

}
