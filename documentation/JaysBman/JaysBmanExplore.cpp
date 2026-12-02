// Charts of the Jays Bman DSP blocks for documentation/JaysBman: the Fender Bassman 5F6-A tone
// stack (dsp/Filters/FenderToneStack.h, component set c_toneStackBassman5F6A) per knob, what the
// amp's source and load do to it, the closed form against the response of the YATSC model
// (yatsc_bassman_5f6a.csv), the cabinet against the Jensen P10R curve
// (dsp/Filters/BassmanCabinet.h), the atan drive on low notes with a highpass in front
// (dsp/NonLinear/AtanDrive.h) and the linear chain at the default settings. Responses are those of
// the designed digital sections at 48 kHz unless a chart says analog (the unit tests check them
// against the running filters and the circuit).
// Writes documentation/Plot/PyConPlot.py text files into the directory given as argument; reads
// ../p10r_8ohm.csv and ../yatsc_bassman_5f6a.csv relative to it.

#include <algorithm>
#include <array>
#include <cmath>
#include <complex>
#include <fstream>
#include <iomanip>
#include <iostream>
#include <limits>
#include <sstream>
#include <string>
#include <utility>
#include <vector>

#include "dsp/Filters/BassmanCabinet.h"
#include "dsp/Filters/BiquadCascade.h"
#include "dsp/Filters/FenderToneStack.h"
#include "dsp/NonLinear/AtanDrive.h"

namespace
{
constexpr float c_fs{48000.0f};
constexpr double c_pi{3.14159265358979323846};

double toDb(const double gain)
{
    return 20.0 * std::log10(std::max(std::abs(gain), 1e-12));
}

std::vector<double> frequencies(const int perOctave = 24)
{
    std::vector<double> out;
    for (double f = 20.0; f <= 20000.0; f *= std::pow(2.0, 1.0 / perOctave))
    {
        out.push_back(f);
    }
    return out;
}

template <typename Response>
void writeSeries(std::ofstream& out, const std::string& name, Response&& response, const double floorDb = -80.0)
{
    out << "#" << name << "\n";
    for (const double f : frequencies())
    {
        out << f << " " << std::max(toDb(std::abs(response(f))), floorDb) << "\n";
    }
}

std::string knobName(const double position)
{
    std::ostringstream s;
    s << position * 10.0;
    return s.str();
}

/// The pot tapers of the Bassman as the pedal applies them: bass audio, mid and treble linear.
void setKnobs(jp::FenderToneStack& stack, const double bass, const double mid, const double treble)
{
    stack.setPotFractions(jp::audioTaper(bass), mid, treble);
}

void writeToneStack(const std::string& dir, std::ofstream& summary)
{
    std::ofstream out(dir + "/jb_tonestack.txt");
    jp::FenderToneStack stack;
    stack.setSampleRate(c_fs);
    stack.setComponents(jp::c_toneStackBassman5F6A);
    const std::vector<double> positions{0.0, 0.25, 0.5, 0.75, 1.0};
    const char* const header = "labelx=\"frequency (Hz)\" labely=\"dB\" logx=true hzticks=true miny=-50 maxy=0";
    out << "@New plot: title=\"Treble 0 to 10 (bass, mid 5)\" " << header << "\n";
    for (const double p : positions)
    {
        setKnobs(stack, 0.5, 0.5, p);
        writeSeries(out, "treble " + knobName(p), [&](const double f) { return stack.response(f); });
    }
    out << "@New plot: title=\"Mid 0 to 10 (bass, treble 5)\" " << header << "\n";
    for (const double p : positions)
    {
        setKnobs(stack, 0.5, p, 0.5);
        writeSeries(out, "mid " + knobName(p), [&](const double f) { return stack.response(f); });
    }
    out << "@New plot: title=\"Bass 0 to 10 (mid, treble 5)\" " << header << "\n";
    for (const double p : positions)
    {
        setKnobs(stack, p, 0.5, 0.5);
        writeSeries(out, "bass " + knobName(p), [&](const double f) { return stack.response(f); });
    }
    out << "@New plot: title=\"Settings\" " << header << "\n";
    const std::vector<std::pair<std::string, std::array<double, 3>>> settings{
        {"all 5", {0.5, 0.5, 0.5}},
        {"all 10", {1.0, 1.0, 1.0}},
        {"all 0", {0.0, 0.0, 0.0}},
        {"bass 7 mid 3 treble 6", {0.7, 0.3, 0.6}},
        {"mid 0, bass, treble 10", {1.0, 0.0, 1.0}}};
    for (const auto& [name, s] : settings)
    {
        setKnobs(stack, s[0], s[1], s[2]);
        writeSeries(out, name, [&](const double f) { return stack.response(f); });
    }
    setKnobs(stack, 0.5, 0.5, 0.5);
    double peak = -1e9;
    double peakHz = 0.0;
    for (const double f : frequencies(48))
    {
        const double db = toDb(std::abs(stack.response(f)));
        if (db > peak)
        {
            peak = db;
            peakHz = f;
        }
    }
    summary << "tone stack, all at 5: 40 Hz " << toDb(std::abs(stack.response(40.0))) << " dB, 100 Hz "
            << toDb(std::abs(stack.response(100.0))) << " dB, 700 Hz " << toDb(std::abs(stack.response(700.0)))
            << " dB, 4 kHz " << toDb(std::abs(stack.response(4000.0))) << " dB, maximum " << peak << " dB at " << peakHz
            << " Hz\n";
    const auto gainAt = [&](const double bass, const double mid, const double treble, const double f)
    {
        setKnobs(stack, bass, mid, treble);
        return toDb(std::abs(stack.response(f)));
    };
    summary << "knobs: bass 0 -> 10 at 40 Hz " << gainAt(1.0, 0.5, 0.5, 40.0) - gainAt(0.0, 0.5, 0.5, 40.0)
            << " dB, mid 0 -> 10 at 800 Hz " << gainAt(0.5, 1.0, 0.5, 800.0) - gainAt(0.5, 0.0, 0.5, 800.0)
            << " dB, treble 0 -> 10 at 4 kHz " << gainAt(0.5, 0.5, 1.0, 4000.0) - gainAt(0.5, 0.5, 0.0, 4000.0)
            << " dB\n";
    for (const auto& [name, s] : std::vector<std::pair<std::string, std::array<double, 3>>>{
             {"bass 0", {0.0, 0.5, 0.5}}, {"bass 10", {1.0, 0.5, 0.5}}})
    {
        setKnobs(stack, s[0], s[1], s[2]);
        summary << "tone stack " << name << " (mid, treble 5): 40 Hz " << toDb(std::abs(stack.response(40.0)))
                << " dB, 100 Hz " << toDb(std::abs(stack.response(100.0))) << " dB\n";
    }
}

/// What the amp's source (1.3k) and load (1M) do: the analog response with them and without.
void writeLoading(const std::string& dir, std::ofstream& summary)
{
    std::ofstream out(dir + "/jb_loading.txt");
    jp::ToneStackComponents ideal = jp::c_toneStackBassman5F6A;
    ideal.rSource = 0.0;
    ideal.rLoad = std::numeric_limits<double>::infinity();
    out << "@New plot: title=\"Source 1.3k and load 1M of the amp (analog), with and without\" labelx=\"frequency "
           "(Hz)\" labely=\"dB\" logx=true hzticks=true miny=-50 maxy=0\n";
    const std::vector<std::pair<std::string, std::array<double, 3>>> settings{
        {"all 5", {0.5, 0.5, 0.5}}, {"treble 10, bass, mid 5", {0.5, 0.5, 1.0}}};
    for (const auto& [name, s] : settings)
    {
        const double bass = jp::audioTaper(s[0]);
        const auto loaded = jp::toneStackAnalog(jp::c_toneStackBassman5F6A, s[2], s[1], bass);
        const auto bare = jp::toneStackAnalog(ideal, s[2], s[1], bass);
        writeSeries(out, name + ", with source and load",
                    [&](const double f) { return jp::toneStackAnalogResponse(loaded, f); });
        writeSeries(out, name + ", ideal source, no load",
                    [&](const double f) { return jp::toneStackAnalogResponse(bare, f); });
        double worst = 0.0;
        for (const double f : frequencies(12))
        {
            worst = std::max(worst, std::abs(toDb(std::abs(jp::toneStackAnalogResponse(loaded, f))) -
                                             toDb(std::abs(jp::toneStackAnalogResponse(bare, f)))));
        }
        summary << "loading, " << name << ": 20 Hz "
                << toDb(std::abs(jp::toneStackAnalogResponse(loaded, 20.0))) -
                       toDb(std::abs(jp::toneStackAnalogResponse(bare, 20.0)))
                << " dB, 300 Hz "
                << toDb(std::abs(jp::toneStackAnalogResponse(loaded, 300.0))) -
                       toDb(std::abs(jp::toneStackAnalogResponse(bare, 300.0)))
                << " dB, 5 kHz "
                << toDb(std::abs(jp::toneStackAnalogResponse(loaded, 5000.0))) -
                       toDb(std::abs(jp::toneStackAnalogResponse(bare, 5000.0)))
                << " dB (loaded minus ideal), largest " << worst << " dB\n";
    }
}

struct YatscRow
{
    std::string model;
    double bass{};
    double mid{};
    double treble{};
    std::vector<double> db;
};

/// Reads yatsc_bassman_5f6a.csv: header "model,bass,mid,treble,f1,f2,...", then one row per
/// model and pot setting.
std::vector<YatscRow> readYatsc(const std::string& path, std::vector<double>& freqs)
{
    std::ifstream file(path);
    std::vector<YatscRow> rows;
    std::string line;
    bool header = true;
    while (std::getline(file, line))
    {
        if (line.empty() || line[0] == '#')
        {
            continue;
        }
        std::istringstream fields(line);
        std::string cell;
        std::vector<std::string> cells;
        while (std::getline(fields, cell, ','))
        {
            cells.push_back(cell);
        }
        if (header)
        {
            for (size_t i = 4; i < cells.size(); ++i)
            {
                freqs.push_back(std::stod(cells[i]));
            }
            header = false;
            continue;
        }
        YatscRow row;
        row.model = cells[0];
        row.bass = std::stod(cells[1]);
        row.mid = std::stod(cells[2]);
        row.treble = std::stod(cells[3]);
        for (size_t i = 4; i < cells.size(); ++i)
        {
            row.db.push_back(std::stod(cells[i]));
        }
        rows.push_back(row);
    }
    return rows;
}

void writeYatsc(const std::string& dir, std::ofstream& summary)
{
    std::vector<double> freqs;
    const auto rows = readYatsc(dir + "/../yatsc_bassman_5f6a.csv", freqs);
    if (rows.empty())
    {
        std::cerr << "yatsc_bassman_5f6a.csv not found next to " << dir << "\n";
        return;
    }
    jp::ToneStackComponents ideal = jp::c_toneStackBassman5F6A;
    ideal.rSource = 0.0;
    ideal.rLoad = std::numeric_limits<double>::infinity();
    std::ofstream out(dir + "/jb_yatsc.txt");
    out << "@New plot: title=\"Closed form (line) and YATSC model (points), source 1.3k and load 1M\" "
           "labelx=\"frequency (Hz)\" labely=\"dB\" logx=true hzticks=true miny=-35 maxy=0\n";
    double worstLoaded = 0.0;
    double worstIdeal = 0.0;
    for (const auto& row : rows)
    {
        const bool loaded = row.model == "yatsc";
        const auto h = jp::toneStackAnalog(loaded ? jp::c_toneStackBassman5F6A : ideal, row.treble, row.mid, row.bass);
        double worst = 0.0;
        for (size_t i = 0; i < freqs.size(); ++i)
        {
            worst = std::max(worst, std::abs(toDb(std::abs(jp::toneStackAnalogResponse(h, freqs[i]))) - row.db[i]));
        }
        (loaded ? worstLoaded : worstIdeal) = std::max(loaded ? worstLoaded : worstIdeal, worst);
    }
    // four settings with the model as the tool has it
    for (const std::array<double, 3> s :
         {std::array<double, 3>{0.5, 0.5, 0.5}, {0.1, 0.5, 0.5}, {0.5, 0.0, 0.5}, {0.5, 0.5, 1.0}})
    {
        for (const auto& row : rows)
        {
            if (row.model != "yatsc" || row.bass != s[0] || row.mid != s[1] || row.treble != s[2])
            {
                continue;
            }
            std::ostringstream name;
            name << "pots " << s[0] << " " << s[1] << " " << s[2];
            const auto h = jp::toneStackAnalog(jp::c_toneStackBassman5F6A, row.treble, row.mid, row.bass);
            writeSeries(out, name.str() + " closed form",
                        [&](const double f) { return jp::toneStackAnalogResponse(h, f); });
            out << "#" << name.str() << " YATSC\n";
            for (size_t i = 0; i < freqs.size(); ++i)
            {
                out << freqs[i] << " " << row.db[i] << "\n";
            }
        }
    }
    summary << "closed form against the YATSC model (" << rows.size() << " rows x " << freqs.size()
            << " frequencies): with source and load, worst " << worstLoaded << " dB; ideal source, no load, worst "
            << worstIdeal << " dB (the CSV has three decimals)\n";
}

std::vector<std::pair<double, double>> readCurve(const std::string& path)
{
    std::ifstream file(path);
    std::vector<std::pair<double, double>> curve;
    std::string line;
    while (std::getline(file, line))
    {
        if (!line.empty() && line[0] != '#')
        {
            std::istringstream fields(line);
            double f = 0.0;
            double db = 0.0;
            fields >> f >> db;
            curve.emplace_back(f, db);
        }
    }
    return curve;
}

std::complex<double> speakerResponse(const double f)
{
    std::complex<double> h{1.0, 0.0};
    for (const auto& d : jp::c_jensenP10RSections)
    {
        h *= jp::biquadSectionResponse(jp::designBiquad(d, c_fs), f, c_fs);
    }
    return h;
}

void writeCabinet(const std::string& dir, std::ofstream& summary)
{
    const auto curve = readCurve(dir + "/../p10r_8ohm.csv");
    if (curve.empty())
    {
        std::cerr << "p10r_8ohm.csv not found next to " << dir << "\n";
        return;
    }
    // the level that the fit found: the weighted mean of curve - fit (as fit_cabinet.py)
    double sumW = 0.0;
    double sumWE = 0.0;
    for (const auto& [f, db] : curve)
    {
        if (f >= 30.0 && f <= 8000.0)
        {
            const double w = f > 6000.0 ? 0.3 : 1.0;
            sumW += w;
            sumWE += w * (db - toDb(std::abs(speakerResponse(f))));
        }
    }
    const double level = sumWE / sumW;
    jp::BiquadCascade<jp::c_bassmanCabinetSections> cabinet;
    jp::designBassmanCabinet(cabinet, c_fs);
    std::ofstream out(dir + "/jb_cabinet.txt");
    out << "@New plot: title=\"Jensen P10R 8 ohm: Jensen's curve (IEC baffle, level " << std::fixed
        << std::setprecision(1) << level << std::defaultfloat << std::setprecision(6)
        << " dB SPL = 0 dB) and the biquad chain\" labelx=\"frequency (Hz)\" labely=\"dB\" logx=true hzticks=true "
           "miny=-60 maxy=15\n";
    out << "#P10R (Jensen)\n";
    for (const auto& [f, db] : curve)
    {
        out << f << " " << db - level << "\n";
    }
    writeSeries(out, "7 biquads (fit)", speakerResponse);
    writeSeries(out, "with open back (80 Hz first order)",
                [&](const double f) { return cabinet.response(f, static_cast<double>(c_fs)); });
    summary << "cabinet: level " << level << " dB SPL; with open back 40 Hz "
            << toDb(std::abs(cabinet.response(40.0, c_fs))) << " dB, 100 Hz "
            << toDb(std::abs(cabinet.response(100.0, c_fs))) << " dB, 1 kHz "
            << toDb(std::abs(cabinet.response(1000.0, c_fs))) << " dB, 2.7 kHz "
            << toDb(std::abs(cabinet.response(2700.0, c_fs))) << " dB, 6 kHz "
            << toDb(std::abs(cabinet.response(6000.0, c_fs))) << " dB, 10 kHz "
            << toDb(std::abs(cabinet.response(10000.0, c_fs))) << " dB\n";
}

/// Level in dB of the component at `hz` in `signal` (integer number of cycles in the window).
double toneDb(const std::vector<double>& signal, const double hz)
{
    double re = 0.0;
    double im = 0.0;
    for (size_t i = 0; i < signal.size(); ++i)
    {
        const double phase = 2.0 * c_pi * hz * static_cast<double>(i) / static_cast<double>(c_fs);
        re += signal[i] * std::cos(phase);
        im -= signal[i] * std::sin(phase);
    }
    return toDb(2.0 * std::hypot(re, im) / static_cast<double>(signal.size()));
}

/// A low note through a first-order highpass (corner in Hz, 0: none) and the atan drive: the
/// third harmonic against the fundamental, and what the highpass costs the fundamental.
struct DriveRun
{
    double fundamentalDb;
    double thirdDb;
};

DriveRun runLowNote(const double highpassHz, const float drive, const double amplitude, const double hz)
{
    jp::BiquadCascade<1> filter;
    if (highpassHz > 0.0)
    {
        filter.setSection(0, jp::firstOrderHighpassSection(highpassHz, static_cast<double>(c_fs)));
    }
    jp::AtanDrive atan;
    atan.setDrive(drive);
    const size_t n = static_cast<size_t>(c_fs); // one second: an integer number of cycles of 40 and 60 Hz
    std::vector<double> out(n);
    for (size_t i = 0; i < 2 * n; ++i)
    {
        const double x = amplitude * std::sin(2.0 * c_pi * hz * static_cast<double>(i) / static_cast<double>(c_fs));
        const float filtered = highpassHz > 0.0 ? filter.process(static_cast<float>(x)) : static_cast<float>(x);
        const double y = static_cast<double>(atan.process(filtered));
        if (i >= n)
        {
            out[i - n] = y;
        }
    }
    return {toneDb(out, hz), toneDb(out, 3.0 * hz)};
}

void writeDrive(const std::string& dir, std::ofstream& summary)
{
    std::ofstream out(dir + "/jb_drive.txt");
    out << "@New plot: title=\"Third harmonic of a 40 Hz note through a highpass and atan (d = 10)\" "
           "labelx=\"input amplitude\" labely=\"3rd harmonic re fundamental (dB)\" logx=true miny=-60 maxy=0\n";
    const std::vector<double> amplitudes{0.02, 0.03, 0.05, 0.07, 0.1, 0.15, 0.2, 0.3, 0.5, 0.7, 1.0};
    for (const double corner : {0.0, 20.0, 40.0, 80.0, 160.0})
    {
        out << "#" << (corner > 0.0 ? "highpass " + std::to_string(static_cast<int>(corner)) + " Hz" : "no highpass")
            << "\n";
        for (const double a : amplitudes)
        {
            const DriveRun run = runLowNote(corner, 10.0f, a, 40.0);
            out << a << " " << run.thirdDb - run.fundamentalDb << "\n";
        }
    }
    for (const double corner : {0.0, 20.0, 40.0, 80.0, 160.0})
    {
        const DriveRun run = runLowNote(corner, 10.0f, 0.1, 40.0);
        const DriveRun linear = runLowNote(0.0, 1e-3f, 0.1, 40.0);
        summary << "drive d = 10, 40 Hz at 0.1: highpass " << corner << " Hz: fundamental "
                << run.fundamentalDb - linear.fundamentalDb << " dB re the undriven note, third harmonic "
                << run.thirdDb - run.fundamentalDb << " dB re fundamental\n";
    }
}

/// The Reggae preset (bass 10, mid 0, treble 0) against the defaults: tone stack x cabinet, small signals.
void writeReggae(const std::string& dir, std::ofstream& summary)
{
    jp::FenderToneStack stack;
    stack.setSampleRate(c_fs);
    stack.setComponents(jp::c_toneStackBassman5F6A);
    jp::BiquadCascade<jp::c_bassmanCabinetSections> cabinet;
    jp::designBassmanCabinet(cabinet, c_fs);
    const auto chain = [&](const double bass, const double mid, const double treble, const double f)
    {
        setKnobs(stack, bass, mid, treble);
        return stack.response(f) * cabinet.response(f, c_fs);
    };
    std::ofstream out(dir + "/jb_reggae.txt");
    out << "@New plot: title=\"Tone stack x cabinet, Reggae preset against the defaults (small signals)\" "
           "labelx=\"frequency (Hz)\" labely=\"dB\" logx=true hzticks=true miny=-70 maxy=10\n";
    writeSeries(out, "defaults, bass, mid, treble 5", [&](const double f) { return chain(0.5, 0.5, 0.5, f); });
    writeSeries(out, "Reggae, bass 10, mid 0, treble 0", [&](const double f) { return chain(1.0, 0.0, 0.0, f); });
    for (const double f : {41.2, 98.0, 250.0, 1000.0, 3000.0})
    {
        summary << "Reggae against the defaults at " << f
                << " Hz: " << toDb(std::abs(chain(1.0, 0.0, 0.0, f))) - toDb(std::abs(chain(0.5, 0.5, 0.5, f)))
                << " dB\n";
    }
}

void writeChain(const std::string& dir)
{
    jp::FenderToneStack stack;
    stack.setSampleRate(c_fs);
    stack.setComponents(jp::c_toneStackBassman5F6A);
    setKnobs(stack, 0.5, 0.5, 0.5);
    jp::BiquadCascade<jp::c_bassmanCabinetSections> cabinet;
    jp::designBassmanCabinet(cabinet, c_fs);
    std::ofstream out(dir + "/jb_chain.txt");
    out << "@New plot: title=\"Linear chain, bass, mid, treble 5 (small signals)\" labelx=\"frequency (Hz)\" "
           "labely=\"dB\" logx=true hzticks=true miny=-70 maxy=10\n";
    writeSeries(out, "tone stack", [&](const double f) { return stack.response(f); });
    writeSeries(out, "cabinet", [&](const double f) { return cabinet.response(f, c_fs); });
    writeSeries(out, "tone stack x cabinet",
                [&](const double f) { return stack.response(f) * cabinet.response(f, c_fs); });
}
}

int main(int argc, char** argv)
{
    if (argc < 2)
    {
        std::cerr << "usage: JaysBmanExplore <output directory>\n";
        return 1;
    }
    const std::string dir = argv[1];
    std::ofstream summary(dir + "/summary.txt");
    writeToneStack(dir, summary);
    writeLoading(dir, summary);
    writeYatsc(dir, summary);
    writeCabinet(dir, summary);
    writeDrive(dir, summary);
    writeChain(dir);
    writeReggae(dir, summary);
    return 0;
}
