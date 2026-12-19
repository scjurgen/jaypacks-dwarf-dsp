// Expected values for the strangersghost device test (tools/device_tests/test_strangersghost.py): the wet level of
// white noise on the aux alone relative to that noise, per entry point, measured on jp::StrangersGhostPedal itself
// with the device test's settings (dry muted, wet 0 dB, the rest at the defaults) and its timing (settle, then one
// window). The noise is siggen's (uniform, 2 u - 1); the ratio does not depend on its level. Prints JSON on stdout.
//
// Usage: strangersghost_expected SAMPLE_RATE SETTLE_SECONDS WINDOW_SECONDS

#include <cmath>
#include <cstdio>
#include <cstdlib>

#include "dsp/Numbers/Random.h"
#include "plugins/strangersghost/StrangersGhostPedal.h"

namespace
{
double wetLevelDb(const float sampleRate, const double settle, const double window, const int point)
{
    jp::StrangersGhostPedal pedal;
    pedal.setSampleRate(sampleRate);
    pedal.setDry(jp::StrangersGhostPedal::c_muteDb);
    pedal.setWet(0.0f);
    pedal.setAuxInto(static_cast<float>(point));
    pedal.reset();
    jp::Random random(5);
    const auto settleSamples = static_cast<size_t>(settle * sampleRate);
    const auto total = settleSamples + static_cast<size_t>(window * sampleRate);
    double in2 = 0.0;
    double out2 = 0.0;
    float left = 0.0f;
    float right = 0.0f;
    const float silent = 0.0f;
    for (size_t i = 0; i < total; ++i)
    {
        const float x = 2.0f * random.uniform() - 1.0f;
        const float* in[3] = {&silent, &silent, &x};
        float* out[2] = {&left, &right};
        pedal.process(in, out, 1);
        if (i >= settleSamples)
        {
            in2 += static_cast<double>(x) * x;
            out2 += static_cast<double>(left) * left;
        }
    }
    return 10.0 * std::log10(out2 / in2);
}
}

int main(int argc, char** argv)
{
    if (argc != 4)
    {
        std::fprintf(stderr, "usage: strangersghost_expected SAMPLE_RATE SETTLE_SECONDS WINDOW_SECONDS\n");
        return 1;
    }
    const auto sampleRate = static_cast<float>(std::atof(argv[1]));
    const double settle = std::atof(argv[2]);
    const double window = std::atof(argv[3]);
    std::printf("{\"levelDb\": [");
    for (int point = 0; point < 3; ++point)
    {
        std::printf("%s%.17g", point == 0 ? "" : ", ", wetLevelDb(sampleRate, settle, window, point));
    }
    std::printf("]}\n");
    return 0;
}
