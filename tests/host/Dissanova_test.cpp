// Integration tests of dissanova through the built LV2 binary (<build>/lv2/jaypacks-dissanova.lv2): what a host sets on
// the ports and what the scripts do must come out of the audio.
//
// A constant input of 1 makes the plugin's output the carrier itself (wet = 1 x carrier; the dry part of Mix 100 % is
// -4e-8 of the input), so the frequency, the shape and the offset of the carrier are read from the audio directly.
// The tests that need a fixed carrier run a user script that sets it in OnStart.

#include <algorithm>
#include <chrono>
#include <cmath>
#include <filesystem>
#include <fstream>
#include <gtest/gtest.h>
#include <iostream>
#include <map>
#include <memory>
#include <string>
#include <unistd.h>
#include <vector>

#include "Lv2Host.h"
#include "dsp/Analysis/SignalStats.h"
#include "dsp/Analysis/ToneFit.h"
#include "dsp/Analysis/ZeroCrossingFrequency.h"
#include "dsp/Generators/CarrierSample.h"
#include "dsp/Numbers/Random.h"

namespace jp::host
{

namespace
{
constexpr float c_fs{48000.0f};
using Settings = std::map<std::string, float>;

constexpr float c_userScript{9.0f}; // user-1 (dissanova.json)
constexpr double c_rms{static_cast<double>(jp::c_carrierRms)};

std::vector<float> constant(const size_t length, const float value = 1.0f)
{
    return std::vector<float>(length, value);
}

std::vector<float> noise(const size_t length, const float amplitude, const uint64_t seed = 3u)
{
    Random random(seed);
    std::vector<float> out(length);
    for (auto& x : out)
    {
        x = amplitude * (2.0f * random.uniform() - 1.0f);
    }
    return out;
}

double frequencyOf(const std::vector<float>& x, const size_t from)
{
    ZeroCrossingFrequency counter(c_fs, 0.05f);
    counter.add(x.data() + from, x.size() - from);
    return counter.frequency();
}

double cents(const double hz, const double reference)
{
    return 1200.0 * std::log2(hz / reference);
}
}

class Dissanova : public ::testing::Test
{
  protected:
    static void SetUpTestSuite()
    {
        s_bundle = std::make_unique<BundleInfo>(readBundle(fs::path(JP_LV2_DIR) / "jaypacks-dissanova.lv2"));
        s_library = std::make_unique<Library>(*s_bundle);
        s_userFolder = fs::current_path() / "dissanova-host-test" / ("user-" + std::to_string(::getpid()));
        fs::remove_all(s_userFolder);
        fs::create_directories(s_userFolder / "dissanova");
        ::setenv("JP_SCRIPT_DIR", s_userFolder.c_str(), 1);
    }

    static void TearDownTestSuite()
    {
        ::unsetenv("JP_SCRIPT_DIR");
        fs::remove_all(s_userFolder);
        s_library.reset();
        s_bundle.reset();
    }

    /// The text of user-1, for the plugins made from now on (the script is loaded when a plugin is activated).
    static void writeUser(const std::string& text, const int edit = 1)
    {
        const fs::path path = s_userFolder / "dissanova" / "user-1.lua";
        {
            std::ofstream out(path, std::ios::binary | std::ios::trunc);
            out << text;
        }
        fs::last_write_time(path, fs::file_time_type::clock::now() + std::chrono::seconds(edit));
    }

    /// A fresh instance at c_fs with these settings, activated as a host does after setting the ports.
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

    static std::vector<float> run(const Settings& settings, const std::vector<float>& input, const size_t block = 128)
    {
        return instance(settings)->process(input, block);
    }

    /// The plugin running the user script `text`, with these port settings besides.
    static std::vector<float> runScript(const std::string& text, const std::vector<float>& input,
                                        Settings settings = {})
    {
        writeUser(text);
        settings["script"] = c_userScript;
        return run(settings, input);
    }

    static std::string userLog()
    {
        const fs::path path = s_userFolder / "dissanova" / "user-1.log";
        return fs::exists(path) ? readFile(path) : std::string();
    }

    static std::unique_ptr<BundleInfo> s_bundle;
    static std::unique_ptr<Library> s_library;
    static fs::path s_userFolder;
};

std::unique_ptr<BundleInfo> Dissanova::s_bundle;
std::unique_ptr<Library> Dissanova::s_library;
fs::path Dissanova::s_userFolder;

TEST_F(Dissanova, Mix0IsTheInput)
{
    const auto input = noise(48000, 0.5f);
    EXPECT_EQ(run({{"mix", 0.0f}}, input), input);
}

TEST_F(Dissanova, TempoSyncAndStepDoNotChangeAScriptThatDoesNotUseTheClock)
{
    // Classic has no steps: the clock settings act only on a script with OnStep, OnTimer or OnTick
    const auto input = noise(48000, 0.5f);
    const auto reference = run({}, input);
    EXPECT_EQ(run({{"tempo", 20.0f}}, input), reference);
    EXPECT_EQ(run({{"tempo", 300.0f}}, input), reference);
    EXPECT_EQ(run({{"sync", 1.0f}}, input), reference);
    EXPECT_EQ(run({{"step", 0.0f}}, input), reference);
    EXPECT_EQ(run({{"step", 9.0f}}, input), reference);
}

TEST_F(Dissanova, TheSameSettingsGiveTheSameAudioEveryTime)
{
    const auto input = noise(48000, 0.5f);
    const auto first = run({}, input);
    for (int i = 0; i < 3; ++i)
    {
        EXPECT_EQ(run({}, input), first) << i;
    }
}

TEST_F(Dissanova, AScriptThatSetsNothingIsARingModulatorWithASineAt440Hz)
{
    const auto output = runScript("-- nothing\n", constant(48000));
    const double hz = frequencyOf(output, 4800);
    std::cout << "[ default  ] carrier of a script that sets nothing: " << hz << " Hz\n";
    EXPECT_NEAR(cents(hz, 440.0), 0.0, 1.0);
    // 1 x carrier: a sine of the RMS of the carrier
    SignalStats stats;
    stats.add(output.data() + 4800, output.size() - 4800);
    EXPECT_NEAR(stats.rms(), c_rms, 0.002);
}

TEST_F(Dissanova, ClassicXMovesTheCarrierFromTwentyHertzToFiveKilohertzOnALogScale)
{
    for (const auto& [x, expected] : {std::pair{0.0f, 20.0}, std::pair{25.0f, 20.0 * std::pow(250.0, 0.25)},
                                      std::pair{50.0f, 20.0 * std::sqrt(250.0)},
                                      std::pair{75.0f, 20.0 * std::pow(250.0, 0.75)}, std::pair{100.0f, 5000.0}})
    {
        const auto output = run({{"x", x}, {"y", 0.0f}}, constant(96000));
        const double hz = frequencyOf(output, 24000);
        std::cout << "[ classic  ] X " << x << ": carrier " << hz << " Hz (expected " << expected << ")\n";
        EXPECT_NEAR(cents(hz, expected), 0.0, 3.0) << x;
    }
}

TEST_F(Dissanova, ClassicYIsTheShapeOfTheOddFamily)
{
    // 440 Hz carrier, 1 x carrier at the output: a sine has a crest factor of sqrt(2); a square band-limited to 27
    // harmonics overshoots by 9 % of its step at the edges (Gibbs), so its peak is 1.18 times its plateau
    for (const auto& [y, crest] : {std::pair{0.0f, std::sqrt(2.0)}, std::pair{100.0f, 1.18}})
    {
        const auto output = run({{"x", 56.0f}, {"y", y}}, constant(48000));
        SignalStats stats;
        stats.add(output.data() + 9600, output.size() - 9600);
        std::cout << "[ classic  ] Y " << y << ": crest factor " << stats.peak() / stats.rms() << "\n";
        EXPECT_NEAR(stats.peak() / stats.rms(), crest, 0.03) << y;
        EXPECT_NEAR(stats.rms(), c_rms, 0.003) << y;
    }
}

TEST_F(Dissanova, AValueOutsideItsRangeIsClampedAndSaidInTheLog)
{
    // SetDCOffset(5) is 1: a gate, which for a sine carrier lies between 0 and 1 around 0.5
    const auto output = runScript("function OnStart()\n    SetDCOffset(5, { glide = 0 })\nend\n", constant(48000));
    float lowest = 1e9f;
    float highest = -1e9f;
    double sum = 0.0;
    for (size_t i = 9600; i < output.size(); ++i)
    {
        lowest = std::min(lowest, output[i]);
        highest = std::max(highest, output[i]);
        sum += static_cast<double>(output[i]);
    }
    EXPECT_GE(lowest, -1e-6f);
    EXPECT_LE(highest, 1.0f + 1e-6f);
    EXPECT_NEAR(sum / static_cast<double>(output.size() - 9600), 0.5, 0.01);
    const std::string log = userLog();
    EXPECT_NE(log.find("SetDCOffset: 'offset' = 5 is outside 0..1, clamped to 1"), std::string::npos) << log;
}

TEST_F(Dissanova, AFrequencyAboveTheRangeIsClampedToAQuarterOfTheSampleRate)
{
    // 1e6 Hz is clamped by the script layer to 12000 Hz (a quarter of 48 kHz): a sine carrier sampled at 4 per cycle
    const auto output =
        runScript("function OnStart()\n    SetFrequency(1000000, { glide = 0 })\nend\n", constant(48000));
    // at fs / 4 a sine takes the values 0, +A, 0, -A for phase 0; with the carrier amplitude sqrt(2) c the peak is that
    float peak = 0.0f;
    for (size_t i = 9600; i < output.size(); ++i)
    {
        peak = std::max(peak, std::abs(output[i]));
    }
    EXPECT_GT(peak, 0.5f);
    EXPECT_NE(userLog().find("SetFrequency: 'hz' = 1e+06 is outside 0.1..12000, clamped to 12000"), std::string::npos)
        << userLog();
}

TEST_F(Dissanova, TheStatusOfTheScriptIsOkAndABrokenUserScriptIsReported)
{
    auto good = instance({});
    static_cast<void>(good->process(noise(4800, 0.1f), 128));
    EXPECT_EQ(good->output("scriptStatus"), 1.0f);
    writeUser("this is not lua (\n");
    auto bad = instance({{"script", c_userScript}});
    static_cast<void>(bad->process(noise(4800, 0.1f), 128));
    EXPECT_EQ(bad->output("scriptStatus"), 3.0f) << "compile error";
    EXPECT_EQ(bad->output("late"), 0.0f);
    EXPECT_EQ(bad->output("dropped"), 0.0f);
}

TEST_F(Dissanova, TheNotesLibraryOfTheBundleImportsAndConvertsNotesToHertz)
{
    // A5 is note 81: 880 Hz
    const auto output = runScript(
        "import \"notes\"\nfunction OnStart()\n    SetFrequency(Notes.hz(81), { glide = 0 })\nend\n", constant(48000));
    const double hz = frequencyOf(output, 9600);
    EXPECT_NEAR(cents(hz, 880.0), 0.0, 1.0) << hz;
    std::cout << "[ notes    ] Notes.hz(81) gives a carrier of " << hz << " Hz\n";
}

TEST_F(Dissanova, EveryFactoryScriptLoadsWithStatusOk)
{
    const fs::path scripts = s_bundle->dir / "scripts";
    for (int script = 0; script < 9; ++script)
    {
        auto plugin = instance({{"script", static_cast<float>(script)}});
        static_cast<void>(plugin->process(noise(24000, 0.3f), 128));
        EXPECT_EQ(plugin->output("scriptStatus"), 1.0f) << "script " << script;
        EXPECT_EQ(plugin->output("dropped"), 0.0f) << "script " << script;
    }
    for (const char* name : {"classic", "pentatonic-hop", "interval", "pentatonic-follow", "noise-breath", "texture",
                             "siren", "dive", "gate"})
    {
        const std::string text = readFile(scripts / (std::string(name) + ".lua"));
        EXPECT_NE(text.find("-- X:"), std::string::npos) << name << " documents X in its header";
        EXPECT_NE(text.find("-- Y:"), std::string::npos) << name << " documents Y in its header";
    }
}

TEST_F(Dissanova, TheFactoryPresetsSetTheScriptMixTempoXAndYAndNothingElse)
{
    const std::string presets = readFile(s_bundle->dir / "presets.ttl");
    size_t count = 0;
    std::vector<bool> scripts(9, false);
    for (size_t at = presets.find("a pset:Preset"); at != std::string::npos; at = presets.find("a pset:Preset", at + 1))
    {
        ++count;
        const size_t end = std::min(presets.find("a pset:Preset", at + 1), presets.size());
        const std::string block = presets.substr(at, end - at);
        std::vector<std::string> symbols;
        for (size_t k = block.find("lv2:symbol \""); k != std::string::npos; k = block.find("lv2:symbol \"", k + 1))
        {
            const size_t from = k + 12;
            symbols.push_back(block.substr(from, block.find('"', from) - from));
        }
        EXPECT_EQ(symbols, (std::vector<std::string>{"mix", "tempo", "script", "x", "y"})) << block;
        const size_t value = block.find("pset:value", block.find("\"script\""));
        const auto script = static_cast<size_t>(std::stof(block.substr(value + 10)));
        ASSERT_LT(script, scripts.size());
        scripts[script] = true;
    }
    EXPECT_EQ(count, 9u) << "one preset per factory script";
    EXPECT_EQ(std::count(scripts.begin(), scripts.end(), true), 9) << "each script once";
}

TEST_F(Dissanova, GateSwitchesTheInputBetweenZeroAndOneInTimeWithTheTempo)
{
    // X 55 is a cycle of 2 steps, 7 steps per second at 105 bpm and 1/16: 3.5 Hz,
    // Y 30 is a duty of 50 % - 0.6 * 30 % = 32 %; a constant input shows the gate
    const auto output = run({{"script", 8.0f}, {"x", 55.0f}, {"y", 30.0f}}, constant(240000));
    size_t high = 0;
    size_t low = 0;
    size_t between = 0;
    size_t rising = 0;
    for (size_t i = 9600; i < output.size(); ++i)
    {
        high += output[i] > 0.99f ? 1 : 0;
        low += output[i] < 0.01f ? 1 : 0;
        between += (output[i] >= 0.01f && output[i] <= 0.99f) ? 1 : 0;
        rising += (output[i - 1] < 0.5f && output[i] >= 0.5f) ? 1 : 0;
    }
    const double length = static_cast<double>(output.size() - 9600);
    std::cout << "[ gate     ] " << high << " samples at 1, " << low << " at 0, " << between << " on the edges, "
              << rising << " cycles in " << length / 48000.0 << " s; open " << static_cast<double>(high) / length
              << "\n";
    EXPECT_LT(static_cast<double>(between) / length, 0.05) << "the edges only";
    EXPECT_NEAR(static_cast<double>(rising) / (length / 48000.0), 3.5, 0.2);
    EXPECT_NEAR(static_cast<double>(high) / length, 0.32, 0.03);
    for (size_t i = 9600; i < output.size(); ++i)
    {
        ASSERT_GE(output[i], -1e-6f);
        ASSERT_LE(output[i], 1.0f + 1e-6f);
    }
}

TEST_F(Dissanova, GateCyclesFollowTheTempoAndStartOnAStep)
{
    // 210 bpm is 14 steps per second: X 55 (2 steps) makes 7 cycles per second
    const auto output = run({{"script", 8.0f}, {"x", 55.0f}, {"y", 30.0f}, {"tempo", 210.0f}}, constant(96000));
    size_t rising = 0;
    for (size_t i = 9600; i < output.size(); ++i)
    {
        rising += (output[i - 1] < 0.5f && output[i] >= 0.5f) ? 1 : 0;
    }
    EXPECT_NEAR(static_cast<double>(rising) / (static_cast<double>(output.size() - 9600) / 48000.0), 7.0, 0.6);
    // X 0 is a cycle of 16 steps: a bar, 0.875 cycles per second at 14 steps per second
    const auto slow = run({{"script", 8.0f}, {"x", 0.0f}, {"y", 30.0f}, {"tempo", 210.0f}}, constant(96000));
    size_t slowRising = 0;
    for (size_t i = 9600; i < slow.size(); ++i)
    {
        slowRising += (slow[i - 1] < 0.5f && slow[i] >= 0.5f) ? 1 : 0;
    }
    EXPECT_EQ(slowRising, 1u) << "one cycle in the 1.8 s after the first";
}

TEST_F(Dissanova, TheBundleHasTheScriptsAndTheGeneratedReference)
{
    const fs::path scripts = s_bundle->dir / "scripts";
    for (const char* name : {"classic.lua", "notes.lua", "API.md", "constants.lua", "AGENTS.md"})
    {
        EXPECT_TRUE(fs::exists(scripts / name)) << name;
    }
    const std::string api = readFile(scripts / "API.md");
    for (const char* command : {"SetFrequency", "SetFamily", "SetShape", "SetDCOffset", "SetPreLowpass",
                                "SetPostLowpass", "ResetPhase", "SetDrift", "SetTimer", "GetX", "OnNewPitch"})
    {
        EXPECT_NE(api.find(command), std::string::npos) << command;
    }
    EXPECT_NE(api.find("In the Noise family the frequency acts only on the tone part"), std::string::npos)
        << "the reference says that the frequency of the Noise family acts only on the tone part";
    EXPECT_NE(readFile(scripts / "constants.lua").find("Noise"), std::string::npos);
}

}
