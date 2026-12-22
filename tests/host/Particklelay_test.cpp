// Integration tests of particklelay through the built LV2 binary (<build>/lv2/jaypacks-particklelay.lv2): the bundle's
// scripts and documents, what a script's particles do to the audio (where an impulse comes back, how loud, which side),
// and a script that does not load. The worker runs at the end of each run() (as mod-host's does after it), so a
// particle starts one block after its tap has asked; the timing tests use that, and one test runs the worker on a
// thread of its own as the host does.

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
#include <tuple>
#include <unistd.h>
#include <vector>

#include "Lv2Host.h"
#include "dsp/Numbers/Random.h"

namespace jp::host
{

namespace
{
constexpr float c_fs{48000.0f};
constexpr float c_userScript{8.0f}; // user-1 (particklelay.json)
using Settings = std::map<std::string, float>;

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

double rmsOf(const std::vector<float>& x, const size_t begin, const size_t end)
{
    double sum = 0.0;
    for (size_t i = begin; i < end; ++i)
    {
        sum += static_cast<double>(x[i]) * static_cast<double>(x[i]);
    }
    return std::sqrt(sum / static_cast<double>(end - begin));
}
}

class Particklelay : public ::testing::Test
{
  protected:
    static void SetUpTestSuite()
    {
        s_bundle = std::make_unique<BundleInfo>(readBundle(fs::path(JP_LV2_DIR) / "jaypacks-particklelay.lv2"));
        s_library = std::make_unique<Library>(*s_bundle);
        s_userFolder = fs::current_path() / "particklelay-host-test" / ("user-" + std::to_string(::getpid()));
        fs::remove_all(s_userFolder);
        fs::create_directories(s_userFolder / "particklelay");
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
        const fs::path path = s_userFolder / "particklelay" / "user-1.lua";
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

    static inline std::unique_ptr<BundleInfo> s_bundle;
    static inline std::unique_ptr<Library> s_library;
    static inline fs::path s_userFolder;
};

TEST_F(Particklelay, TheBundleShipsItsScriptAndTheDocumentsAboutTheApi)
{
    const fs::path scripts = s_bundle->dir / "scripts";
    EXPECT_TRUE(fs::exists(scripts / "dense-cloud.lua"));
    const std::string api = readFile(scripts / "API.md");
    for (const char* fragment : {"SetTap", "assignNextTap", "GetTaps", "panEnd"})
    {
        EXPECT_NE(api.find(fragment), std::string::npos) << fragment;
    }
    EXPECT_TRUE(fs::exists(scripts / "constants.lua"));
}

TEST_F(Particklelay, TheDefaultScriptMakesAWetThatFollowsTheInput)
{
    const Settings settings{{"dry", 0.0f}, {"wet", 100.0f}, {"taps", 16.0f}};
    auto plugin = instance(settings);
    const auto input = noise(48000 * 4, 0.3f);
    const auto output = plugin->process(input, 128);
    EXPECT_EQ(plugin->output("scriptStatus"), 1.0f);
    const double wet = rmsOf(output, 48000 * 2, 48000 * 4);
    const double in = rmsOf(input, 48000 * 2, 48000 * 4);
    std::cout << "[ cloud    ] default script, 16 taps: wet rms " << wet << " against the input's " << in << "\n";
    EXPECT_GT(wet, 0.2 * in);
    EXPECT_LT(wet, 1.5 * in);
}

TEST_F(Particklelay, AUserParticleComesBackAtItsDistanceOnTheSideItIsPannedTo)
{
    writeUser("function assignNextTap(tap)\n"
              "  SetTap(tap, {distance = 0.25, life = 30, fadeIn = 0.001, fadeOut = 0.001, pan = -1, level = 1})\n"
              "end\n");
    auto plugin = instance({{"dry", 0.0f}, {"wet", 100.0f}, {"taps", 1.0f}, {"script", c_userScript}});
    std::vector<float> input(48000 * 2, 0.0f);
    input[30000] = 1.0f;
    const auto outputs = plugin->processAll({input}, input.size(), 128);
    ASSERT_EQ(outputs.size(), 2u);
    size_t arrival = 0;
    float best = 0.0f;
    for (size_t n = 0; n < outputs[0].size(); ++n)
    {
        if (std::abs(outputs[0][n]) > best)
        {
            best = std::abs(outputs[0][n]);
            arrival = n;
        }
    }
    EXPECT_EQ(arrival, 30000u + 12000u);
    EXPECT_NEAR(best, 1.0f, 1.0e-3f) << "pan -1 is all left";
    EXPECT_LT(std::abs(outputs[1][arrival]), 1.0e-3f);
}

TEST_F(Particklelay, TheWorkerThreadOfAHostDoesTheSame)
{
    writeUser("function assignNextTap(tap)\n"
              "  SetTap(tap, {distance = 0.25, life = 30, fadeIn = 0.001, fadeOut = 0.001, pan = 1, level = 1})\n"
              "end\n");
    auto plugin = instance({{"dry", 0.0f}, {"wet", 100.0f}, {"taps", 1.0f}, {"script", c_userScript}});
    plugin->startWorkerThread();
    std::vector<float> input(48000 * 3, 0.0f);
    input[100000] = 1.0f;
    const auto outputs = plugin->processAll({input}, input.size(), 128);
    plugin->waitForWorker();
    ASSERT_EQ(outputs.size(), 2u);
    size_t arrival = 0;
    float best = 0.0f;
    for (size_t n = 0; n < outputs[1].size(); ++n)
    {
        if (std::abs(outputs[1][n]) > best)
        {
            best = std::abs(outputs[1][n]);
            arrival = n;
        }
    }
    EXPECT_EQ(arrival, 100000u + 12000u);
    EXPECT_NEAR(best, 1.0f, 6.0e-3f) << "pan 1 is all right: the sine polynomial gives 0.9955";
    EXPECT_EQ(plugin->output("scriptStatus"), 1.0f);
}

TEST_F(Particklelay, AScriptThatDoesNotLoadChangesNothing)
{
    writeUser("function assignNextTap(tap) SetTap(tap, {distance = 0.1, life = 30}) end\n");
    auto plugin = instance({{"dry", 0.0f}, {"wet", 100.0f}, {"taps", 4.0f}, {"script", c_userScript}});
    plugin->startWorkerThread();
    const auto before = plugin->process(noise(24000, 0.5f), 128);
    EXPECT_EQ(plugin->output("scriptStatus"), 1.0f);
    writeUser("function assignNextTap(tap  -- oops", 5);
    const auto after = plugin->process(noise(48000 * 2, 0.5f, 9u), 128);
    plugin->waitForWorker();
    EXPECT_EQ(plugin->output("scriptStatus"), 3.0f) << "compile error";
    EXPECT_GT(rmsOf(after, 48000, 48000 * 2), 0.03) << "the particles of the script before keep sounding";
    (void) before;
}

TEST_F(Particklelay, AMissingUserScriptIsReportedAndTheScriptBeforeKeepsSounding)
{
    // the instance is activated with the first script (dense cloud) before the host sets the Script port, as the
    // device does at load; a script that cannot be read does not replace it
    fs::remove(s_userFolder / "particklelay" / "user-1.lua");
    auto plugin = instance({{"dry", 0.0f}, {"wet", 100.0f}, {"taps", 8.0f}, {"script", c_userScript}});
    const auto output = plugin->process(noise(48000 * 2, 0.3f), 128);
    EXPECT_EQ(plugin->output("scriptStatus"), 2.0f) << "file missing";
    EXPECT_GT(rmsOf(output, 48000, 48000 * 2), 0.03);
}

}
