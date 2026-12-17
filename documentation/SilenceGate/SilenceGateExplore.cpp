// What a silence gate of lv2/Lv2Adapter.h leaves behind, for documentation/SilenceGate
// (dsp/Analysis/SilenceGate.h): a plugin runs a noise burst, then silence, then another burst. The reference runs
// everything. The gated copy runs behind SilenceGate with the hold in question: once input and output have been quiet
// for the hold, the pedal is not called until the input is loud again. The difference of the two in the second burst,
// in dB relative to the loudest reference output, shows how long the hold has to be.
// Jays Bman at its hardest compression (the state the output does not show is the gain of the compressor: the gain
// error falls by 12 dB per release time), and Eigenghost with its modulation off (the reverb tail below the
// threshold). Writes documentation/Plot/PyConPlot.py text files and summary.txt into the directory given as argument.

#include <algorithm>
#include <array>
#include <cmath>
#include <fstream>
#include <iostream>
#include <memory>
#include <string>
#include <vector>

#include "dsp/Analysis/SilenceGate.h"
#include "dsp/Numbers/Random.h"
#include "plugins/eigenghost/EigenghostPedal.h"
#include "plugins/jaysbman/JaysBmanPedal.h"

namespace
{
constexpr float c_fs{48000.0f};
constexpr size_t c_burst{24000};

std::vector<float> noiseBurst(const size_t length)
{
    jp::Random random(3);
    std::vector<float> out(length);
    for (auto& x : out)
    {
        x = 0.5f * (2.0f * random.uniform() - 1.0f);
    }
    return out;
}

float decibels(const double value)
{
    return 20.0f * std::log10(std::max(static_cast<float>(value), 1.0e-12f));
}

/// Runs burst, silence, burst through `process(in, out, n)` in blocks. With a gate (hold in seconds, 0: none) the
/// pedal is not called while the gate is closed, as lv2/Lv2Adapter.h does it: the block is bypassed (here: it is
/// silent, so the output is zero). Returns the output of the second burst.
template <typename Process>
std::vector<float> run(Process&& process, const std::vector<float>& burst, const size_t silenceSamples,
                       const double holdSeconds)
{
    constexpr size_t block = 64;
    jp::SilenceGate gate;
    gate.setSampleRate(c_fs);
    gate.setHoldSeconds(static_cast<float>(holdSeconds));
    std::vector<float> in(block);
    std::vector<float> out(block);
    std::vector<float> second;
    const size_t total = 2 * burst.size() + silenceSamples;
    for (size_t pos = 0; pos < total; pos += block)
    {
        const size_t n = std::min(block, total - pos);
        for (size_t i = 0; i < n; ++i)
        {
            const size_t at = pos + i;
            const bool sound = at < burst.size() || at >= burst.size() + silenceSamples;
            in[i] = sound ? burst[at < burst.size() ? at : at - burst.size() - silenceSamples] : 0.0f;
        }
        const float* inputs = in.data();
        if (gate.isClosed())
        {
            if (jp::SilenceGate::firstLoud(&inputs, 1, n) == n)
            {
                std::fill(out.begin(), out.begin() + static_cast<std::ptrdiff_t>(n), 0.0f);
            }
            else
            {
                gate.open();
            }
        }
        if (!gate.isClosed())
        {
            const size_t inputQuiet = jp::SilenceGate::trailingQuiet(&inputs, 1, n);
            process(in.data(), out.data(), n);
            const float* outputs = out.data();
            gate.update(n, std::min(inputQuiet, jp::SilenceGate::trailingQuiet(&outputs, 1, n)));
        }
        if (pos + n > burst.size() + silenceSamples)
        {
            const size_t from = pos < burst.size() + silenceSamples ? burst.size() + silenceSamples - pos : 0;
            second.insert(second.end(), out.begin() + static_cast<std::ptrdiff_t>(from),
                          out.begin() + static_cast<std::ptrdiff_t>(n));
        }
    }
    return second;
}

struct Result
{
    double differenceDb; ///< largest difference to the reference, in dB relative to the reference peak
};

template <typename Make, typename Process>
double differenceDb(Make&& make, Process&& processOf, const double silenceSeconds, const double holdSeconds)
{
    const auto burst = noiseBurst(c_burst);
    const auto silence = static_cast<size_t>(silenceSeconds * c_fs);
    auto reference = make();
    auto gated = make();
    const auto expected = run(processOf(*reference), burst, silence, 0.0);
    const auto actual = run(processOf(*gated), burst, silence, holdSeconds);
    float difference = 0.0f;
    float peak = 0.0f;
    for (size_t i = 0; i < expected.size(); ++i)
    {
        difference = std::max(difference, std::abs(expected[i] - actual[i]));
        peak = std::max(peak, std::abs(expected[i]));
    }
    return decibels(difference / static_cast<double>(std::max(peak, 1.0e-12f)));
}

std::unique_ptr<jp::JaysBmanPedal> makeBman(const float releaseMs)
{
    auto pedal = std::make_unique<jp::JaysBmanPedal>();
    pedal->setSampleRate(c_fs);
    pedal->setThreshold(-60.0f);
    pedal->setRatio(20.0f);
    pedal->setAttack(5.0f);
    pedal->setRelease(releaseMs);
    pedal->setGain(10.0f);
    pedal->reset();
    return pedal;
}

std::unique_ptr<jp::EigenghostPedal> makeEigenghost(const float decaySeconds)
{
    auto pedal = std::make_unique<jp::EigenghostPedal>();
    pedal->setSampleRate(c_fs);
    pedal->setDecay(decaySeconds);
    pedal->setModDepth(0.0f);
    pedal->setShimmer(0.0f);
    pedal->setWet(-6.0f);
    pedal->reset();
    return pedal;
}

void writeBman(const std::string& dir, std::ofstream& summary)
{
    std::ofstream out(dir + "/sg_bman.txt");
    out << "@New plot: title=\"Jays Bman, hardest compression: the second burst against the hold\" "
           "labelx=\"hold (release times)\" labely=\"difference to the ungated run (dB re peak)\"\n";
    for (const float release : {100.0f, 300.0f, 1000.0f})
    {
        out << "#release " << release << " ms\n";
        double firstBelow = -1.0;
        for (double releases = 0.25; releases <= 12.0; releases += 0.5)
        {
            const double silence = 14.0 * release * 0.001 + 0.5;
            const double difference = differenceDb(
                [&] { return makeBman(release); },
                [](jp::JaysBmanPedal& pedal)
                { return [&pedal](const float* in, float* o, size_t n) { pedal.process(in, o, n); }; }, silence,
                releases * release * 0.001);
            out << releases << " " << difference << "\n";
            if (firstBelow < 0.0 && difference < -60.0)
            {
                firstBelow = releases;
            }
        }
        summary << "Jays Bman, release " << release << " ms: the difference first falls below -60 dB re peak at a hold of "
                << firstBelow << " release times (the pedal asks for 9 release times plus 100 ms)\n";
    }
}

void writeEigenghost(const std::string& dir, std::ofstream& summary)
{
    std::ofstream out(dir + "/sg_eigenghost.txt");
    out << "@New plot: title=\"Eigenghost, modulation off: the second burst against the hold\" "
           "labelx=\"hold (s)\" labely=\"difference to the ungated run (dB re peak)\"\n";
    for (const float decay : {0.5f, 1.5f, 3.0f})
    {
        out << "#decay " << decay << " s\n";
        for (const double hold : {0.01, 0.05, 0.1, 0.2, 0.3, 0.5, 0.75, 1.0, 1.5, 2.0, 3.0, 4.0})
        {
            const double difference = differenceDb(
                [&] { return makeEigenghost(decay); },
                [](jp::EigenghostPedal& pedal)
                {
                    return [&pedal](const float* in, float* o, size_t n)
                    {
                        std::array<float, 64> right;
                        const std::array<float*, 2> outputs{o, right.data()};
                        const std::array<const float*, 1> inputs{in};
                        pedal.process(inputs.data(), outputs.data(), n);
                    };
                },
                8.0, hold);
            out << hold << " " << difference << "\n";
            if (hold == 0.3)
            {
                summary << "Eigenghost, decay " << decay << " s, hold 0.3 s: " << difference << " dB re peak\n";
            }
        }
    }
}
}

int main(const int argc, const char* const* argv)
{
    const std::string dir = argc > 1 ? argv[1] : ".";
    std::ofstream summary(dir + "/summary.txt");
    writeBman(dir, summary);
    writeEigenghost(dir, summary);
    return 0;
}
