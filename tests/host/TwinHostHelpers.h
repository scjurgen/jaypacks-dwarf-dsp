#pragma once

// Helpers of the host tests of Jays TwinPreamp, Jays SpringTank and Jays TwinCab: a loaded bundle, fresh instances
// with settings, the TTL defaults against the pedal's constants, and the click check of JaysTwin_test.cpp (largest
// sample step of a knob swept and jumped by a host, against the largest step of the steady outputs over its range).

#include <algorithm>
#include <cmath>
#include <cstddef>
#include <functional>
#include <gtest/gtest.h>
#include <map>
#include <memory>
#include <string>
#include <vector>

#include "Lv2Host.h"
#include "dsp/Analysis/SignalStats.h"
#include "tests/unit/TestHelpers.h"

namespace jp::host::twin
{

constexpr float c_fs{48000.0f};
using Settings = std::map<std::string, float>;

/// A bundle of the build and its library, loaded once per test suite.
struct LoadedBundle
{
    explicit LoadedBundle(const std::string& name)
        : bundle(readBundle(fs::path(JP_LV2_DIR) / ("jaypacks-" + name + ".lv2")))
        , library(bundle)
    {
    }

    /// A fresh instance with these settings, activated as a host does after setting the ports.
    [[nodiscard]] std::unique_ptr<Instance> instance(const Settings& settings) const
    {
        auto plugin = std::make_unique<Instance>(library.descriptor(), bundle, c_fs);
        for (const auto& [symbol, value] : settings)
        {
            plugin->setControl(symbol, value);
        }
        plugin->reactivate();
        return plugin;
    }

    BundleInfo bundle;
    Library library;
};

inline std::vector<float> sine(const double frequency, const double amplitude, const size_t length)
{
    std::vector<float> out(length);
    for (size_t i = 0; i < length; ++i)
    {
        out[i] = static_cast<float>(amplitude * std::sin(2.0 * test::c_pi * frequency * static_cast<double>(i) / c_fs));
    }
    return out;
}

inline double maxStep(const std::vector<float>& x, const size_t from)
{
    SignalStats stats;
    stats.add(x.data() + from, x.size() - from);
    return stats.maxDelta();
}

/// Every control input of the TTL has the default of expected, and expected names every control input.
inline void expectTtlDefaults(const BundleInfo& bundle, const Settings& expected)
{
    size_t controls = 0;
    for (const PortInfo& port : bundle.ports)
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

/// The largest sample steps of one knob, on every audio output: step is the knob moved once per block of 128 from
/// low to high and back over 2 s and then jumped between both every 107 ms, bound the largest step of the steady
/// output at eleven settings over the range. inputs gives one signal per audio input.
struct KnobSteps
{
    std::vector<double> step;
    std::vector<double> bound;
};

inline KnobSteps knobSteps(const LoadedBundle& plugin, const std::string& knob, const float low, const float high,
                           const Settings& base, const std::vector<std::vector<float>>& inputs)
{
    const size_t start = 4800;
    const size_t length = inputs[0].size();
    const auto with = [&base, &knob](const float value)
    {
        Settings s = base;
        s[knob] = value;
        return s;
    };
    KnobSteps result;
    for (int k = 0; k <= 10; ++k)
    {
        const float value = low + (high - low) * static_cast<float>(k) / 10.0f;
        const auto outs = plugin.instance(with(value))->processAll(inputs, length, 128);
        result.bound.resize(outs.size(), 0.0);
        for (size_t c = 0; c < outs.size(); ++c)
        {
            result.bound[c] = std::max(result.bound[c], maxStep(outs[c], start));
        }
    }
    auto moved = plugin.instance(with(low));
    Instance* raw = moved.get();
    const auto outs = moved->processAll(inputs, length, 128, false,
                                        [raw, &knob, low, high](const size_t position)
                                        {
                                            const float t = static_cast<float>(position) / c_fs;
                                            float value =
                                                t < 1.0f ? low + (high - low) * t : low + (high - low) * (2.0f - t);
                                            if (t >= 2.0f)
                                            {
                                                value = (position / 5120) % 2 == 0 ? low : high;
                                            }
                                            raw->setControl(knob, value);
                                        });
    for (const auto& out : outs)
    {
        result.step.push_back(maxStep(out, start));
    }
    return result;
}

}
