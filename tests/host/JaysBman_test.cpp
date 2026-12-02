// Integration tests of jaysbman through the built LV2 binary (<build>/lv2/jaypacks-jaysbman.lv2):
// the TTL agrees with the pedal's constants, knob sweeps and jumps have no clicks (largest
// sample step of a 98 Hz sine against the largest step of the steady outputs over the knob's
// range, with a deliberate step as the control), the output level against the gain knob, the
// aliasing of the atan drive at high gain, a low note through the whole chain, and no subnormal
// output in a decaying tail.

#include <algorithm>
#include <cmath>
#include <gtest/gtest.h>
#include <iostream>
#include <map>
#include <memory>
#include <string>
#include <utility>
#include <vector>

#include "Lv2Host.h"
#include "dsp/Analysis/SignalStats.h"
#include "plugins/jaysbman/JaysBmanPedal.h"
#include "tests/unit/TestHelpers.h"

namespace jp::host
{

namespace
{
constexpr float c_fs{48000.0f};
using Settings = std::map<std::string, float>;

std::vector<float> sine(const double frequency, const double amplitude, const size_t length)
{
    std::vector<float> out(length);
    for (size_t i = 0; i < length; ++i)
    {
        out[i] = static_cast<float>(amplitude * std::sin(2.0 * test::c_pi * frequency * static_cast<double>(i) / c_fs));
    }
    return out;
}

/// The four open strings of a bass (E1, A1, D2, G2) with eight harmonics each, peaking at -12 dBFS.
std::vector<float> chord(const size_t length)
{
    const double notes[] = {41.2, 55.0, 73.42, 98.0};
    std::vector<float> out(length);
    double peak = 0.0;
    for (size_t i = 0; i < length; ++i)
    {
        double s = 0.0;
        for (const double f : notes)
        {
            for (int k = 1; k <= 8; ++k)
            {
                s += std::sin(2.0 * test::c_pi * f * k * static_cast<double>(i) / c_fs + k) / (0.5 * k * k + 0.5);
            }
        }
        out[i] = static_cast<float>(s);
        peak = std::max(peak, std::abs(s));
    }
    for (float& v : out)
    {
        v = static_cast<float>(v * 0.25 / peak);
    }
    return out;
}

double rmsDb(const std::vector<float>& x, const size_t from)
{
    double sum = 0.0;
    for (size_t i = from; i < x.size(); ++i)
    {
        sum += static_cast<double>(x[i]) * x[i];
    }
    return 10.0 * std::log10(sum / static_cast<double>(x.size() - from));
}

double maxStep(const std::vector<float>& x, const size_t from)
{
    SignalStats stats;
    stats.add(x.data() + from, x.size() - from);
    return stats.maxDelta();
}
}

class JaysBman : public ::testing::Test
{
  protected:
    static void SetUpTestSuite()
    {
        s_bundle = std::make_unique<BundleInfo>(readBundle(fs::path(JP_LV2_DIR) / "jaypacks-jaysbman.lv2"));
        s_library = std::make_unique<Library>(*s_bundle);
    }

    static void TearDownTestSuite()
    {
        s_library.reset();
        s_bundle.reset();
    }

    /// A fresh instance with these settings, activated as a host does after setting the ports.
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

    static std::unique_ptr<BundleInfo> s_bundle;
    static std::unique_ptr<Library> s_library;
};

std::unique_ptr<BundleInfo> JaysBman::s_bundle;
std::unique_ptr<Library> JaysBman::s_library;

TEST_F(JaysBman, TtlDefaultsAreThePedalDefaults)
{
    using P = JaysBmanPedal;
    const std::map<std::string, float> expected{{"bass", P::c_defaultBass},       {"mid", P::c_defaultMid},
                                                {"treble", P::c_defaultTreble},   {"gain", P::c_defaultGain},
                                                {"level", P::c_defaultLevel},     {"threshold", P::c_defaultThreshold},
                                                {"ratio", P::c_defaultRatio},     {"attack", P::c_defaultAttack},
                                                {"release", P::c_defaultRelease}, {"makeup", P::c_defaultMakeup}};
    size_t controls = 0;
    for (const PortInfo& port : s_bundle->ports)
    {
        if (port.audio || !port.input)
        {
            continue;
        }
        ++controls;
        const auto it = expected.find(port.symbol);
        ASSERT_NE(it, expected.end()) << port.symbol;
        EXPECT_FLOAT_EQ(port.defaultValue, it->second) << port.symbol;
    }
    EXPECT_EQ(controls, expected.size());
}

TEST_F(JaysBman, KnobSweepsAndJumpsHaveNoClicks)
{
    const auto input = sine(98.0, 0.25, 48000 * 3);
    const size_t start = 4800;
    // A 20 ms tone change of a driven signal overshoots the steady steps a little even with a
    // per-sample redesign (measured up to 1.17 times, treble); designs applied at once every 16
    // samples made 3.1 times. The redesign artifact itself is pinned exactly in the unit test
    // FenderToneStack.RampedRedesignEqualsPerSampleRedesign.
    // the compressor knobs are swept with the compressor working (threshold -30 dB, ratio 4)
    const Settings compressing{{"threshold", -30.0f}, {"ratio", 4.0f}, {"makeup", 6.0f}};
    struct KnobCase
    {
        std::string knob;
        float low;
        float top;
        Settings base;
    };
    const std::vector<KnobCase> cases{{"bass", 0.0f, 10.0f, {}},
                                      {"mid", 0.0f, 10.0f, {}},
                                      {"treble", 0.0f, 10.0f, {}},
                                      {"gain", 0.0f, 10.0f, {}},
                                      {"threshold", -60.0f, 0.0f, {{"ratio", 4.0f}}},
                                      {"ratio", 1.0f, 20.0f, {{"threshold", -30.0f}}},
                                      {"attack", 5.0f, 100.0f, compressing},
                                      {"release", 50.0f, 1000.0f, compressing},
                                      {"makeup", 0.0f, 24.0f, {{"threshold", -30.0f}, {"ratio", 4.0f}}}};
    for (const auto& knobCase : cases)
    {
        const std::string& knob = knobCase.knob;
        const Settings& base = knobCase.base;
        const float low = knobCase.low;
        const auto with = [&base](const std::string& symbol, const float value)
        {
            Settings s = base;
            s[symbol] = value;
            return s;
        };
        // the largest step of the steady output anywhere on the knob's range
        const float top = knobCase.top;
        double bound = 0.0;
        for (int i = 0; i <= 10; ++i)
        {
            const float value = low + (top - low) * static_cast<float>(i) / 10.0f;
            bound = std::max(bound, maxStep(instance(with(knob, value))->process(input, 128), start));
        }
        // a host moves the knob once per block: 0 -> top -> 0 over 2 s, then jumps between 0
        // and top every 107 ms
        auto plugin = instance(with(knob, low));
        const auto moved = plugin->process(input, 128, false,
                                           [&plugin, &knob, low, top](const size_t position)
                                           {
                                               const float t = static_cast<float>(position) / c_fs;
                                               float travel = t < 1.0f ? t : 2.0f - t;
                                               if (t >= 2.0f)
                                               {
                                                   travel = (position / 5120) % 2 == 0 ? 0.0f : 1.0f;
                                               }
                                               plugin->setControl(knob, low + (top - low) * travel);
                                           });
        const double step = maxStep(moved, start);
        std::cout << "[ bman     ] " << knob << " sweep and jumps: largest step " << step
                  << ", steady over the range at most " << bound << "\n";
        EXPECT_LT(step, 1.3 * bound) << knob;
    }
    // control: the steady output with a hard step to half its level
    auto stepped = instance({})->process(input, 128);
    const double steady = maxStep(stepped, start);
    for (size_t i = 24000 + 3; i < stepped.size(); ++i)
    {
        stepped[i] *= 0.5f;
    }
    std::cout << "[ bman     ] control: steady step " << steady << ", with a hard half-level step "
              << maxStep(stepped, start) << "\n";
    EXPECT_GT(maxStep(stepped, start), 2.0 * steady);
}

TEST_F(JaysBman, LevelRisesWithTheGainAndTheDefaultsMatchTheInput)
{
    const auto input = chord(96000);
    const double inputDb = rmsDb(input, 48000);
    double previous = -1e9;
    for (float gain = 0.0f; gain <= 10.0f; gain += 1.0f)
    {
        const auto out = instance({{"gain", gain}})->process(input, 128);
        const double db = rmsDb(out, 48000);
        std::cout << "[ bman     ] chord at -12 dBFS peak (" << inputDb << " dBFS rms), gain " << gain << ": " << db
                  << " dBFS rms\n";
        EXPECT_GT(db, previous) << gain;
        previous = db;
    }
    const double defaults = rmsDb(instance({})->process(input, 128), 48000);
    EXPECT_NEAR(defaults, inputDb, 1.0);
    // the presets are levelled to the defaults
    const std::map<std::string, Settings> presets{
        {"Scooped", {{"bass", 7}, {"mid", 2}, {"treble", 7}, {"gain", 3}, {"level", -1}}},
        {"Vintage drive", {{"bass", 6}, {"mid", 5}, {"treble", 4}, {"gain", 7}, {"level", -10}}},
        {"Mid push", {{"bass", 4}, {"mid", 8}, {"treble", 5}, {"gain", 4}, {"level", -2}}},
        {"Reggae",
         {{"bass", 10},
          {"mid", 0},
          {"treble", 0},
          {"gain", 2},
          {"level", 0},
          {"threshold", -30},
          {"ratio", 4},
          {"attack", 20},
          {"release", 200},
          {"makeup", 6}}}};
    for (const auto& [name, settings] : presets)
    {
        const double db = rmsDb(instance(settings)->process(input, 128), 48000);
        std::cout << "[ bman     ] preset " << name << ": " << db - defaults << " dB against the defaults\n";
        EXPECT_NEAR(db, defaults, 1.0) << name;
    }
}

TEST_F(JaysBman, CompressorEvensOutALevelStep)
{
    // 98 Hz at 0.2, then at 0.02 (-20 dB): rms -17 dB and -37 dB, both above a threshold of -60 dB, so
    // a ratio of 4 leaves a fourth of the step (5 dB); gain 0 keeps the atan nearly linear
    std::vector<float> input = sine(98.0, 0.2, 48000 * 2);
    const std::vector<float> quiet = sine(98.0, 0.02, 48000 * 2);
    input.insert(input.end(), quiet.begin(), quiet.end());
    const auto step = [&input](const Settings& settings)
    {
        const auto out = instance(settings)->process(input, 128);
        const std::vector<float> loud(out.begin() + 48000, out.begin() + 96000);
        const std::vector<float> soft(out.begin() + 144000, out.end());
        return rmsDb(loud, 0) - rmsDb(soft, 0);
    };
    const double off = step({{"gain", 0}});
    const double on = step({{"gain", 0}, {"threshold", -60}, {"ratio", 4}, {"attack", 5}, {"release", 50}});
    std::cout << "[ bman     ] level step of 20 dB at the input: " << off << " dB out with the compressor off, " << on
              << " dB at ratio 4\n";
    EXPECT_NEAR(off, 20.0, 0.5);
    EXPECT_NEAR(on, 5.0, 1.0);
}

TEST_F(JaysBman, EveryCompressorControlChangesTheAudioWhileItWorks)
{
    std::vector<float> input = sine(98.0, 0.2, 48000);
    const std::vector<float> quiet = sine(98.0, 0.02, 48000);
    input.insert(input.end(), quiet.begin(), quiet.end());
    input.insert(input.end(), input.begin(), input.begin() + 48000);
    const Settings working{{"threshold", -40}, {"ratio", 4}, {"attack", 20}, {"release", 100}, {"makeup", 6}};
    const auto reference = instance(working)->process(input, 128);
    for (const auto& [symbol, value] : std::map<std::string, float>{
             {"threshold", -60}, {"ratio", 20}, {"attack", 5}, {"release", 1000}, {"makeup", 0}})
    {
        Settings changed = working;
        changed[symbol] = value;
        EXPECT_NE(instance(changed)->process(input, 128), reference) << symbol;
    }
}

TEST_F(JaysBman, AliasingOfTheDriveAtHighGain)
{
    // the atan sees a sine (the tone stack before it is linear), so the clean output holds odd
    // harmonics only; every component k f0 above Nyquist folds back as an alias. Measured on
    // the output (after the cabinet), relative to the fundamental.
    const size_t settle = 24000;
    const size_t window = 65536;
    for (const float gain : {7.0f, 10.0f})
    {
        for (const double f0 : {410.0, 1300.0})
        {
            const auto out = instance({{"gain", gain}})->process(sine(f0, 0.25, settle + window), 128);
            const std::vector<float> tail(out.begin() + static_cast<long>(settle), out.end());
            const double fundamental = std::abs(test::toneAmplitude(tail, f0, c_fs));
            double aliasAll = 0.0;
            double aliasLow = 0.0;
            double harmonics = 0.0;
            for (int k = 3; k <= 199; k += 2)
            {
                double f = std::fmod(k * f0, static_cast<double>(c_fs));
                f = f > 0.5 * c_fs ? c_fs - f : f;
                const double a = std::abs(test::toneAmplitude(tail, f, c_fs)) / fundamental;
                if (k * f0 < 0.5 * c_fs)
                {
                    harmonics += a * a;
                }
                else
                {
                    aliasAll += a * a;
                    aliasLow += f < 5000.0 ? a * a : 0.0;
                }
            }
            std::cout << "[ bman     ] gain " << gain << ", " << f0 << " Hz at -12 dBFS: harmonics "
                      << 10.0 * std::log10(harmonics) << " dB, aliases " << 10.0 * std::log10(aliasAll)
                      << " dB (below 5 kHz " << 10.0 * std::log10(aliasLow) << " dB) re fundamental\n";
            EXPECT_LT(10.0 * std::log10(aliasAll), 10.0 * std::log10(harmonics)) << gain << " " << f0;
        }
    }
}

TEST_F(JaysBman, ALowNotePassesTheWholeChain)
{
    // the low E (41 Hz) and the low B of a five-string (31 Hz) through the defaults at a small
    // level (the atan is linear there): the output follows the designed chain (tone stack,
    // cabinet with the assumed open back) at the same frequency
    JaysBmanPedal designed;
    for (const double f : {31.0, 41.2, 55.0, 98.0})
    {
        const size_t settle = 24000;
        const size_t window = 48000;
        const auto out = instance({})->process(sine(f, 1e-3, settle + window), 128);
        const std::vector<float> tail(out.begin() + static_cast<long>(settle), out.end());
        const double measured = 20.0 * std::log10(std::abs(test::toneAmplitude(tail, f, c_fs)) / 1e-3);
        const double expected =
            20.0 * std::log10(std::abs(designed.getToneStack().response(f) * designed.getCabinet().response(f, c_fs))) +
            static_cast<double>(JaysBmanPedal::c_toneStackMakeupDb) +
            20.0 * std::log10(static_cast<double>(designed.getDrive().getSmallSignalGain())) +
            static_cast<double>(JaysBmanPedal::c_outputDb);
        std::cout << "[ bman     ] " << f << " Hz at the defaults: " << measured << " dB (designed " << expected
                  << " dB)\n";
        EXPECT_NEAR(measured, expected, 0.05) << f;
    }
}

TEST_F(JaysBman, DecayingTailHasNoSubnormals)
{
    std::vector<float> input = chord(48000 * 6);
    std::fill(input.begin() + 48000, input.end(), 0.0f);
    const auto out = instance({{"gain", 10.0f}, {"bass", 10.0f}})->process(input, 128);
    size_t subnormals = 0;
    for (const float y : out)
    {
        subnormals += std::fpclassify(y) == FP_SUBNORMAL ? 1u : 0u;
    }
    EXPECT_EQ(subnormals, 0u);
    EXPECT_LT(std::abs(out.back()), 1e-20f);
}

}
