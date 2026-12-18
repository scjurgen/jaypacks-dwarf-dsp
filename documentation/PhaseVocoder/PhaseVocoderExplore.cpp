// Charts of jp::PhaseVocoderPitchShifter (dsp/Spectral/PhaseVocoderPitchShifter.h) for
// documentation/PhaseVocoder: the pitch error over the shift against what a frame distance
// rounded once would give, signal to residual over the shift, level and residual over the input
// frequency, and the spectrum of a saw shifted an octave down.
// Writes documentation/Plot/PyConPlot.py text files and summary.txt into the directory given
// as argument.

#include <algorithm>
#include <array>
#include <cmath>
#include <cstddef>
#include <fstream>
#include <iomanip>
#include <iostream>
#include <string>
#include <utility>
#include <vector>

#include "dsp/Analysis/ToneFit.h"
#include "dsp/Spectral/PhaseVocoderPitchShifter.h"
#include "tests/unit/TestHelpers.h"

namespace
{
using jp::test::c_pi;
using jp::test::toDb;
constexpr double c_fs{48000.0};
constexpr size_t c_hop{jp::PhaseVocoderPitchShifter<1>::c_hop};
constexpr std::array<size_t, 2> c_frames{8, 10};

std::vector<float> shift(const std::vector<float>& input, const size_t frames, const float semitones)
{
    jp::PhaseVocoderPitchShifter<1> shifter(frames);
    shifter.setSemitones(0, semitones);
    // one hop of buffering: feed one more hop of silence and drop the first one
    std::vector<float> out(input.size() / c_hop * c_hop + c_hop, 0.f);
    std::copy_n(input.begin(), out.size() - c_hop, out.begin());
    shifter.process(out.data(), {out.data()}, out.size());
    out.erase(out.begin(), out.begin() + c_hop);
    out.erase(out.begin(), out.begin() + 12032);
    return out;
}

std::vector<float> sine(const double hz)
{
    std::vector<float> x(48000 + 12032);
    for (size_t n = 0; n < x.size(); ++n)
    {
        x[n] = static_cast<float>(0.5 * std::sin(2.0 * c_pi * hz * static_cast<double>(n) / c_fs));
    }
    return x;
}

struct Tone
{
    double cents;
    double levelDb;
    double snrDb;
};

/// Fits the strongest sine within 20 cent of the wanted frequency, to 0.1 cent.
Tone measure(const std::vector<float>& signal, const double wantedHz)
{
    const auto fit = [&signal](const double hz)
    {
        jp::ToneFit tone(hz, c_fs);
        tone.add(signal.data(), signal.size());
        return tone.result();
    };
    double best = 0.0;
    double bestAmplitude = -1.0;
    const auto search = [&](const double from, const double to, const double step)
    {
        for (double cents = from; cents <= to + step / 2.0; cents += step)
        {
            const double amplitude = fit(wantedHz * std::exp2(cents / 1200.0)).amplitude;
            if (amplitude > bestAmplitude)
            {
                bestAmplitude = amplitude;
                best = cents;
            }
        }
    };
    search(-16.0, 16.0, 1.0);
    search(best - 1.0, best + 1.0, 0.1);
    double energy = 0.0;
    for (const float v : signal)
    {
        energy += static_cast<double>(v) * v;
    }
    const auto r = fit(wantedHz * std::exp2(best / 1200.0));
    return {best, toDb(std::sqrt(energy / static_cast<double>(signal.size())) / (0.5 / std::sqrt(2.0))),
            toDb(r.amplitude / std::sqrt(2.0) / r.residualRms)};
}

/// Error in cent of a frame distance rounded once to whole samples.
double roundedCents(const double semitones)
{
    const double exact = static_cast<double>(c_hop) * std::exp2(semitones / 12.0);
    return 1200.0 * std::log2(std::round(exact) / exact);
}

void writePitch(const std::string& dir, std::ofstream& summary)
{
    std::ofstream pitch(dir + "/pv_pitch.txt");
    pitch << "@New plot: title=\"pitch error in cent, frame distance rounded once (theory)\" miny=-15 "
             "maxy=15\n#rounded\n";
    for (int i = -1200; i <= 1200; ++i)
    {
        pitch << i * 0.01 << " " << roundedCents(i * 0.01) << "\n";
    }
    pitch << "@New plot: title=\"pitch error in cent, this vocoder (440 Hz, 8 frames, measured)\" miny=-15 maxy=15\n"
          << "#measured\n";
    double worst = 0.0;
    for (int i = -240; i <= 240; ++i)
    {
        const double st = i * 0.05;
        const double hz = 440.0 * std::exp2(st / 12.0);
        const double cents = measure(shift(sine(440.0), 8, static_cast<float>(st)), hz).cents;
        worst = std::max(worst, std::abs(cents));
        pitch << st << " " << cents << "\n";
    }
    summary << "Largest measured pitch error over -12 .. 12 st in 0.05 steps: " << worst
            << " cent (step of the fit 0.1)\n";
}

void writeShiftSweep(const std::string& dir, std::ofstream& summary)
{
    std::ofstream snr(dir + "/pv_shift.txt");
    for (const int hz : {110, 440, 3000})
    {
        snr << "@New plot: title=\"signal to residual in dB over the shift in st, sine " << hz
            << " Hz\" miny=0 maxy=115\n";
        for (const size_t frames : c_frames)
        {
            snr << "#" << frames << "_frames\n";
            double lowest = 1000.0;
            for (int i = -120; i <= 120; ++i)
            {
                const double st = i * 0.1;
                const Tone t = measure(shift(sine(hz), frames, static_cast<float>(st)), hz * std::exp2(st / 12.0));
                lowest = std::min(lowest, t.snrDb);
                snr << st << " " << std::min(t.snrDb, 110.0) << "\n";
            }
            summary << "Sine " << hz << " Hz, " << frames << " frames: lowest SNR over the shifts " << lowest
                    << " dB\n";
        }
    }
}

void writeFrequency(const std::string& dir, std::ofstream& summary)
{
    std::ofstream file(dir + "/pv_frequency.txt");
    for (const auto& [level, semitones] : {std::pair{true, -5}, {false, -5}, {true, 7}, {false, 7}})
    {
        file << "@New plot: title=\"" << (level ? "level against the input in dB, " : "signal to residual in dB, ")
             << semitones << (level ? " st, over Hz\" miny=-12 maxy=2" : " st, over Hz\" miny=0 maxy=80")
             << " logx=true\n";
        for (const size_t frames : c_frames)
        {
            file << "#" << frames << "_frames\n";
            for (double hz = 55.0; hz <= 6000.0; hz *= std::exp2(1.0 / 12.0))
            {
                const Tone t =
                    measure(shift(sine(hz), frames, static_cast<float>(semitones)), hz * std::exp2(semitones / 12.0));
                file << hz << " " << (level ? t.levelDb : t.snrDb) << "\n";
                if (level && semitones < 0 && std::abs(hz - 82.4) < 2.0)
                {
                    summary << "Low E (" << hz << " Hz), " << frames << " frames: level " << t.levelDb << " dB, SNR "
                            << t.snrDb << " dB\n";
                }
            }
        }
    }
}

void writeSawSpectrum(const std::string& dir)
{
    constexpr size_t c_length{16384};
    std::vector<float> saw(c_length + 12032 + c_hop, 0.f);
    for (size_t n = 0; n < saw.size(); ++n)
    {
        for (int h = 1; h * 110 < 8000; ++h)
        {
            saw[n] += static_cast<float>(0.3 / h * std::sin(2.0 * c_pi * 110.0 * h * static_cast<double>(n) / c_fs));
        }
    }
    std::ofstream file(dir + "/pv_spectrum.txt");
    for (const size_t frames : c_frames)
    {
        const auto out = shift(saw, frames, -12.f);
        const auto magnitude = jp::test::hannMagnitudeSpectrum({out.begin(), out.begin() + c_length});
        file << "@New plot: title=\"110 Hz saw at -12 st, " << frames
             << " frames: dB over Hz\" miny=-100 maxy=0\n#output\n";
        for (size_t k = 1; static_cast<double>(k) * c_fs / c_length < 1000.0; ++k)
        {
            file << static_cast<double>(k) * c_fs / c_length << " " << toDb(magnitude[k] * 4.0 / c_length) << "\n";
        }
    }
}

}

/// Saws over the guitar's range an octave down: the largest deviation of the first eight
/// harmonics of the output from their level in the input.
void writeSawHarmonics(std::ofstream& summary)
{
    constexpr size_t c_length{48000};
    for (const double f0 : {82.41, 110.0, 164.81, 220.0, 329.63})
    {
        std::vector<float> saw(c_length + 12032 + c_hop, 0.f);
        for (size_t n = 0; n < saw.size(); ++n)
        {
            for (int h = 1; h * f0 < 8000.0; ++h)
            {
                saw[n] += static_cast<float>(0.3 / h * std::sin(2.0 * c_pi * f0 * h * static_cast<double>(n) / c_fs));
            }
        }
        summary << "Saw " << f0 << " Hz at -12 st, largest deviation of harmonics 1 to 8 (dB):";
        for (const size_t frames : c_frames)
        {
            auto out = shift(saw, frames, -12.f);
            out.resize(c_length);
            double worst = 0.0;
            for (int h = 1; h <= 8; ++h)
            {
                const double level = toDb(std::abs(jp::test::toneAmplitude(out, f0 * h / 2.0, c_fs)) / (0.3 / h));
                worst = std::abs(level) > std::abs(worst) ? level : worst;
            }
            summary << "  " << frames << " frames " << worst;
        }
        summary << "\n";
    }
}

/// Sines above half of Nyquist an octave up: what is left of them.
void writeFolding(std::ofstream& summary)
{
    for (const size_t frames : c_frames)
    {
        double loudest = -300.0;
        for (double hz = 13000.0; hz <= 22000.0; hz += 500.0)
        {
            const auto out = shift(sine(hz), frames, 12.f);
            double energy = 0.0;
            for (const float v : out)
            {
                energy += static_cast<double>(v) * v;
            }
            loudest = std::max(loudest, toDb(std::sqrt(energy / static_cast<double>(out.size()) / 0.125)));
        }
        summary << "Sines 13 to 22 kHz at +12 st, " << frames << " frames: loudest output " << loudest << " dB\n";
    }
}

int main(const int argc, char** argv)
{
    if (argc < 2)
    {
        std::cerr << "usage: PhaseVocoderExplore <output directory>\n";
        return 1;
    }
    const std::string dir{argv[1]};
    std::ofstream summary(dir + "/summary.txt");
    summary << std::fixed << std::setprecision(2);
    summary << "Latency (samples, ms at 48 kHz):";
    for (const size_t frames : c_frames)
    {
        summary << "  " << frames << " frames " << c_hop * frames << " ("
                << 1000.0 * static_cast<double>(c_hop * frames) / c_fs << ")";
    }
    summary << "\n";
    writePitch(dir, summary);
    writeShiftSweep(dir, summary);
    writeFrequency(dir, summary);
    writeSawSpectrum(dir);
    writeSawHarmonics(summary);
    writeFolding(summary);
    return 0;
}
