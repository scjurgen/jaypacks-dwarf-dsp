#pragma once

// The measurement shared by the expected-value programs of the Jays Twin split's device tests
// (JaysTwinPreampExpected.cpp, JaysSpringTankExpected.cpp, JaysTwinCabExpected.cpp): the device
// test's signals (siggen's white noise and sine) through a processor, read with the meter's
// analysis, printed as JSON, so the expectation is not written a second time in Python.
//
// Command line of the programs, after the program's own leading options:
//   transfer SAMPLE_RATE SETTLE WINDOW LEVEL_DB [setting...]
//     White noise like siggen's (level (2 u - 1), siggen's seed) through the processor: the
//     meter's band gains (TransferBand, Hann blocks of MeterPedal::c_bandBlockSize, H1) at its
//     default band frequencies, per output: {"bandHz": [...], "bandGainDb": [[...], ...]}.
//   level SAMPLE_RATE SETTLE WINDOW FREQUENCY LEVEL_DB [setting...]
//     A sine like siggen's (level sin(2 pi f n / fs)): RMS of each output minus RMS of the input
//     in dB over the window: {"levelDb": [...]}.
// A setting is "symbol=value" or "instance.symbol=value"; the program applies it.
// The measurement starts after SETTLE seconds of the same signal (smoothers at their targets).

#include <array>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <string>
#include <vector>

#include "dsp/Analysis/GoertzelBand.h"
#include "dsp/Numbers/Random.h"
#include "plugins/meter/MeterPedal.h"
#include "plugins/siggen/SigGenPedal.h"

namespace jp::expected
{
// the meter's default band frequencies (meter.json band1 to band8)
constexpr std::array<double, 8> c_bandHz{63.0, 125.0, 250.0, 500.0, 1000.0, 2000.0, 4000.0, 8000.0};

struct Setting
{
    std::string instance; // empty without a prefix
    std::string symbol;
    float value{0.0f};
};

// Parses "symbol=value" or "instance.symbol=value"; false for anything else.
inline bool parseSetting(const char* text, Setting& setting)
{
    const char* equals = std::strchr(text, '=');
    if (equals == nullptr)
    {
        return false;
    }
    const std::string name(text, equals);
    const auto dot = name.find('.');
    setting.instance = dot == std::string::npos ? std::string() : name.substr(0, dot);
    setting.symbol = dot == std::string::npos ? name : name.substr(dot + 1);
    setting.value = static_cast<float>(std::atof(equals + 1));
    return !setting.symbol.empty();
}

struct Request
{
    bool transfer{false};
    float sampleRate{48000.0f};
    double settle{1.0};
    double window{1.0};
    double frequency{0.0};
    double levelDb{0.0};
    std::vector<Setting> settings;
};

// Reads the arguments from first on; false on a malformed line.
inline bool parseRequest(const int argc, char** argv, const int first, Request& request)
{
    if (argc - first < 5)
    {
        return false;
    }
    const std::string mode = argv[first];
    request.transfer = mode == "transfer";
    if (!request.transfer && (mode != "level" || argc - first < 6))
    {
        return false;
    }
    request.sampleRate = static_cast<float>(std::atof(argv[first + 1]));
    request.settle = std::atof(argv[first + 2]);
    request.window = std::atof(argv[first + 3]);
    request.frequency = request.transfer ? 0.0 : std::atof(argv[first + 4]);
    request.levelDb = std::atof(argv[first + (request.transfer ? 4 : 5)]);
    for (int i = first + (request.transfer ? 5 : 6); i < argc; ++i)
    {
        Setting setting;
        if (!parseSetting(argv[i], setting))
        {
            return false;
        }
        request.settings.push_back(setting);
    }
    return true;
}

// Runs the request's signal through process(x, outputs) (one sample in, Outputs samples out) and
// prints the result as JSON on stdout.
template <size_t Outputs, typename Process>
void measure(const Request& request, Process&& process)
{
    const double amplitude = std::pow(10.0, request.levelDb / 20.0);
    const auto rate = static_cast<double>(request.sampleRate);
    Random random(SigGenPedal::c_seed);
    std::array<std::array<TransferBand, c_bandHz.size()>, Outputs> bands{};
    for (auto& output : bands)
    {
        for (size_t k = 0; k < output.size(); ++k)
        {
            output[k].setup(c_bandHz[k], rate, MeterPedal::c_bandBlockSize);
        }
    }
    const auto settleSamples = static_cast<size_t>(request.settle * rate);
    const auto total = settleSamples + static_cast<size_t>(request.window * rate);
    double in2 = 0.0;
    std::array<double, Outputs> out2{};
    std::array<float, Outputs> y{};
    constexpr double twoPi{6.283185307179586476925286766559};
    for (size_t i = 0; i < total; ++i)
    {
        const double raw = request.transfer ? 2.0 * static_cast<double>(random.uniform()) - 1.0
                                            : std::sin(twoPi * request.frequency * static_cast<double>(i) / rate);
        const auto x = static_cast<float>(amplitude * raw);
        process(x, y.data());
        if (i >= settleSamples)
        {
            in2 += static_cast<double>(x) * x;
            for (size_t c = 0; c < Outputs; ++c)
            {
                out2[c] += static_cast<double>(y[c]) * y[c];
                for (auto& band : bands[c])
                {
                    band.add(x, y[c]);
                }
            }
        }
    }
    if (request.transfer)
    {
        std::printf("{\"bandHz\": [");
        for (size_t k = 0; k < c_bandHz.size(); ++k)
        {
            std::printf("%s%.17g", k == 0 ? "" : ", ", c_bandHz[k]);
        }
        std::printf("], \"bandGainDb\": [");
        for (size_t c = 0; c < Outputs; ++c)
        {
            std::printf("%s[", c == 0 ? "" : ", ");
            for (size_t k = 0; k < c_bandHz.size(); ++k)
            {
                std::printf("%s%.17g", k == 0 ? "" : ", ", 20.0 * std::log10(bands[c][k].gain()));
            }
            std::printf("]");
        }
        std::printf("]}\n");
    }
    else
    {
        std::printf("{\"levelDb\": [");
        for (size_t c = 0; c < Outputs; ++c)
        {
            std::printf("%s%.17g", c == 0 ? "" : ", ", 10.0 * std::log10(out2[c] / in2));
        }
        std::printf("]}\n");
    }
}

inline int usage(const char* name, const char* options)
{
    std::fprintf(stderr,
                 "usage: %s %stransfer SAMPLE_RATE SETTLE WINDOW LEVEL_DB [setting...]\n"
                 "       %s %slevel SAMPLE_RATE SETTLE WINDOW FREQUENCY LEVEL_DB [setting...]\n"
                 "a setting is symbol=value\n",
                 name, options, name, options);
    return 1;
}
}
