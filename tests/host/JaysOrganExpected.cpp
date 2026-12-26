
// Expected values for the jaysorgan device test (tools/device_tests/test_jaysorgan.py), measured on jp::JaysOrganPedal
// itself with the meter's analysis (SignalStats, ZeroCrossingFrequency with the meter's hysteresis), so the expectation
// is not written a second time in Python. Prints JSON on stdout.
//
//   jaysorgan_expected SAMPLE_RATE SETTLE WINDOW [key=value...]
//     The MIDI messages come at sample 0; after SETTLE seconds the output is analysed over WINDOW seconds (peak and RMS
//     in dB, zero-crossing frequency). Keys: the pedal's ports by symbol (vol, user1 to user5, script, mpe, mpeMaster,
//     mpeLower, mpeUpper, mpeBend, bendRange, hostTempo) and
//       userdir=FOLDER                 the folder with user-1.lua to user-8.lua
//       midi=STATUS:DATA1:DATA2[,...]  the messages, decimal

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <memory>
#include <sstream>
#include <string>
#include <vector>

#include "dsp/Analysis/SignalStats.h"
#include "dsp/Analysis/ZeroCrossingFrequency.h"
#include "plugins/jaysorgan/JaysOrganPedal.h"

namespace
{
constexpr float c_zeroCrossingHysteresis{1e-3f};
constexpr double c_floorDb{-240.0};

double toDb(const double x)
{
    return x > 0.0 ? std::max(20.0 * std::log10(x), c_floorDb) : c_floorDb;
}

bool setPort(jp::JaysOrganPedal& pedal, const std::string& symbol, const float value)
{
    struct Port
    {
        const char* symbol;
        void (jp::JaysOrganPedal::*set)(float);
    };
    using Pedal = jp::JaysOrganPedal;
    constexpr std::array<Port, 14> c_ports{{{"vol", &Pedal::setVol},
                                            {"user1", &Pedal::setUser1},
                                            {"user2", &Pedal::setUser2},
                                            {"user3", &Pedal::setUser3},
                                            {"user4", &Pedal::setUser4},
                                            {"user5", &Pedal::setUser5},
                                            {"script", &Pedal::setScript},
                                            {"mpe", &Pedal::setMpe},
                                            {"mpeMaster", &Pedal::setMpeMaster},
                                            {"mpeLower", &Pedal::setMpeLower},
                                            {"mpeUpper", &Pedal::setMpeUpper},
                                            {"mpeBend", &Pedal::setMpeBend},
                                            {"bendRange", &Pedal::setBendRange},
                                            {"hostTempo", &Pedal::setHostTempo}}};
    const auto port = std::find_if(c_ports.begin(), c_ports.end(), [&](const Port& p) { return symbol == p.symbol; });
    if (port == c_ports.end())
    {
        return false;
    }
    (pedal.*(port->set))(value);
    return true;
}
}

int main(int argc, char** argv)
{
    if (argc < 4)
    {
        std::fprintf(stderr, "usage: jaysorgan_expected SAMPLE_RATE SETTLE WINDOW [key=value...]\n");
        return 2;
    }
    const double sampleRate = std::atof(argv[1]);
    const auto settle = static_cast<size_t>(std::atof(argv[2]) * sampleRate);
    const auto window = static_cast<size_t>(std::atof(argv[3]) * sampleRate);
    auto pedal = std::make_unique<jp::JaysOrganPedal>();
    std::string userFolder;
    std::string messages;
    for (int i = 4; i < argc; ++i)
    {
        const std::string setting = argv[i];
        const size_t equals = setting.find('=');
        const std::string key = setting.substr(0, equals);
        const std::string text = equals == std::string::npos ? "" : setting.substr(equals + 1);
        if (key == "userdir")
        {
            userFolder = text;
        }
        else if (key == "midi")
        {
            messages = text;
        }
        else if (!setPort(*pedal, key, static_cast<float>(std::atof(text.c_str()))))
        {
            std::fprintf(stderr, "bad setting %s\n", argv[i]);
            return 2;
        }
    }
    pedal->setScriptDirectories(std::string(JP_SOURCE_DIR) + "/plugins/jaysorgan/scripts", userFolder);
    pedal->setSampleRate(static_cast<float>(sampleRate));
    pedal->reset();
    std::istringstream list(messages);
    for (std::string message; std::getline(list, message, ',');)
    {
        std::array<int, 3> bytes{};
        if (std::sscanf(message.c_str(), "%d:%d:%d", &bytes[0], &bytes[1], &bytes[2]) < 2)
        {
            std::fprintf(stderr, "bad message %s\n", message.c_str());
            return 2;
        }
        const std::array<uint8_t, 3> raw{static_cast<uint8_t>(bytes[0]), static_cast<uint8_t>(bytes[1]),
                                         static_cast<uint8_t>(bytes[2])};
        pedal->midi(raw.data(), 3);
    }
    std::vector<float> out(settle + window);
    jp::WorkResponder responder{nullptr, nullptr};
    for (size_t pos = 0; pos < out.size(); pos += 128)
    {
        pedal->process(out.data() + pos, std::min<size_t>(128, out.size() - pos));
        pedal->work(nullptr, 0, responder);
    }
    jp::SignalStats stats;
    jp::ZeroCrossingFrequency crossings(sampleRate, c_zeroCrossingHysteresis);
    for (size_t i = settle; i < out.size(); ++i)
    {
        stats.add(out[i]);
        crossings.add(out[i]);
    }
    std::printf("{\"peak\": %.4f, \"rms\": %.4f, \"frequency\": %.4f}\n", toDb(static_cast<double>(stats.peak())),
                toDb(static_cast<double>(stats.rms())), static_cast<double>(crossings.frequency()));
    return 0;
}
