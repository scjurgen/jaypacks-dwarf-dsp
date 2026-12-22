// Charts of Jays Wah for documentation/JaysWah (plugins/jayswah, dsp/Numbers/Taper.h): the tapers, the response of the
// five filter types, where the resonance peak sits, the loudness against resonance with and without the compensation
// (the table the pedal holds is measured here), and the envelope CV that guitar recordings give through Jays Comp.
// Writes documentation/Plot/PyConPlot.py text files and summary.txt into the directory given as first argument; the
// second argument is the folder of the recordings (documentation/PeakPitch/samples).

#include <algorithm>
#include <array>
#include <cmath>
#include <complex>
#include <cstdint>
#include <cstdlib>
#include <cstring>
#include <fstream>
#include <iostream>
#include <iterator>
#include <memory>
#include <string>
#include <vector>

#include "dsp/Filters/PoleMixingBandpassFilter.h"
#include "dsp/Numbers/Random.h"
#include "dsp/Numbers/Taper.h"
#include "plugins/jayscomp/JaysCompPedal.h"
#include "plugins/jayswah/JaysWahPedal.h"

namespace
{
constexpr float c_fs{48000.0f};
constexpr double c_pi{3.14159265358979323846};

const std::array<std::string, 5> c_typeNames{"Lowpass", "Highpass", "Bandpass", "Notch", "Phaser"};
const std::array<std::string, 7> c_taperNames{"Linear", "Log",    "Log Slow Start", "Log Fast Start",
                                              "Log S",  "Square", "Square Root"};
const std::vector<std::string> c_recordings{"guitar-7-string-chromatic.wav", "guitar-bends.wav"};
// across the default sweep of 300 to 2500 Hz in equal ratios
const std::vector<float> c_positions{300.0f, 510.0f, 866.0f, 1470.0f, 2500.0f};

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

double rmsDb(const std::vector<float>& x)
{
    double sum = 0.0;
    for (const float v : x)
    {
        sum += static_cast<double>(v) * static_cast<double>(v);
    }
    return 10.0 * std::log10(sum / static_cast<double>(x.size()) + 1e-20);
}

/// Level of a signal through the bare filter, the mean in dB over the positions of the default sweep.
double filterLevelDb(const size_t type, const float resonance, const std::vector<float>& input)
{
    double sum = 0.0;
    std::vector<float> out(input.size());
    for (const float cutoff : c_positions)
    {
        jp::PoleMixingBandpassFilter filter(c_fs);
        filter.setPreset(jp::JaysWahPedal::c_typePresets[type]);
        filter.setCutoffFrequency(cutoff);
        filter.setResonance(resonance);
        filter.reset();
        filter.process(input.data(), out.data(), input.size());
        sum += rmsDb(out);
    }
    return sum / static_cast<double>(c_positions.size());
}

/// The compensation table and the chart of the loudness against resonance.
void writeLevel(const std::string& dir, std::ofstream& summary, const std::vector<float>& input)
{
    std::ofstream out(dir + "/jw_level.txt");
    std::array<std::array<double, 21>, 5> level{};
    for (size_t type = 0; type < c_typeNames.size(); ++type)
    {
        const double flat = filterLevelDb(type, 0.0f, input);
        summary << "compensation " << c_typeNames[type] << " at resonance 0, 25, 50, 75, 100 %:";
        for (size_t step = 0; step < jp::JaysWahPedal::c_resonanceSteps; ++step)
        {
            const float resonance = static_cast<float>(step) / 4.0f;
            summary << " " << flat - filterLevelDb(type, resonance, input);
        }
        summary << " dB\n";
        for (size_t i = 0; i < level[type].size(); ++i)
        {
            level[type][i] = filterLevelDb(type, static_cast<float>(i) / 20.0f, input) - flat;
        }
    }
    for (const bool compensated : {false, true})
    {
        out << "@New plot: title=\"Level against resonance, " << (compensated ? "with" : "without")
            << " compensation\" labelx=\"resonance (%)\" labely=\"level re resonance 0 (dB)\" miny=-12 maxy=18\n";
        for (size_t type = 0; type < c_typeNames.size(); ++type)
        {
            double worst = 0.0;
            out << "#" << c_typeNames[type] << "\n";
            for (size_t i = 0; i < level[type].size(); ++i)
            {
                const float resonance = static_cast<float>(i) / 20.0f;
                const double value =
                    level[type][i] + (compensated ? jp::JaysWahPedal::compensationDb(type, resonance) : 0.0f);
                out << 5 * i << " " << value << "\n";
                worst = std::abs(value) > std::abs(worst) ? value : worst;
            }
            summary << (compensated ? "compensated " : "uncompensated ") << c_typeNames[type]
                    << ": largest level change over resonance " << worst << " dB\n";
        }
    }
}

void writeTapers(const std::string& dir)
{
    std::ofstream out(dir + "/jw_taper.txt");
    for (const bool logarithmic : {false, true})
    {
        out << "@New plot: title=\"Cutoff against position, 300 to 2500 Hz\" labelx=\"position\" labely=\"cutoff (Hz"
            << (logarithmic ? ", log scale)\" logy=true\n" : ")\"\n");
        for (int taper = 0; taper < jp::c_taperCount; ++taper)
        {
            out << "#" << c_taperNames[static_cast<size_t>(taper)] << "\n";
            for (int i = 0; i <= 100; ++i)
            {
                const float t = static_cast<float>(i) / 100.0f;
                out << t << " " << jp::taperedFrequency(static_cast<jp::Taper>(taper), 300.0f, 2500.0f, t) << "\n";
            }
        }
    }
}

/// Small signal impulse response of the bare filter (amplitude 0.001: the saturator is linear there).
std::vector<float> impulseResponse(const size_t preset, const float cutoff, const float resonance)
{
    jp::PoleMixingBandpassFilter filter(c_fs);
    filter.setPreset(preset);
    filter.setCutoffFrequency(cutoff);
    filter.setResonance(resonance);
    filter.reset();
    std::vector<float> out(16384);
    for (size_t i = 0; i < out.size(); ++i)
    {
        out[i] = filter.process(i == 0 ? 0.001f : 0.0f) * 1000.0f;
    }
    return out;
}

double magnitudeDb(const std::vector<float>& h, const double frequency)
{
    std::complex<double> sum{};
    for (size_t i = 0; i < h.size(); ++i)
    {
        sum += static_cast<double>(h[i]) *
               std::polar(1.0, -2.0 * c_pi * frequency * static_cast<double>(i) / static_cast<double>(c_fs));
    }
    return 20.0 * std::log10(std::abs(sum) + 1e-12);
}

std::vector<double> logFrequencies()
{
    std::vector<double> out;
    for (double f = 30.0; f < 16000.0; f *= 1.03)
    {
        out.push_back(f);
    }
    return out;
}

void writeResponse(const std::string& dir)
{
    std::ofstream out(dir + "/jw_response.txt");
    for (size_t type = 0; type < c_typeNames.size(); ++type)
    {
        out << "@New plot: title=\"" << c_typeNames[type]
            << ", resonance 70 %\" labelx=\"frequency (Hz)\" labely=\"gain (dB)\" logx=true miny=-48 maxy=18\n";
        for (const float cutoff : {300.0f, 866.0f, 2500.0f})
        {
            const auto h = impulseResponse(jp::JaysWahPedal::c_typePresets[type], cutoff, 0.7f);
            out << "#" << cutoff << " Hz\n";
            for (const double f : logFrequencies())
            {
                out << f << " " << magnitudeDb(h, f) << "\n";
            }
        }
    }
    out << "@New plot: title=\"Notches at 866 Hz, resonance 0\" labelx=\"frequency (Hz)\" labely=\"gain (dB)\" "
           "logx=true miny=-48 maxy=6\n";
    for (const char* name : {"2 pole notch", "* 4 pole notch", "* Double Notch Octaves"})
    {
        const auto h = impulseResponse(jp::findPoleMixingPreset(name), 866.0f, 0.0f);
        out << "#" << (name[0] == '*' ? name + 2 : name) << "\n";
        for (const double f : logFrequencies())
        {
            out << f << " " << magnitudeDb(h, f) << "\n";
        }
    }
}

void writePeak(const std::string& dir, std::ofstream& summary)
{
    std::ofstream out(dir + "/jw_peak.txt");
    out << "@New plot: title=\"Bandpass: resonance peak against the cutoff asked for\" labelx=\"cutoff (Hz)\" "
           "labely=\"peak (% off)\" logx=true miny=-20 maxy=20\n";
    for (const float resonance : {0.3f, 0.7f, 0.95f})
    {
        double worst = 0.0;
        out << "#resonance " << std::lround(resonance * 100.0f) << " %\n";
        for (float cutoff = 50.0f; cutoff <= 8000.0f; cutoff *= 1.25f)
        {
            const auto h = impulseResponse(jp::JaysWahPedal::c_typePresets[2], cutoff, resonance);
            double best = -1e9;
            double peak = 0.0;
            for (double f = 0.6 * cutoff; f < 1.6 * cutoff && f < 20000.0; f *= 1.004)
            {
                const double db = magnitudeDb(h, f);
                if (db > best)
                {
                    best = db;
                    peak = f;
                }
            }
            const double off = 100.0 * (peak / cutoff - 1.0);
            out << cutoff << " " << off << "\n";
            worst = std::abs(off) > std::abs(worst) ? off : worst;
        }
        summary << "bandpass peak at resonance " << std::lround(resonance * 100.0f) << " %, 50 to 8000 Hz: largest "
                << worst << " % off\n";
    }
}

/// Peak output of the pedal at full resonance while the CV sweeps: white noise at full scale and a guitar.
void writeExtremes(std::ofstream& summary, const std::vector<float>& guitar)
{
    jp::Random random(3u);
    std::vector<float> noise(guitar.size());
    for (float& x : noise)
    {
        x = 2.0f * random.uniform() - 1.0f;
    }
    for (const auto& [what, input] : {std::pair<const char*, const std::vector<float>*>{"full scale noise", &noise},
                                      {"guitar at -12 dBFS peak", &guitar}})
    {
        for (size_t type = 0; type < c_typeNames.size(); ++type)
        {
            auto pedal = std::make_unique<jp::JaysWahPedal>();
            pedal->setType(static_cast<float>(type));
            pedal->setResonance(100.0f);
            pedal->setStart(50.0f);
            pedal->setStop(8000.0f);
            pedal->setCvStart(0.0f);
            pedal->setCvStop(10.0f);
            pedal->reset();
            float peak = 0.0f;
            for (size_t i = 0; i < input->size(); ++i)
            {
                // a 7 Hz triangle over the whole CV range
                const double phase = std::fmod(7.0 * static_cast<double>(i) / static_cast<double>(c_fs), 1.0);
                const float cv = static_cast<float>(10.0 * (1.0 - std::abs(2.0 * phase - 1.0)));
                float made = 0.0f;
                const float* const in[2]{&(*input)[i], &cv};
                float* const outs[1]{&made};
                pedal->process(in, outs, 1);
                peak = std::max(peak, std::abs(made));
            }
            summary << "resonance 100 %, CV sweeping at 7 Hz, " << what << ", " << c_typeNames[type] << ": peak output "
                    << 20.0 * std::log10(static_cast<double>(peak)) << " dBFS\n";
        }
    }
}

/// The envelope CV of Jays Comp over the sounding parts of the recordings, at several input levels.
void writeEnvelope(std::ofstream& summary, const std::string& samples)
{
    for (const float peakDb : {-18.0f, -12.0f, -6.0f})
    {
        std::vector<float> volts;
        for (const std::string& name : c_recordings)
        {
            const auto input = readWav(samples + "/" + name, peakDb);
            auto compressor = std::make_unique<jp::JaysCompPedal>();
            const float silent = 0.0f;
            for (size_t i = 0; i < input.size(); ++i)
            {
                std::array<float, 3> made{};
                const float* const in[2]{&input[i], &silent};
                float* const outs[3]{&made[0], &made[1], &made[2]};
                compressor->process(in, outs, 1);
                // above -50 dB: a note sounds
                if (made[1] > 10.0f / 60.0f * 10.0f)
                {
                    volts.push_back(made[1]);
                }
            }
        }
        std::sort(volts.begin(), volts.end());
        const auto at = [&volts](const double fraction)
        { return volts[static_cast<size_t>(fraction * static_cast<double>(volts.size() - 1))]; };
        summary << "envelope CV of Jays Comp while notes sound, recordings at " << peakDb << " dBFS peak: 5 % "
                << at(0.05) << " V, median " << at(0.5) << " V, 95 % " << at(0.95) << " V\n";
    }
}
}

int main(int argc, char** argv)
{
    if (argc < 3)
    {
        std::cerr << "usage: JaysWahExplore OUTDIR SAMPLEDIR\n";
        return 1;
    }
    const std::string dir = argv[1];
    const std::string samples = argv[2];
    std::ofstream summary(dir + "/summary.txt");
    summary.precision(3);
    std::vector<float> guitar;
    for (const std::string& name : c_recordings)
    {
        const auto part = readWav(samples + "/" + name, -12.0f);
        guitar.insert(guitar.end(), part.begin(), part.end());
    }
    writeTapers(dir);
    writeResponse(dir);
    writePeak(dir, summary);
    writeLevel(dir, summary, guitar);
    writeExtremes(summary, guitar);
    writeEnvelope(summary, samples);
    return 0;
}
