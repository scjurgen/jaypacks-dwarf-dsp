// What jp::JaysVcaPedal itself makes of signals recorded on the Dwarf, for the device test
// (tools/device_tests/test_jaysvca.py), so the expectation is not written a second time in Python.
//
//   jaysvca_expected IN.f32 OUT.f32 [symbol=value...]
//     IN.f32: frames of three floats (In L, In R, CV) at 48 kHz. OUT.f32: frames of two floats (Out L, Out R) of the
//     pedal with these settings, started at rest.

#include <array>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <memory>
#include <string>

#include "plugins/jaysvca/JaysVcaPedal.h"

namespace
{
using Setter = void (jp::JaysVcaPedal::*)(float) noexcept;

struct Control
{
    const char* symbol;
    Setter setter;
};

constexpr std::array<Control, 6> c_controls{{{"start", &jp::JaysVcaPedal::setStart},
                                             {"mid", &jp::JaysVcaPedal::setMid},
                                             {"end", &jp::JaysVcaPedal::setEnd},
                                             {"smooth", &jp::JaysVcaPedal::setSmooth},
                                             {"cvStart", &jp::JaysVcaPedal::setCvStart},
                                             {"cvEnd", &jp::JaysVcaPedal::setCvEnd}}};

bool apply(jp::JaysVcaPedal& pedal, const char* setting)
{
    const char* equals = std::strchr(setting, '=');
    if (equals == nullptr)
    {
        return false;
    }
    const std::string symbol(setting, equals);
    for (const Control& control : c_controls)
    {
        if (symbol == control.symbol)
        {
            (pedal.*control.setter)(static_cast<float>(std::atof(equals + 1)));
            return true;
        }
    }
    return false;
}
}

int main(int argc, char** argv)
{
    if (argc < 3)
    {
        std::fprintf(stderr, "usage: jaysvca_expected IN.f32 OUT.f32 [symbol=value...]\n");
        return 1;
    }
    auto pedal = std::make_unique<jp::JaysVcaPedal>();
    pedal->setSampleRate(48000.0f);
    for (int i = 3; i < argc; ++i)
    {
        if (!apply(*pedal, argv[i]))
        {
            std::fprintf(stderr, "unknown setting %s\n", argv[i]);
            return 1;
        }
    }
    pedal->reset();
    FILE* input = std::fopen(argv[1], "rb");
    FILE* output = std::fopen(argv[2], "wb");
    if (input == nullptr || output == nullptr)
    {
        std::fprintf(stderr, "cannot open the files\n");
        return 1;
    }
    std::array<float, 3> frame{};
    while (std::fread(frame.data(), sizeof(float), frame.size(), input) == frame.size())
    {
        std::array<float, 2> made{};
        const float* const in[3]{&frame[0], &frame[1], &frame[2]};
        float* const out[2]{&made[0], &made[1]};
        pedal->process(in, out, 1);
        std::fwrite(made.data(), sizeof(float), made.size(), output);
    }
    std::fclose(input);
    std::fclose(output);
    return 0;
}
