// Charts of jp::LinkwitzRileySplit (dsp/Filters/LinkwitzRileySplit.h) and the pedal JP LR4 for
// documentation/LinkwitzRiley: the bands and their sum in both slopes, the phase of the sum, the sum when one output
// comes late, and the accuracy against the bilinear transform of the analog crossover. Writes
// documentation/Plot/PyConPlot.py text files and summary.txt into the directory given as first argument.

#include <algorithm>
#include <cmath>
#include <complex>
#include <cstddef>
#include <fstream>
#include <iomanip>
#include <iostream>
#include <string>
#include <vector>

#include "dsp/Filters/LinkwitzRileySplit.h"

namespace
{
using Order = jp::LinkwitzRileySplit::Order;
constexpr double c_fs{48000.0};
constexpr double c_pi{3.14159265358979323846};

struct Impulse
{
    std::vector<double> low;
    std::vector<double> high;
};

Impulse impulse(const Order order, const float cutoff)
{
    jp::LinkwitzRileySplit split{order};
    split.setSampleRate(static_cast<float>(c_fs));
    split.setFrequency(cutoff);
    Impulse out;
    for (size_t i = 0; i < 48000; ++i)
    {
        const auto bands = split.step(i == 0 ? 1.f : 0.f);
        out.low.push_back(bands.low);
        out.high.push_back(bands.high);
    }
    return out;
}

std::complex<double> transform(const std::vector<double>& x, const double hz)
{
    const auto turn = std::polar(1.0, -2.0 * c_pi * hz / c_fs);
    std::complex<double> phasor{1.0, 0.0};
    std::complex<double> sum{};
    for (const double v : x)
    {
        sum += v * phasor;
        phasor *= turn;
    }
    return sum;
}

double toDb(const std::complex<double>& h)
{
    return 20.0 * std::log10(std::max(std::abs(h), 1e-6));
}

std::vector<double> frequencies()
{
    std::vector<double> f;
    for (double hz = 20.0; hz < 20000.0; hz *= 1.02)
    {
        f.push_back(hz);
    }
    return f;
}

const char* name(const Order order)
{
    return order == Order::Second ? "12 dB" : "24 dB";
}

void writeResponse(const std::string& dir)
{
    std::ofstream file(dir + "/lr_response.txt");
    for (const auto order : {Order::Second, Order::Fourth})
    {
        file << "@New plot: title=\"" << name(order)
             << " per octave at 500 Hz: magnitude in dB\" logx=true hzticks=true labelx=\"Hz\" labely=\"dB\"\n";
        const auto h = impulse(order, 500.f);
        for (const int band : {0, 1, 2})
        {
            file << (band == 0 ? "#low\n" : band == 1 ? "#high\n" : "#low + high\n");
            for (const double hz : frequencies())
            {
                const auto low = transform(h.low, hz);
                const auto high = transform(h.high, hz);
                const auto value = band == 0 ? low : band == 1 ? high : low + high;
                file << hz << " " << std::max(toDb(value), -60.0) << "\n";
            }
        }
    }
}

void writePhase(const std::string& dir)
{
    std::ofstream file(dir + "/lr_phase.txt");
    file << "@New plot: title=\"phase of low + high in degrees, cutoff 500 Hz\" logx=true hzticks=true labelx=\"Hz\" "
            "labely=\"degrees\"\n";
    for (const auto order : {Order::Second, Order::Fourth})
    {
        file << "#" << name(order) << "\n";
        const auto h = impulse(order, 500.f);
        for (const double hz : frequencies())
        {
            file << hz << " " << std::arg(transform(h.low, hz) + transform(h.high, hz)) * 180.0 / c_pi << "\n";
        }
    }
}

void writeLate(const std::string& dir, std::ofstream& summary)
{
    std::ofstream file(dir + "/lr_late.txt");
    file << "@New plot: title=\"low + high in dB with the high output late, 24 dB at 500 Hz\" logx=true "
            "hzticks=true labelx=\"Hz\" labely=\"dB\"\n";
    const auto h = impulse(Order::Fourth, 500.f);
    for (const double ms : {0.0, 0.1, 0.3, 1.0})
    {
        file << "#" << ms << " ms\n";
        double deepest = 0.0;
        for (const double hz : frequencies())
        {
            const auto late = std::polar(1.0, -2.0 * c_pi * hz * ms * 0.001);
            const double db = toDb(transform(h.low, hz) + late * transform(h.high, hz));
            deepest = std::min(deepest, db);
            file << hz << " " << std::max(db, -30.0) << "\n";
        }
        summary << "high late by " << ms << " ms: deepest dip " << deepest << " dB\n";
    }
}

void writeAccuracy(std::ofstream& summary)
{
    for (const auto order : {Order::Second, Order::Fourth})
    {
        const double n = order == Order::Second ? 2.0 : 4.0;
        for (const float cutoff : {40.f, 500.f, 8000.f})
        {
            const auto h = impulse(order, cutoff);
            const double k = std::tan(c_pi * cutoff / c_fs);
            double worstBand = 0.0;
            double worstSum = 0.0;
            for (const double hz : frequencies())
            {
                const double w = std::tan(c_pi * hz / c_fs) / k;
                const auto low = transform(h.low, hz);
                const auto high = transform(h.high, hz);
                const double lowTheory = -20.0 * std::log10(1.0 + std::pow(w, n));
                const double highTheory = -20.0 * std::log10(1.0 + std::pow(w, -n));
                if (lowTheory > -60.0)
                {
                    worstBand = std::max(worstBand, std::abs(toDb(low) - lowTheory));
                }
                if (highTheory > -60.0)
                {
                    worstBand = std::max(worstBand, std::abs(toDb(high) - highTheory));
                }
                worstSum = std::max(worstSum, std::abs(toDb(low + high)));
            }
            summary << name(order) << " at " << cutoff << " Hz: band - theory " << worstBand << " dB, sum - flat "
                    << worstSum << " dB\n";
        }
    }
}
}

int main(const int argc, char** argv)
{
    if (argc < 2)
    {
        std::cerr << "usage: LinkwitzRileyExplore <output directory>\n";
        return 1;
    }
    const std::string dir{argv[1]};
    std::ofstream summary(dir + "/summary.txt");
    summary << std::fixed << std::setprecision(3);
    writeResponse(dir);
    writePhase(dir);
    writeLate(dir, summary);
    writeAccuracy(summary);
    return 0;
}
