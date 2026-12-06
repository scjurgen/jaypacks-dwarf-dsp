// Views of jp::designHalfband, jp::HalfbandDecimator and jp::HalfbandInterpolator (dsp/Filters/HalfbandFir.h) for
// documentation/Filters/Halfband: the amplitude in theory for three lengths with the running decimator measured on
// top, the pass band, and the down-and-up pair (gain, alias and image) as Jays Twin's economic reverb uses it.
// Writes documentation/Plot/PyConPlot.py text files and summary.txt into the directory given as the only argument.

#include <algorithm>
#include <array>
#include <cmath>
#include <complex>
#include <fstream>
#include <iostream>
#include <string>
#include <vector>

#include "dsp/Filters/HalfbandFir.h"

namespace
{
constexpr double c_pi{3.14159265358979323846};
constexpr double c_rate{48000.0};
constexpr double c_attenuationDb{90.0};
constexpr size_t c_taps{23};
constexpr double c_passEdge{5000.0};
constexpr double c_stopEdge{19000.0};

double toDb(const double gain)
{
    return 20.0 * std::log10(std::max(std::abs(gain), 1e-12));
}

/// Hann-windowed single-bin DFT, scaled so that a sine of amplitude A gives A.
double toneLevel(const std::vector<float>& x, const double hz, const double rate)
{
    std::complex<double> sum{0.0, 0.0};
    double windowSum = 0.0;
    const size_t n = x.size();
    for (size_t i = 0; i < n; ++i)
    {
        const double w = 0.5 - 0.5 * std::cos(2.0 * c_pi * static_cast<double>(i) / static_cast<double>(n));
        sum += w * static_cast<double>(x[i]) * std::polar(1.0, -2.0 * c_pi * hz * static_cast<double>(i) / rate);
        windowSum += w;
    }
    return 2.0 * std::abs(sum) / windowSum;
}

std::vector<float> sine(const double hz, const double rate, const size_t samples)
{
    std::vector<float> x(samples);
    for (size_t i = 0; i < samples; ++i)
    {
        x[i] = static_cast<float>(0.5 * std::sin(2.0 * c_pi * hz * static_cast<double>(i) / rate));
    }
    return x;
}

template <size_t Taps>
std::vector<float> decimate(const jp::HalfbandKernel<Taps>& kernel, const std::vector<float>& x)
{
    jp::HalfbandDecimator<Taps> decimator{kernel};
    std::vector<float> y;
    for (size_t i = 0; i + 1 < x.size(); i += 2)
    {
        const float v = decimator.process(x[i], x[i + 1]);
        if (i >= 200)
        {
            y.push_back(v);
        }
    }
    return y;
}

template <size_t Taps>
std::vector<float> downUp(const jp::HalfbandKernel<Taps>& kernel, const std::vector<float>& x)
{
    jp::HalfbandDecimator<Taps> decimator{kernel};
    jp::HalfbandInterpolator<Taps> interpolator{kernel};
    std::vector<float> y;
    for (size_t i = 0; i + 1 < x.size(); i += 2)
    {
        float first = 0.0f;
        float second = 0.0f;
        interpolator.process(decimator.process(x[i], x[i + 1]), first, second);
        if (i >= 200)
        {
            y.push_back(first);
            y.push_back(second);
        }
    }
    return y;
}

template <size_t Taps>
void writeTheory(std::ofstream& out, std::ofstream& summary, const double attenuationDb, const double fromHz,
                 const double toHz)
{
    const auto kernel = jp::designHalfband<Taps>(attenuationDb);
    out << "#" << Taps << " taps, " << attenuationDb << " dB\n";
    for (int i = 0; i <= 600; ++i)
    {
        const double f = fromHz + (toHz - fromHz) * i / 600.0;
        out << f << " " << std::max(toDb(jp::halfbandAmplitude(kernel, f, c_rate)), -140.0) << "\n";
    }
    if (fromHz == 0.0 && toHz == c_rate / 2.0)
    {
        double pass = 0.0;
        double stop = -300.0;
        for (double f = 0.0; f <= c_rate / 2.0; f += 5.0)
        {
            const double db = toDb(jp::halfbandAmplitude(kernel, f, c_rate));
            if (f <= c_passEdge)
            {
                pass = std::max(pass, std::abs(db));
            }
            if (f >= c_stopEdge)
            {
                stop = std::max(stop, db);
            }
        }
        summary << Taps << " taps at " << attenuationDb << " dB (beta " << jp::kaiserBeta(attenuationDb)
                << "): pass ripple to " << c_passEdge << " Hz " << pass << " dB, stop band from " << c_stopEdge
                << " Hz " << stop << " dB, delay " << jp::HalfbandKernel<Taps>::c_centre << " samples, "
                << jp::HalfbandKernel<Taps>::c_pairs + 1 << " multiplications per decimated sample\n";
    }
}
}

int main(int argc, char** argv)
{
    if (argc < 2)
    {
        std::cerr << "usage: HalfbandExplore <output directory>\n";
        return 1;
    }
    const std::string dir{argv[1]};
    std::ofstream summary(dir + "/summary.txt");
    const auto kernel = jp::designHalfband<c_taps>(c_attenuationDb);

    summary << "kernel " << c_taps << " taps, " << c_attenuationDb << " dB: centre 0.5, odd taps";
    for (const double tap : kernel.odd)
    {
        summary << " " << tap;
    }
    summary << "\n";

    // 1. Amplitude in theory for three lengths, the running decimator on top (above 12 kHz the level that folds).
    {
        std::ofstream out(dir + "/hb_response.txt");
        out << "@New plot: title=\"Amplitude, 48 kHz\" hzticks=true miny=-130 maxy=5\n";
        writeTheory<15>(out, summary, 70.0, 0.0, c_rate / 2.0);
        writeTheory<19>(out, summary, 80.0, 0.0, c_rate / 2.0);
        writeTheory<23>(out, summary, c_attenuationDb, 0.0, c_rate / 2.0);
        out << "#decimator 23 taps, measured\n";
        double worstError = 0.0;
        for (double f = 250.0; f < c_rate / 2.0; f += 500.0)
        {
            const auto y = decimate(kernel, sine(f, c_rate, 96000));
            const double at = f < c_rate / 4.0 ? f : c_rate / 2.0 - f;
            const double measured = toDb(toneLevel(y, at, c_rate / 2.0) / 0.5);
            out << f << " " << std::max(measured, -140.0) << "\n";
            const double theory = toDb(jp::halfbandAmplitude(kernel, f, c_rate));
            if (theory > -80.0)
            {
                worstError = std::max(worstError, std::abs(measured - theory));
            }
        }
        summary << "decimator 23 taps measured against the theory (where the theory is above -80 dB): worst "
                << worstError << " dB\n";
        out << "\n@New plot: title=\"Pass band\" hzticks=true miny=-0.01 maxy=0.01\n";
        writeTheory<19>(out, summary, 80.0, 0.0, 6000.0);
        writeTheory<23>(out, summary, c_attenuationDb, 0.0, 6000.0);
    }

    // 2. The pair down and up at 48 kHz: gain, and the strongest unwanted tone (alias or image).
    {
        std::ofstream out(dir + "/hb_pair.txt");
        out << "@New plot: title=\"Down to 24 kHz and up, 23 taps\" hzticks=true miny=-130 maxy=5\n";
        std::vector<std::array<double, 3>> rows;
        double passGain = 0.0;
        double unwantedBelow = -300.0;
        for (double f = 250.0; f < c_rate / 2.0; f += 250.0)
        {
            const auto y = downUp(kernel, sine(f, c_rate, 96000));
            const double gain = toDb(toneLevel(y, f, c_rate) / 0.5);
            // a tone below 12 kHz leaves an image at 24 kHz - f, one above it an alias there
            const double other = toDb(toneLevel(y, c_rate / 2.0 - f, c_rate) / 0.5);
            rows.push_back({f, gain, other});
            if (f <= c_passEdge)
            {
                passGain = std::max(passGain, std::abs(gain));
                unwantedBelow = std::max(unwantedBelow, other);
            }
            if (f >= c_stopEdge)
            {
                unwantedBelow = std::max(unwantedBelow, other);
            }
        }
        out << "#gain at f\n";
        for (const auto& r : rows)
        {
            out << r[0] << " " << std::max(r[1], -140.0) << "\n";
        }
        out << "#at 24 kHz - f (image or alias)\n";
        for (const auto& r : rows)
        {
            out << r[0] << " " << std::max(r[2], -140.0) << "\n";
        }
        summary << "down and up: gain up to " << c_passEdge << " Hz within " << passGain
                << " dB; image or alias of a tone up to " << c_passEdge << " Hz or from " << c_stopEdge
                << " Hz at most " << unwantedBelow << " dB; delay " << 2 * jp::HalfbandKernel<c_taps>::c_centre - 1
                << " samples at 48 kHz\n";
    }

    std::cout << "written to " << dir << "\n";
    return 0;
}
