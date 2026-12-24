// Integration tests of jaystwin through the built LV2 binary (<build>/lv2/jaypacks-jaystwin.lv2):
// the TTL agrees with the pedal's constants, knob sweeps and jumps have no clicks (largest
// sample step of a 237 Hz sine against the largest step of the steady outputs over the knob's
// range, with a deliberate step as the control; the tone and gain knobs on the dry amp, the
// reverb knob on its own), the output level against the gain knob, the aliasing of the tube
// stages at high gain, and no subnormal output in a decaying tail, dry and with the reverb.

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
#include "plugins/jaystwin/JaysTwinPedal.h"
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

/// Six open-string notes with eight harmonics each, peaking at -12 dBFS.
std::vector<float> chord(const size_t length)
{
    const double notes[] = {82.41, 110.0, 146.83, 196.0, 246.94, 329.63};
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

class JaysTwin : public ::testing::Test
{
  protected:
    static void SetUpTestSuite()
    {
        s_bundle = std::make_unique<BundleInfo>(readBundle(fs::path(JP_LV2_DIR) / "jaypacks-jaystwin.lv2"));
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

std::unique_ptr<BundleInfo> JaysTwin::s_bundle;
std::unique_ptr<Library> JaysTwin::s_library;

TEST_F(JaysTwin, TtlDefaultsAreThePedalDefaults)
{
    using P = JaysTwinPedal;
    const std::map<std::string, float> expected{{"bass", P::c_defaultBass},
                                                {"mid", P::c_defaultMid},
                                                {"treble", P::c_defaultTreble},
                                                {"gain", P::c_defaultGain},
                                                {"level", P::c_defaultLevel},
                                                {"bright", P::c_defaultBright},
                                                {"reverb", P::c_defaultReverb},
                                                {"spring", P::c_defaultSpring},
                                                {"decay", P::c_defaultDecay},
                                                {"dwell", P::c_defaultDwell},
                                                {"kick", 0.0f},
                                                {"cabinet", P::c_defaultCabinet},
                                                {"quality", P::c_defaultQuality},
                                                {"reverbIn", P::c_defaultReverbIn}};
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

TEST_F(JaysTwin, KnobSweepsAndJumpsHaveNoClicks)
{
    const auto input = sine(237.0, 0.25, 48000 * 3);
    const size_t start = 4800;
    // A 20 ms tone change of a driven signal overshoots the steady steps a little even with a
    // per-sample redesign (measured up to 1.17 times, treble); designs applied at once every 16
    // samples made 3.1 times. The redesign artifact itself is pinned exactly in the unit test
    // FenderToneStack.RampedRedesignEqualsPerSampleRedesign. The tone and gain knobs are tried on the
    // dry amp: the reverb's chirps make the steady steps larger and would hide a click.
    const std::vector<std::pair<std::string, Settings>> cases{{"bass", {{"reverb", 0.0f}}},
                                                              {"mid", {{"reverb", 0.0f}}},
                                                              {"treble", {{"reverb", 0.0f}}},
                                                              {"gain", {{"reverb", 0.0f}}},
                                                              {"gain", {{"reverb", 0.0f}, {"bright", 1.0f}}},
                                                              {"reverb", {}}};
    for (const auto& knobCase : cases)
    {
        const std::string& knob = knobCase.first;
        const Settings& base = knobCase.second;
        const auto with = [&base](const std::string& symbol, const float value)
        {
            Settings s = base;
            s[symbol] = value;
            return s;
        };
        // the largest step of the steady output anywhere on the knob's range
        // gain goes up to eleven, the tone knobs to 10
        const float top = knob == "gain" ? 11.0f : 10.0f;
        double bound = 0.0;
        for (float value = 0.0f; value <= top; value += 1.0f)
        {
            bound = std::max(bound, maxStep(instance(with(knob, value))->process(input, 128), start));
        }
        // a host moves the knob once per block: 0 -> top -> 0 over 2 s, then jumps between 0
        // and top every 107 ms
        auto plugin = instance(with(knob, 0.0f));
        const auto moved = plugin->process(input, 128, false,
                                           [&plugin, &knob, top](const size_t position)
                                           {
                                               const float t = static_cast<float>(position) / c_fs;
                                               float value = t < 1.0f ? top * t : top * (2.0f - t);
                                               if (t >= 2.0f)
                                               {
                                                   value = (position / 5120) % 2 == 0 ? 0.0f : top;
                                               }
                                               plugin->setControl(knob, value);
                                           });
        const double step = maxStep(moved, start);
        std::cout << "[ twin     ] " << knob << (base.count("bright") == 0 ? "" : " (bright)")
                  << " sweep and jumps: largest step " << step << ", steady over the range at most " << bound << "\n";
        EXPECT_LT(step, 1.3 * bound) << knob;
    }
    // control: the steady output with a hard step to half its level
    auto stepped = instance({{"reverb", 0.0f}})->process(input, 128);
    const double steady = maxStep(stepped, start);
    for (size_t i = 24000 + 3; i < stepped.size(); ++i)
    {
        stepped[i] *= 0.5f;
    }
    std::cout << "[ twin     ] control: steady step " << steady << ", with a hard half-level step "
              << maxStep(stepped, start) << "\n";
    EXPECT_GT(maxStep(stepped, start), 2.0 * steady);
}

TEST_F(JaysTwin, LevelRisesWithTheGainAndTheDefaultsMatchTheInput)
{
    const auto input = chord(96000);
    const double inputDb = rmsDb(input, 48000);
    double previous = -1e9;
    for (float gain = 0.0f; gain <= 11.0f; gain += 1.0f)
    {
        const auto out = instance({{"gain", gain}})->process(input, 128);
        const double db = rmsDb(out, 48000);
        std::cout << "[ twin     ] chord at -12 dBFS peak (" << inputDb << " dBFS rms), gain " << gain << ": " << db
                  << " dBFS rms\n";
        EXPECT_GT(db, previous) << gain;
        previous = db;
    }
    const double defaults = rmsDb(instance({})->process(input, 128), 48000);
    EXPECT_NEAR(defaults, inputDb, 1.0);
    // each cabinet has its own output trim
    const double bludotone = rmsDb(instance({{"cabinet", 1.0f}})->process(input, 128), 48000);
    std::cout << "[ twin     ] defaults: Jensen " << defaults - inputDb << " dB, Bludotone " << bludotone - inputDb
              << " dB against the input\n";
    EXPECT_NEAR(bludotone, inputDb, 0.5);
    EXPECT_NEAR(defaults, inputDb, 0.5);
    // the presets are levelled to the defaults
    const std::map<std::string, Settings> presets{
        {"Bright clean", {{"bass", 4}, {"mid", 5}, {"treble", 6}, {"gain", 2}, {"level", 6.5f}, {"bright", 1}}},
        {"Edge", {{"bass", 5}, {"mid", 6}, {"treble", 5}, {"gain", 7}, {"level", -11.5f}}},
        {"Scooped", {{"bass", 7}, {"mid", 2}, {"treble", 7}, {"gain", 3}, {"level", -1.5f}}}};
    for (const auto& [name, settings] : presets)
    {
        const double db = rmsDb(instance(settings)->process(input, 128), 48000);
        std::cout << "[ twin     ] preset " << name << ": " << db - defaults << " dB against the defaults\n";
        EXPECT_NEAR(db, defaults, 1.0) << name;
    }
}

TEST_F(JaysTwin, AliasingOfTheStagesAtHighGain)
{
    // the triodes add even and odd harmonics of the sine; every component k f0 above Nyquist folds
    // back as an alias (neither 1300 nor 3100 Hz folds onto its own harmonics). Measured on the
    // output (after the cabinet), relative to the fundamental; the stages have first-order ADAA.
    const size_t settle = 24000;
    const size_t window = 65536;
    for (const float gain : {7.0f, 10.0f, 11.0f})
    {
        for (const double f0 : {1300.0, 3100.0})
        {
            const auto out =
                instance({{"gain", gain}, {"reverb", 0.0f}})->process(sine(f0, 0.25, settle + window), 128);
            const std::vector<float> tail(out.begin() + static_cast<long>(settle), out.end());
            const double fundamental = std::abs(test::toneAmplitude(tail, f0, c_fs));
            double aliasAll = 0.0;
            double aliasLow = 0.0;
            double harmonics = 0.0;
            for (int k = 2; k <= 199; ++k)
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
            std::cout << "[ twin     ] gain " << gain << ", " << f0 << " Hz at -12 dBFS: harmonics "
                      << 10.0 * std::log10(harmonics) << " dB, aliases " << 10.0 * std::log10(aliasAll)
                      << " dB (below 5 kHz " << 10.0 * std::log10(aliasLow) << " dB) re fundamental\n";
            // at 1.3 kHz the aliases stay 27 dB and more below the harmonics up to eleven. At 3.1 kHz
            // they are at -46 dB (gain 7) to -30 dB (gain 11), at 10 and 11 above the few harmonics
            // below Nyquist that the Jensen cabinet leaves (-33 to -35 dB): reported (no oversampling
            // needed for now, the author, 2026-12-03)
            if (f0 < 2000.0)
            {
                EXPECT_LT(10.0 * std::log10(aliasAll), 10.0 * std::log10(harmonics)) << gain << " " << f0;
            }
        }
    }
}

TEST_F(JaysTwin, DecayingTailHasNoSubnormals)
{
    std::vector<float> input = chord(48000 * 6);
    std::fill(input.begin() + 48000, input.end(), 0.0f);
    const auto out = instance({{"gain", 11.0f}, {"bass", 10.0f}, {"reverb", 0.0f}})->process(input, 128);
    size_t subnormals = 0;
    for (const float y : out)
    {
        subnormals += std::fpclassify(y) == FP_SUBNORMAL ? 1u : 0u;
    }
    EXPECT_EQ(subnormals, 0u);
    EXPECT_LT(std::abs(out.back()), 1e-20f);
}

TEST_F(JaysTwin, ReverbTailHasNoSubnormals)
{
    // the shortest decay, 1 s of the chord, then 11 s of silence: about 500 dB of decay, so the tank's
    // anti-subnormal offset is all that is left; High and Econ
    std::vector<float> input = chord(48000 * 12);
    std::fill(input.begin() + 48000, input.end(), 0.0f);
    for (const float quality : {2.0f, 1.0f})
    {
        const auto out = instance({{"gain", 11.0f},
                                   {"bass", 10.0f},
                                   {"reverb", 10.0f},
                                   {"decay", 1.2f},
                                   {"spring", 1.0f},
                                   {"quality", quality}})
                             ->process(input, 128);
        size_t subnormals = 0;
        for (const float y : out)
        {
            subnormals += std::fpclassify(y) == FP_SUBNORMAL ? 1u : 0u;
        }
        std::cout << "[ twin     ] quality " << quality << ", reverb tail after 11 s: " << std::abs(out.back()) << "\n";
        EXPECT_EQ(subnormals, 0u) << quality;
        EXPECT_LT(std::abs(out.back()), 1e-12f) << quality;
    }
}

TEST_F(JaysTwin, ReverbQualityKeepsTheLevelAndOffIsReverbZero)
{
    // the clean chord at Reverb 10: Econ as loud as High, Off exactly the output of Reverb 0. The wet alone agrees
    // within 0.01 dB (c_econTrimDb, JaysTwinPedal_test); the sum with the dry differs by 0.28 dB, as the wet adds to
    // the dry at another phase (21 samples more delay through the half-band pair, other echo phases)
    const auto input = chord(48000 * 4);
    const auto level = [&](const Settings& settings)
    {
        const auto out = instance(settings)->process(input, 128);
        return rmsDb(std::vector<float>(out.begin() + 2 * 48000, out.end()), 48000);
    };
    const double high = level({{"reverb", 10.0f}});
    const double econ = level({{"reverb", 10.0f}, {"quality", 1.0f}});
    std::cout << "[ twin     ] chord at reverb 10: high " << high << " dBFS rms, econ " << econ << " dBFS rms\n";
    EXPECT_NEAR(econ, high, 0.5);
    EXPECT_EQ(instance({{"reverb", 10.0f}, {"quality", 0.0f}})->process(input, 128),
              instance({{"reverb", 0.0f}})->process(input, 128));
}

}
