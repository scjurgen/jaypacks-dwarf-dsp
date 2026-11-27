// Expected values for the chronochroma device test (tools/device_tests/test_chronochroma.py): the level of white noise
// through tap 1 with each module, relative to the input, measured on jp::ChronochromaPedal itself with the device
// test's settings (tap 1 alone at 1/8, level 100 %, hard left, feedback 0, Mix 100 %; module pitch and Amount as given)
// and its timing (settle, then one window). The noise is siggen's (uniform, 2 u - 1); the ratio does not depend on its
// level. Prints JSON on stdout, so the expectation is not written a second time in Python.
//
// Usage: chronochroma_expected SAMPLE_RATE SETTLE_SECONDS WINDOW_SECONDS NOTE OCTAVE AMOUNT

#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <memory>

#include "dsp/Numbers/Random.h"
#include "plugins/chronochroma/ChronochromaPedal.h"

namespace
{
double moduleLevelDb(const float sampleRate, const double settle, const double window, const int module,
                     const float note, const float octave, const float amount)
{
    auto pedal = std::make_unique<jp::ChronochromaPedal>();
    pedal->setSampleRate(sampleRate);
    pedal->setMix(100.0f);
    pedal->setFeedback(0.0f);
    pedal->setT1Time(7.0f); // 1/8
    pedal->setT1Level(100.0f);
    pedal->setT1Pan(-100.0f);
    pedal->setT1Module(static_cast<float>(module));
    pedal->setT1Note(note);
    pedal->setT1Octave(octave);
    pedal->setT1Amount(amount);
    pedal->setT2Level(0.0f);
    pedal->setT3Level(0.0f);
    pedal->setT4Level(0.0f);
    pedal->reset();
    jp::Random random(5);
    const auto settleSamples = static_cast<size_t>(settle * sampleRate);
    const auto total = settleSamples + static_cast<size_t>(window * sampleRate);
    double in2 = 0.0;
    double out2 = 0.0;
    float left = 0.0f;
    float right = 0.0f;
    for (size_t i = 0; i < total; ++i)
    {
        const float x = 2.0f * random.uniform() - 1.0f;
        const float* in[1] = {&x};
        float* out[2] = {&left, &right};
        pedal->process(in, out, 1);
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
    if (argc < 7)
    {
        std::fprintf(stderr,
                     "usage: chronochroma_expected SAMPLE_RATE SETTLE_SECONDS WINDOW_SECONDS NOTE OCTAVE AMOUNT\n");
        return 1;
    }
    const auto sampleRate = static_cast<float>(std::atof(argv[1]));
    const double settle = std::atof(argv[2]);
    const double window = std::atof(argv[3]);
    const auto note = static_cast<float>(std::atof(argv[4]));
    const auto octave = static_cast<float>(std::atof(argv[5]));
    const auto amount = static_cast<float>(std::atof(argv[6]));
    static const char* const names[] = {"Off", "Filter", "Ring", "Comb", "Comb Odd"};
    std::printf("{\"sampleRate\": %.17g, \"settle\": %.17g, \"window\": %.17g, \"moduleLevelDb\": {", sampleRate,
                settle, window);
    for (int module = 0; module < 5; ++module)
    {
        std::printf("%s\"%s\": %.17g", module == 0 ? "" : ", ", names[module],
                    moduleLevelDb(sampleRate, settle, window, module, note, octave, amount));
    }
    std::printf("}}\n");
    return 0;
}
