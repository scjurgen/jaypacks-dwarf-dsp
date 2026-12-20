// Expected values of the device tests of JP Rotor Horn and JP Rotor Drum (tools/device_tests/test_rotorhorn.py,
// test_rotordrum.py): the pedal itself on what the device recorded, so the model is not written a second time.
//
// Command line:
//   rotor_expected horn|drum INPUT OUTPUT [symbol=value...]
// INPUT: raw float32 frames of two channels (audio input, phase CV); OUTPUT: raw float32 frames of two channels (left,
// right). The settings are applied before the delay is cleared, so they hold from the first sample.

#include <array>
#include <cstddef>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <string>

#include "plugins/rotordrum/RotorDrumPedal.h"
#include "plugins/rotorhorn/RotorHornPedal.h"

namespace
{
constexpr float c_sampleRate{48000.f};

template <typename Pedal>
bool apply(Pedal& pedal, const std::string& symbol, const float value)
{
    if (symbol == "depth")
    {
        pedal.setDepth(value);
    }
    else if (symbol == "micAngle")
    {
        pedal.setMicAngle(value);
    }
    else if (symbol == "crosstalk")
    {
        pedal.setCrosstalk(value);
    }
    else if (symbol == "level")
    {
        pedal.setLevel(value);
    }
    else
    {
        return false;
    }
    return true;
}

bool applyAll(jp::RotorHornPedal& pedal, const std::string& symbol, const float value)
{
    if (symbol == "radius")
    {
        pedal.setRadius(value);
        return true;
    }
    if (symbol == "angleFilter")
    {
        pedal.setAngleFilter(value);
        return true;
    }
    if (symbol == "reflections")
    {
        pedal.setReflections(value);
        return true;
    }
    return apply(pedal, symbol, value);
}

bool applyAll(jp::RotorDrumPedal& pedal, const std::string& symbol, const float value)
{
    if (symbol == "doppler")
    {
        pedal.setDoppler(value);
        return true;
    }
    return apply(pedal, symbol, value);
}

template <typename Pedal>
int render(const int argc, char** argv)
{
    Pedal pedal;
    pedal.setSampleRate(c_sampleRate);
    for (int i = 4; i < argc; ++i)
    {
        const char* equals = std::strchr(argv[i], '=');
        if (equals == nullptr || !applyAll(pedal, std::string(argv[i], static_cast<size_t>(equals - argv[i])),
                                           static_cast<float>(std::atof(equals + 1))))
        {
            std::fprintf(stderr, "unknown setting %s\n", argv[i]);
            return 2;
        }
    }
    pedal.reset();

    std::FILE* input = std::fopen(argv[2], "rb");
    std::FILE* output = std::fopen(argv[3], "wb");
    if (input == nullptr || output == nullptr)
    {
        std::fprintf(stderr, "cannot open %s or %s\n", argv[2], argv[3]);
        return 1;
    }
    std::array<float, 2> frame{};
    while (std::fread(frame.data(), sizeof(float), frame.size(), input) == frame.size())
    {
        std::array<float, 2> result{};
        const std::array<const float*, 2> in{&frame[0], &frame[1]};
        const std::array<float*, 2> out{&result[0], &result[1]};
        pedal.process(in.data(), out.data(), 1);
        std::fwrite(result.data(), sizeof(float), result.size(), output);
    }
    std::fclose(input);
    std::fclose(output);
    return 0;
}
}

int main(int argc, char** argv)
{
    if (argc >= 4 && std::strcmp(argv[1], "horn") == 0)
    {
        return render<jp::RotorHornPedal>(argc, argv);
    }
    if (argc >= 4 && std::strcmp(argv[1], "drum") == 0)
    {
        return render<jp::RotorDrumPedal>(argc, argv);
    }
    std::fprintf(stderr, "usage: rotor_expected horn|drum INPUT OUTPUT [symbol=value...]\n");
    return 2;
}
