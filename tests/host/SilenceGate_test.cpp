// The silence gate of lv2/Lv2Adapter.h on the real plugins: a plugin with its gate on must give what the same plugin
// gives without the gate (a build of the same table with a hold of 0, tests/host/SilenceGateRig.h), within the
// silence threshold, after a burst, a long silence and a second burst, at the default, the lowest and the highest
// setting of every control. A hold that is too short must show up as a difference (the test has teeth).

#include <algorithm>
#include <cmath>
#include <filesystem>
#include <gtest/gtest.h>
#include <iostream>
#include <string>
#include <vector>

#include "Lv2Host.h"
#include "SilenceGateRig.h"
#include "dsp/Numbers/Random.h"
#include "dsp/Analysis/SilenceGate.h"

namespace jp::host
{

namespace
{
namespace fs = std::filesystem;

constexpr double c_rate{48000.0};
constexpr size_t c_burst{24000}; // 0.5 s
constexpr size_t c_block{128};

enum class Setting
{
    Defaults,
    Lowest,
    Highest,
    Worst
};

const char* settingName(const Setting setting)
{
    switch (setting)
    {
        case Setting::Defaults:
            return "defaults";
        case Setting::Lowest:
            return "lowest";
        case Setting::Highest:
            return "highest";
        case Setting::Worst:
            return "worst";
    }
    return "";
}

/// The control inputs the test moves.
std::vector<PortInfo> movableControls(const BundleInfo& bundle)
{
    std::vector<PortInfo> controls;
    for (const PortInfo& port : bundle.ports)
    {
        if (!port.audio && !port.atom && port.input)
        {
            controls.push_back(port);
        }
    }
    return controls;
}

void applySetting(Instance& instance, const std::vector<PortInfo>& controls, const test::GateSubject& subject,
                  const Setting setting)
{
    for (const PortInfo& port : controls)
    {
        const float value = setting == Setting::Lowest
                                ? port.minimum
                                : (setting == Setting::Highest ? port.maximum : port.defaultValue);
        instance.setControl(port.symbol, value);
    }
    if (setting == Setting::Worst)
    {
        for (const auto& [symbol, value] : subject.worst)
        {
            instance.setControl(symbol, value);
        }
    }
    for (const auto& [symbol, value] : subject.pinned)
    {
        instance.setControl(symbol, value);
    }
}

/// One signal per audio input: noise burst, silence, noise burst.
std::vector<std::vector<float>> burstSilenceBurst(const size_t channels, const size_t silence)
{
    std::vector<std::vector<float>> signals;
    for (size_t channel = 0; channel < channels; ++channel)
    {
        jp::Random random(1u + channel);
        std::vector<float> signal(2 * c_burst + silence, 0.0f);
        for (size_t i = 0; i < signal.size(); ++i)
        {
            if (i < c_burst || i >= c_burst + silence)
            {
                signal[i] = 0.5f * (2.0f * random.uniform() - 1.0f);
            }
        }
        signals.push_back(std::move(signal));
    }
    return signals;
}

struct Comparison
{
    float difference{0.0f}; ///< largest absolute difference between the gated and the reference output
    float peak{0.0f};       ///< largest absolute sample of the reference output
};

Comparison compare(const std::vector<std::vector<float>>& reference, const std::vector<std::vector<float>>& gated)
{
    Comparison result;
    for (size_t channel = 0; channel < reference.size(); ++channel)
    {
        for (size_t i = 0; i < reference[channel].size(); ++i)
        {
            result.difference = std::max(result.difference, std::abs(reference[channel][i] - gated[channel][i]));
            result.peak = std::max(result.peak, std::abs(reference[channel][i]));
        }
    }
    return result;
}

/// What a closed gate may change: the state it freezes is at or below the silence threshold at the output (a reverb
/// tank holds more than its output shows, by its wet gain), and whatever the plugin makes of it afterwards stays
/// 50 dB below the loudest output.
float allowedDifference(const Comparison& comparison)
{
    return std::max(4.0f * SilenceGate::c_threshold, 3.2e-3f * comparison.peak);
}

float decibels(const float value)
{
    return 20.0f * std::log10(std::max(value, 1.0e-12f));
}

/// The reference (hold 0) against an instance built from the same table with `hold` seconds, or against `shipped`
/// (the bundle as built, null for the instance with the hold) through burst, silence and burst.
Comparison runComparison(const test::GateSubject& subject, const BundleInfo& bundle, const Setting setting,
                         const LV2_Descriptor* shipped, const float hold)
{
    const auto controls = movableControls(bundle);
    *subject.hold[0] = 0.0f;
    *subject.hold[1] = hold;
    Instance reference(subject.descriptor[0](), bundle, c_rate);
    Instance gated(shipped != nullptr ? shipped : subject.descriptor[1](), bundle, c_rate);
    applySetting(reference, controls, subject, setting);
    applySetting(gated, controls, subject, setting);
    const auto input = burstSilenceBurst(reference.audioInputs(),
                                         static_cast<size_t>(static_cast<double>(subject.silenceSeconds) * c_rate));
    const size_t length = input[0].size();
    return compare(reference.processAll(input, length, c_block), gated.processAll(input, length, c_block));
}

class SilenceGatePlugin : public ::testing::TestWithParam<test::GateSubject>
{
  protected:
    void SetUp() override
    {
        m_bundle = readBundle(fs::path(JP_LV2_DIR) / (std::string("jaypacks-") + GetParam().name + ".lv2"));
    }

    BundleInfo m_bundle;
};
}

TEST_P(SilenceGatePlugin, ShippedGateIsTransparent)
{
    const test::GateSubject& subject = GetParam();
    Library library(m_bundle);
    for (const Setting setting : {Setting::Defaults, Setting::Lowest, Setting::Highest, Setting::Worst})
    {
        const Comparison comparison = runComparison(subject, m_bundle, setting, library.descriptor(), 0.0f);
        std::cout << "[ gate ] " << subject.name << " " << settingName(setting) << ": largest difference "
                  << decibels(comparison.difference) << " dBFS, output peak " << decibels(comparison.peak) << " dBFS\n";
        EXPECT_LE(comparison.difference, allowedDifference(comparison)) << settingName(setting);
    }
}

TEST_P(SilenceGatePlugin, AHoldThatIsTooShortIsAudible)
{
    // the test has teeth: where the hold has to cover state the output does not show, 0.1 s is not enough
    const test::GateSubject& subject = GetParam();
    const std::string name = subject.name;
    if (name != "jaysbman" && name != "chronochroma")
    {
        GTEST_SKIP() << "the hold of " << name << " is the floor";
    }
    const Setting setting = name == "jaysbman" ? Setting::Worst : Setting::Highest;
    const Comparison comparison = runComparison(subject, m_bundle, setting, nullptr, 0.1f);
    std::cout << "[ gate ] " << name << " with a hold of 0.1 s: largest difference " << decibels(comparison.difference)
              << " dBFS, output peak " << decibels(comparison.peak) << " dBFS\n";
    EXPECT_GT(comparison.difference, allowedDifference(comparison));
}

// Not part of the suite (run with --gtest_also_run_disabled_tests): prints the difference to the reference against
// the hold, to choose a hold time.
TEST_P(SilenceGatePlugin, DISABLED_ReportHoldSweep)
{
    const test::GateSubject& subject = GetParam();
    for (const Setting setting : {Setting::Defaults, Setting::Worst})
    {
        for (const float hold : {0.1f, 0.3f, 1.0f, 2.0f, 3.0f, 5.0f, 7.0f, 9.0f, 11.0f, 13.0f})
        {
            if (hold >= subject.silenceSeconds)
            {
                continue;
            }
            const Comparison comparison = runComparison(subject, m_bundle, setting, nullptr, hold);
            std::cout << "[ sweep ] " << subject.name << " " << settingName(setting) << " hold " << hold
                      << " s: " << decibels(comparison.difference) << " dBFS (peak " << decibels(comparison.peak)
                      << ")\n";
        }
    }
}

TEST(SilenceGateControls, AControlChangedWhileTheGateIsClosedHasSettledWhenTheInputReturns)
{
    // the copycat's gate has closed 7 s into the silence; Mix then goes to 0: without the gate opening, its ramp would
    // run into the second burst
    const auto subjects = test::gateSubjects();
    const auto subject = std::find_if(subjects.begin(), subjects.end(), [](const test::GateSubject& candidate)
                                      { return std::string(candidate.name) == "jayscopycat"; });
    ASSERT_NE(subject, subjects.end());
    const BundleInfo bundle = readBundle(fs::path(JP_LV2_DIR) / "jaypacks-jayscopycat.lv2");
    Library library(bundle);
    *subject->hold[0] = 0.0f;
    Instance reference(subject->descriptor[0](), bundle, c_rate);
    Instance gated(library.descriptor(), bundle, c_rate);
    const auto silence = static_cast<size_t>(static_cast<double>(subject->silenceSeconds) * c_rate);
    const auto input = burstSilenceBurst(reference.audioInputs(), silence);
    const size_t length = input[0].size();
    const size_t change = c_burst + static_cast<size_t>(8.0 * c_rate);
    const auto run = [&](Instance& instance)
    {
        return instance.processAll(input, length, c_block, false,
                                   [&](const size_t pos)
                                   {
                                       if (pos >= change)
                                       {
                                           instance.setControl("mix", 0.0f);
                                       }
                                   });
    };
    const Comparison comparison = compare(run(reference), run(gated));
    EXPECT_LE(comparison.difference, allowedDifference(comparison)) << decibels(comparison.difference) << " dBFS";
}

INSTANTIATE_TEST_SUITE_P(Plugins, SilenceGatePlugin, ::testing::ValuesIn(test::gateSubjects()),
                         [](const ::testing::TestParamInfo<test::GateSubject>& info)
                         { return std::string(info.param.name); });

}
