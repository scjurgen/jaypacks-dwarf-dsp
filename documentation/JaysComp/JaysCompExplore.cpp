// Charts of Jays Comp for documentation/JaysComp (plugins/jayscomp, dsp/Dynamics/Compressor.h): which detector a
// guitar compressor needs. Compares the mean square window of jp::Compressor (0 = peak detector, up to the 20 ms of
// the bass compressor) by the gain ripple and the harmonics of the lowest guitar notes (low B of a 7 string 62 Hz,
// low E 82 Hz, A 110 Hz), by the time the attack takes, and on guitar recordings by how much of the pick passes.
// Also the static curve by knee with the auto gain, and what the low cut of the detector does.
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
#include <memory>
#include <string>
#include <vector>

#include "dsp/Dynamics/Compressor.h"
#include "plugins/jayscomp/JaysCompPedal.h"

namespace
{
constexpr float c_fs{48000.0f};
constexpr double c_pi{3.14159265358979323846};
constexpr float c_threshold{-30.0f};
constexpr float c_ratio{4.0f};
constexpr double c_sustainReductionDb{6.0};
// the pedal's auto gain gives back what a signal at this detector level loses (JaysCompPedal.h)
constexpr float c_autoGainReferenceDb{-24.0f};

const std::vector<float> c_windows{0.0f, 1.0f, 2.0f, 5.0f, 10.0f, 20.0f};
const std::vector<double> c_lowNotes{61.74, 82.41, 110.0};

struct Settings
{
    float windowMs{0.0f};
    float attackMs{10.0f};
    float releaseMs{200.0f};
};

std::string windowName(const float windowMs)
{
    return windowMs == 0.0f ? "peak" : "RMS " + std::to_string(static_cast<int>(windowMs)) + " ms";
}

jp::Compressor makeCompressor(const Settings& settings)
{
    jp::Compressor compressor;
    compressor.setSampleRate(c_fs);
    compressor.setThresholdDb(c_threshold);
    compressor.setRatio(c_ratio);
    compressor.setRmsMs(settings.windowMs);
    compressor.setAttackMs(settings.attackMs);
    compressor.setReleaseMs(settings.releaseMs);
    return compressor;
}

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

/// A mono 16-bit PCM WAV file, scaled to a peak of -12 dBFS (the recordings are normalised).
std::vector<float> readWav(const std::string& path)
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
            for (float& x : out)
            {
                x *= 0.25f / peak;
            }
            return out;
        }
        i += 8 + size + (size & 1u);
    }
    std::cerr << "no audio in " << path << "\n";
    std::exit(1);
}

/// The note onsets of a recording in seconds: the first column of its notes file.
std::vector<double> readOnsets(const std::string& path)
{
    std::ifstream in(path);
    std::vector<double> out;
    double seconds = 0.0;
    double note = 0.0;
    while (in >> seconds >> note)
    {
        out.push_back(seconds);
    }
    if (out.empty())
    {
        std::cerr << "no notes in " << path << "\n";
        std::exit(1);
    }
    return out;
}

struct Ripple
{
    double rippleDb;
    double harmonicsDb;
    double meanGainDb;
};

/// Gain ripple (peak to peak) and the harmonics 2 to 8 of the output re the fundamental over 1 s, after 2 s.
Ripple ripple(const Settings& settings, const double frequency)
{
    auto compressor = makeCompressor(settings);
    const auto input = sine(frequency, -12.0, 48000 * 3);
    double low = 1e9;
    double high = -1e9;
    double sum = 0.0;
    std::vector<double> output;
    for (size_t i = 0; i < input.size(); ++i)
    {
        const float y = compressor.process(input[i]);
        if (i >= 96000)
        {
            const double g = static_cast<double>(compressor.getGainDb());
            low = std::min(low, g);
            high = std::max(high, g);
            sum += g;
            output.push_back(static_cast<double>(y));
        }
    }
    // a Hann window: the low notes do not fit the second a whole number of times
    const auto bin = [&output](const double f)
    {
        std::complex<double> s{};
        const auto n = static_cast<double>(output.size());
        for (size_t i = 0; i < output.size(); ++i)
        {
            const double window = 0.5 - 0.5 * std::cos(2.0 * c_pi * static_cast<double>(i) / n);
            s += window * output[i] *
                 std::polar(1.0, -2.0 * c_pi * f * static_cast<double>(i) / static_cast<double>(c_fs));
        }
        return std::abs(s) * 4.0 / n;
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

/// Time in ms until 90 % of the final gain reduction of a sine is reached from silence.
double attackTime(const Settings& settings, const double frequency)
{
    auto compressor = makeCompressor(settings);
    const auto input = sine(frequency, -12.0, 48000);
    std::vector<double> gain;
    for (const float x : input)
    {
        static_cast<void>(compressor.process(x));
        gain.push_back(static_cast<double>(compressor.getGainDb()));
    }
    const double final = *std::min_element(gain.end() - 4800, gain.end());
    for (size_t i = 0; i < gain.size(); ++i)
    {
        if (gain[i] <= 0.9 * final)
        {
            return static_cast<double>(i) / static_cast<double>(c_fs) * 1000.0;
        }
    }
    return -1.0;
}

/// One note of a recording: where its attack starts and where the pick's peak is.
struct Pick
{
    size_t start;
    size_t peak;
};

/// The attacks of a recording: around each onset of the notes file (20 ms before to 80 ms after), the first sample
/// that reaches half of the largest one there, and the largest sample of the 10 ms from it.
std::vector<Pick> findPicks(const std::vector<float>& x, const std::vector<double>& onsets)
{
    const auto louder = [](const float a, const float b) { return std::abs(a) < std::abs(b); };
    std::vector<Pick> picks;
    for (const double seconds : onsets)
    {
        const auto onset = static_cast<size_t>(seconds * static_cast<double>(c_fs));
        const size_t from = onset > 960 ? onset - 960 : 0;
        if (onset + 14400 > x.size())
        {
            continue;
        }
        const auto first = x.begin() + static_cast<std::ptrdiff_t>(from);
        const float half = 0.5f * std::abs(*std::max_element(first, first + 4800, louder));
        const auto start = std::find_if(first, first + 4800, [half](const float v) { return std::abs(v) >= half; });
        const auto peak = std::max_element(start, start + 480, louder);
        picks.push_back({static_cast<size_t>(start - x.begin()), static_cast<size_t>(peak - x.begin())});
    }
    return picks;
}

struct Transients
{
    double sustainReductionDb;
    double overshootDb;
};

/// Over all notes: the mean gain change from 100 to 200 ms after the attack, and how much less the pick's peak is
/// reduced than that.
Transients transients(const Settings& settings, const float thresholdDb, const std::vector<float>& input,
                      const std::vector<Pick>& picks)
{
    auto compressor = makeCompressor(settings);
    compressor.setThresholdDb(thresholdDb);
    std::vector<double> gain(input.size());
    for (size_t i = 0; i < input.size(); ++i)
    {
        static_cast<void>(compressor.process(input[i]));
        gain[i] = static_cast<double>(compressor.getGainDb());
    }
    double sustain = 0.0;
    double overshoot = 0.0;
    for (const Pick& pick : picks)
    {
        double sum = 0.0;
        for (size_t i = pick.start + 4800; i < pick.start + 9600; ++i)
        {
            sum += gain[i];
        }
        sustain += sum / 4800.0;
        overshoot += gain[pick.peak] - sum / 4800.0;
    }
    const auto n = static_cast<double>(picks.size());
    return {sustain / n, overshoot / n};
}

/// The threshold at which the sustain of the notes loses c_sustainReductionDb: the detectors read different levels,
/// so they are compared at the same amount of compression.
float matchedThreshold(const Settings& settings, const std::vector<float>& input, const std::vector<Pick>& picks)
{
    float low = -60.0f;
    float high = 0.0f;
    for (int i = 0; i < 16; ++i)
    {
        const float middle = 0.5f * (low + high);
        if (transients(settings, middle, input, picks).sustainReductionDb < -c_sustainReductionDb)
        {
            low = middle;
        }
        else
        {
            high = middle;
        }
    }
    return 0.5f * (low + high);
}

void writeDetector(const std::string& dir, std::ofstream& summary)
{
    std::ofstream out(dir + "/jc_detector.txt");
    for (const bool harmonics : {false, true})
    {
        out << "@New plot: title=\"" << (harmonics ? "Harmonics of the output" : "Gain ripple")
            << " (sine at -12 dBFS)\" labelx=\"RMS window (ms), 0 = peak\" labely=\""
            << (harmonics ? "harmonics re fundamental (dB)" : "gain ripple, peak to peak (dB)") << "\"\n";
        for (const double frequency : c_lowNotes)
        {
            out << "#" << frequency << " Hz\n";
            for (const float window : c_windows)
            {
                const auto r = ripple({window, 10.0f, 200.0f}, frequency);
                out << window << " " << (harmonics ? r.harmonicsDb : r.rippleDb) << "\n";
            }
        }
    }
    for (const float window : c_windows)
    {
        for (const float release : {20.0f, 50.0f, 200.0f})
        {
            summary << windowName(window) << ", release " << release << " ms:";
            for (const double frequency : c_lowNotes)
            {
                const auto r = ripple({window, 10.0f, release}, frequency);
                summary << " " << frequency << " Hz ripple " << r.rippleDb << " dB harmonics " << r.harmonicsDb
                        << " dB;";
            }
            summary << "\n";
        }
        summary << windowName(window) << ", attack 0.5, release 200 ms:";
        for (const double frequency : c_lowNotes)
        {
            summary << " " << frequency << " Hz harmonics " << ripple({window, 0.5f, 200.0f}, frequency).harmonicsDb
                    << " dB;";
        }
        summary << "\n";
    }
}

void writeAttack(const std::string& dir, std::ofstream& summary)
{
    std::ofstream out(dir + "/jc_attack.txt");
    out << "@New plot: title=\"Attack: an 82 Hz sine at -12 dBFS starts (attack 1 ms)\" labelx=\"time (ms)\" "
           "labely=\"gain change (dB)\" minx=0 maxx=60\n";
    for (const float window : c_windows)
    {
        auto compressor = makeCompressor({window, 1.0f, 200.0f});
        const auto input = sine(82.41, -12.0, 2880);
        out << "#" << windowName(window) << "\n";
        for (size_t i = 0; i < input.size(); ++i)
        {
            static_cast<void>(compressor.process(input[i]));
            if (i % 12 == 0)
            {
                out << static_cast<double>(i) / 48.0 << " " << compressor.getGainDb() << "\n";
            }
        }
    }
    out << "@New plot: title=\"90 % of the gain reduction of an 82 Hz sine after\" labelx=\"attack setting (ms)\" "
           "labely=\"time (ms)\" logx=true logy=true\n";
    for (const float window : c_windows)
    {
        out << "#" << windowName(window) << "\n";
        summary << windowName(window) << ", 90 % of the reduction of an 82 Hz sine after:";
        for (const float attack : {0.5f, 1.0f, 5.0f, 10.0f, 30.0f, 100.0f})
        {
            const double ms = attackTime({window, attack, 200.0f}, 82.41);
            out << attack << " " << ms << "\n";
            summary << " attack " << attack << ": " << ms << " ms;";
        }
        summary << "\n";
    }
}

void writeRecordings(const std::string& dir, std::ofstream& summary, const std::string& samples)
{
    const std::string base = samples + "/guitar-7-string-chromatic";
    const auto input = readWav(base + ".wav");
    const auto picks = findPicks(input, readOnsets(base + ".notes.txt"));
    std::ofstream out(dir + "/jc_pick.txt");
    out << "@New plot: title=\"Pick peak: reduction it escapes (" << picks.size() << " notes, sustain reduced "
        << c_sustainReductionDb << " dB)\" labelx=\"RMS window (ms), 0 = peak\" labely=\"escaped (dB)\"\n";
    for (const float attack : {0.5f, 2.0f, 5.0f, 10.0f, 30.0f})
    {
        out << "#attack " << attack << " ms\n";
        summary << "recording, " << picks.size() << " notes, attack " << attack << " ms:";
        for (const float window : c_windows)
        {
            const Settings settings{window, attack, 200.0f};
            const float threshold = matchedThreshold(settings, input, picks);
            const auto t = transients(settings, threshold, input, picks);
            out << window << " " << t.overshootDb << "\n";
            summary << " " << windowName(window) << " " << t.overshootDb << " dB (threshold " << threshold << ");";
        }
        summary << "\n";
    }
}

/// Auto gain: what a signal at the reference level loses, given back.
float autoGainDb(const float threshold, const float ratio, const float knee, const float referenceDb)
{
    return -jp::compressorGainDb(referenceDb, threshold, ratio, knee);
}

/// Loudness of the recording after compression with auto gain, re the input, for a few reference levels: the
/// default settings and a hard setting.
void writeAutoGainLoudness(std::ofstream& summary, const std::string& samples)
{
    const auto input = readWav(samples + "/guitar-7-string-chromatic.wav");
    const auto rmsDb = [](const std::vector<float>& x)
    {
        double sum = 0.0;
        for (const float v : x)
        {
            sum += static_cast<double>(v) * static_cast<double>(v);
        }
        return 10.0 * std::log10(sum / static_cast<double>(x.size()));
    };
    for (const auto& [threshold, ratio] : {std::pair<float, float>{c_threshold, c_ratio}, {-40.0f, 8.0f}})
    {
        auto compressor = makeCompressor({1.0f, 10.0f, 200.0f});
        compressor.setThresholdDb(threshold);
        compressor.setRatio(ratio);
        std::vector<float> out(input.size());
        for (size_t i = 0; i < input.size(); ++i)
        {
            out[i] = compressor.process(input[i]);
        }
        summary << "auto gain on the 7 string recording (peak -12 dBFS), threshold " << threshold << ", ratio " << ratio
                << ": rms change";
        for (const float reference : {-12.0f, -18.0f, -24.0f})
        {
            const double makeup = static_cast<double>(autoGainDb(threshold, ratio, 6.0f, reference));
            summary << ", reference " << reference << " dB " << rmsDb(out) + makeup - rmsDb(input) << " dB";
        }
        summary << "\n";
    }
}

void writeCurve(const std::string& dir, std::ofstream& summary)
{
    std::ofstream out(dir + "/jc_curve.txt");
    out << "@New plot: title=\"Knee (threshold -30 dB, ratio 4)\" labelx=\"detector level (dB)\" labely=\"output "
           "level (dB)\" minx=-48 maxx=0 miny=-48 maxy=0\n";
    for (const float knee : {0.0f, 6.0f, 12.0f, 18.0f})
    {
        out << "#knee " << knee << " dB\n";
        for (float level = -48.0f; level <= 0.0f; level += 0.5f)
        {
            out << level << " " << level + jp::compressorGainDb(level, c_threshold, c_ratio, knee) << "\n";
        }
    }
    out << "@New plot: title=\"Auto gain, reference -24 dB (threshold -30 dB, knee 6 dB)\" labelx=\"detector level "
           "(dB)\" labely=\"output level (dB)\" minx=-48 maxx=0\n";
    for (const float ratio : {1.0f, 2.0f, 4.0f, 20.0f})
    {
        const float makeup = autoGainDb(c_threshold, ratio, 6.0f, c_autoGainReferenceDb);
        out << "#ratio " << ratio << "\n";
        for (float level = -48.0f; level <= 0.0f; level += 0.5f)
        {
            out << level << " " << level + jp::compressorGainDb(level, c_threshold, ratio, 6.0f) + makeup << "\n";
        }
        summary << "auto gain at threshold -30, ratio " << ratio << ", knee 6: " << makeup << " dB\n";
    }
}

/// Gain reduction of the pedal (its reduction CV, 3 dB per volt) for a steady sine at -12 dBFS, after 1 s.
double reductionDb(const float lowCutHz, const double frequency)
{
    auto pedal = std::make_unique<jp::JaysCompPedal>();
    pedal->setSampleRate(c_fs);
    pedal->setLowCut(lowCutHz);
    pedal->reset();
    const auto input = sine(frequency, -12.0, 96000);
    const float key = 0.0f;
    double sum = 0.0;
    for (size_t i = 0; i < input.size(); ++i)
    {
        std::array<float, 3> made{};
        const float* const in[2]{&input[i], &key};
        float* const out[3]{&made[0], &made[1], &made[2]};
        pedal->process(in, out, 1);
        if (i >= 48000)
        {
            sum += static_cast<double>(made[2]);
        }
    }
    return 3.0 * sum / 48000.0;
}

void writeLowCut(const std::string& dir, std::ofstream& summary)
{
    std::ofstream out(dir + "/jc_lowcut.txt");
    out << "@New plot: title=\"Detector Low Cut: gain reduction of a sine at -12 dBFS (the pedal's defaults)\" "
           "labelx=\"frequency (Hz)\" labely=\"gain reduction (dB)\" logx=true\n";
    for (const float lowCut : {20.0f, 80.0f, 150.0f, 300.0f, 500.0f})
    {
        out << (lowCut == 20.0f ? "#off (20 Hz)\n" : "#" + std::to_string(static_cast<int>(lowCut)) + " Hz\n");
        for (int i = 0; i <= 48; ++i)
        {
            const double frequency = 40.0 * std::pow(50.0, i / 48.0);
            out << frequency << " " << reductionDb(lowCut, frequency) << "\n";
        }
        summary << "low cut " << lowCut << " Hz, reduction:";
        for (const double frequency : {82.41, 196.0, 1000.0})
        {
            summary << " " << frequency << " Hz " << reductionDb(lowCut, frequency) << " dB;";
        }
        summary << "\n";
    }
}
}

int main(int argc, char** argv)
{
    if (argc < 3)
    {
        std::cerr << "usage: JaysCompExplore <output directory> <recordings directory>\n";
        return 1;
    }
    const std::string dir = argv[1];
    std::ofstream summary(dir + "/summary.txt");
    writeDetector(dir, summary);
    writeAttack(dir, summary);
    writeRecordings(dir, summary, argv[2]);
    writeCurve(dir, summary);
    writeLowCut(dir, summary);
    writeAutoGainLoudness(summary, argv[2]);
    return 0;
}
