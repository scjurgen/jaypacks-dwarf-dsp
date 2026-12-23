// Integration tests of lab through the built LV2 binary (<build>/lv2/jaypacks-lab.lv2): the port layout, what the
// bundle ships, the CV ports, and the tempo port, which the generic test cannot check with the default script.

#include <cstddef>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <gtest/gtest.h>
#include <iterator>
#include <memory>
#include <string>
#include <unistd.h>
#include <vector>

#include "Lv2Host.h"

namespace jp::host
{

namespace
{

std::string textOf(const fs::path& path)
{
    std::ifstream in(path, std::ios::binary);
    return {std::istreambuf_iterator<char>(in), std::istreambuf_iterator<char>()};
}

}

class Lab : public ::testing::Test
{
  protected:
    static void SetUpTestSuite()
    {
        s_bundle = std::make_unique<BundleInfo>(readBundle(fs::path(JP_LV2_DIR) / "jaypacks-lab.lv2"));
        s_library = std::make_unique<Library>(*s_bundle);
    }

    static void TearDownTestSuite()
    {
        s_library.reset();
        s_bundle.reset();
    }

    static std::unique_ptr<Instance> instance()
    {
        return std::make_unique<Instance>(s_library->descriptor(), *s_bundle, 48000.0);
    }

    static std::unique_ptr<BundleInfo> s_bundle;
    static std::unique_ptr<Library> s_library;
};

std::unique_ptr<BundleInfo> Lab::s_bundle;
std::unique_ptr<Library> Lab::s_library;

TEST_F(Lab, ThePortsAreInTheDocumentedOrder)
{
    const std::vector<std::string> symbols{
        "in1",    "in2",   "out1",  "out2",    "cvin1", "cvin2",   "cv1",          "cv2",       "cv3",   "cv4",
        "script", "x",     "y",     "restart", "tempo", "latency", "scriptStatus", "restartId", "read1", "read2",
        "read3",  "read4", "read5", "read6",   "read7", "read8",   "midiIn",       "midiOut"};
    ASSERT_EQ(s_bundle->ports.size(), symbols.size());
    for (size_t i = 0; i < symbols.size(); ++i)
    {
        EXPECT_EQ(s_bundle->ports[i].symbol, symbols[i]) << i;
    }
}

TEST_F(Lab, TheBundleShipsTheScriptsTheExamplesAndTheDocumentsAboutTheScriptApi)
{
    const fs::path scripts = s_bundle->dir / "scripts";
    for (const char* name : {"thru", "voltages", "tones", "midi-to-cv", "cv-to-midi", "envelope"})
    {
        EXPECT_TRUE(fs::exists(scripts / (std::string(name) + ".lua"))) << name;
    }
    EXPECT_TRUE(fs::exists(scripts / "AGENTS.md"));
    EXPECT_TRUE(fs::exists(scripts / "examples" / "01-knob-to-voltage.lua"));
    const std::string api = textOf(scripts / "API.md");
    for (const char* fragment : {"# Lab scripting API", "### Lfo(id, { fields })", "### Connect(from, to)",
                                 "### Set(id, parameter, value)", "### OnStart()"})
    {
        EXPECT_NE(api.find(fragment), std::string::npos) << fragment;
    }
    EXPECT_NE(textOf(scripts / "constants.lua").find("Wave = {"), std::string::npos);
}

TEST_F(Lab, TheDefaultScriptCarriesTheCvInputsAndTheKnobsToTheCvOutputs)
{
    auto plugin = instance();
    plugin->setControl("x", 20.0f);
    plugin->setControl("y", 90.0f);
    const std::vector<float> silence(4800, 0.0f);
    // the audio and CV inputs in port order: in1, in2, cvin1, cvin2; the outputs: out1, out2, cv1 to cv4
    const auto out = plugin->processAll(
        {silence, silence, std::vector<float>(4800, 3.0f), std::vector<float>(4800, -2.0f)}, 4800, 128);
    EXPECT_EQ(plugin->output("scriptStatus"), 1.0f);
    ASSERT_EQ(out.size(), 6u);
    EXPECT_EQ(out[2].back(), 3.0f);
    EXPECT_EQ(out[3].back(), -2.0f);
    EXPECT_FLOAT_EQ(out[4].back(), 2.0f);
    EXPECT_FLOAT_EQ(out[5].back(), 9.0f);
    EXPECT_FLOAT_EQ(plugin->output("read3"), 3.0f);
}

TEST_F(Lab, AUserScriptStepsWithTheTempoOfTheTempoPort)
{
    const fs::path folder = fs::current_path() / "lab-test" / ("host-" + std::to_string(::getpid()));
    fs::create_directories(folder / "lab");
    fs::copy_file(s_bundle->dir / "scripts" / "examples" / "07-steps-from-the-clock.lua", folder / "lab" / "user-1.lua",
                  fs::copy_options::overwrite_existing);
    ASSERT_EQ(::setenv("JP_SCRIPT_DIR", folder.c_str(), 1), 0);
    const std::vector<float> silence(36000, 0.0f);
    for (const float tempo : {60.0f, 120.0f})
    {
        auto plugin = instance();
        plugin->setControl("script", 6.0f);
        plugin->setControl("tempo", tempo);
        plugin->reactivate();
        const auto out = plugin->processAll({silence, silence, silence, silence}, silence.size(), 128);
        EXPECT_EQ(plugin->output("scriptStatus"), 1.0f);
        // a quarter note is 48000 samples at 60 bpm and 24000 at 120 bpm: the second step is 3 V
        EXPECT_EQ(out[2].back(), tempo == 60.0f ? 0.0f : 3.0f) << tempo;
    }
    ::unsetenv("JP_SCRIPT_DIR");
    fs::remove_all(folder);
}

}
