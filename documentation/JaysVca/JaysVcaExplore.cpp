// Charts of Jays VCA for documentation/JaysVca (plugins/jaysvca, dsp/Numbers/ThreePointCurve.h): the gain against the
// CV for several settings, what Smooth does to a CV that jumps, and a delay's wet signal ducked by the Gain Reduction
// output of Jays Comp. Writes documentation/Plot/PyConPlot.py text files and summary.txt into the directory given as
// first argument; the second argument is the folder of the recordings (documentation/PeakPitch/samples).

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <cstdlib>
#include <cstring>
#include <fstream>
#include <iostream>
#include <iterator>
#include <memory>
#include <string>
#include <vector>

#include "plugins/jayscomp/JaysCompPedal.h"
#include "plugins/jaysvca/JaysVcaPedal.h"

namespace
{
constexpr float c_fs{48000.0f};

struct Curve
{
    const char* name;
    float start;
    float mid;
    float end;
};

constexpr std::array<Curve, 5> c_curves{{{"0, -15, -30 (default)", 0.0f, -15.0f, -30.0f},
                                         {"0, 0, -30 (only when loud)", 0.0f, 0.0f, -30.0f},
                                         {"0, -24, -30 (early)", 0.0f, -24.0f, -30.0f},
                                         {"-60, -15, 0 (swell)", -60.0f, -15.0f, 0.0f},
                                         {"0, -30, 0 (dip)", 0.0f, -30.0f, 0.0f}}};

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

void writeCurves(const std::string& dir, std::ofstream& summary)
{
    std::ofstream out(dir + "/jv_curve.txt");
    out << "@New plot: title=\"Gain against CV (Gain at Start, Mid, End in dB)\" labelx=\"CV (V)\" "
           "labely=\"gain (dB)\" miny=-62 maxy=4\n";
    for (const Curve& curve : c_curves)
    {
        jp::ThreePointCurve gain;
        gain.setPoints(curve.start, curve.mid, curve.end);
        out << "#" << curve.name << "\n";
        double outside = 0.0;
        for (int i = 0; i <= 200; ++i)
        {
            const float t = static_cast<float>(i) / 200.0f;
            const float db = gain.value(t);
            out << 10.0f * t << " " << db << "\n";
            const float low = std::min({curve.start, curve.mid, curve.end});
            const float high = std::max({curve.start, curve.mid, curve.end});
            outside = std::max(outside, static_cast<double>(std::max(low - db, db - high)));
        }
        summary << "curve " << curve.name << ": leaves the range of its three gains by " << outside << " dB\n";
    }
}

void writeSmooth(const std::string& dir, std::ofstream& summary)
{
    std::ofstream out(dir + "/jv_smooth.txt");
    out << "@New plot: title=\"CV jumps 0 V to 10 V at 50 ms and back at 550 ms (default curve)\" labelx=\"time (ms)\" "
           "labely=\"gain (dB)\" miny=-32 maxy=2\n";
    for (const float smooth : {1.0f, 20.0f, 100.0f, 500.0f})
    {
        auto pedal = std::make_unique<jp::JaysVcaPedal>();
        pedal->setSmooth(smooth);
        pedal->reset();
        out << "#Smooth " << smooth << " ms\n";
        double reached = -1.0;
        for (int i = 0; i < 48000; ++i)
        {
            const double ms = 1000.0 * i / static_cast<double>(c_fs);
            const float cv = ms >= 50.0 && ms < 550.0 ? 10.0f : 0.0f;
            const float one = 1.0f;
            std::array<float, 2> made{};
            const float* const in[3]{&one, &one, &cv};
            float* const outs[2]{&made[0], &made[1]};
            pedal->process(in, outs, 1);
            if (reached < 0.0 && pedal->getGainDb() < -27.0f)
            {
                reached = ms - 50.0;
            }
            if (i % 48 == 0)
            {
                out << ms << " " << pedal->getGainDb() << "\n";
            }
        }
        summary << "Smooth " << smooth << " ms: 90 % of the way (27 of 30 dB) ";
        if (reached < 0.0)
        {
            summary << "not reached within the 500 ms of the jump\n";
        }
        else
        {
            summary << "after " << reached << " ms\n";
        }
    }
}

/// Level in dB over windows of 10 ms.
std::vector<double> levels(const std::vector<float>& x)
{
    std::vector<double> out;
    for (size_t at = 0; at + 480 <= x.size(); at += 480)
    {
        double sum = 0.0;
        for (size_t i = 0; i < 480; ++i)
        {
            sum += static_cast<double>(x[at + i]) * static_cast<double>(x[at + i]);
        }
        out.push_back(10.0 * std::log10(sum / 480.0 + 1e-12));
    }
    return out;
}

/// The wet of an echo (380 ms, repeating) of a played phrase, ducked by Jays Comp's Gain Red of the dry playing.
void writeDucking(const std::string& dir, std::ofstream& summary, const std::string& samples)
{
    auto dry = readWav(samples + "/guitar-bends.wav", -12.0f);
    dry.resize(std::min<size_t>(dry.size(), 48000 * 8));
    std::vector<float> wet(dry.size(), 0.0f);
    constexpr size_t delay{18240};
    for (size_t i = delay; i < dry.size(); ++i)
    {
        wet[i] = 0.7f * (dry[i - delay] + 0.6f * wet[i - delay]);
    }
    auto compressor = std::make_unique<jp::JaysCompPedal>();
    compressor->setThreshold(-40.0f);
    compressor->setRatio(20.0f);
    compressor->setRelease(300.0f);
    compressor->reset();
    auto vca = std::make_unique<jp::JaysVcaPedal>();
    std::vector<float> ducked(dry.size());
    std::vector<float> reductionVolts(dry.size());
    const float silent = 0.0f;
    for (size_t i = 0; i < dry.size(); ++i)
    {
        std::array<float, 3> comp{};
        const float* const compIn[2]{&dry[i], &silent};
        float* const compOut[3]{&comp[0], &comp[1], &comp[2]};
        compressor->process(compIn, compOut, 1);
        reductionVolts[i] = comp[2];
        std::array<float, 2> made{};
        const float* const in[3]{&wet[i], &wet[i], &comp[2]};
        float* const outs[2]{&made[0], &made[1]};
        vca->process(in, outs, 1);
        ducked[i] = made[0];
    }
    std::ofstream out(dir + "/jv_duck.txt");
    out << "@New plot: title=\"An echo's wet signal, ducked by the playing\" labelx=\"time (s)\" "
           "labely=\"level (dB)\" miny=-72 maxy=-6\n";
    const std::array<std::pair<const char*, const std::vector<float>*>, 3> series{
        {{"playing (dry)", &dry}, {"wet", &wet}, {"wet ducked", &ducked}}};
    for (const auto& [name, signal] : series)
    {
        out << "#" << name << "\n";
        const auto db = levels(*signal);
        for (size_t i = 0; i < db.size(); ++i)
        {
            out << 0.01 * static_cast<double>(i) << " " << std::max(db[i], -72.0) << "\n";
        }
    }
    out << "@New plot: title=\"Jays Comp's Gain Reduction CV\" labelx=\"time (s)\" labely=\"volts\" miny=0 maxy=10\n"
        << "#Gain Red\n";
    for (size_t i = 0; i < reductionVolts.size(); i += 480)
    {
        out << static_cast<double>(i) / static_cast<double>(c_fs) << " " << reductionVolts[i] << "\n";
    }
    double sum = 0.0;
    double peak = 0.0;
    for (const float v : reductionVolts)
    {
        sum += static_cast<double>(v);
        peak = std::max(peak, static_cast<double>(v));
    }
    const double mean = sum / static_cast<double>(reductionVolts.size());
    summary << "ducking a phrase (threshold -40 dB, ratio 20): CV mean " << mean << " V, peak " << peak
            << " V, that is " << 3.0 * mean << " dB and " << 3.0 * peak << " dB off the wet\n";
}
}

int main(int argc, char** argv)
{
    if (argc < 3)
    {
        std::cerr << "usage: JaysVcaExplore OUTDIR SAMPLEDIR\n";
        return 1;
    }
    const std::string dir = argv[1];
    std::ofstream summary(dir + "/summary.txt");
    summary.precision(3);
    writeCurves(dir, summary);
    writeSmooth(dir, summary);
    writeDucking(dir, summary, argv[2]);
    return 0;
}
