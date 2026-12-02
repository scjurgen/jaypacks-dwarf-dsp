// Charts of the compressor of Jays Bman for documentation/Compressor (dsp/Dynamics/Compressor.h,
// dsp/Analysis/EnvelopeFollower.h): the static curve with its knee, attack and release as the gain
// change over time, and what the detector does to a low note (gain ripple and harmonics of a 40 Hz
// and a 98 Hz sine for a peak detector and for the RMS detector of the class, and the gain a
// sine of 20 Hz to 1 kHz gets with a highpass of 150 Hz in the detector).
// Writes documentation/Plot/PyConPlot.py text files and summary.txt into the directory given as
// argument.

#include <algorithm>
#include <cmath>
#include <complex>
#include <fstream>
#include <iostream>
#include <string>
#include <vector>

#include "dsp/Analysis/EnvelopeFollower.h"
#include "dsp/Dynamics/Compressor.h"
#include "dsp/Filters/Biquad.h"

namespace
{
constexpr float c_fs{48000.0f};
constexpr double c_pi{3.14159265358979323846};

std::vector<float> sine(const double frequency, const double peakDb, const size_t length)
{
    std::vector<float> out(length);
    const double amplitude = std::pow(10.0, peakDb / 20.0);
    for (size_t i = 0; i < length; ++i)
    {
        out[i] = static_cast<float>(amplitude * std::sin(2.0 * c_pi * frequency * static_cast<double>(i) / c_fs));
    }
    return out;
}

/// The three detectors of the charts: a peak follower on the input, the same after a 150 Hz highpass, and the
/// class (RMS stage, then the follower).
enum class Detector
{
    Peak,
    PeakHighpass,
    Rms,
};

std::string detectorName(const Detector detector)
{
    switch (detector)
    {
        case Detector::Peak:
            return "peak";
        case Detector::PeakHighpass:
            return "peak, highpass 150 Hz";
        case Detector::Rms:
            return "RMS 20 ms";
    }
    return "";
}

/// Gain change in dB per sample of an input through a detector with the compressor's gain computer.
std::vector<double> gainTrace(const Detector detector, const std::vector<float>& input, const float thresholdDb,
                              const float ratio, const float attackMs, const float releaseMs)
{
    std::vector<double> gain(input.size());
    if (detector == Detector::Rms)
    {
        jp::Compressor compressor;
        compressor.setThresholdDb(thresholdDb);
        compressor.setRatio(ratio);
        compressor.setAttackMs(attackMs);
        compressor.setReleaseMs(releaseMs);
        for (size_t i = 0; i < input.size(); ++i)
        {
            static_cast<void>(compressor.process(input[i]));
            gain[i] = static_cast<double>(compressor.getGainDb());
        }
        return gain;
    }
    jp::PeakEnvelopeFollower<jp::Compressor::c_envelopeDbRange> follower;
    follower.setSampleRate(c_fs);
    follower.setAttackMs(attackMs);
    follower.setReleaseMs(releaseMs);
    jp::Biquad<jp::BiquadFilterType::HighPass> highpass;
    highpass.computeCoefficients(c_fs, 150.0f, 0.70710678f, 0.0f);
    for (size_t i = 0; i < input.size(); ++i)
    {
        const float detected = detector == Detector::PeakHighpass ? highpass.process(input[i]) : input[i];
        const float level = 20.0f * std::log10(follower.process(detected) + jp::Compressor::c_levelFloor);
        gain[i] = static_cast<double>(jp::compressorGainDb(level, thresholdDb, ratio, jp::Compressor::c_kneeDb));
    }
    return gain;
}

struct Ripple
{
    double rippleDb;
    double harmonicsDb;
    double meanGainDb;
};

/// Gain ripple (largest minus smallest gain change over the last second) and the harmonics (2 to 8) of the
/// output relative to the fundamental for a sine of the given peak level, after 2 s of settling.
Ripple ripple(const Detector detector, const double frequency, const double peakDb, const float thresholdDb,
              const float ratio, const float attackMs, const float releaseMs)
{
    const auto input = sine(frequency, peakDb, 48000 * 3);
    const auto gain = gainTrace(detector, input, thresholdDb, ratio, attackMs, releaseMs);
    double low = 1e9;
    double high = -1e9;
    double sum = 0.0;
    std::vector<double> output;
    for (size_t i = 96000; i < input.size(); ++i)
    {
        low = std::min(low, gain[i]);
        high = std::max(high, gain[i]);
        sum += gain[i];
        output.push_back(static_cast<double>(input[i]) * std::pow(10.0, gain[i] / 20.0));
    }
    const auto bin = [&output](const double f)
    {
        std::complex<double> s{};
        for (size_t i = 0; i < output.size(); ++i)
        {
            s += output[i] * std::polar(1.0, -2.0 * c_pi * f * static_cast<double>(i) / static_cast<double>(c_fs));
        }
        return std::abs(s) * 2.0 / static_cast<double>(output.size());
    };
    const double fundamental = bin(frequency);
    double harmonics = 0.0;
    for (int k = 2; k <= 8; ++k)
    {
        harmonics += std::pow(bin(frequency * k), 2.0);
    }
    return {high - low, 10.0 * std::log10(harmonics / (fundamental * fundamental) + 1e-20),
            sum / static_cast<double>(output.size())};
}

void writeCurve(const std::string& dir, std::ofstream& summary)
{
    std::ofstream out(dir + "/cp_curve.txt");
    out << "@New plot: title=\"Output level against input level (threshold -30 dB, knee 6 dB)\" labelx=\"input level "
           "(dB)\" labely=\"output level (dB)\" minx=-60 maxx=0 miny=-60 maxy=0\n";
    for (const float ratio : {1.0f, 2.0f, 4.0f, 8.0f, 20.0f})
    {
        out << "#ratio " << ratio << "\n";
        for (float level = -60.0f; level <= 0.0f; level += 0.5f)
        {
            out << level << " " << level + jp::compressorGainDb(level, -30.0f, ratio, 6.0f) << "\n";
        }
    }
    out << "#ratio 4, no knee\n";
    for (float level = -60.0f; level <= 0.0f; level += 0.5f)
    {
        out << level << " " << level + jp::compressorGainDb(level, -30.0f, 4.0f, 0.0f) << "\n";
    }
    out << "@New plot: title=\"Gain change against input level (threshold -30 dB, knee 6 dB)\" labelx=\"input level "
           "(dB)\" labely=\"gain change (dB)\" minx=-60 maxx=0 miny=-30 maxy=1\n";
    for (const float ratio : {2.0f, 4.0f, 8.0f, 20.0f})
    {
        out << "#ratio " << ratio << "\n";
        for (float level = -60.0f; level <= 0.0f; level += 0.5f)
        {
            out << level << " " << jp::compressorGainDb(level, -30.0f, ratio, 6.0f) << "\n";
        }
    }
    summary << "curve, threshold -30, knee 6: gain change at -30 dB: ratio 4 "
            << jp::compressorGainDb(-30.0f, -30.0f, 4.0f, 6.0f) << " dB (hard knee "
            << jp::compressorGainDb(-30.0f, -30.0f, 4.0f, 0.0f) << "), at -15 dB: ratio 2 "
            << jp::compressorGainDb(-15.0f, -30.0f, 2.0f, 6.0f) << ", 4 "
            << jp::compressorGainDb(-15.0f, -30.0f, 4.0f, 6.0f) << ", 20 "
            << jp::compressorGainDb(-15.0f, -30.0f, 20.0f, 6.0f) << " dB\n";
}

/// Time in ms until the gain change has covered `fraction` of the way from its start to its final value.
double timeToFraction(const std::vector<double>& gain, const double start, const double final, const double fraction)
{
    for (size_t i = 0; i < gain.size(); ++i)
    {
        if (std::abs(gain[i] - start) >= fraction * std::abs(final - start))
        {
            return static_cast<double>(i) / static_cast<double>(c_fs) * 1000.0;
        }
    }
    return -1.0;
}

void writeDynamics(const std::string& dir, std::ofstream& summary)
{
    std::ofstream out(dir + "/cp_dynamics.txt");
    // attack: silence, then a 98 Hz sine at -12 dBFS (rms -15 dB; 11.2 dB of gain reduction at threshold -30, ratio 4)
    out << "@New plot: title=\"Attack: a 98 Hz sine at -12 dBFS starts\" labelx=\"time (ms)\" labely=\"gain change "
           "(dB)\" minx=0 maxx=300\n";
    const auto loud = sine(98.0, -12.0, 48000);
    for (const float attack : {5.0f, 20.0f, 100.0f})
    {
        const auto gain = gainTrace(Detector::Rms, loud, -30.0f, 4.0f, attack, 100.0f);
        out << "#attack " << attack << " ms\n";
        for (size_t i = 0; i < 14400; i += 24)
        {
            out << static_cast<double>(i) / static_cast<double>(c_fs) * 1000.0 << " " << gain[i] << "\n";
        }
        const double final = jp::compressorGainDb(-12.0f - 3.0103f, -30.0f, 4.0f, jp::Compressor::c_kneeDb);
        summary << "attack " << attack << " ms: 50 % of the gain reduction after "
                << timeToFraction(gain, 0.0, final, 0.5) << " ms, 90 % after " << timeToFraction(gain, 0.0, final, 0.9)
                << " ms (final " << final << " dB)\n";
    }
    // release: the sine of the attack test, then -45 dBFS (below the threshold: no gain reduction)
    out << "@New plot: title=\"Release: the sine drops from -12 to -45 dBFS\" labelx=\"time (ms)\" labely=\"gain "
           "change (dB)\" minx=0 maxx=1500\n";
    std::vector<float> drop = sine(98.0, -12.0, 48000);
    const auto quiet = sine(98.0, -45.0, 72000);
    drop.insert(drop.end(), quiet.begin(), quiet.end());
    for (const float release : {50.0f, 200.0f, 1000.0f})
    {
        const auto gain = gainTrace(Detector::Rms, drop, -30.0f, 4.0f, 5.0f, release);
        out << "#release " << release << " ms\n";
        const std::vector<double> after(gain.begin() + 48000, gain.end());
        for (size_t i = 0; i < 72000; i += 48)
        {
            out << static_cast<double>(i) / static_cast<double>(c_fs) * 1000.0 << " " << after[i] << "\n";
        }
        summary << "release " << release << " ms: 50 % of the gain reduction gone after "
                << timeToFraction(after, after[0], 0.0, 0.5) << " ms, 90 % after "
                << timeToFraction(after, after[0], 0.0, 0.9) << " ms\n";
    }
}

void writeRipple(const std::string& dir, std::ofstream& summary)
{
    std::ofstream out(dir + "/cp_ripple.txt");
    const std::vector<float> releases{50.0f, 100.0f, 200.0f, 500.0f, 1000.0f};
    for (const bool harmonics : {false, true})
    {
        out << "@New plot: title=\"" << (harmonics ? "Harmonics of the output" : "Gain ripple")
            << ", sine at -12 dBFS (threshold -30, ratio 4, attack 20 ms)\" labelx=\"release (ms)\" labely=\""
            << (harmonics ? "harmonics re fundamental (dB)" : "gain ripple, peak to peak (dB)") << "\" logx=true"
            << (harmonics ? "" : " logy=true") << "\n";
        for (const double frequency : {40.0, 98.0})
        {
            for (const Detector detector : {Detector::Peak, Detector::Rms})
            {
                out << "#" << detectorName(detector) << ", " << frequency << " Hz\n";
                for (const float release : releases)
                {
                    const auto r = ripple(detector, frequency, -12.0, -30.0f, 4.0f, 20.0f, release);
                    out << release << " " << (harmonics ? r.harmonicsDb : std::max(r.rippleDb, 1e-3)) << "\n";
                }
            }
        }
    }
    for (const double frequency : {40.0, 98.0})
    {
        for (const Detector detector : {Detector::Peak, Detector::Rms})
        {
            const auto r = ripple(detector, frequency, -12.0, -30.0f, 4.0f, 20.0f, 100.0f);
            summary << detectorName(detector) << " detector, " << frequency
                    << " Hz at -12 dBFS (threshold -30, ratio 4, attack 20, release 100): ripple " << r.rippleDb
                    << " dB, harmonics " << r.harmonicsDb << " dB, mean gain " << r.meanGainDb << " dB\n";
        }
    }
}

void writeLowCut(const std::string& dir, std::ofstream& summary)
{
    std::ofstream out(dir + "/cp_lowcut.txt");
    out << "@New plot: title=\"Mean gain change of a sine at -12 dBFS (threshold -30, ratio 4, attack 20, release "
           "100)\" labelx=\"frequency (Hz)\" labely=\"gain change (dB)\" logx=true hzticks=true\n";
    for (const Detector detector : {Detector::Peak, Detector::PeakHighpass, Detector::Rms})
    {
        out << "#" << detectorName(detector) << "\n";
        for (double f = 20.0; f <= 1000.0; f *= std::pow(2.0, 1.0 / 6.0))
        {
            out << f << " " << ripple(detector, f, -12.0, -30.0f, 4.0f, 20.0f, 100.0f).meanGainDb << "\n";
        }
    }
    for (const double f : {40.0, 98.0, 1000.0})
    {
        summary << "mean gain change at " << f << " Hz: peak "
                << ripple(Detector::Peak, f, -12.0, -30.0f, 4.0f, 20.0f, 100.0f).meanGainDb
                << " dB, peak with highpass 150 Hz "
                << ripple(Detector::PeakHighpass, f, -12.0, -30.0f, 4.0f, 20.0f, 100.0f).meanGainDb << " dB, RMS "
                << ripple(Detector::Rms, f, -12.0, -30.0f, 4.0f, 20.0f, 100.0f).meanGainDb << " dB\n";
    }
}
}

int main(int argc, char** argv)
{
    if (argc < 2)
    {
        std::cerr << "usage: CompressorExplore <output directory>\n";
        return 1;
    }
    const std::string dir = argv[1];
    std::ofstream summary(dir + "/summary.txt");
    writeCurve(dir, summary);
    writeDynamics(dir, summary);
    writeRipple(dir, summary);
    writeLowCut(dir, summary);
    return 0;
}
