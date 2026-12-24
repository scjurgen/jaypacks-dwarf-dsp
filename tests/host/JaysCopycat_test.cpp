// Integration tests of jayscopycat through the built LV2 binary (<build>/lv2/jaypacks-jayscopycat.lv2): what a host
// sets on the ports must come out of the audio. The host returns the left output with processAll() giving all three
// (left, right, Send) and one signal per input (In, Return). The controls that the generic tests exempt (Feedback,
// Feed, Age, Sync, Note, Tempo, Beats per bar and Bars act only after the first repeat, with Hold, with Analog or with
// Sync) are checked here with what they need switched on.

#include <algorithm>
#include <cmath>
#include <filesystem>
#include <gtest/gtest.h>
#include <iostream>
#include <map>
#include <memory>
#include <string>
#include <vector>

#include "Lv2Host.h"
#include "dsp/Numbers/Random.h"
#include "plugins/jayscopycat/JaysCopycatPedal.h"

namespace jp::host
{

namespace
{
constexpr float c_fs{48000.0f};
/// Mix 100 leaves the dry gain at cos(pi / 2) in float, about -4e-8.
constexpr float c_silent{1e-6f};
using Settings = std::map<std::string, float>;
using Signals = std::vector<std::vector<float>>;

std::vector<float> noise(const size_t length, const float amplitude = 0.3f, const uint64_t seed = 5u)
{
    Random random(seed);
    std::vector<float> out(length);
    for (auto& x : out)
    {
        x = amplitude * (2.0f * random.uniform() - 1.0f);
    }
    return out;
}

std::vector<float> silence(const size_t length)
{
    return std::vector<float>(length, 0.0f);
}

/// Noise for the first `burst` samples, then silence.
std::vector<float> burst(const size_t length, const size_t burstLength, const float amplitude = 0.3f)
{
    auto out = noise(length, amplitude);
    std::fill(out.begin() + static_cast<std::ptrdiff_t>(burstLength), out.end(), 0.0f);
    return out;
}

float peak(const std::vector<float>& x, const size_t from, const size_t to)
{
    float result = 0.0f;
    for (size_t i = from; i < to && i < x.size(); ++i)
    {
        result = std::max(result, std::abs(x[i]));
    }
    return result;
}

/// The presets of presets.ttl: label and port values.
std::vector<std::pair<std::string, Settings>> readPresets(const std::string& ttl)
{
    std::vector<std::pair<std::string, Settings>> presets;
    for (size_t at = ttl.find("a pset:Preset"); at != std::string::npos; at = ttl.find("a pset:Preset", at + 1))
    {
        const size_t end = std::min(ttl.find("a pset:Preset", at + 1), ttl.size());
        const std::string block = ttl.substr(at, end - at);
        const size_t label = block.find("rdfs:label \"") + 12;
        Settings values;
        for (size_t k = block.find("lv2:symbol \""); k != std::string::npos; k = block.find("lv2:symbol \"", k + 1))
        {
            const size_t from = k + 12;
            const std::string symbol = block.substr(from, block.find('"', from) - from);
            const size_t value = block.find("pset:value", from) + 10;
            values[symbol] = std::stof(block.substr(value));
        }
        presets.emplace_back(block.substr(label, block.find('"', label) - label), values);
    }
    return presets;
}
}

class JaysCopycat : public ::testing::Test
{
  protected:
    static void SetUpTestSuite()
    {
        s_bundle = std::make_unique<BundleInfo>(readBundle(fs::path(JP_LV2_DIR) / "jaypacks-jayscopycat.lv2"));
        s_library = std::make_unique<Library>(*s_bundle);
    }

    static void TearDownTestSuite()
    {
        s_library.reset();
        s_bundle.reset();
    }

    /// Left, right and Send of a fresh instance with these settings, activated as a host does after setting the ports.
    static Signals run(const Settings& settings, const Signals& inputs, const size_t block = 128)
    {
        auto plugin = std::make_unique<Instance>(s_library->descriptor(), *s_bundle, c_fs);
        for (const auto& [symbol, value] : settings)
        {
            plugin->setControl(symbol, value);
        }
        plugin->reactivate();
        return plugin->processAll(inputs, inputs[0].size(), block);
    }

    /// Wet only, both sides the same, 100 ms loop: the first repeat of a sample at n is heard at n + 4800.
    static Settings wetOnly()
    {
        return {{"mix", 100.0f}, {"width", 0.0f}, {"time", 100.0f}};
    }

    static const PortInfo& port(const std::string& symbol)
    {
        for (const PortInfo& info : s_bundle->ports)
        {
            if (info.symbol == symbol)
            {
                return info;
            }
        }
        throw std::runtime_error("no port " + symbol);
    }

    static std::unique_ptr<BundleInfo> s_bundle;
    static std::unique_ptr<Library> s_library;
};

std::unique_ptr<BundleInfo> JaysCopycat::s_bundle;
std::unique_ptr<Library> JaysCopycat::s_library;

TEST_F(JaysCopycat, HasTwoInputsAndThreeOutputsAndTheDocumentedControls)
{
    size_t controls = 0;
    for (const PortInfo& info : s_bundle->ports)
    {
        if (!info.audio && !info.atom && info.input)
        {
            ++controls;
        }
    }
    EXPECT_EQ(controls, 17u);
    Instance plugin(s_library->descriptor(), *s_bundle, c_fs);
    EXPECT_EQ(plugin.audioInputs(), 2u);
}

TEST_F(JaysCopycat, TtlDefaultsAreThePedalDefaults)
{
    const auto input = noise(48000);
    const auto fromPlugin = run({}, {input, silence(input.size())});

    jp::JaysCopycatPedal pedal;
    pedal.setSampleRate(c_fs);
    pedal.reset();
    std::vector<float> left(input.size());
    std::vector<float> right(input.size());
    std::vector<float> send(input.size());
    const auto zero = silence(input.size());
    const float* in[2] = {input.data(), zero.data()};
    float* out[3] = {left.data(), right.data(), send.data()};
    pedal.process(in, out, input.size());
    EXPECT_EQ(fromPlugin[0], left);
    EXPECT_EQ(fromPlugin[1], right);
    EXPECT_EQ(fromPlugin[2], send);
}

TEST_F(JaysCopycat, Mix0IsTheInput)
{
    const auto input = noise(48000);
    const auto out = run({{"mix", 0.0f}, {"feedback", 100.0f}, {"diffusion", 100.0f}}, {input, silence(48000)});
    EXPECT_EQ(out[0], input);
}

TEST_F(JaysCopycat, TheSendCarriesTheRepeatAndTheReturnIsHeardInParallel)
{
    const auto input = burst(24000, 2400);
    Settings settings = wetOnly();
    settings["feedback"] = 0.0f;
    const auto plain = run(settings, {input, silence(24000)});
    EXPECT_EQ(peak(plain[2], 0, 4800), 0.0f);
    EXPECT_GT(peak(plain[2], 4800, 7200), 0.1f);
    EXPECT_LT(peak(plain[0], 0, 4800), c_silent) << "wet only: nothing before the first repeat";

    const auto returned = burst(24000, 2400, 0.2f);
    const auto none = run(settings, {silence(24000), returned});
    EXPECT_LT(peak(none[0], 0, 24000), c_silent) << "Loop FX None ignores the Return";
    settings["loopFx"] = 2.0f;
    const auto parallel = run(settings, {silence(24000), returned});
    EXPECT_GT(peak(parallel[0], 0, 2400), 0.05f) << "Parallel plays the Return at once";
}

TEST_F(JaysCopycat, SerialPlaysTheReturnInsteadOfTheRepeat)
{
    const auto input = burst(24000, 2400);
    Settings settings = wetOnly();
    settings["feedback"] = 0.0f;
    settings["loopFx"] = 1.0f;
    const auto unpatched = run(settings, {input, silence(24000)});
    EXPECT_LT(peak(unpatched[0], 0, 24000), c_silent);
    const auto patched = run(settings, {input, input});
    EXPECT_GT(peak(patched[0], 0, 2400), 0.05f);
}

TEST_F(JaysCopycat, TheExemptedControlsAct)
{
    const auto input = noise(96000);
    const Signals signals{input, silence(input.size())};

    // Feedback: the second repeat
    Settings base = wetOnly();
    base["feedback"] = 0.0f;
    Settings changed = base;
    changed["feedback"] = 90.0f;
    EXPECT_NE(run(base, signals)[0], run(changed, signals)[0]) << "feedback";

    // Feed: only while held
    base = wetOnly();
    base["hold"] = 1.0f;
    base["feed"] = 0.0f;
    changed = base;
    changed["feed"] = 100.0f;
    EXPECT_LT(peak(run(base, signals)[0], 0, 96000), c_silent) << "Hold with Feed 0 lets nothing in";
    EXPECT_GT(peak(run(changed, signals)[0], 0, 96000), 0.1f) << "Hold with Feed 100";

    // Feed In: off, nothing is layered onto the held loop, as with Feed 0
    base = changed;
    changed["feedIn"] = 0.0f;
    EXPECT_LT(peak(run(changed, signals)[0], 0, 96000), c_silent) << "Feed In off under Hold";

    // Echo In: off, nothing enters while hold is off; while held it does not act
    changed = wetOnly();
    changed["echoIn"] = 0.0f;
    EXPECT_LT(peak(run(changed, signals)[0], 0, 96000), c_silent) << "Echo In off";
    changed["hold"] = 1.0f;
    changed["feed"] = 100.0f;
    EXPECT_EQ(run(changed, signals)[0], run(base, signals)[0]) << "Echo In does not act under Hold";

    // Age: only with Analog
    base = wetOnly();
    base["feedback"] = 80.0f;
    base["age"] = 0.0f;
    base["repeats"] = 1.0f;
    changed = base;
    changed["age"] = 100.0f;
    EXPECT_NE(run(base, signals)[0], run(changed, signals)[0]) << "age";
    base["repeats"] = 0.0f;
    changed["repeats"] = 0.0f;
    EXPECT_EQ(run(base, signals)[0], run(changed, signals)[0]) << "Age is out with Repeats 1:1";

    // Sync, Note and Tempo: the note value at the board tempo is the loop time
    base = wetOnly();
    base["sync"] = 1.0f;
    base["note"] = 10.0f;
    base["tempo"] = 120.0f;
    const auto quarter = run(base, signals)[0];
    EXPECT_NE(quarter, run(wetOnly(), signals)[0]) << "sync: 1/4 at 120 bpm is 500 ms, not 100 ms";
    changed = base;
    changed["note"] = 7.0f;
    EXPECT_NE(quarter, run(changed, signals)[0]) << "note";
    changed = base;
    changed["tempo"] = 60.0f;
    EXPECT_NE(quarter, run(changed, signals)[0]) << "tempo";

    // Sync Bars, Beats per bar and Bars: bars of the board's beats at its tempo are the loop time
    base = wetOnly();
    base["sync"] = 2.0f;
    base["tempo"] = 240.0f;
    base["beatsPerBar"] = 4.0f;
    base["bars"] = 1.0f;
    const auto bar = run(base, signals)[0];
    EXPECT_NE(bar, quarter) << "sync Bars: 1 bar of 4 beats at 240 bpm is 1 s";
    changed = base;
    changed["beatsPerBar"] = 3.0f;
    EXPECT_NE(bar, run(changed, signals)[0]) << "beats per bar";
    changed = base;
    changed["bars"] = 0.0f;
    EXPECT_NE(bar, run(changed, signals)[0]) << "bars";
    changed = base;
    changed["tempo"] = 120.0f;
    EXPECT_NE(bar, run(changed, signals)[0]) << "tempo in Bars";
}

TEST_F(JaysCopycat, AHeldOneToOneLoopStaysBitForBitWhatItWas)
{
    // 100 ms loop: noise is fed in at Feed 100 and Hold on, then Feed goes to 0 and the loop runs 20 passes
    constexpr size_t n{4800};
    auto plugin = std::make_unique<Instance>(s_library->descriptor(), *s_bundle, c_fs);
    for (const auto& [symbol, value] : Settings{
             {"mix", 100.0f}, {"width", 0.0f}, {"time", 100.0f}, {"hold", 1.0f}, {"feed", 100.0f}, {"repeats", 0.0f}})
    {
        plugin->setControl(symbol, value);
    }
    plugin->reactivate();
    const size_t length = n * 40;
    const auto input = burst(length, 480);
    const auto out = plugin->processAll({input, silence(length)}, length, 128, false,
                                        [&](const size_t pos)
                                        {
                                            if (pos >= n)
                                            {
                                                plugin->setControl("feed", 0.0f);
                                            }
                                        });
    EXPECT_GT(peak(out[0], 30 * n, 30 * n + 480), 0.1f);
    for (size_t pass = 11; pass < 40; ++pass)
    {
        for (size_t i = 0; i < 480; ++i)
        {
            ASSERT_EQ(out[0][pass * n + i], out[0][10 * n + i]) << "pass " << pass << " sample " << i;
        }
    }
}

TEST_F(JaysCopycat, TheFactoryPresetsSetEveryControlButTheTempoAndHoldAndPlay)
{
    const auto presets = readPresets(readFile(s_bundle->dir / "presets.ttl"));
    ASSERT_EQ(presets.size(), 6u);
    const auto input = noise(96000, 0.3f);
    const Signals signals{input, silence(input.size())};
    for (const auto& [name, values] : presets)
    {
        EXPECT_EQ(values.size(), 11u) << name;
        EXPECT_EQ(values.count("tempo"), 0u) << name;
        EXPECT_EQ(values.count("hold"), 0u) << name;
        for (const auto& [symbol, value] : values)
        {
            const PortInfo& info = port(symbol);
            EXPECT_GE(value, info.minimum) << name << " " << symbol;
            EXPECT_LE(value, info.maximum) << name << " " << symbol;
        }
        const auto out = run(values, signals);
        double power = 0.0;
        for (const float y : out[0])
        {
            ASSERT_TRUE(std::isfinite(y)) << name;
            power += static_cast<double>(y) * static_cast<double>(y);
        }
        const double rmsDb = 10.0 * std::log10(power / static_cast<double>(out[0].size()));
        std::cout << "[ preset   ] " << name << ": left output " << rmsDb << " dB RMS for noise at "
                  << 20.0 * std::log10(0.3 / std::sqrt(3.0)) << " dB\n";
        EXPECT_GT(rmsDb, -30.0) << name;
    }
}

}
