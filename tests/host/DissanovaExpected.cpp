// Expected values for the dissanova device test (tools/device_tests/test_dissanova.py): a sine through the engine with
// a given carrier, measured with the blocks the meter plugin runs on the device (RMS, and the level of the fitted sine
// at each frequency asked for), so the Mac and the device measure the same way and the theory is not written a second
// time in Python.
//
// Usage: dissanova_expected SECONDS INPUT_HZ INPUT_DB FAMILY SHAPE_PERCENT OFFSET CARRIER_HZ [TONE_HZ...]
// FAMILY is 0 Odd, 1 Full, 2 Pulse, 3 Noise. The first half second is left out of the measurement (the smoothing and
// the glides of the defaults have settled). Prints {"rmsDb": ..., "tonesDb": [...]} (dBFS; the levels are those of a
// sine of that amplitude, as the meter's Tone level).

#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <vector>

#include "dsp/Analysis/SignalStats.h"
#include "dsp/Analysis/ToneFit.h"
#include "plugins/dissanova/DissanovaEngine.h"

int main(int argc, char** argv)
{
    if (argc < 8)
    {
        std::fprintf(stderr, "usage: dissanova_expected SECONDS INPUT_HZ INPUT_DB FAMILY SHAPE_PERCENT OFFSET "
                             "CARRIER_HZ [TONE_HZ...]\n");
        return 1;
    }
    constexpr double sampleRate = 48000.0;
    constexpr double pi = 3.14159265358979323846;
    const double seconds = std::atof(argv[1]);
    const double inputHz = std::atof(argv[2]);
    const double amplitude = std::pow(10.0, std::atof(argv[3]) / 20.0);
    const float family = static_cast<float>(std::atof(argv[4]));
    const float shape = static_cast<float>(std::atof(argv[5]));
    const float offset = static_cast<float>(std::atof(argv[6]));
    const float carrier = static_cast<float>(std::atof(argv[7]));
    std::vector<double> tones;
    for (int i = 8; i < argc; ++i)
    {
        tones.push_back(std::atof(argv[i]));
    }

    const jp::WaveTableBank bank({jp::BasicWave::Sine, jp::BasicWave::Triangle, jp::BasicWave::Square,
                                  jp::BasicWave::RoundedSaw, jp::BasicWave::Saw});
    jp::DissanovaEngine engine(bank);
    engine.setSampleRate(static_cast<float>(sampleRate));
    engine.reset();
    engine.setMix(100.0f);
    engine.frequency(carrier, 0);
    engine.family(family);
    engine.shape(shape, 0);
    engine.dcOffset(offset, 0);

    std::vector<jp::ToneFit> fits;
    for (const double hz : tones)
    {
        fits.emplace_back(hz, sampleRate);
    }
    jp::SignalStats stats;
    const auto settle = static_cast<size_t>(0.5 * sampleRate);
    const auto length = static_cast<size_t>(seconds * sampleRate);
    for (size_t n = 0; n < settle + length; ++n)
    {
        const float in =
            static_cast<float>(amplitude * std::sin(2.0 * pi * inputHz * static_cast<double>(n) / sampleRate));
        float out = 0.0f;
        engine.process(&in, &out, 1);
        if (n >= settle)
        {
            stats.add(out);
            for (auto& fit : fits)
            {
                fit.add(out);
            }
        }
    }
    std::printf("{\"rmsDb\": %.17g, \"tonesDb\": [", 20.0 * std::log10(std::max(stats.rms(), 1e-12)));
    for (size_t k = 0; k < fits.size(); ++k)
    {
        std::printf("%s%.17g", k == 0 ? "" : ", ", 20.0 * std::log10(std::max(fits[k].result().amplitude, 1e-12)));
    }
    std::printf("]}\n");
    return 0;
}
