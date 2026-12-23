// Charts of Jays Gate for documentation/JaysGate (plugins/jaysgate, dsp/Dynamics/NoiseGate.h): what passes against
// the level of a sine while the gate opens and while it closes, the gain over time for several release times, the
// first milliseconds of a played note, and a recorded phrase with hiss under it. Writes documentation/Plot/PyConPlot.py
// text files and summary.txt into the directory given as first argument; the second argument is the folder of the
// recordings (documentation/PeakPitch/samples).

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <cstdlib>
#include <cstring>
#include <fstream>
#include <iostream>
#include <iterator>
#include <string>
#include <vector>

#include "dsp/Dynamics/NoiseGate.h"
#include "dsp/Numbers/Random.h"
#include "plugins/jaysgate/JaysGatePedal.h"

namespace
{
constexpr float c_fs{48000.0f};
constexpr double c_pi{3.14159265358979323846};

double toDb(const double x)
{
    return 20.0 * std::log10(std::max(std::abs(x), 1e-12));
}

/// A mono 16-bit PCM WAV file, scaled to the given peak (the recordings are normalised).
std::vector<float> readWav(const std::string& path, const float peakDb)
{
    std::ifstream in(path, std::ios::binary);
    const std::vector<char> data((std::istreambuf_iterator<char>(in)), std::istreambuf_iterator<char>());
    for (size_t i = 12; i + 8 <= data.size();)
    {
        uint32_t size = 0;
        std::memcpy(&size, &data[i + 4], 4);
        if (std::strncmp(&data[i], "data", 4) == 0)
        {
            std::vector<float> out(std::min<size_t>(size, data.size() - i - 8) / 2);
            float peak = 0.0f;
            for (size_t f = 0; f < out.size(); ++f)
            {
                int16_t sample = 0;
                std::memcpy(&sample, &data[i + 8 + 2 * f], 2);
                out[f] = static_cast<float>(sample) / 32767.0f;
                peak = std::max(peak, std::abs(out[f]));
            }
            const float scale = std::pow(10.0f, peakDb / 20.0f) / peak;
            for (float& x : out)
            {
                x *= scale;
            }
            return out;
        }
        i += 8 + size + (size & 1u);
    }
    std::cerr << "no audio in " << path << "\n";
    std::exit(1);
}

jp::NoiseGate gateAt(const float thresholdDb, const float releaseMs)
{
    jp::NoiseGate gate;
    gate.setSampleRate(c_fs);
    gate.setThresholdDb(thresholdDb);
    gate.setReleaseMs(releaseMs);
    gate.reset();
    return gate;
}

/// Feeds a 1 kHz sine of this peak level; returns the peak gain of the last 10 ms.
float gainForSine(jp::NoiseGate& gate, const double levelDb, const size_t samples)
{
    const double amplitude = std::pow(10.0, levelDb / 20.0);
    float peak = 0.0f;
    for (size_t i = 0; i < samples; ++i)
    {
        // a quarter period offset: a sample lands on the peak
        const double phase = 2.0 * c_pi * 1000.0 * static_cast<double>(i) / c_fs + 0.5 * c_pi;
        const float gain = gate.process(static_cast<float>(amplitude * std::cos(phase - 0.5 * c_pi)));
        if (i + 480 >= samples)
        {
            peak = std::max(peak, gain);
        }
    }
    return peak;
}

void writeThreshold(const std::string& dir, std::ofstream& summary)
{
    constexpr float threshold{-40.0f};
    std::ofstream out(dir + "/jg_threshold.txt");
    out << "@New plot: title=\"What passes of a 1 kHz sine (Threshold -40 dB)\" labelx=\"peak level of the sine (dB)\" "
           "labely=\"output peak (dB)\" miny=-62 maxy=-30\n";
    for (const bool falling : {false, true})
    {
        out << (falling ? "#gate was open (level falling)" : "#gate was shut (level rising)") << "\n";
        double lowestPassed = 0.0;
        for (int step = 0; step <= 120; ++step)
        {
            const double level = -52.0 + 0.2 * step;
            auto gate = gateAt(threshold, 20.0f);
            if (falling)
            {
                static_cast<void>(gainForSine(gate, -20.0, 4800));
            }
            const float gain = gainForSine(gate, level, 48000);
            out << level << " " << std::max(level + toDb(gain), -60.0) << "\n";
            if (gain >= 1.0f && level < lowestPassed)
            {
                lowestPassed = level;
            }
        }
        summary << (falling ? "falling: stays open down to " : "rising: opens from ") << lowestPassed
                << " dB (threshold " << threshold << " dB)\n";
    }
}

void writeTiming(const std::string& dir, std::ofstream& summary)
{
    constexpr size_t burst{9600};
    std::ofstream out(dir + "/jg_timing.txt");
    out << "@New plot: title=\"Gain of the gate: a burst of 0.2 s, then silence\" labelx=\"time (s)\" "
           "labely=\"gain (dB)\" miny=-92 maxy=3\n";
    for (const float releaseMs : {20.0f, 500.0f, 4000.0f})
    {
        out << "#Release " << releaseMs << " ms\n";
        auto gate = gateAt(-40.0f, releaseMs);
        long full = -1;
        long closing = -1;
        long minus60 = -1;
        long zero = -1;
        for (size_t i = 0; i < 7 * 48000; ++i)
        {
            const float gain = gate.process(i < burst ? 0.5f : 0.0f);
            const auto n = static_cast<long>(i);
            full = full < 0 && gain >= 1.0f ? n : full;
            closing = closing < 0 && full >= 0 && gain < 1.0f ? n : closing;
            minus60 = minus60 < 0 && closing >= 0 && toDb(gain) <= -60.0 ? n : minus60;
            zero = zero < 0 && closing >= 0 && gain == 0.0f ? n : zero;
            if (i % 240 == 0 && i < 2 * 48000 + 24000)
            {
                out << static_cast<double>(i) / c_fs << " " << std::max(toDb(gain), -90.0) << "\n";
            }
        }
        const auto ms = [](const long samples) { return static_cast<double>(samples) * 1000.0 / c_fs; };
        summary << "release " << releaseMs << " ms: fully open after " << ms(full + 1) << " ms, starts to close "
                << ms(closing - static_cast<long>(burst) + 1) << " ms after the burst, -60 dB "
                << ms(minus60 - closing + 1) << " ms later, exactly 0 after " << ms(zero - closing + 1) << " ms\n";
    }
}

void writeOnset(const std::string& dir, std::ofstream& summary, const std::vector<float>& phrase)
{
    constexpr float threshold{-60.0f};
    auto gate = gateAt(threshold, 500.0f);
    std::vector<float> out(phrase.size());
    size_t first = phrase.size();
    for (size_t i = 0; i < phrase.size(); ++i)
    {
        out[i] = phrase[i] * gate.process(phrase[i]);
        if (first == phrase.size() && gate.isOpen())
        {
            first = i;
        }
    }
    std::ofstream file(dir + "/jg_onset.txt");
    file << "@New plot: title=\"The first note of a phrase (Threshold -60 dB): the gate opens in 1 ms\" "
            "labelx=\"time after opening (ms)\" labely=\"sample\"\n";
    for (const bool gated : {false, true})
    {
        file << (gated ? "#gated" : "#input") << "\n";
        for (size_t i = 0; i < 240 && first + i < phrase.size(); ++i)
        {
            file << 1000.0 * static_cast<double>(i) / c_fs << " " << (gated ? out : phrase)[first + i] << "\n";
        }
    }
    double removed = 0.0;
    double peak = 0.0;
    for (size_t i = first; i < first + 24000 && i < phrase.size(); ++i)
    {
        removed = std::max(removed, std::abs(static_cast<double>(phrase[i] - out[i])));
        peak = std::max(peak, std::abs(static_cast<double>(phrase[i])));
    }
    summary << "onset: the attack ramp changes samples by at most " << toDb(removed) << " dB, the note peaks at "
            << toDb(peak) << " dB\n";
}

/// Peak level in dB over windows of 10 ms.
std::vector<double> peaks(const std::vector<float>& x)
{
    std::vector<double> out;
    for (size_t at = 0; at + 480 <= x.size(); at += 480)
    {
        float peak = 0.0f;
        for (size_t i = 0; i < 480; ++i)
        {
            peak = std::max(peak, std::abs(x[at + i]));
        }
        out.push_back(toDb(peak));
    }
    return out;
}

void writePhrase(const std::string& dir, std::ofstream& summary, const std::vector<float>& phrase)
{
    constexpr float threshold{-60.0f};
    constexpr float hissDb{-66.0f};
    // three seconds of nothing but hiss before and after the playing
    std::vector<float> in(phrase.size() + 6 * 48000, 0.0f);
    std::copy(phrase.begin(), phrase.end(), in.begin() + 3 * 48000);
    jp::Random random(7);
    const float hiss = std::pow(10.0f, hissDb / 20.0f);
    for (float& x : in)
    {
        x += hiss * (2.0f * random.uniform() - 1.0f);
    }
    std::ofstream file(dir + "/jg_phrase.txt");
    file << "@New plot: title=\"A played phrase with hiss of -66 dB under it (Threshold -60 dB, Release 500 ms)\" "
            "labelx=\"time (s)\" labely=\"peak per 10 ms (dB)\" miny=-92 maxy=-6\n";
    jp::JaysGatePedal pedal;
    pedal.setSampleRate(c_fs);
    pedal.setThreshold(threshold);
    pedal.reset();
    std::vector<float> out(in.size());
    pedal.process(in.data(), out.data(), in.size());
    for (const bool gated : {false, true})
    {
        file << (gated ? "#output" : "#input") << "\n";
        const auto db = peaks(gated ? out : in);
        for (size_t i = 0; i < db.size(); ++i)
        {
            file << 0.01 * static_cast<double>(i) << " " << std::max(db[i], -90.0) << "\n";
        }
    }
    auto gate = gateAt(threshold, 500.0f);
    bool wasOpen = false;
    int openings = 0;
    size_t open = 0;
    size_t silent = 0;
    for (const float x : in)
    {
        const float gain = gate.process(x);
        openings += gate.isOpen() && !wasOpen ? 1 : 0;
        wasOpen = gate.isOpen();
        open += gate.isOpen() ? 1 : 0;
        silent += gain == 0.0f ? 1 : 0;
    }
    summary << "phrase: " << openings << " openings, open for " << static_cast<double>(open) / c_fs << " s, digital "
            << "silence for " << static_cast<double>(silent) / c_fs << " s of " << static_cast<double>(in.size()) / c_fs
            << " s\n";
}
}

int main(int argc, char** argv)
{
    if (argc < 3)
    {
        std::cerr << "usage: JaysGateExplore OUTDIR SAMPLEDIR\n";
        return 1;
    }
    const std::string dir = argv[1];
    std::ofstream summary(dir + "/summary.txt");
    summary.precision(3);
    const auto phrase = readWav(std::string(argv[2]) + "/guitar-bends.wav", -12.0f);
    writeThreshold(dir, summary);
    writeTiming(dir, summary);
    writeOnset(dir, summary, phrase);
    writePhrase(dir, summary, phrase);
    return 0;
}
