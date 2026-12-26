// Integration tests of jaysorgan through the built LV2 binary (<build>/lv2/jaypacks-jaysorgan.lv2): notes in, tones
// out, with the ports of jaysorgan.json and the scripts of the bundle. The sound of the engine is tested in
// tests/unit/Plugins/JaysOrganEngine_test.cpp, the scripts in JaysOrganPedal_test.cpp.

#include <algorithm>
#include <array>
#include <cmath>
#include <filesystem>
#include <fstream>
#include <gtest/gtest.h>
#include <map>
#include <memory>
#include <string>
#include <unistd.h>
#include <vector>

#include "Lv2Host.h"
#include "dsp/Analysis/ToneFit.h"
#include "plugins/jaysorgan/JaysOrganPedal.h"

namespace jp::host
{

namespace
{
constexpr double c_fs{48000.0};
constexpr float c_firstUserScript{17.0f};
constexpr double c_a4{440.0};
using Settings = std::map<std::string, float>;

/// The script Drawbars with the 8' drawbar of the upper manual alone.
const Settings c_eightFootOnly{{"user1", 0.0f}, {"user2", 100.0f}, {"user3", 0.0f}, {"user4", 0.0f}, {"user5", 0.0f}};

Settings with(Settings settings, const Settings& changes)
{
    for (const auto& [symbol, value] : changes)
    {
        settings[symbol] = value;
    }
    return settings;
}

std::vector<float> run(Instance& plugin, const double seconds, const size_t blockSize = 128)
{
    return plugin.process(std::vector<float>(static_cast<size_t>(seconds * c_fs)), blockSize);
}

/// Level of a tone in dB relative to full scale, over the whole signal.
double levelDb(const std::vector<float>& x, const double frequency)
{
    ToneFit fit(frequency, c_fs);
    fit.add(x.data(), x.size());
    return 20.0 * std::log10(std::max(static_cast<double>(fit.result().amplitude), 1e-9));
}

float peak(const std::vector<float>& x)
{
    float largest = 0.0f;
    for (const float v : x)
    {
        largest = std::max(largest, std::fabs(v));
    }
    return largest;
}
}

class JaysOrgan : public ::testing::Test
{
  protected:
    static void SetUpTestSuite()
    {
        s_bundle = std::make_unique<BundleInfo>(readBundle(fs::path(JP_LV2_DIR) / "jaypacks-jaysorgan.lv2"));
        s_library = std::make_unique<Library>(*s_bundle);
        s_userFolder = fs::current_path() / "jaysorgan-host-test" / ("user-" + std::to_string(::getpid()));
        fs::remove_all(s_userFolder);
        fs::create_directories(s_userFolder / "jaysorgan");
        ::setenv("JP_SCRIPT_DIR", s_userFolder.c_str(), 1);
    }

    static void TearDownTestSuite()
    {
        ::unsetenv("JP_SCRIPT_DIR");
        fs::remove_all(s_userFolder);
        s_library.reset();
        s_bundle.reset();
    }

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

    /// One second of a held note after half a second to settle.
    static std::vector<float> held(const Settings& settings, const uint8_t note)
    {
        const auto plugin = instance(settings);
        plugin->sendMidi(0, 0x90, note, 100);
        run(*plugin, 0.5);
        return run(*plugin, 1.0);
    }

    static void writeUser(const std::string& text)
    {
        std::ofstream(s_userFolder / "jaysorgan" / "user-1.lua", std::ios::binary | std::ios::trunc) << text;
    }

    static std::unique_ptr<BundleInfo> s_bundle;
    static std::unique_ptr<Library> s_library;
    static fs::path s_userFolder;
};

std::unique_ptr<BundleInfo> JaysOrgan::s_bundle;
std::unique_ptr<Library> JaysOrgan::s_library;
fs::path JaysOrgan::s_userFolder;

TEST_F(JaysOrgan, TheScriptPortListsTheScriptsOfTheBundle)
{
    for (const auto& entry : c_jaysOrganScriptEntries)
    {
        if (entry.origin == script::Origin::Factory)
        {
            EXPECT_TRUE(fs::exists(s_bundle->dir / "scripts" / (std::string(entry.name) + ".lua"))) << entry.name;
        }
    }
    for (const char* file : {"organ.lua", "API.md", "constants.lua", "AGENTS.md"})
    {
        EXPECT_TRUE(fs::exists(s_bundle->dir / "scripts" / file)) << file;
    }
    // The menu names are the file names ("Morph AB" is morph-ab), so port and table cannot drift apart.
    const std::string ttl = readFile(s_bundle->dir / "jaysorgan.ttl");
    size_t at = 0;
    for (const auto& entry : c_jaysOrganScriptEntries)
    {
        std::string label = entry.name;
        std::replace(label.begin(), label.end(), '-', ' ');
        std::string lower = ttl;
        std::transform(lower.begin(), lower.end(), lower.begin(),
                       [](const unsigned char c) { return std::tolower(c); });
        const size_t found = lower.find("\"" + label + "\"", at);
        ASSERT_NE(found, std::string::npos) << label;
        at = found;
    }
}

TEST_F(JaysOrgan, ANoteSoundsAtItsPitchAndStopsAfterItsRelease)
{
    const auto plugin = instance(c_eightFootOnly);
    EXPECT_EQ(peak(run(*plugin, 0.5)), 0.0f);
    plugin->sendMidi(0, 0x90, 69, 100);
    run(*plugin, 0.5);
    const auto tone = run(*plugin, 1.0);
    ToneFit fit(c_a4, c_fs);
    fit.add(tone.data(), tone.size());
    EXPECT_GT(fit.result().amplitude, 0.03);
    EXPECT_LT(levelDb(tone, 2.0 * c_a4), levelDb(tone, c_a4) - 30.0);
    plugin->sendMidi(0, 0x80, 69, 0);
    run(*plugin, 0.1);
    EXPECT_LT(peak(run(*plugin, 0.5)), 1e-4f);
    EXPECT_EQ(plugin->output("scriptStatus"), 1.0f);
    EXPECT_EQ(plugin->output("dropped"), 0.0f);
}

TEST_F(JaysOrgan, AUserKnobMovesItsDrawbarThreeDecibelsPerStep)
{
    const double full = levelDb(held(c_eightFootOnly, 69), c_a4);
    const double half = levelDb(held(with(c_eightFootOnly, {{"user2", 50.0f}}), 69), c_a4);
    EXPECT_NEAR(full - half, 12.0, 0.2);
    // The same knob turned while the note sounds.
    const auto plugin = instance(c_eightFootOnly);
    plugin->sendMidi(0, 0x90, 69, 100);
    run(*plugin, 0.5);
    plugin->setControl("user2", 50.0f);
    run(*plugin, 0.5);
    EXPECT_NEAR(levelDb(run(*plugin, 1.0), c_a4), half, 0.05);
}

TEST_F(JaysOrgan, VolumeIsInDecibels)
{
    const double reference = levelDb(held(c_eightFootOnly, 69), c_a4);
    const double quieter = levelDb(held(with(c_eightFootOnly, {{"vol", -20.0f}}), 69), c_a4);
    EXPECT_NEAR(reference - quieter, 20.0, 0.05);
}

TEST_F(JaysOrgan, SelectingAScriptChangesTheSoundOfAHeldNote)
{
    // Odd intervals has no octave of the key above the 8' at rest, Full organ has.
    const auto plugin = instance({{"script", 12.0f}, {"user1", 0.0f}, {"user2", 0.0f}, {"user3", 0.0f}});
    plugin->sendMidi(0, 0x90, 69, 100);
    run(*plugin, 0.5);
    const double before = levelDb(run(*plugin, 1.0), 2.0 * c_a4);
    plugin->setControl("script", 6.0f);
    for (const char* knob : {"user1", "user2", "user3"})
    {
        plugin->setControl(knob, 50.0f);
    }
    run(*plugin, 0.5);
    EXPECT_GT(levelDb(run(*plugin, 1.0), 2.0 * c_a4), before + 20.0);
    EXPECT_EQ(plugin->output("scriptStatus"), 1.0f);
}

TEST_F(JaysOrgan, AProgramChangeSelectsAUserScriptAndMovesTheScriptSettingWhereTheHostAllows)
{
    writeUser("SetDrawbars(Area.Upper, {d1 = 0, d2 = 0, d3 = 0, d4 = 8})\n");
    for (const bool canRequest : {true, false})
    {
        Instance plugin(s_library->descriptor(), *s_bundle, c_fs, canRequest);
        plugin.sendMidi(0, 0xC0, static_cast<uint8_t>(c_firstUserScript));
        run(plugin, 0.3);
        plugin.sendMidi(0, 0x90, 69, 100);
        run(plugin, 0.3);
        const auto out = run(plugin, 1.0);
        EXPECT_GT(levelDb(out, 2.0 * c_a4), -40.0) << canRequest;
        EXPECT_LT(levelDb(out, c_a4), -60.0) << canRequest;
        EXPECT_EQ(plugin.inputValue("script"), canRequest ? c_firstUserScript : 0.0f);
    }
}

TEST_F(JaysOrgan, WithMpePressureStaysWithItsFinger)
{
    // Pressure on the drawbar an octave up; two notes on two channels, only the first is pressed. Without MPE the whole
    // keyboard is one, so the pressure of any channel reaches both.
    writeUser("SetDrawbars(Area.Upper, {d1 = 0, d2 = 0, d3 = 8, d4 = 0})\nSetPressure(Area.Upper, {d4 = 8})\n");
    constexpr double c_e5{659.2};
    std::array<std::array<double, 2>, 2> octave{};
    for (const bool isMpe : {false, true})
    {
        const auto plugin = instance({{"script", c_firstUserScript}, {"mpe", isMpe ? 1.0f : 0.0f}});
        plugin->sendMidi(0, 0x91, 69, 100);
        plugin->sendMidi(0, 0x92, 76, 100);
        plugin->sendMidi(10, 0xD1, 127, 0);
        run(*plugin, 0.5);
        const auto out = run(*plugin, 1.0);
        octave[isMpe ? 1 : 0] = {levelDb(out, 2.0 * c_a4), levelDb(out, 2.0 * c_e5)};
    }
    EXPECT_GT(octave[0][0], -40.0);
    EXPECT_GT(octave[0][1], -40.0);
    EXPECT_NEAR(octave[1][0], octave[0][0], 0.5);
    EXPECT_LT(octave[1][1], octave[0][1] - 20.0);
}

TEST_F(JaysOrgan, WithMpeTheBendOfAFingerIsIgnoredOrMovesItsNoteInSemitones)
{
    // From G#4 one semitone up to A4 on channel 11 of a zone with master 10, bend range 24.
    for (const float mode : {0.0f, 1.0f, 2.0f})
    {
        const auto plugin = instance(with(c_eightFootOnly, {{"mpe", 1.0f},
                                                            {"mpeMaster", 10.0f},
                                                            {"mpeLower", 11.0f},
                                                            {"mpeUpper", 12.0f},
                                                            {"mpeBend", mode},
                                                            {"bendRange", 24.0f}}));
        plugin->sendMidi(0, 0x9A, 68, 100);
        plugin->sendMidi(0, 0x91, 81, 100); // outside the zone
        run(*plugin, 0.3);
        constexpr int c_bend{8192 + 8191 / 24};
        plugin->sendMidi(0, 0xEA, c_bend & 0x7F, c_bend >> 7);
        run(*plugin, 0.3);
        const auto out = run(*plugin, 1.0);
        const int note = mode == 0.0f ? 68 : 69;
        const double frequency = mode == 0.0f ? 415.3 : c_a4;
        const double silent = mode == 0.0f ? c_a4 : 415.3;
        EXPECT_NEAR(levelDb(out, frequency), levelDb(held(c_eightFootOnly, note), frequency), 0.05) << mode;
        EXPECT_LT(levelDb(out, silent), -60.0) << mode;
        EXPECT_LT(levelDb(out, 880.0), -60.0) << mode;
    }
}

TEST_F(JaysOrgan, TheBoardTempoDrivesTheClockOfAScript)
{
    // One drawbar opens at the second quarter note: after 1 s at 60 bpm, after 0.25 s at 240 bpm.
    writeUser("SetDrawbars(Area.Upper, {d1 = 0, d2 = 0, d3 = 0})\nSetClick({level = 0})\n"
              "function OnTick(tick) if tick == Ticks.Quarter then SetDrawbars(Area.Upper, {d3 = 8}) end end\n");
    for (const auto& [tempo, start] : std::map<float, double>{{60.0f, 1.0}, {240.0f, 0.25}})
    {
        const auto plugin = instance({{"script", c_firstUserScript}, {"hostTempo", tempo}});
        plugin->sendMidi(0, 0x90, 69, 100);
        const auto out = run(*plugin, 1.5);
        const auto first = std::find_if(out.begin(), out.end(), [](const float v) { return std::fabs(v) > 0.001f; });
        EXPECT_NEAR(static_cast<double>(first - out.begin()) / c_fs, start, 0.02) << tempo;
    }
}

TEST_F(JaysOrgan, EveryFactoryScriptRunsInTheBundle)
{
    for (size_t i = 0; i < 17; ++i)
    {
        const auto plugin = instance({{"script", static_cast<float>(i)}});
        for (const uint8_t note : {30, 50, 64, 67})
        {
            plugin->sendMidi(0, 0x90, note, 100);
        }
        const float loudest = peak(run(*plugin, 1.0));
        EXPECT_GT(loudest, 0.05f) << c_jaysOrganScriptEntries[i].name;
        EXPECT_LT(loudest, 1.0f) << c_jaysOrganScriptEntries[i].name;
        EXPECT_EQ(plugin->output("scriptStatus"), 1.0f) << c_jaysOrganScriptEntries[i].name;
        EXPECT_EQ(plugin->output("dropped"), 0.0f) << c_jaysOrganScriptEntries[i].name;
    }
}

}
