// Integration tests of chronochroma through the built LV2 binary (<build>/lv2/jaypacks-chronochroma.lv2): what a host
// sets on the ports must come out of the audio. The host returns the left output; a tap panned hard left (-100) is all
// there. The controls that the generic tests exempt (the module controls, and every control of tap 4, which is silent
// by default, Level 0) are checked here with their tap and module switched on. MIDI goes through the adapter as a host
// sends it: notes, control changes and All Sound Off at their frames.

#include <algorithm>
#include <array>
#include <cmath>
#include <filesystem>
#include <gtest/gtest.h>
#include <iostream>
#include <map>
#include <memory>
#include <string>
#include <tuple>
#include <vector>

#include "Lv2Host.h"
#include "dsp/Analysis/ZeroCrossingFrequency.h"
#include "dsp/Numbers/Random.h"
#include "plugins/chronochroma/ChronochromaPedal.h"

namespace jp::host
{

namespace
{
constexpr float c_fs{48000.0f};
using Settings = std::map<std::string, float>;
using P = ChronochromaPedal;

constexpr float c_time116{4.0f}; // 1/16 on a tap's Time (an index into the note values, 0 is 1/32 T)
constexpr std::array<const char*, 4> c_modules{"Filter", "Ring", "Comb", "Comb Odd"};

std::vector<float> noise(const size_t length, const float amplitude = 0.5f, const uint64_t seed = 5u)
{
    Random random(seed);
    std::vector<float> out(length);
    for (auto& x : out)
    {
        x = amplitude * (2.0f * random.uniform() - 1.0f);
    }
    return out;
}

std::string tap(const size_t n, const char* control)
{
    return "t" + std::to_string(n) + control;
}

/// Only tap n sounding (1/16 after the taps before it, which are 1/32 T and silent; level 100, hard left), wet only,
/// no feedback: tap 4 arrives at 0.5 beat.
Settings soloTap(const size_t n)
{
    Settings settings{{"mix", 100.0f}, {"feedback", 0.0f}};
    for (size_t k = 1; k <= 4; ++k)
    {
        settings[tap(k, "Time")] = k == n ? c_time116 : 0.0f;
        settings[tap(k, "Level")] = 0.0f;
    }
    settings[tap(n, "Level")] = 100.0f;
    settings[tap(n, "Pan")] = -100.0f;
    return settings;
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

class Chronochroma : public ::testing::Test
{
  protected:
    static void SetUpTestSuite()
    {
        s_bundle = std::make_unique<BundleInfo>(readBundle(fs::path(JP_LV2_DIR) / "jaypacks-chronochroma.lv2"));
        s_library = std::make_unique<Library>(*s_bundle);
    }

    static void TearDownTestSuite()
    {
        s_library.reset();
        s_bundle.reset();
    }

    /// A fresh instance at c_fs with these settings, activated as a host does after setting the ports.
    static std::vector<float> run(const Settings& settings, const std::vector<float>& input, const size_t block = 128)
    {
        auto plugin = std::make_unique<Instance>(s_library->descriptor(), *s_bundle, c_fs);
        for (const auto& [symbol, value] : settings)
        {
            plugin->setControl(symbol, value);
        }
        plugin->reactivate();
        return plugin->process(input, block);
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

std::unique_ptr<BundleInfo> Chronochroma::s_bundle;
std::unique_ptr<Library> Chronochroma::s_library;

TEST_F(Chronochroma, TtlDefaultsAreThePedalDefaults)
{
    Settings expected{{"input", P::c_defaultInput}, {"fbTime", P::c_defaultFbTime}, {"feedback", P::c_defaultFeedback},
                      {"mix", P::c_defaultMix},     {"tempo", P::c_defaultTempo},   {"delayIn", P::c_defaultDelayIn}};
    for (size_t n = 1; n <= 4; ++n)
    {
        expected[tap(n, "Time")] = P::c_defaultTime[n - 1];
        expected[tap(n, "Level")] = P::c_defaultLevel[n - 1];
        expected[tap(n, "Pan")] = P::c_defaultPan[n - 1];
        expected[tap(n, "Module")] = P::c_defaultModule;
        expected[tap(n, "Note")] = P::c_defaultNote;
        expected[tap(n, "Octave")] = P::c_defaultOctave;
        expected[tap(n, "Mix")] = P::c_defaultColor;
        expected[tap(n, "Amount")] = P::c_defaultAmount;
    }
    size_t controls = 0;
    for (const PortInfo& info : s_bundle->ports)
    {
        if (info.audio || info.atom || !info.input)
        {
            continue;
        }
        ++controls;
        const auto it = expected.find(info.symbol);
        ASSERT_NE(it, expected.end()) << info.symbol;
        EXPECT_FLOAT_EQ(info.defaultValue, it->second) << info.symbol;
    }
    EXPECT_EQ(controls, 38u);
}

TEST_F(Chronochroma, Mix0IsTheInput)
{
    const auto input = noise(48000);
    EXPECT_EQ(run({{"mix", 0.0f}, {"feedback", 100.0f}, {"t1Module", 3.0f}}, input), input);
}

TEST_F(Chronochroma, EveryExemptedControlActsOnceItsTapAndModuleAreOn)
{
    const auto input = noise(24000);
    for (size_t n = 1; n <= 4; ++n)
    {
        // tap 4: its Level switches it on, and once on its Time and Pan act
        if (n == 4)
        {
            Settings off = soloTap(4);
            off[tap(4, "Level")] = 0.0f;
            EXPECT_NE(run(soloTap(4), input), run(off, input)) << "t4Level";
            for (const auto& [control, value] : {std::pair<const char*, float>{"Time", 7.0f}, {"Pan", 100.0f}})
            {
                Settings changed = soloTap(4);
                changed[tap(4, control)] = value;
                EXPECT_NE(run(changed, input), run(soloTap(4), input)) << tap(4, control);
            }
        }
        for (size_t m = 0; m < c_modules.size(); ++m)
        {
            Settings base = soloTap(n);
            base[tap(n, "Module")] = static_cast<float>(m + 1);
            const auto reference = run(base, input);
            for (const char* control : {"Note", "Octave", "Mix", "Amount"})
            {
                const PortInfo& info = port(tap(n, control));
                const bool useMinimum = info.defaultValue - info.minimum > info.maximum - info.defaultValue;
                Settings changed = base;
                changed[info.symbol] = useMinimum ? info.minimum : info.maximum;
                EXPECT_NE(run(changed, input), reference) << info.symbol << " with " << c_modules[m];
            }
        }
    }
}

TEST_F(Chronochroma, EveryModuleChangesTheTapAndStaysFinite)
{
    const auto input = noise(48000);
    for (size_t n = 1; n <= 4; ++n)
    {
        const auto plain = run(soloTap(n), input);
        for (size_t m = 0; m < c_modules.size(); ++m)
        {
            Settings settings = soloTap(n);
            settings[tap(n, "Module")] = static_cast<float>(m + 1);
            settings[tap(n, "Amount")] = 100.0f;
            const auto out = run(settings, input);
            EXPECT_NE(out, plain) << c_modules[m] << " on tap " << n;
            EXPECT_TRUE(std::all_of(out.begin(), out.end(), [](const float y) { return std::isfinite(y); }))
                << c_modules[m] << " on tap " << n;
        }
    }
}

TEST_F(Chronochroma, TheBoardTempoMovesTheTaps)
{
    std::vector<float> impulse(120000, 0.0f);
    impulse[0] = 1.0f;
    for (const float bpm : {60.0f, 120.0f, 200.0f})
    {
        Settings settings = soloTap(1);
        settings["t1Time"] = 7.0f; // 1/8
        settings["tempo"] = bpm;
        const auto out = run(settings, impulse);
        size_t arrival = 0;
        for (size_t i = 1; i < out.size() && arrival == 0; ++i)
        {
            arrival = std::abs(out[i]) > 0.5f ? i : 0;
        }
        EXPECT_EQ(arrival, noteValueSamples(7, bpm, c_fs)) << bpm << " bpm";
    }
}

TEST_F(Chronochroma, ANoteEntryGivesTheRingItsFrequency)
{
    // a constant input of 1 through Ring at Amount 0 (a sine): the tap's output is the carrier
    for (const auto& [note, octave, hz] :
         {std::tuple<float, float, double>{9.0f, 3.0f, 440.0}, {7.0f, 2.0f, 195.9977}, {4.0f, 5.0f, 1318.51}})
    {
        Settings settings = soloTap(1);
        settings["t1Module"] = 2.0f;
        settings["t1Amount"] = 0.0f;
        settings["t1Note"] = note;
        settings["t1Octave"] = octave;
        const auto out = run(settings, std::vector<float>(96000, 1.0f));
        ZeroCrossingFrequency counter(c_fs, 0.01f);
        for (size_t i = 48000; i < out.size(); ++i)
        {
            counter.add(out[i]);
        }
        EXPECT_NEAR(counter.frequency() / hz, 1.0, 1e-3) << note << " " << octave;
    }
}

TEST_F(Chronochroma, TheFactoryPresetsSetEveryControlButTheTempoAndDelayInAndPlay)
{
    const auto presets = readPresets(readFile(s_bundle->dir / "presets.ttl"));
    ASSERT_EQ(presets.size(), 5u);
    const auto input = noise(96000, 0.3f);
    for (const auto& [name, values] : presets)
    {
        EXPECT_EQ(values.size(), 36u) << name;
        EXPECT_EQ(values.count("tempo"), 0u) << name;
        EXPECT_EQ(values.count("delayIn"), 0u) << name; // a preset leaves the foot switch as it is
        for (const auto& [symbol, value] : values)
        {
            const PortInfo& info = port(symbol);
            EXPECT_GE(value, info.minimum) << name << " " << symbol;
            EXPECT_LE(value, info.maximum) << name << " " << symbol;
        }
        const auto out = run(values, input);
        double power = 0.0;
        for (const float y : out)
        {
            ASSERT_TRUE(std::isfinite(y)) << name;
            power += static_cast<double>(y) * static_cast<double>(y);
        }
        const double rmsDb = 10.0 * std::log10(power / static_cast<double>(out.size()));
        std::cout << "[ preset   ] " << name << ": left output " << rmsDb << " dB RMS for noise at "
                  << 20.0 * std::log10(0.3 / std::sqrt(3.0)) << " dB\n";
        EXPECT_GT(rmsDb, -30.0) << name;
    }
}

TEST_F(Chronochroma, AReleasedNoteTunesItsTapThroughTheMidiInput)
{
    // tap 1 through Ring at Amount 0 on a constant input of 1: its output is the carrier, at the default A4 until the
    // note E4 (64) is released, then at E4; the note-on alone changes nothing
    Settings settings = soloTap(1);
    settings["t1Module"] = 2.0f;
    settings["t1Amount"] = 0.0f;
    const std::vector<float> ones(48000, 1.0f);
    for (const bool release : {false, true})
    {
        Instance plugin(s_library->descriptor(), *s_bundle, c_fs);
        for (const auto& [symbol, value] : settings)
        {
            plugin.setControl(symbol, value);
        }
        plugin.reactivate();
        plugin.sendMidi(0, 0x95, 64, 127); // channel 6
        if (release)
        {
            plugin.sendMidi(100, 0x85, 64, 0);
        }
        const auto out = plugin.process(ones, 128);
        ZeroCrossingFrequency counter(c_fs, 0.01f);
        for (size_t i = 24000; i < out.size(); ++i)
        {
            counter.add(out[i]);
        }
        EXPECT_NEAR(counter.frequency() / (release ? 329.6276 : 440.0), 1.0, 1e-3) << "released " << release;
    }
}

TEST_F(Chronochroma, AControlChangeHoldsUntilItsKnobMoves)
{
    // CC 19 at 127 puts tap 1 hard right: the left output (the host's) falls silent and stays so while the host
    // keeps sending the port's unchanged value, even when it sets the same value again; a moved knob takes over
    Instance plugin(s_library->descriptor(), *s_bundle, c_fs);
    for (const auto& [symbol, value] : soloTap(1))
    {
        plugin.setControl(symbol, value);
    }
    plugin.reactivate();
    const auto input = noise(12000);
    const auto peak = [](const std::vector<float>& x, const size_t from)
    {
        float largest = 0.0f;
        for (size_t i = from; i < x.size(); ++i)
        {
            largest = std::max(largest, std::abs(x[i]));
        }
        return largest;
    };
    EXPECT_GT(peak(plugin.process(input, 128), 4000), 0.1f);
    plugin.sendMidi(0, 0xB3, 19, 127);
    plugin.process(input, 128); // the pan glides over (20 ms time constant)
    plugin.process(input, 128);
    EXPECT_LT(peak(plugin.process(input, 128), 0), 1e-6f);
    plugin.setControl("t1Pan", -100.0f);
    EXPECT_LT(peak(plugin.process(input, 128), 0), 1e-6f);
    plugin.setControl("t1Pan", -99.0f);
    plugin.process(input, 128);
    plugin.process(input, 128);
    EXPECT_GT(peak(plugin.process(input, 128), 0), 0.1f);
}

TEST_F(Chronochroma, AllSoundOffClearsTheRepeats)
{
    // noise for 0.25 s into tap 1 with feedback 90 %, then silence; CC 120 at 0.5 s ends the repeats after its fade
    Settings settings = soloTap(1);
    settings["feedback"] = 90.0f;
    settings["fbTime"] = 7.0f; // 1/8
    std::vector<float> input = noise(48000);
    std::fill(input.begin() + 12000, input.end(), 0.0f);
    for (const bool off : {false, true})
    {
        Instance plugin(s_library->descriptor(), *s_bundle, c_fs);
        for (const auto& [symbol, value] : settings)
        {
            plugin.setControl(symbol, value);
        }
        plugin.reactivate();
        if (off)
        {
            plugin.sendMidi(24000, 0xB0, 120, 0);
        }
        const auto out = plugin.process(input, 128);
        double energy = 0.0;
        for (size_t i = 24000 + 240; i < out.size(); ++i)
        {
            energy += static_cast<double>(out[i]) * static_cast<double>(out[i]);
        }
        if (off)
        {
            EXPECT_EQ(energy, 0.0);
        }
        else
        {
            EXPECT_GT(energy, 1.0) << "nothing to clear";
        }
    }
}

}
