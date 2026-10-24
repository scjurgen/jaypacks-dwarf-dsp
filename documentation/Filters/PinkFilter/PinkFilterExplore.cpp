// Views of jp::PinkFilter (dsp/Filters/PinkFilter.h) for documentation/Filters/PinkFilter: the power density
// of white noise and of the filtered noise per third octave against the ideal -3 dB per octave line, and the
// deviation from that line. Writes documentation/Plot/PyConPlot.py text files and summary.txt into the directory
// given as the only argument.

#include <cmath>
#include <fstream>
#include <iostream>
#include <string>
#include <utility>
#include <vector>

#include "dsp/Filters/PinkFilter.h"
#include "dsp/Numbers/Random.h"
#include "tests/unit/TestHelpers.h"

namespace
{
constexpr double c_sampleRate{48000.0};
constexpr size_t c_block{16384};
constexpr size_t c_blocks{400};

/// Mean power density in dB per third-octave band (centres 50 Hz to 10 kHz) of the signal made by next().
template <typename Next>
std::vector<std::pair<double, double>> thirdOctaveDensityDb(Next next)
{
    std::vector<double> power(c_block / 2 + 1, 0.0);
    std::vector<float> block(c_block);
    for (size_t b = 0; b < c_blocks; ++b)
    {
        for (auto& x : block)
        {
            x = next();
        }
        const auto spectrum = jp::test::hannMagnitudeSpectrum(block);
        for (size_t k = 0; k < spectrum.size(); ++k)
        {
            power[k] += spectrum[k] * spectrum[k];
        }
    }
    std::vector<std::pair<double, double>> bands;
    for (double centre = 50.0; centre < 10100.0; centre *= std::pow(2.0, 1.0 / 3.0))
    {
        double sum = 0.0;
        size_t count = 0;
        for (size_t k = 0; k < power.size(); ++k)
        {
            const double f = static_cast<double>(k) * c_sampleRate / static_cast<double>(c_block);
            if (f >= centre / std::pow(2.0, 1.0 / 6.0) && f < centre * std::pow(2.0, 1.0 / 6.0))
            {
                sum += power[k];
                ++count;
            }
        }
        bands.emplace_back(centre, 10.0 * std::log10(sum / static_cast<double>(count)));
    }
    return bands;
}
}

int main(int argc, char** argv)
{
    if (argc < 2)
    {
        std::cerr << "usage: PinkFilterExplore <output directory>\n";
        return 1;
    }
    const std::string dir{argv[1]};
    jp::Random whiteRandom(1234);
    jp::Random pinkRandom(1234);
    jp::PinkFilter filter;
    for (size_t i = 0; i < 4096; ++i)
    {
        static_cast<void>(filter.process(2.0f * pinkRandom.uniform() - 1.0f));
    }
    const auto white = thirdOctaveDensityDb([&] { return 2.0f * whiteRandom.uniform() - 1.0f; });
    const auto pink = thirdOctaveDensityDb([&] { return filter.process(2.0f * pinkRandom.uniform() - 1.0f); });

    double offset = 0.0;
    for (const auto& [centre, db] : pink)
    {
        offset += db + 10.0 * std::log10(centre);
    }
    offset /= static_cast<double>(pink.size());

    std::ofstream out(dir + "/pk_spectrum.txt");
    out << "@New plot: title=\"Power density per third octave\" logx=true hzticks=true\n";
    out << "#white noise\n";
    for (const auto& [centre, db] : white)
    {
        out << centre << " " << db << "\n";
    }
    out << "#through PinkFilter\n";
    for (const auto& [centre, db] : pink)
    {
        out << centre << " " << db << "\n";
    }
    out << "#ideal -3 dB per octave\n";
    for (const auto& [centre, db] : pink)
    {
        out << centre << " " << offset - 10.0 * std::log10(centre) << "\n";
    }
    out << "\n@New plot: title=\"Deviation from -3 dB per octave\" logx=true hzticks=true miny=-1 maxy=1\n#deviation\n";
    double worst = 0.0;
    double worstCentre = 0.0;
    for (const auto& [centre, db] : pink)
    {
        const double deviation = db + 10.0 * std::log10(centre) - offset;
        out << centre << " " << deviation << "\n";
        if (std::abs(deviation) > worst)
        {
            worst = std::abs(deviation);
            worstCentre = centre;
        }
    }
    std::ofstream summary(dir + "/summary.txt");
    summary
        << "pink filter, 400 blocks of 16384 samples of uniform white noise (seed 1234), third-octave bands 50 Hz to "
           "10 kHz: largest deviation from -3 dB per octave "
        << worst << " dB at " << worstCentre << " Hz\n";
    std::cout << "written to " << dir << "\n";
    return 0;
}
