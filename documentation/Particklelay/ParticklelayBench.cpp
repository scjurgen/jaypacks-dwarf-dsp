// Cost of dsp/Delays/ParticleDelay.h per 128 frames for 32, 50 and 64 taps (the worst cases), for
// documentation/Particklelay (the section "Cost"). Not a chart program: it prints a table. Built by hand for the Mac
// and cross-built for the Dwarf (the routine "Timing DSP on the device" in docs/working-with-claude-code.md); the
// numbers in the README are from the Dwarf run.
#include <chrono>
#include <cstdio>

#include "dsp/Delays/ParticleDelay.h"
#include "dsp/Numbers/Random.h"

using jp::ParticleDelay;
using jp::ParticleRequest;

namespace
{
constexpr size_t c_line = 768000;
constexpr size_t c_samples = 48000 * 6;
/// Input written before the timing so that every read hits written data: the largest distance is 4800 + 150000.
constexpr size_t c_fill = 160000;

double usPer128(const double seconds, const size_t samples)
{
    return seconds * 1e6 / (static_cast<double>(samples) / 128.0);
}

/// scenario: 0 = nothing playing (taps requested, never answered), 1 = long lives, 2 = shortest lives (churn)
double run(const size_t taps, const int scenario, double& outputSink)
{
    ParticleDelay sut(c_line);
    jp::Random random(3);
    sut.setTaps(taps);
    for (size_t n = 0; n < c_fill; ++n)
    {
        (void) sut.process(random.uniform() - 0.5f);
    }
    float sink = 0.0f;
    const auto t0 = std::chrono::steady_clock::now();
    for (size_t n = 0; n < c_samples; ++n)
    {
        size_t tap = 0;
        while (scenario != 0 && sut.popFinished(tap))
        {
            ParticleRequest r;
            r.distance = 4800.0 + random.uniformDouble() * 150000.0;
            r.rate = 0.5 + random.uniformDouble() * 1.5;
            r.life = scenario == 1 ? 24000.0 + random.uniformDouble() * 48000.0 : 64.0;
            r.pan = random.uniform() * 2.0f - 1.0f;
            r.panEnd = random.uniform() * 2.0f - 1.0f;
            r.level = 0.1f;
            sut.assign(tap, r);
        }
        const auto out = sut.process(random.uniform() - 0.5f);
        sink += out.left + out.right;
    }
    const double s = std::chrono::duration<double>(std::chrono::steady_clock::now() - t0).count();
    outputSink += static_cast<double>(sink);
    return s;
}
}

int main()
{
    double sink = 0.0;
    const char* names[3] = {"idle (none playing)", "playing, lives 0.5-1.5 s", "churn, lives 64 samples"};
    std::printf("us per 128 frames (budget at 48 kHz: 2666.7 us), percent of the budget, ns per particle-sample\n");
    for (int scenario = 0; scenario < 3; ++scenario)
    {
        for (const size_t taps : {size_t{32}, size_t{50}, size_t{64}})
        {
            double best = 1e9;
            for (int repeat = 0; repeat < 3; ++repeat)
            {
                best = std::min(best, run(taps, scenario, sink));
            }
            const double us = usPer128(best, c_samples);
            const double nsPer = best * 1e9 / (static_cast<double>(c_samples) * static_cast<double>(taps));
            std::printf("%-26s taps %2zu: %8.2f us  %6.2f %%  %7.2f ns\n", names[scenario], taps, us,
                        us / 2666.7 * 100.0, nsPer);
        }
    }
    std::printf("sink %g\n", sink);
    return 0;
}
