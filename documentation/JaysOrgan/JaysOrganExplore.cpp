
// Charts of jp::JaysOrganEngine (plugins/jaysorgan/JaysOrganEngine.h) for documentation/JaysOrgan: the level of every
// key per drawbar against the contacts of the instrument, the first and last milliseconds of a key, the percussion
// against its law, drawbars that pressure lifts, and the output under many keys. Writes documentation/Plot/PyConPlot.py
// text files and summary.txt into the directory given as argument.

#include <algorithm>
#include <array>
#include <cmath>
#include <fstream>
#include <iostream>
#include <memory>
#include <string>
#include <vector>

#include "dsp/Analysis/ToneFit.h"
#include "plugins/jaysorgan/JaysOrganEngine.h"

namespace
{
using jp::JaysOrganEngine;
using jp::OrganArea;
namespace Tonewheel = jp::Tonewheel;
constexpr double c_rate{48000.0};
constexpr int c_noteOfKeyZero{35};

double toDb(const double x)
{
    return 20.0 * std::log10(std::max(x, 1e-9));
}

/// The upper area over the whole keyboard, no drawbar out, no click.
class Organ
{
  public:
    Organ()
        : m_engine(std::make_unique<JaysOrganEngine>())
    {
        m_engine->setSampleRate(static_cast<float>(c_rate));
        m_engine->setSplits(0, 0);
        m_engine->setClickLevel(0.0f);
        for (size_t i = 0; i < JaysOrganEngine::c_drawbars; ++i)
        {
            m_engine->setDrawbar(OrganArea::Upper, i, 0, 0.0f);
        }
    }

    JaysOrganEngine& engine()
    {
        return *m_engine;
    }

    void midi(const int status, const int data1, const int data2)
    {
        const std::array<uint8_t, 3> message{static_cast<uint8_t>(status), static_cast<uint8_t>(data1),
                                             static_cast<uint8_t>(data2)};
        m_engine->midi(message.data(), 3);
    }

    std::vector<float> render(const double seconds)
    {
        std::vector<float> out(static_cast<size_t>(seconds * c_rate));
        for (size_t pos = 0; pos < out.size(); pos += 128)
        {
            m_engine->process(out.data() + pos, std::min<size_t>(128, out.size() - pos));
        }
        return out;
    }

  private:
    std::unique_ptr<JaysOrganEngine> m_engine;
};

/// Level of a tone in dB against a full 8' drawbar at middle C.
double levelDb(const std::vector<float>& x, const size_t start, const size_t length, const double frequency)
{
    jp::ToneFit fit(frequency, c_rate);
    fit.add(x.data() + start, length);
    return toDb(static_cast<double>(fit.result().amplitude) / static_cast<double>(JaysOrganEngine::c_outputGain));
}

float peak(const std::vector<float>& x)
{
    float largest = 0.0f;
    for (const float v : x)
    {
        largest = std::max(largest, std::fabs(v));
    }
    return largest;
}

struct Bar
{
    const char* name;
    size_t row; ///< of the nine drawbars of the instrument
};

void writeLevels(const std::string& folder, std::ostream& summary)
{
    std::ofstream out(folder + "/jo_levels.txt");
    out << "@New plot: title=\"Level of every key of a manual, one full drawbar (lines: contacts of the instrument)\" "
           "labelx=\"MIDI note\" labely=\"dB against 8' at middle C\"\n";
    double worst = 0.0;
    for (const Bar& bar : {Bar{"16'", 0}, Bar{"8'", 2}, Bar{"2 2/3'", 4}, Bar{"1'", 8}})
    {
        const int semitones = Tonewheel::c_drawbarOffsets[bar.row];
        std::vector<double> law;
        out << "#" << bar.name << " measured\n";
        for (int note = 36; note <= 96; ++note)
        {
            Organ organ;
            organ.engine().setDrawbar(OrganArea::Upper, 0, semitones, 8.0f);
            organ.engine().reset();
            organ.midi(0x90, note, 100);
            const auto signal = organ.render(0.5);
            const int key = note - c_noteOfKeyZero;
            const double level =
                levelDb(signal, 4800, signal.size() - 4800, Tonewheel::frequency(Tonewheel::wheelOf(key, semitones)));
            law.push_back(toDb(static_cast<double>(Tonewheel::contactGain(bar.row, key))));
            worst = std::max(worst, std::fabs(level - law.back()));
            out << note << ' ' << level << '\n';
        }
        out << "#" << bar.name << " contacts\n";
        for (int note = 36; note <= 96; ++note)
        {
            out << note << ' ' << law[static_cast<size_t>(note - 36)] << '\n';
        }
    }
    summary << "levels: largest difference from the contact table " << worst << " dB (4 drawbars, 61 keys)\n";
}

void writeKey(const std::string& folder, std::ostream& summary)
{
    constexpr std::array<int, 8> c_distances{-12, 7, 0, 12, 19, 24, 28, 36};
    const auto play = [&](const uint64_t skip, const double clickLevel)
    {
        Organ organ;
        for (size_t i = 0; i < c_distances.size(); ++i)
        {
            organ.engine().setDrawbar(OrganArea::Upper, i, c_distances[i], 8.0f);
        }
        organ.engine().setClickLevel(static_cast<float>(clickLevel) * JaysOrganEngine::c_defaultClick);
        organ.engine().reset();
        organ.render(0.1 + 0.0137 * static_cast<double>(skip));
        organ.midi(0x90, 60, 100);
        auto out = organ.render(0.05);
        organ.midi(0x80, 60, 0);
        const auto tail = organ.render(0.02);
        out.insert(out.end(), tail.begin(), tail.end());
        return out;
    };
    std::ofstream out(folder + "/jo_key.txt");
    for (const double click : {0.0, 1.0})
    {
        out << "@New plot: title=\"A key of a full registration, pressed at 0 and released at 50 ms, "
            << (click > 0.0 ? "with" : "without") << " click\" labelx=\"time (ms)\" labely=\"sample\"\n#output\n";
        const auto signal = play(0, click);
        for (size_t n = 0; n < signal.size(); ++n)
        {
            out << 1000.0 * static_cast<double>(n) / c_rate << ' ' << signal[n] << '\n';
        }
    }
    size_t lastSounding = 0;
    for (uint64_t skip = 0; skip < 20; ++skip)
    {
        const auto signal = play(skip, 0.0);
        for (size_t n = 2400; n < signal.size(); ++n)
        {
            lastSounding = std::max(lastSounding, signal[n] != 0.0f ? n - 2400 : 0);
        }
    }
    summary << "key: exactly silent at the latest " << 1000.0 * static_cast<double>(lastSounding) / c_rate
            << " ms after the release (20 keys)\n";
}

void writePercussion(const std::string& folder, std::ostream& summary)
{
    std::ofstream out(folder + "/jo_percussion.txt");
    out << "@New plot: title=\"Percussion of the 3rd harmonic on a held key\" labelx=\"time (s)\" "
           "labely=\"dB against 8' at middle C\" miny=-70 maxy=10\n";
    constexpr int c_key{60 - c_noteOfKeyZero};
    const double frequency = Tonewheel::frequency(Tonewheel::wheelOf(c_key, 19));
    const double start = toDb(static_cast<double>(Tonewheel::contactGain(4, c_key))) +
                         static_cast<double>(JaysOrganEngine::c_defaultPercussionDb);
    double worst = 0.0;
    for (const double seconds : {0.10, 0.31})
    {
        Organ organ;
        organ.engine().setPercussionOn(true);
        organ.engine().setPercussionHarmonic(19);
        organ.engine().setPercussionTime(static_cast<float>(seconds));
        organ.engine().reset();
        organ.midi(0x90, 60, 100);
        const auto signal = organ.render(1.0);
        constexpr size_t c_window{480};
        std::vector<std::array<double, 3>> rows;
        for (size_t at = 480; at + c_window <= signal.size(); at += c_window)
        {
            const double t = static_cast<double>(at + c_window / 2) / c_rate;
            const double law = start - 8.685889638 * std::pow(t / seconds, 1.75);
            if (law < -60.0)
            {
                break;
            }
            rows.push_back({t, levelDb(signal, at, c_window, frequency), law});
            if (law > -40.0)
            {
                worst = std::max(worst, std::fabs(rows.back()[1] - law));
            }
        }
        out << "#T " << seconds << " s\n";
        for (const auto& row : rows)
        {
            out << row[0] << ' ' << row[1] << '\n';
        }
        out << "#exp(-(t / T)^1.75), T " << seconds << " s\n";
        for (const auto& row : rows)
        {
            out << row[0] << ' ' << row[2] << '\n';
        }
    }
    summary << "percussion: largest difference from the law " << worst << " dB down to -40 dB (windows of 10 ms)\n";
}

void writeExpression(const std::string& folder, std::ostream& summary)
{
    std::ofstream out(folder + "/jo_expression.txt");
    out << "@New plot: title=\"A drawbar that pressure moves to 8, from different positions at rest\" "
           "labelx=\"channel pressure\" labely=\"dB against the full drawbar\" miny=-50 maxy=3\n";
    double worst = 0.0;
    for (const float rest : {4.0f, 0.0f, -4.0f, -8.0f})
    {
        out << "#at rest " << rest << '\n';
        Organ organ;
        organ.engine().setDrawbar(OrganArea::Upper, 0, 0, rest);
        organ.engine().setDrawbarExpression(OrganArea::Upper, 0, 8.0f - rest, 0.0f);
        organ.engine().reset();
        organ.midi(0x90, 60, 100);
        for (int pressure = 0; pressure <= 127; ++pressure)
        {
            organ.midi(0xD0, pressure, 0);
            organ.render(0.05);
            const auto signal = organ.render(0.05);
            const double level = levelDb(signal, 0, signal.size(), Tonewheel::frequency(37));
            if (level > -60.0)
            {
                out << pressure << ' ' << level << '\n';
            }
            const double at = pressure <= 64 ? pressure / 128.0 : 0.5 + (pressure - 64) / 126.0;
            const double position = static_cast<double>(rest) + (8.0 - static_cast<double>(rest)) * at;
            if (position >= 1.0)
            {
                worst = std::max(worst, std::fabs(level - 3.0 * (position - 8.0)));
            }
        }
    }
    summary << "expression: largest difference from 3 dB per position " << worst << " dB above position 1\n";
}

void writeKeys(const std::string& folder, std::ostream& summary)
{
    std::ofstream out(folder + "/jo_keys.txt");
    out << "@New plot: title=\"Peak of the output, full registration, keys four semitones apart from C2 up\" "
           "labelx=\"keys held\" labely=\"peak\"\n";
    constexpr std::array<int, 8> c_distances{-12, 7, 0, 12, 19, 24, 28, 36};
    constexpr float c_quiet{-40.0f};
    std::array<std::vector<float>, 2> peaks;
    for (size_t run = 0; run < 2; ++run)
    {
        for (int keys = 1; keys <= 16; ++keys)
        {
            Organ organ;
            for (size_t i = 0; i < c_distances.size(); ++i)
            {
                organ.engine().setDrawbar(OrganArea::Upper, i, c_distances[i], 8.0f);
            }
            organ.engine().setVolume(run == 0 ? 0.0f : c_quiet);
            organ.engine().reset();
            for (int k = 0; k < keys; ++k)
            {
                organ.midi(0x90, 36 + 4 * k, 100);
            }
            peaks[run].push_back(peak(organ.render(1.0)) * (run == 0 ? 1.0f : 100.0f));
        }
        out << (run == 0 ? "#output\n" : "#without the soft limit (measured 40 dB lower)\n");
        for (size_t k = 0; k < peaks[run].size(); ++k)
        {
            out << k + 1 << ' ' << peaks[run][k] << '\n';
        }
    }
    const auto first = std::find_if(peaks[1].begin(), peaks[1].end(), [](const float p) { return p > 0.7f; });
    summary << "keys: the soft limit starts to act (peak above 0.7) with " << first - peaks[1].begin() + 1
            << " keys of a full registration; 16 keys give " << peaks[0].back() << " instead of " << peaks[1].back()
            << '\n';
}
}

int main(int argc, char** argv)
{
    if (argc != 2)
    {
        std::cerr << "usage: JaysOrganExplore OUTPUT_FOLDER\n";
        return 2;
    }
    const std::string folder = argv[1];
    std::ofstream summary(folder + "/summary.txt");
    writeLevels(folder, summary);
    writeKey(folder, summary);
    writePercussion(folder, summary);
    writeExpression(folder, summary);
    writeKeys(folder, summary);
    return 0;
}
