// Charts of the Jays Twin DSP blocks for documentation/JaysTwin: the Fender AB763 tone stack
// (dsp/Filters/FenderToneStack.h) per knob, the bright cap per volume
// (dsp/Filters/VolumeBright.h), the two cabinets against their targets (dsp/Filters/TwinCabinet.h,
// ../fm3_jensen.csv and ../fm3_bludotone.csv), the linear chain of the pedal at the default settings, and the
// pedal's tube stages (plugins/jaystwin/JaysTwinPedal.h on dsp/NonLinear/TriodeStage.h and
// PushPullPowerStage.h): distortion per stage against Gain, a loud burst and the recovery, the
// level against Gain and the intermodulation of a fifth, each against the previous pedal (0.1.1,
// an atan drive, dsp/NonLinear/AtanDrive.h); these run the dry amp (Reverb 0). The spring reverb
// (dsp/Reverbs/SpringReverb.h behind the driver and recovery stages): its level against the dry
// signal over the input level, its tail against the decay setting, and the input diffuser against the springs'
// fast repeat (a short damped note through the tank alone, with and without the diffuser), and the kick
// (dsp/Generators/TankKick.h: the pulses of one kick and the crash at the output). Filter responses are those
// of the designed digital sections at 48 kHz (the unit tests check them against the running filters and the circuit).
// Writes documentation/Plot/PyConPlot.py text files into the directory given as argument; reads ../fm3_jensen.csv
// and ../fm3_bludotone.csv relative to it.

#include <algorithm>
#include <array>
#include <chrono>
#include <cmath>
#include <complex>
#include <fstream>
#include <iomanip>
#include <iostream>
#include <sstream>
#include <string>
#include <utility>
#include <vector>

#include "dsp/Diffuser/SchroederAllpass.h"
#include "dsp/Filters/BiquadCascade.h"
#include "dsp/Filters/FenderToneStack.h"
#include "dsp/Filters/TwinCabinet.h"
#include "dsp/Filters/VolumeBright.h"
#include "dsp/NonLinear/AtanDrive.h"
#include "plugins/jaystwin/JaysTwinPedal.h"

namespace
{
constexpr float c_fs{48000.0f};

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

void writeToneStack(const std::string& dir, std::ofstream& summary)
{
    std::ofstream out(dir + "/jt_tonestack.txt");
    jp::FenderToneStack stack;
    stack.setSampleRate(c_fs);
    const std::vector<double> positions{0.0, 0.25, 0.5, 0.75, 1.0};
    const char* const header = "labelx=\"frequency (Hz)\" labely=\"dB\" logx=true hzticks=true miny=-50 maxy=0";
    out << "@New plot: title=\"Treble 0 to 10 (bass, mid 5)\" " << header << "\n";
    for (const double p : positions)
    {
        stack.setControls(0.5, 0.5, p);
        writeSeries(out, "treble " + knobName(p), [&](const double f) { return stack.response(f); });
    }
    out << "@New plot: title=\"Mid 0 to 10 (bass, treble 5)\" " << header << "\n";
    for (const double p : positions)
    {
        stack.setControls(0.5, p, 0.5);
        writeSeries(out, "mid " + knobName(p), [&](const double f) { return stack.response(f); });
    }
    out << "@New plot: title=\"Bass 0 to 10 (mid, treble 5)\" " << header << "\n";
    for (const double p : positions)
    {
        stack.setControls(p, 0.5, 0.5);
        writeSeries(out, "bass " + knobName(p), [&](const double f) { return stack.response(f); });
    }
    out << "@New plot: title=\"Settings\" " << header << "\n";
    const std::vector<std::pair<std::string, std::array<double, 3>>> settings{
        {"all 5", {0.5, 0.5, 0.5}},
        {"all 10", {1.0, 1.0, 1.0}},
        {"all 0", {0.0, 0.0, 0.0}},
        {"bass 3 mid 4 treble 6", {0.3, 0.4, 0.6}},
        {"mid 10, bass, treble 0", {0.0, 1.0, 0.0}}};
    for (const auto& [name, s] : settings)
    {
        stack.setControls(s[0], s[1], s[2]);
        writeSeries(out, name, [&](const double f) { return stack.response(f); });
    }
    stack.setControls(0.5, 0.5, 0.5);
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
    summary << "tone stack, all at 5: 80 Hz " << toDb(std::abs(stack.response(80.0))) << " dB, 500 Hz "
            << toDb(std::abs(stack.response(500.0))) << " dB, 4 kHz " << toDb(std::abs(stack.response(4000.0)))
            << " dB, maximum " << peak << " dB at " << peakHz << " Hz\n";
}

void writeBright(const std::string& dir, std::ofstream& summary)
{
    std::ofstream out(dir + "/jt_bright.txt");
    jp::VolumeBright bright;
    bright.setSampleRate(c_fs);
    bright.setAmount(1.0f);
    out << "@New plot: title=\"Bright lift per volume (gain) position\" labelx=\"frequency (Hz)\" labely=\"dB\" "
           "logx=true hzticks=true miny=-1 maxy=30\n";
    for (const double p : {0.0, 0.2, 0.4, 0.6, 0.8, 1.0})
    {
        bright.setVolume(p);
        writeSeries(out, "volume " + knobName(p), [&](const double f) { return bright.response(f); });
        summary << "bright at volume " << p * 10.0 << ": 1 kHz " << toDb(std::abs(bright.response(1000.0)))
                << " dB, 3 kHz " << toDb(std::abs(bright.response(3000.0))) << " dB, 10 kHz "
                << toDb(std::abs(bright.response(10000.0))) << " dB\n";
    }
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

void writeCabinet(const std::string& dir, std::ofstream& summary)
{
    struct Cabinet
    {
        jp::TwinCabinetType type;
        const char* name;
        const char* target;
        const char* title;
    };
    const Cabinet cabinets[] = {{jp::TwinCabinetType::Jensen, "Jensen", "fm3_jensen.csv",
                                 "Jensen: FM3 2x12 DOUBLE VERB (4 mics, power average)"},
                                {jp::TwinCabinetType::Bludotone, "Bludotone", "fm3_bludotone.csv",
                                 "Bludotone: FM3 2x12 Bludo ASW 57 (4 mics, power average)"}};
    std::ofstream out(dir + "/jt_cabinet.txt");
    for (const Cabinet& c : cabinets)
    {
        const auto curve = readCurve(dir + "/../" + c.target);
        if (curve.empty())
        {
            std::cerr << c.target << " not found next to " << dir << "\n";
            return;
        }
        jp::BiquadCascade<jp::c_twinCabinetSections> cabinet;
        jp::setTwinCabinet(cabinet, jp::designTwinCabinet(c.type, c_fs));
        const auto chainDb = [&cabinet](const double f) { return toDb(std::abs(cabinet.response(f, c_fs))); };
        // the target's level where the fit's level puts the chain at 0 dB: its mean from 500 Hz to 2 kHz
        double passband = 0.0;
        size_t passbandPoints = 0;
        for (const auto& [f, db] : curve)
        {
            if (f >= 500.0 && f <= 2000.0)
            {
                passband += db;
                ++passbandPoints;
            }
        }
        passband /= static_cast<double>(passbandPoints);
        double sum8 = 0.0;
        double sum16 = 0.0;
        double worst8 = 0.0;
        double worstAt = 0.0;
        size_t n8 = 0;
        size_t n16 = 0;
        for (const auto& [f, db] : curve)
        {
            if (f < 34.6)
            {
                continue;
            }
            const double e = chainDb(f) - (db - passband);
            sum16 += e * e;
            ++n16;
            if (f <= 8080.0)
            {
                sum8 += e * e;
                ++n8;
                if (std::abs(e) > worst8)
                {
                    worst8 = std::abs(e);
                    worstAt = f;
                }
            }
        }
        out << "@New plot: title=\"" << c.title
            << ": 1/6-octave target and the 8 biquads\" labelx=\"frequency (Hz)\" labely=\"dB\" logx=true "
               "hzticks=true miny=-60 maxy=10\n";
        out << "#target (fm3_" << (c.type == jp::TwinCabinetType::Jensen ? "jensen" : "bludotone") << ".csv)\n";
        for (const auto& [f, db] : curve)
        {
            out << f << " " << db - passband << "\n";
        }
        writeSeries(out, "8 biquads (dsp/Filters/TwinCabinet.h)",
                    [&](const double f) { return cabinet.response(f, static_cast<double>(c_fs)); });
        summary << "cabinet " << c.name << ": 35 Hz to 8 kHz rms " << std::sqrt(sum8 / static_cast<double>(n8))
                << " dB, worst " << worst8 << " dB at " << worstAt << " Hz; to 16 kHz rms "
                << std::sqrt(sum16 / static_cast<double>(n16)) << " dB; chain at 20 Hz " << chainDb(20.0)
                << " dB, 40 Hz " << chainDb(40.0) << " dB, 100 Hz " << chainDb(100.0) << " dB, 1 kHz "
                << chainDb(1000.0) << " dB, 4 kHz " << chainDb(4000.0) << " dB, 10 kHz " << chainDb(10000.0)
                << " dB, 16 kHz " << chainDb(16000.0) << " dB\n";
    }
}

constexpr double c_pi{3.14159265358979323846};

/// Amplitude of the component at f over the whole of x (exact for whole periods).
double tone(const std::vector<float>& x, const size_t from, const size_t length, const double f)
{
    double c = 0.0;
    double s = 0.0;
    for (size_t i = 0; i < length; ++i)
    {
        const double phase = 2.0 * c_pi * f * static_cast<double>(i) / static_cast<double>(c_fs);
        c += static_cast<double>(x[from + i]) * std::cos(phase);
        s += static_cast<double>(x[from + i]) * std::sin(phase);
    }
    return 2.0 * std::hypot(c, s) / static_cast<double>(length);
}

/// THD in % of a 440 Hz tone, 110 periods after 0.5 s, harmonics up to Nyquist.
double thd(const std::vector<float>& x)
{
    const double fundamental = tone(x, 24000, 12000, 440.0);
    double sum = 0.0;
    for (int h = 2; h * 440 < 24000; ++h)
    {
        sum += std::pow(tone(x, 24000, 12000, 440.0 * h), 2.0);
    }
    return 100.0 * std::sqrt(sum) / fundamental;
}

std::vector<float> sine(const double f, const double amplitude, const size_t length)
{
    std::vector<float> x(length);
    for (size_t i = 0; i < length; ++i)
    {
        x[i] = static_cast<float>(amplitude * std::sin(2.0 * c_pi * f * static_cast<double>(i) / c_fs));
    }
    return x;
}

/// Six open-string notes with eight harmonics each, peaking at -12 dBFS (the host test's chord).
std::vector<float> chord(const size_t length)
{
    const double notes[] = {82.41, 110.0, 146.83, 196.0, 246.94, 329.63};
    std::vector<float> out(length);
    double peak = 0.0;
    for (size_t i = 0; i < length; ++i)
    {
        double s = 0.0;
        for (const double f : notes)
        {
            for (int k = 1; k <= 8; ++k)
            {
                s += std::sin(2.0 * c_pi * f * k * static_cast<double>(i) / c_fs + k) / (0.5 * k * k + 0.5);
            }
        }
        out[i] = static_cast<float>(s);
        peak = std::max(peak, std::abs(s));
    }
    for (float& v : out)
    {
        v = static_cast<float>(v * 0.25 / peak);
    }
    return out;
}

double rmsDb(const std::vector<float>& x, const size_t from)
{
    double sum = 0.0;
    for (size_t i = from; i < x.size(); ++i)
    {
        sum += static_cast<double>(x[i]) * x[i];
    }
    return 10.0 * std::log10(sum / static_cast<double>(x.size() - from));
}

/// The pedal at fixed knobs (bass, mid, treble 5, level 0, reverb 0), whole.
std::vector<float> pedal(const std::vector<float>& in, const float gain)
{
    jp::JaysTwinPedal p;
    p.setGain(gain);
    p.setReverb(0.0f);
    p.reset();
    std::vector<float> out(in.size());
    p.process(in.data(), out.data(), in.size());
    return out;
}

/// The previous pedal (0.1.1) at fixed knobs: tone stack with 14.2 dB makeup, bright, atan drive of
/// 10^(3.6 gain / 20), cabinet, -4 dB. The cabinet is today's Jensen (0.1.1 had the C12K fit), so both
/// pedals end in the same cabinet.
std::vector<float> previousPedal(const std::vector<float>& in, const float gain)
{
    jp::FenderToneStack stack;
    stack.setSampleRate(c_fs);
    stack.setControls(0.5, 0.5, 0.5);
    stack.reset();
    jp::AtanDrive drive;
    drive.setDrive(std::pow(10.0f, 3.6f * std::min(gain, 11.0f) / 20.0f));
    jp::BiquadCascade<jp::c_twinCabinetSections> cabinet;
    jp::setTwinCabinet(cabinet, jp::designTwinCabinet(jp::TwinCabinetType::Jensen, c_fs));
    cabinet.reset();
    const float makeup = std::pow(10.0f, 14.2f / 20.0f);
    const float trim = std::pow(10.0f, -4.0f / 20.0f);
    std::vector<float> out(in.size());
    for (size_t i = 0; i < in.size(); ++i)
    {
        out[i] = cabinet.process(drive.process(stack.process(in[i]) * makeup)) * trim;
    }
    return out;
}

/// Copies of the pedal's stages and filters, run in its order, every stage output kept.
struct StageOutputs
{
    std::vector<float> v2a, v2b, v4b, power;
};

StageOutputs runStages(const std::vector<float>& in, const float gain)
{
    jp::JaysTwinPedal p;
    p.setGain(gain);
    p.reset();
    jp::JaysTwinPedal::Stages s = p.getStages();
    jp::FenderToneStack stack = p.getToneStack();
    jp::VolumeBright bright = p.getBright();
    jp::OnePoleHighpass highpass = p.getInverterHighpass();
    const float volume = jp::JaysTwinPedal::volumeForGain(gain);
    StageOutputs out{std::vector<float>(in.size()), std::vector<float>(in.size()), std::vector<float>(in.size()),
                     std::vector<float>(in.size())};
    for (size_t i = 0; i < in.size(); ++i)
    {
        out.v2a[i] = s.v2a.process(in[i] * jp::JaysTwinPedal::c_inputVolts);
        out.v2b[i] = s.v2b.process(bright.process(stack.process(out.v2a[i])) * volume);
        out.v4b[i] = s.v4b.process(out.v2b[i]);
        out.power[i] = s.power.process(highpass.process(out.v4b[i] * p.getInverterDivider()));
    }
    return out;
}

void writeHarmonics(const std::string& dir, std::ofstream& summary)
{
    std::ofstream out(dir + "/jt_harmonics.txt");
    out << "@New plot: title=\"THD per stage, 440 Hz at 250 mV (-12 dBFS)\" labelx=\"Gain\" labely=\"THD (%)\" "
           "logy=true miny=0.1 maxy=100\n";
    std::vector<float> gains;
    for (float g = 0.0f; g <= 11.0f; g += 0.5f)
    {
        gains.push_back(g);
    }
    std::vector<std::array<double, 4>> perStage;
    for (const float g : gains)
    {
        const auto s = runStages(sine(440.0, 0.25, 36000), g);
        perStage.push_back({thd(s.v2a), thd(s.v2b), thd(s.v4b), thd(s.power)});
    }
    const char* const names[] = {"V2A", "V2B", "V4B", "PI + power"};
    for (size_t k = 0; k < 4; ++k)
    {
        out << "#" << names[k] << "\n";
        for (size_t i = 0; i < gains.size(); ++i)
        {
            out << gains[i] << " " << perStage[i][k] << "\n";
        }
    }
    out << "@New plot: title=\"THD at the output transformer against the input level\" labelx=\"Gain\" "
           "labely=\"THD (%)\" logy=true miny=0.1 maxy=100\n";
    for (const double amplitude : {0.0625, 0.25, 1.0})
    {
        std::ostringstream name;
        name << amplitude * 1000.0 << " mV (" << std::round(20.0 * std::log10(amplitude)) << " dBFS)";
        out << "#" << name.str() << "\n";
        double tenPercent = -1.0;
        for (const float g : gains)
        {
            const double d = thd(runStages(sine(440.0, amplitude, 36000), g).power);
            out << g << " " << d << "\n";
            if (tenPercent < 0.0 && d >= 10.0)
            {
                tenPercent = static_cast<double>(g);
            }
        }
        summary << "power section 10 % THD at " << amplitude * 1000.0 << " mV from gain " << tenPercent << "\n";
    }
    for (const float g : {3.0f, 5.0f, 6.0f, 7.0f, 10.0f})
    {
        const auto& d = perStage[static_cast<size_t>(g * 2.0f)];
        summary << "250 mV, gain " << g << ": THD V2A " << d[0] << " %, V2B " << d[1] << " %, V4B " << d[2]
                << " %, power " << d[3] << " %\n";
    }
}

void writeBurst(const std::string& dir, std::ofstream& summary)
{
    // 10 mV at 1 kHz, 200 ms of 800 mV at 110 Hz, the probe again; the probe level over 10 ms windows (10 periods: the
    // offset and the slow tail after the burst stay out of the 1 kHz bin) every 2 ms, plotted at their start
    const size_t start = 24000;
    const size_t end = start + 9600;
    std::vector<float> in(end + 24000);
    for (size_t i = 0; i < in.size(); ++i)
    {
        const double t = static_cast<double>(i) / c_fs;
        in[i] = static_cast<float>(i >= start && i < end ? 0.8 * std::sin(2.0 * c_pi * 110.0 * t)
                                                         : 0.01 * std::sin(2.0 * c_pi * 1000.0 * t));
    }
    std::ofstream out(dir + "/jt_burst.txt");
    out << "@New plot: title=\"Probe (10 mV, 1 kHz) after 200 ms of 800 mV at 110 Hz\" labelx=\"time after the "
           "burst (ms)\" labely=\"probe level re before (dB)\" miny=-30 maxy=3\n";
    for (const float g : {3.0f, 5.0f, 7.0f})
    {
        const auto y = pedal(in, g);
        const double before = tone(y, start - 960, 960, 1000.0);
        out << "#gain " << g << "\n";
        summary << "burst, gain " << g << ": probe";
        for (size_t ms = 0; ms <= 400; ms += 2)
        {
            const double db = 20.0 * std::log10(tone(y, end + ms * 48, 480, 1000.0) / before);
            out << ms << " " << db << "\n";
            if (ms == 10 || ms == 50 || ms == 100 || ms == 200)
            {
                summary << " " << db << " dB after " << ms << " ms,";
            }
        }
        summary << "\n";
    }
    const auto y = previousPedal(in, 5.0f);
    const double before = tone(y, start - 960, 960, 1000.0);
    out << "#previous pedal, gain 5\n";
    for (size_t ms = 0; ms <= 400; ms += 2)
    {
        out << ms << " " << 20.0 * std::log10(tone(y, end + ms * 48, 480, 1000.0) / before) << "\n";
    }
}

void writeLevels(const std::string& dir, std::ofstream& summary)
{
    const auto in = chord(96000);
    const double inDb = rmsDb(in, 48000);
    std::ofstream out(dir + "/jt_levels.txt");
    out << "@New plot: title=\"Output against Gain (bass, mid, treble 5, level 0)\" labelx=\"Gain\" "
           "labely=\"dB re input\" miny=-50 maxy=30\n";
    const auto smallSignal = [](const bool previous, const float g)
    {
        const auto x = sine(1000.0, 1e-4, 24000);
        const auto y = previous ? previousPedal(x, g) : pedal(x, g);
        return 20.0 * std::log10(tone(y, 12000, 12000, 1000.0) / 1e-4);
    };
    for (const bool previous : {false, true})
    {
        out << "#" << (previous ? "previous, " : "") << "chord peaking at -12 dBFS (RMS)\n";
        for (float g = 0.0f; g <= 11.0f; g += 0.5f)
        {
            const double db = rmsDb(previous ? previousPedal(in, g) : pedal(in, g), 48000) - inDb;
            out << g << " " << db << "\n";
            if (!previous && (g == 0.0f || g == 3.0f || g == 5.0f || g == 7.0f || g == 10.0f || g == 11.0f))
            {
                summary << "chord at -12 dBFS, gain " << g << ": " << db << " dB re input\n";
            }
        }
        out << "#" << (previous ? "previous, " : "") << "small signals at 1 kHz\n";
        for (float g = 0.0f; g <= 11.0f; g += 0.5f)
        {
            out << g << " " << smallSignal(previous, g) << "\n";
        }
    }
}

/// Amplitudes (dB re the stronger note) of the components on the 110 Hz grid of a 220 + 330 Hz fifth.
void writeImd(const std::string& dir, std::ofstream& summary)
{
    std::vector<float> in(48000 + 4800);
    for (size_t i = 0; i < in.size(); ++i)
    {
        const double t = static_cast<double>(i) / c_fs;
        in[i] = static_cast<float>(0.125 * (std::sin(2.0 * c_pi * 220.0 * t) + std::sin(2.0 * c_pi * 330.0 * t)));
    }
    std::ofstream out(dir + "/jt_imd.txt");
    const auto spectrum = [&](const std::vector<float>& y, std::ofstream& file, const std::string& name)
    {
        const double reference = std::max(tone(y, 24000, 24000, 220.0), tone(y, 24000, 24000, 330.0));
        double harmonics = 0.0;
        double products = 0.0;
        file << "#" << name << "\n";
        for (int k = 1; k * 110 <= 5000; ++k)
        {
            const double a = tone(y, 24000, 24000, 110.0 * k) / reference;
            file << 110 * k << " " << 20.0 * std::log10(std::max(a, 1e-6)) << "\n";
            if (k == 2 || k == 3)
            {
                continue;
            }
            const bool harmonic = k % 2 == 0 || k % 3 == 0;
            (harmonic ? harmonics : products) += a * a;
        }
        return std::make_pair(10.0 * std::log10(harmonics), 10.0 * std::log10(products));
    };
    for (const float g : {5.0f, 7.0f})
    {
        out << "@New plot: title=\"A fifth (220 + 330 Hz, 250 mV peak), gain " << g
            << "\" labelx=\"frequency (Hz)\" labely=\"dB re the notes\" miny=-90 maxy=5\n";
        const auto now = spectrum(pedal(in, g), out, "tube stages");
        const auto before = spectrum(previousPedal(in, g), out, "previous (atan)");
        summary << "fifth at gain " << g << ": harmonics " << now.first << " dB, products " << now.second
                << " dB; previous " << before.first << " dB, " << before.second << " dB\n";
    }
}

void writeChain(const std::string& dir, std::ofstream& summary)
{
    const jp::JaysTwinPedal p;
    const jp::JaysTwinPedal::Stages& s = p.getStages();
    const double power = (s.power.staticOutput(1e-3) - s.power.staticOutput(-1e-3)) / 2e-3;
    const double stages = std::abs(s.v2a.smallSignalGain() * s.v2b.smallSignalGain() * s.v4b.smallSignalGain() * power *
                                   static_cast<double>(p.getInverterDivider()));
    const double volume = static_cast<double>(jp::JaysTwinPedal::volumeForGain(jp::JaysTwinPedal::c_defaultGain));
    const auto pole = static_cast<double>(p.getInverterHighpass().getPole());
    const auto highpass = [pole](const double f)
    {
        const std::complex<double> z = std::polar(1.0, -2.0 * c_pi * f / static_cast<double>(c_fs));
        return 0.5 * (1.0 + pole) * (1.0 - z) / (1.0 - pole * z);
    };
    const double trim = std::pow(10.0, static_cast<double>(jp::JaysTwinPedal::c_outputDb[0]) / 20.0);
    const auto total = [&](const double f)
    {
        return stages * volume * trim * p.getToneStack().response(f) * p.getBright().response(f) * highpass(f) *
               p.getCabinet().response(f, c_fs) * std::pow(std::cos(c_pi * f / static_cast<double>(c_fs)), 3.0);
    };
    jp::VolumeBright bright = p.getBright();
    bright.setAmount(1.0f);
    std::ofstream out(dir + "/jt_chain.txt");
    out << "@New plot: title=\"Linear chain, bass, mid, treble 5, gain 3 (small signals)\" labelx=\"frequency (Hz)\" "
           "labely=\"dB\" logx=true hzticks=true miny=-70 maxy=10\n";
    writeSeries(out, "tone stack (V2A as source, the 1M pot as load)",
                [&](const double f) { return p.getToneStack().response(f); });
    writeSeries(out, "cabinet (Jensen)", [&](const double f) { return p.getCabinet().response(f, c_fs); });
    writeSeries(out, "the pedal", total);
    writeSeries(out, "with bright", [&](const double f) { return total(f) * bright.response(f); });
    summary << "linear chain at the defaults: stage gains x divider " << toDb(stages) << " dB, volume " << toDb(volume)
            << " dB, inverter highpass " << p.getInverterHighpassHz() << " Hz, pedal at 100 Hz "
            << toDb(std::abs(total(100.0))) << " dB, 1 kHz " << toDb(std::abs(total(1000.0))) << " dB, 2.3 kHz "
            << toDb(std::abs(total(2300.0))) << " dB, 5 kHz " << toDb(std::abs(total(5000.0)))
            << " dB; the ADAA's mean at 5 kHz " << 3.0 * toDb(std::cos(c_pi * 5000.0 / static_cast<double>(c_fs)))
            << " dB (three triodes)\n";
    // the extremes of the pedal's curve in three bands: the low hump, the scoop, the presence
    const auto extreme = [&total](const double from, const double to, const bool highest)
    {
        std::pair<double, double> best{from, toDb(std::abs(total(from)))};
        for (double f = from; f <= to; f *= std::pow(2.0, 1.0 / 48.0))
        {
            const double db = toDb(std::abs(total(f)));
            if (highest ? db > best.second : db < best.second)
            {
                best = {f, db};
            }
        }
        return best;
    };
    const auto hump = extreme(40.0, 500.0, true);
    const auto scoop = extreme(500.0, 2000.0, false);
    const auto presence = extreme(2000.0, 6000.0, true);
    summary << "linear chain at the defaults: low hump " << hump.second << " dB at " << hump.first << " Hz, scoop "
            << scoop.second << " dB at " << scoop.first << " Hz, presence " << presence.second << " dB at "
            << presence.first << " Hz; with bright at 1 kHz " << toDb(std::abs(total(1000.0) * bright.response(1000.0)))
            << " dB, 4 kHz " << toDb(std::abs(total(4000.0) * bright.response(4000.0))) << " dB\n";
}
}

/// The pedal with the reverb (bass, mid, treble 5, level 0).
std::vector<float> reverbPedal(const std::vector<float>& in, const float gain, const float reverb, const float dwell,
                               const float decay, const float quality = jp::JaysTwinPedal::c_defaultQuality)
{
    jp::JaysTwinPedal p;
    p.setGain(gain);
    p.setReverb(reverb);
    p.setDwell(dwell);
    p.setDecay(decay);
    p.setQuality(quality);
    p.reset();
    std::vector<float> out(in.size());
    p.process(in.data(), out.data(), in.size());
    return out;
}

/// Wet against dry at the output (dB): the output at Reverb 10 minus the dry output, from sample `from` on.
double wetDb(const std::vector<float>& in, const float gain, const float dwell, const size_t from)
{
    const auto dry = reverbPedal(in, gain, 0.0f, dwell, jp::JaysTwinPedal::c_defaultDecay);
    const auto wet = reverbPedal(in, gain, 10.0f, dwell, jp::JaysTwinPedal::c_defaultDecay);
    double d = 0.0;
    double w = 0.0;
    for (size_t i = from; i < in.size(); ++i)
    {
        d += static_cast<double>(dry[i]) * dry[i];
        w += static_cast<double>(wet[i] - dry[i]) * (wet[i] - dry[i]);
    }
    return 10.0 * std::log10(w / d);
}

/// A short damped note: a 196 Hz sawtooth at -12 dBFS falling with this time constant.
std::vector<float> dampedNote(const size_t length, const double fallSeconds)
{
    std::vector<float> in(length);
    for (size_t i = 0; i < length; ++i)
    {
        const double t = static_cast<double>(i) / static_cast<double>(c_fs);
        in[i] = static_cast<float>(0.25 * (2.0 * std::fmod(196.0 * t, 1.0) - 1.0) * std::exp(-t / fallSeconds));
    }
    return in;
}

/// The tank of the pedal's defaults alone, optionally behind the pedal's input diffuser (same lengths and gains).
std::vector<float> tankAlone(const std::vector<float>& in, const bool diffused)
{
    using P = jp::JaysTwinPedal;
    using Stage = jp::SchroederAllPassSoftTransition<1280, 16>;
    jp::SpringReverb tank{c_fs, {0.1f, 4000.0f, 100, 0}};
    tank.setTank(P::springType(0, P::c_highSections));
    tank.setDecay(P::springDecay(P::c_defaultDecay));
    std::vector<Stage> diffuser;
    for (size_t i = 0; i < P::c_diffuserStages; ++i)
    {
        diffuser.emplace_back(c_fs);
        diffuser.back().setSize(P::diffuserLength(i, c_fs), true);
        diffuser.back().setGain(P::c_diffuserGains[i]);
    }
    std::vector<float> out(in.size());
    for (size_t i = 0; i < in.size(); ++i)
    {
        float x = in[i];
        if (diffused)
        {
            for (auto& stage : diffuser)
            {
                x = stage.step(x);
            }
        }
        out[i] = tank.process(x);
    }
    return out;
}

/// Log envelope in 2 ms windows from `from` to `to` seconds.
std::vector<double> envelopeDb(const std::vector<float>& y, const double from, const double to)
{
    constexpr size_t window = 96;
    std::vector<double> out;
    for (auto i = static_cast<size_t>(from * 48000.0); i + window <= static_cast<size_t>(to * 48000.0); i += window)
    {
        double sum = 0.0;
        for (size_t k = 0; k < window; ++k)
        {
            sum += static_cast<double>(y[i + k]) * y[i + k];
        }
        out.push_back(10.0 * std::log10(std::max(sum / window, 1e-14)));
    }
    return out;
}

/// How strongly the envelope repeats at the echo period: the log envelope from 0.15 to 1.2 s, its straight decay
/// removed, autocorrelated; the largest value at lags of 40 to 80 ms (as the unit test
/// ShortDampedNotesHaveNoFastRepeat).
double echoPeriodicity(const std::vector<float>& y)
{
    std::vector<double> e = envelopeDb(y, 0.15, 1.2);
    const auto n = static_cast<double>(e.size());
    double sx = 0.0;
    double sy = 0.0;
    double sxx = 0.0;
    double sxy = 0.0;
    for (size_t i = 0; i < e.size(); ++i)
    {
        const auto x = static_cast<double>(i);
        sx += x;
        sy += e[i];
        sxx += x * x;
        sxy += x * e[i];
    }
    const double slope = (n * sxy - sx * sy) / (n * sxx - sx * sx);
    const double offset = (sy - slope * sx) / n;
    double r0 = 0.0;
    for (size_t i = 0; i < e.size(); ++i)
    {
        e[i] -= offset + slope * static_cast<double>(i);
        r0 += e[i] * e[i];
    }
    double best = -1.0;
    for (size_t lag = 20; lag <= 40; ++lag)
    {
        double r = 0.0;
        for (size_t i = 0; i + lag < e.size(); ++i)
        {
            r += e[i] * e[i + lag];
        }
        best = std::max(best, r / r0);
    }
    return best;
}

/// The pedal on silence at this reverb, kicked at the given samples (defaults otherwise).
std::vector<float> kickedPedal(const size_t length, const std::vector<size_t>& kicks, const float reverb)
{
    jp::JaysTwinPedal p;
    p.setReverb(reverb);
    p.reset();
    std::vector<float> out(length);
    const float silence = 0.0f;
    for (size_t i = 0; i < length; ++i)
    {
        for (const size_t at : kicks)
        {
            if (at == i)
            {
                p.setKick(1.0f);
            }
            if (at + 1 == i)
            {
                p.setKick(0.0f);
            }
        }
        p.process(&silence, &out[i], 1);
    }
    return out;
}

/// Peak of a stretch of samples in dBFS.
double peakDb(const std::vector<float>& y, const size_t from, const size_t to)
{
    float peak = 0.0f;
    for (size_t i = from; i < to; ++i)
    {
        peak = std::max(peak, std::abs(y[i]));
    }
    return toDb(static_cast<double>(peak));
}

/// The pedal's wet tail of a note: the output at Reverb 10 minus the dry output (gain 3).
std::vector<float> pedalWet(const std::vector<float>& in, const float quality = jp::JaysTwinPedal::c_defaultQuality,
                            const float decay = jp::JaysTwinPedal::c_defaultDecay)
{
    const auto dry = reverbPedal(in, 3.0f, 0.0f, 0.0f, decay, quality);
    auto wet = reverbPedal(in, 3.0f, 10.0f, 0.0f, decay, quality);
    for (size_t i = 0; i < wet.size(); ++i)
    {
        wet[i] -= dry[i];
    }
    return wet;
}

void writeReverb(const std::string& dir, std::ofstream& summary)
{
    using P = jp::JaysTwinPedal;
    const P rest;
    summary << "reverb: tank gain " << toDb(static_cast<double>(P::c_tankGain))
            << " dB (output volts per secondary volt), driver small-signal gain "
            << toDb(rest.getStages().driver.smallSignalGain()) << " dB, recovery "
            << toDb(rest.getStages().recovery.smallSignalGain()) << " dB, return highpass "
            << rest.getReturnHighpassHz() << " Hz\n";
    // the chord, 3 s, at peak levels from -42 to 0 dBFS; level over the last 1.5 s
    const auto base = chord(3 * 48000);
    std::ofstream out(dir + "/jt_reverb.txt");
    out << "@New plot: title=\"Reverb 10 against the dry amp, chord\" labelx=\"chord peak (dBFS)\" "
           "labely=\"wet re dry at the output (dB)\" miny=-24 maxy=0\n";
    const std::array<std::pair<float, float>, 3> cases{{{3.0f, 0.0f}, {3.0f, 12.0f}, {7.0f, 0.0f}}};
    for (const auto& [gain, dwell] : cases)
    {
        out << "#gain " << gain << ", dwell " << dwell << " dB\n";
        for (int peakDb = -42; peakDb <= 0; peakDb += 3)
        {
            std::vector<float> in = base;
            const auto scale = static_cast<float>(std::pow(10.0, (peakDb + 12.0) / 20.0));
            for (float& v : in)
            {
                v *= scale;
            }
            const double db = wetDb(in, gain, dwell, 72000);
            out << peakDb << " " << db << "\n";
            if (peakDb == -42 || peakDb == -12 || peakDb == 0)
            {
                summary << "reverb 10, gain " << gain << ", dwell " << dwell << " dB, chord peak " << peakDb
                        << " dBFS: wet " << db << " dB re dry\n";
            }
        }
    }
    // the tail: the chord at -12 dBFS for 1 s, then silence; 20 ms RMS windows every 20 ms
    std::vector<float> in = chord(6 * 48000);
    std::fill(in.begin() + 48000, in.end(), 0.0f);
    out << "@New plot: title=\"Tail after 1 s of the chord (gain 3, reverb 10)\" labelx=\"time (s)\" "
           "labely=\"output level (dBFS)\" miny=-120 maxy=0\n";
    for (const float decay : {P::c_minDecay, 2.0f, P::c_defaultDecay})
    {
        const auto y = reverbPedal(in, 3.0f, 10.0f, 0.0f, decay);
        const auto level = [&y](const size_t from)
        {
            double sum = 0.0;
            for (size_t i = from; i < from + 960; ++i)
            {
                sum += static_cast<double>(y[i]) * y[i];
            }
            return 10.0 * std::log10(std::max(sum / 960.0, 1e-14));
        };
        out << "#decay " << decay << " s\n";
        for (size_t i = 0; i + 960 <= y.size(); i += 960)
        {
            out << static_cast<double>(i) / 48000.0 << " " << level(i) << "\n";
        }
        // T60 from the fall between 1.5 and 2.5 s (the attack and the first echoes are over)
        const double fall = level(72000) - level(120000);
        summary << "reverb tail, decay " << decay << " s: " << fall << " dB from 1.5 to 2.5 s, T60 " << 60.0 / fall
                << " s\n";
    }
    // the diffuser: a 10 ms note through the tank alone, without and with it; envelope in 2 ms windows
    out << "@New plot: title=\"Tank alone, a note falling with 10 ms\" labelx=\"time (s)\" "
           "labely=\"tank output (dB)\" miny=-70 maxy=-10\n";
    const auto note = dampedNote(2 * 48000, 0.01);
    for (const bool diffused : {false, true})
    {
        const auto y = tankAlone(note, diffused);
        out << (diffused ? "#with the input diffuser\n" : "#without diffuser\n");
        const auto e = envelopeDb(y, 0.0, 0.6);
        for (size_t i = 0; i < e.size(); ++i)
        {
            out << static_cast<double>(i) * 0.002 << " " << e[i] << "\n";
        }
    }
    for (const double fall : {0.01, 0.03, 0.08})
    {
        const auto in = dampedNote(2 * 48000, fall);
        summary << "echo periodicity, note falling with " << fall * 1000.0 << " ms: tank alone without diffuser "
                << echoPeriodicity(tankAlone(in, false)) << ", with " << echoPeriodicity(tankAlone(in, true))
                << "; pedal (reverb 10, gain 3) " << echoPeriodicity(pedalWet(in)) << "\n";
    }
    // the kick: the pulses of the first kick of the default seed, and the pedal's output for it
    out << "@New plot: title=\"Kick: the pulses at the tank's input\" labelx=\"time (s)\" "
           "labely=\"jolt (full jolt = 1)\" miny=-1 maxy=1\n";
    jp::TankKick kick{c_fs};
    kick.kick();
    out << "#first kick of the default seed\n";
    for (size_t i = 0; i < static_cast<size_t>(0.7f * c_fs); ++i)
    {
        const float v = kick.next();
        if (i % 24 == 0)
        {
            out << static_cast<double>(i) / 48000.0 << " " << v << "\n";
        }
    }
    out << "@New plot: title=\"Kick on silence, output (defaults)\" labelx=\"time (s)\" "
           "labely=\"output (dBFS)\" miny=-120 maxy=0\n";
    for (const float reverb : {10.0f, 2.0f})
    {
        const auto y = kickedPedal(4 * 48000, {0}, reverb);
        out << "#reverb " << reverb << "\n";
        const auto e = envelopeDb(y, 0.0, 4.0);
        for (size_t i = 0; i < e.size(); i += 5)
        {
            out << static_cast<double>(i) * 0.002 << " " << e[i] << "\n";
        }
    }
    // five kicks in a row, 3 s apart: their peaks at Reverb 10 and 2 (each kick draws its own strengths)
    const std::vector<size_t> five{0, 144000, 288000, 432000, 576000};
    for (const float reverb : {10.0f, 2.0f})
    {
        const auto y = kickedPedal(720000, five, reverb);
        summary << "kick, reverb " << reverb << ": peaks of five kicks";
        for (const size_t at : five)
        {
            summary << " " << peakDb(y, at, at + 144000);
        }
        summary << " dBFS; 2.5 to 3 s after the first " << peakDb(y, 120000, 144000) << " dBFS\n";
    }
}

/// Time per sample of the pedal on the Mac (the chord at gain 3, reverb 2), in ns: the best of five runs of 4 s.
double nanosecondsPerSample(const float quality)
{
    const auto in = chord(4 * 48000);
    std::vector<float> out(in.size());
    double best = 1e30;
    for (int run = 0; run < 5; ++run)
    {
        jp::JaysTwinPedal p;
        p.setQuality(quality);
        p.reset();
        const auto start = std::chrono::steady_clock::now();
        for (size_t i = 0; i < in.size(); i += 128)
        {
            p.process(in.data() + i, out.data() + i, std::min<size_t>(128, in.size() - i));
        }
        const std::chrono::duration<double, std::nano> took = std::chrono::steady_clock::now() - start;
        best = std::min(best, took.count() / static_cast<double>(in.size()));
    }
    return best;
}

void writeQuality(const std::string& dir, std::ofstream& summary)
{
    using P = jp::JaysTwinPedal;
    constexpr float c_econ{1.0f};
    constexpr float c_high{2.0f};
    std::ofstream out(dir + "/jt_quality.txt");
    // 1. one pass through the main cascade of the first spring, in theory: High at 48 kHz, Econ at 24 kHz
    const P pedal;
    out << "@New plot: title=\"One pass of the cascade (first spring)\" logx=true hzticks=true "
           "labelx=\"frequency (Hz)\" labely=\"group delay (ms)\" miny=0 maxy=60\n";
    const std::array<std::pair<const jp::SpringReverb*, double>, 2> tanks{
        {{&pedal.getSpring(), 48000.0}, {&pedal.getEconSpring(), 24000.0}}};
    for (size_t t = 0; t < tanks.size(); ++t)
    {
        const auto& [tank, rate] = tanks[t];
        const jp::SpectralDelayFilter& cascade = tank->lowFilter(0);
        out << (t == 0 ? "#High, " : "#Econ, ") << cascade.sections() << " sections at " << rate / 1000.0 << " kHz\n";
        for (const double f : frequencies(48))
        {
            if (f > 6000.0)
            {
                break;
            }
            out << f << " " << 1000.0 * cascade.groupDelay(2.0 * c_pi * f / rate) / rate << "\n";
        }
        double top = 0.0;
        double topHz = 0.0;
        for (double f = 3000.0; f < 5000.0; f += 5.0)
        {
            const double ms = 1000.0 * cascade.groupDelay(2.0 * c_pi * f / rate) / rate;
            if (ms > top)
            {
                top = ms;
                topHz = f;
            }
        }
        summary << "quality " << (t == 0 ? "high" : "econ") << ": one pass of the cascade " << cascade.sections()
                << " sections at " << rate << " Hz, stretch " << cascade.stretch() << ": group delay at DC "
                << 1000.0 * cascade.groupDelay(0.0) / rate << " ms, 1 kHz "
                << 1000.0 * cascade.groupDelay(2.0 * c_pi * 1000.0 / rate) / rate << " ms, largest " << top << " ms at "
                << topHz << " Hz; loop line " << tank->lowLineSamples(0) << " samples\n";
    }
    // 2. the wet of a short damped note (10 ms) at Reverb 10: envelope of High and Econ
    out << "@New plot: title=\"Wet of a note falling with 10 ms, reverb 10\" labelx=\"time (s)\" "
           "labely=\"wet (dBFS)\" miny=-90 maxy=-20\n";
    const auto note = dampedNote(2 * 48000, 0.01);
    for (const float quality : {c_high, c_econ})
    {
        const auto e = envelopeDb(pedalWet(note, quality), 0.0, 0.6);
        out << (quality == c_high ? "#High\n" : "#Econ\n");
        for (size_t i = 0; i < e.size(); ++i)
        {
            out << static_cast<double>(i) * 0.002 << " " << e[i] << "\n";
        }
    }
    for (const double fall : {0.01, 0.03, 0.08})
    {
        const auto in = dampedNote(2 * 48000, fall);
        summary << "echo periodicity, note falling with " << fall * 1000.0 << " ms: high "
                << echoPeriodicity(pedalWet(in, c_high)) << ", econ " << echoPeriodicity(pedalWet(in, c_econ)) << "\n";
    }
    // 3. the tail after 1 s of the chord (decay 2 s): level and fall of both
    std::vector<float> in = chord(4 * 48000);
    std::fill(in.begin() + 48000, in.end(), 0.0f);
    out << "@New plot: title=\"Tail after 1 s of the chord (gain 3, reverb 10, decay 2 s)\" labelx=\"time (s)\" "
           "labely=\"output level (dBFS)\" miny=-110 maxy=-10\n";
    for (const float quality : {c_high, c_econ})
    {
        const auto y = reverbPedal(in, 3.0f, 10.0f, 0.0f, 2.0f, quality);
        const auto level = [&y](const size_t from)
        {
            double sum = 0.0;
            for (size_t i = from; i < from + 960; ++i)
            {
                sum += static_cast<double>(y[i]) * y[i];
            }
            return 10.0 * std::log10(std::max(sum / 960.0, 1e-14));
        };
        out << (quality == c_high ? "#High\n" : "#Econ\n");
        for (size_t i = 0; i + 960 <= y.size(); i += 960)
        {
            out << static_cast<double>(i) / 48000.0 << " " << level(i) << "\n";
        }
        summary << "quality " << (quality == c_high ? "high" : "econ") << ", decay 2 s: T60 "
                << 60.0 / (level(72000) - level(120000)) << " s\n";
    }
    // wet level against the dry for the clean chord at Reverb 10, and the cost on the Mac
    const auto chordIn = chord(6 * 48000);
    for (const float quality : {c_high, c_econ})
    {
        const auto dry = reverbPedal(chordIn, 3.0f, 0.0f, 0.0f, P::c_defaultDecay, quality);
        const auto wet = reverbPedal(chordIn, 3.0f, 10.0f, 0.0f, P::c_defaultDecay, quality);
        double d = 0.0;
        double w = 0.0;
        for (size_t i = 3 * 48000; i < chordIn.size(); ++i)
        {
            d += static_cast<double>(dry[i]) * dry[i];
            w += static_cast<double>(wet[i] - dry[i]) * (wet[i] - dry[i]);
        }
        summary << "quality " << (quality == c_high ? "high" : "econ") << ": wet at reverb 10 "
                << 10.0 * std::log10(w / d) << " dB re dry (chord at -12 dBFS, gain 3)\n";
    }
    summary << "time per sample on the Mac (chord, defaults): off " << nanosecondsPerSample(0.0f) << " ns, econ "
            << nanosecondsPerSample(c_econ) << " ns, high " << nanosecondsPerSample(c_high) << " ns\n";
}

int main(int argc, char** argv)
{
    if (argc < 2)
    {
        std::cerr << "usage: JaysTwinExplore <output directory>\n";
        return 1;
    }
    const std::string dir = argv[1];
    std::ofstream summary(dir + "/summary.txt");
    writeToneStack(dir, summary);
    writeBright(dir, summary);
    writeCabinet(dir, summary);
    writeChain(dir, summary);
    writeLevels(dir, summary);
    writeHarmonics(dir, summary);
    writeBurst(dir, summary);
    writeImd(dir, summary);
    writeReverb(dir, summary);
    writeQuality(dir, summary);
    return 0;
}
