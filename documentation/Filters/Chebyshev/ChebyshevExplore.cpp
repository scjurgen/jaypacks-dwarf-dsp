// Views of jp::designChebyshev4 / jp::ChebyshevBiquad (dsp/Filters/ChebyshevBiquad.h) for
// documentation/Filters/Chebyshev: the response at three ripples, the stopband against a
// Butterworth of the same order, and the error of a float design and of a double design (float
// coefficients stored) against the closed-form magnitude over the whole cutoff range. Writes
// documentation/Plot/PyConPlot.py text files and summary.txt into the directory given as the
// only argument.

#include <algorithm>
#include <array>
#include <cmath>
#include <complex>
#include <fstream>
#include <iostream>
#include <string>
#include <vector>

#include "dsp/Filters/ChebyshevBiquad.h"

namespace
{
constexpr double c_pi{3.14159265358979323846};
constexpr double c_sampleRate{48000.0};
constexpr double c_nyquist{c_sampleRate / 2.0};

/// Magnitude of the two stored (float) sections at f, evaluated exactly in double.
double sectionsMagnitude(const std::array<jp::BiquadSection, 2>& sections, const double f)
{
    const std::complex<double> zInv = std::polar(1.0, -2.0 * c_pi * f / c_sampleRate);
    std::complex<double> h{1.0, 0.0};
    for (const auto& c : sections)
    {
        const std::complex<double> numerator =
            static_cast<double>(c.b0) + static_cast<double>(c.b1) * zInv + static_cast<double>(c.b2) * zInv * zInv;
        const std::complex<double> denominator =
            1.0 + static_cast<double>(c.a1) * zInv + static_cast<double>(c.a2) * zInv * zInv;
        h *= numerator / denominator;
    }
    return std::abs(h);
}

double toDb(const double gain)
{
    return 20.0 * std::log10(std::max(gain, 1e-30));
}

/// Closed form of a type 1 filter of order 4 with the cutoff on the digital axis:
/// 1 / (1 + eps^2 T4(x)^2), x = tan(pi f / fs) / tan(pi fc / fs) (bilinear warp, cutoff exact).
double referenceDb(const double f, const double cutoff, const double ripple)
{
    const double eps2 = std::pow(10.0, ripple / 10.0) - 1.0;
    const double x = std::tan(c_pi * f / c_sampleRate) / std::tan(c_pi * cutoff / c_sampleRate);
    const double x2 = x * x;
    const double t4 = 8.0 * x2 * x2 - 8.0 * x2 + 1.0;
    return -10.0 * std::log10(1.0 + eps2 * t4 * t4);
}

double butterworthDb(const double f, const double cutoff)
{
    const double x = std::tan(c_pi * f / c_sampleRate) / std::tan(c_pi * cutoff / c_sampleRate);
    return -10.0 * std::log10(1.0 + std::pow(x, 8.0));
}

std::vector<double> logGrid(const double from, const double to, const int points)
{
    std::vector<double> grid(static_cast<size_t>(points));
    for (int i = 0; i < points; ++i)
    {
        grid[static_cast<size_t>(i)] = from * std::pow(to / from, static_cast<double>(i) / (points - 1));
    }
    return grid;
}

struct ErrorStats
{
    double worst{0.0};
    double atFrequency{0.0};
};

/// Largest |dB difference| between a design and the closed form over a log grid of frequencies,
/// leaving out where the reference lies below -70 dB (there a dB difference only measures the
/// float floor of the coefficients, not the design).
ErrorStats designError(const std::array<jp::BiquadSection, 2>& sections, const double cutoff, const double ripple)
{
    ErrorStats stats;
    for (const double f : logGrid(5.0, 0.499 * c_sampleRate, 400))
    {
        const double ref = referenceDb(f, cutoff, ripple);
        if (ref < -70.0)
        {
            continue;
        }
        const double error = std::abs(toDb(sectionsMagnitude(sections, f)) - ref);
        if (error > stats.worst)
        {
            stats = {error, f};
        }
    }
    return stats;
}
}

int main(int argc, char** argv)
{
    if (argc < 2)
    {
        std::cerr << "usage: ChebyshevExplore <output directory>\n";
        return 1;
    }
    const std::string dir{argv[1]};
    std::ofstream summary(dir + "/summary.txt");

    // 1. Response at three ripples, cutoff 2 kHz: the whole range, and the passband.
    {
        std::ofstream out(dir + "/ch_response.txt");
        const std::array<double, 3> ripples{0.1, 1.0, 3.0};
        out << "@New plot: title=\"Response, cutoff 2 kHz\" logx=true hzticks=true miny=-90 maxy=5\n";
        for (const double ripple : ripples)
        {
            const auto sections = jp::designChebyshev4<double>(c_sampleRate, 2000.0, ripple);
            out << "#ripple " << ripple << " dB\n";
            for (const double f : logGrid(20.0, c_nyquist * 0.999, 300))
            {
                out << f << " " << std::max(toDb(sectionsMagnitude(sections, f)), -120.0) << "\n";
            }
        }
        out << "\n@New plot: title=\"Passband\" miny=-3.5 maxy=0.5\n";
        for (const double ripple : ripples)
        {
            const auto sections = jp::designChebyshev4<double>(c_sampleRate, 2000.0, ripple);
            out << "#ripple " << ripple << " dB\n";
            for (int i = 0; i <= 400; ++i)
            {
                const double f = 2300.0 * i / 400.0 + 1e-3;
                out << f << " " << toDb(sectionsMagnitude(sections, f)) << "\n";
            }
            double highest = -1e9;
            double lowest = 1e9;
            for (int i = 1; i <= 2000; ++i)
            {
                const double db = toDb(sectionsMagnitude(sections, 2000.0 * i / 2000.0));
                highest = std::max(highest, db);
                lowest = std::min(lowest, db);
            }
            summary << "ripple set " << ripple << " dB: passband peak " << highest << " dB, lowest " << lowest
                    << " dB, measured ripple " << highest - lowest << " dB, DC "
                    << toDb(sectionsMagnitude(sections, 1e-3)) << " dB\n";
        }
    }

    // 2. Stopband against a Butterworth of order 4 whose -3 dB point is the Chebyshev cutoff.
    {
        std::ofstream out(dir + "/ch_stopband.txt");
        out << "@New plot: title=\"Stopband, cutoff 2 kHz\" miny=-60 maxy=2\n";
        for (const double ripple : {0.1, 1.0, 3.0})
        {
            const auto sections = jp::designChebyshev4<double>(c_sampleRate, 2000.0, ripple);
            out << "#Chebyshev " << ripple << " dB\n";
            for (int i = 0; i <= 300; ++i)
            {
                const double f = 1500.0 + 4500.0 * i / 300.0;
                out << f << " " << toDb(sectionsMagnitude(sections, f)) << "\n";
            }
            summary << "stopband " << ripple << " dB ripple: at 1.5 x cutoff "
                    << toDb(sectionsMagnitude(sections, 3000.0)) << " dB (closed form "
                    << referenceDb(3000.0, 2000.0, ripple) << " dB), at 2 x cutoff "
                    << toDb(sectionsMagnitude(sections, 4000.0)) << " dB\n";
        }
        out << "#Butterworth order 4\n";
        for (int i = 0; i <= 300; ++i)
        {
            const double f = 1500.0 + 4500.0 * i / 300.0;
            out << f << " " << butterworthDb(f, 2000.0) << "\n";
        }
        summary << "Butterworth order 4: at 1.5 x its -3 dB point " << butterworthDb(3000.0, 2000.0) << " dB, at 2 x "
                << butterworthDb(4000.0, 2000.0) << " dB\n";
    }

    // 3. Error of the designs against the closed form over the cutoff range.
    {
        std::ofstream out(dir + "/ch_precision.txt");
        std::array<ErrorStats, 3> worstFloat{};
        std::array<ErrorStats, 3> worstDouble{};
        std::array<double, 3> worstFloatCutoff{};
        std::array<double, 3> worstDoubleCutoff{};
        const std::array<double, 3> ripples{0.1, 1.0, 3.0};
        out << "@New plot: title=\"Design error against the closed form\" logx=true hzticks=true logy=true\n";
        std::array<std::vector<std::pair<double, double>>, 3> floatCurve;
        std::array<std::vector<std::pair<double, double>>, 3> doubleCurve;
        for (const double cutoff : logGrid(20.0, 0.45 * c_sampleRate, 300))
        {
            for (size_t r = 0; r < 3; ++r)
            {
                const auto viaFloat =
                    designError(jp::designChebyshev4<float>(c_sampleRate, cutoff, ripples[r]), cutoff, ripples[r]);
                const auto viaDouble =
                    designError(jp::designChebyshev4<double>(c_sampleRate, cutoff, ripples[r]), cutoff, ripples[r]);
                floatCurve[r].emplace_back(cutoff, viaFloat.worst);
                doubleCurve[r].emplace_back(cutoff, viaDouble.worst);
                if (viaFloat.worst > worstFloat[r].worst)
                {
                    worstFloat[r] = viaFloat;
                    worstFloatCutoff[r] = cutoff;
                }
                if (viaDouble.worst > worstDouble[r].worst)
                {
                    worstDouble[r] = viaDouble;
                    worstDoubleCutoff[r] = cutoff;
                }
            }
        }
        for (size_t r = 0; r < 3; ++r)
        {
            out << "#float design, ripple " << ripples[r] << " dB\n";
            for (const auto& [cutoff, error] : floatCurve[r])
            {
                out << cutoff << " " << std::max(error, 1e-6) << "\n";
            }
        }
        for (size_t r = 0; r < 3; ++r)
        {
            out << "#double design, ripple " << ripples[r] << " dB\n";
            for (const auto& [cutoff, error] : doubleCurve[r])
            {
                out << cutoff << " " << std::max(error, 1e-6) << "\n";
            }
        }
        // Lowest cutoff from which every cutoff up to the top stays within the threshold.
        constexpr double c_threshold{0.05};
        const auto floorOf = [&](const std::vector<std::pair<double, double>>& curve)
        {
            double floor = curve.front().first;
            for (const auto& [cutoff, error] : curve)
            {
                if (error > c_threshold)
                {
                    floor = cutoff;
                }
            }
            return floor;
        };
        for (size_t r = 0; r < 3; ++r)
        {
            summary << "cutoff floor for " << c_threshold << " dB, ripple " << ripples[r] << " dB: float design above "
                    << floorOf(floatCurve[r]) << " Hz, double design above " << floorOf(doubleCurve[r]) << " Hz\n";
        }
        for (size_t r = 0; r < 3; ++r)
        {
            summary << "design error, ripple " << ripples[r] << " dB, 20 Hz to " << 0.45 * c_sampleRate
                    << " Hz cutoff: float design at most " << worstFloat[r].worst << " dB (cutoff "
                    << worstFloatCutoff[r] << " Hz, at " << worstFloat[r].atFrequency << " Hz), double design at most "
                    << worstDouble[r].worst << " dB (cutoff " << worstDoubleCutoff[r] << " Hz, at "
                    << worstDouble[r].atFrequency << " Hz)\n";
        }
    }

    std::cout << "written to " << dir << "\n";
    return 0;
}
