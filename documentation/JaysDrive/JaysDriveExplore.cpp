// Charts of the Jays Drive pedal for documentation/JaysDrive (plugins/jaysdrive): its small signal response and its
// waveforms against reference.py, the harmonics over Gain, the aliasing with no, 2x and the pedal's 4x oversampling,
// the level at the extremes, and the error of the ways to solve the diode pair. Writes documentation/Plot/PyConPlot.py
// text files and summary_pedal.txt into the directory given as first argument, where reference.py must have written
// jd_response.txt and jd_waveforms.txt before.

#include <algorithm>
#include <array>
#include <chrono>
#include <cmath>
#include <complex>
#include <cstddef>
#include <cstdlib>
#include <fstream>
#include <iostream>
#include <map>
#include <memory>
#include <sstream>
#include <string>
#include <utility>
#include <vector>

#include "dsp/Circuit/DiodeClosedForm.h"
#include "plugins/jaysdrive/JaysDrivePedal.h"

namespace
{
using Pedal = jp::JaysDrivePedal;
using Complex = std::complex<double>;
using Curve = std::vector<std::pair<double, double>>;
/// Curves by panel title and curve name, as in a PyConPlot file.
using Panels = std::map<std::string, std::map<std::string, Curve>>;

constexpr double c_fs{48000.0};
constexpr double c_pi{3.14159265358979323846};

struct Pots
{
    float gain{5.0f};
    float treble{5.0f};
    float output{5.0f};
};

/// The pedal's signal path from the same blocks with another oversampling factor (1, 2 or 4).
class Chain
{
  public:
    Chain(const size_t factor, const Pots& pots)
        : m_factor{factor}
        , m_kernel{jp::designHalfband<Pedal::c_halfbandTaps>(Pedal::c_halfbandAttenuationDb)}
        , m_up{m_kernel}
        , m_upTwice{m_kernel}
        , m_down{m_kernel}
        , m_downTwice{m_kernel}
    {
        const jp::JaysDriveValues values;
        m_buffer.setValues(values);
        m_input.setValues(values);
        m_stage.setValues(values);
        m_clipper.setValues(values);
        m_summing.setValues(values);
        m_tone.setValues(values);
        m_out.setValues(values);
        const double high = static_cast<double>(factor) * c_fs;
        m_buffer.setSampleRate(c_fs);
        m_input.setSampleRate(high);
        m_stage.setSampleRate(high);
        m_clipper.setSampleRate(high);
        m_summing.setSampleRate(high);
        m_tone.setSampleRate(c_fs);
        m_out.setSampleRate(c_fs);
        const double gain = pots.gain / 10.0f;
        m_input.setGain(gain);
        m_input.update();
        m_stage.setGain(gain);
        m_clipper.setGain(gain);
        m_clipper.update();
        m_tone.setTreble(pots.treble / 10.0f);
        m_out.setLevel(pots.output / 10.0f);
        m_out.update();
        // in base rate samples: none, the pedal's, and that of two pairs of filters plus one sample at twice the rate
        const size_t centre = jp::HalfbandKernel<Pedal::c_halfbandTaps>::c_centre;
        m_dry.assign(factor == 1 ? 0 : factor == 2 ? centre : centre + (centre + 1) / 2, 0.0);
    }

    [[nodiscard]] float process(const float in)
    {
        const double buffered = m_buffer.process(static_cast<double>(in * Pedal::c_inputVolts));
        double summed = 0.0;
        if (m_factor == 1)
        {
            summed = drive(static_cast<float>(buffered));
        }
        else
        {
            float first = 0.0f;
            float second = 0.0f;
            m_up.process(static_cast<float>(buffered), first, second);
            const float a = m_factor == 2 ? drive(first) : twice(first);
            const float b = m_factor == 2 ? drive(second) : twice(second);
            summed = m_down.process(m_held, a);
            m_held = b;
        }
        double dry = buffered;
        if (!m_dry.empty())
        {
            dry = m_dry[m_dryPos];
            m_dry[m_dryPos] = buffered;
            m_dryPos = (m_dryPos + 1) % m_dry.size();
        }
        return static_cast<float>(m_out.process(m_tone.process(summed), dry)) / Pedal::c_outputVolts;
    }

  private:
    [[nodiscard]] float drive(const float buffered)
    {
        const jp::DriveInputNetwork::Out in = m_input.process(buffered);
        const double amplified = m_stage.process(in.gainStageVolts);
        return static_cast<float>(m_summing.process(in.sumAmps + m_clipper.process(buffered, amplified)));
    }

    /// One sample at twice the rate through the second pair of filters, the drive at four times the rate.
    [[nodiscard]] float twice(const float sample)
    {
        float first = 0.0f;
        float second = 0.0f;
        m_upTwice.process(sample, first, second);
        const float a = drive(first);
        const float b = drive(second);
        const float out = m_downTwice.process(m_heldTwice, a);
        m_heldTwice = b;
        // one more sample at twice the rate makes the whole delay a whole number of base rate samples
        const float late = m_late;
        m_late = out;
        return late;
    }

    size_t m_factor;
    jp::HalfbandKernel<Pedal::c_halfbandTaps> m_kernel;
    jp::HalfbandInterpolator<Pedal::c_halfbandTaps> m_up;
    jp::HalfbandInterpolator<Pedal::c_halfbandTaps> m_upTwice;
    jp::HalfbandDecimator<Pedal::c_halfbandTaps> m_down;
    jp::HalfbandDecimator<Pedal::c_halfbandTaps> m_downTwice;
    jp::DriveInputBuffer m_buffer;
    jp::DriveInputNetwork m_input;
    jp::DriveGainStage m_stage;
    jp::DriveClipper m_clipper;
    jp::DriveSummingStage m_summing;
    jp::DriveToneStage m_tone;
    jp::DriveOutputNetwork m_out;
    float m_held{0.0f};
    float m_heldTwice{0.0f};
    float m_late{0.0f};
    std::vector<double> m_dry;
    size_t m_dryPos{0};
};

std::unique_ptr<Pedal> pedalAt(const Pots& pots, const double sampleRate = c_fs)
{
    auto pedal = std::make_unique<Pedal>();
    pedal->setSampleRate(static_cast<float>(sampleRate));
    pedal->setGain(pots.gain);
    pedal->setTreble(pots.treble);
    pedal->setOutput(pots.output);
    pedal->reset();
    return pedal;
}

std::vector<float> sine(const double hz, const double amplitude, const size_t length, const double sampleRate = c_fs)
{
    std::vector<float> x(length);
    for (size_t n = 0; n < length; ++n)
    {
        x[n] = static_cast<float>(amplitude * std::sin(2.0 * c_pi * hz * static_cast<double>(n) / sampleRate));
    }
    return x;
}

std::vector<float> render(const Pots& pots, std::vector<float> x, const double sampleRate = c_fs)
{
    pedalAt(pots, sampleRate)->process(x.data(), x.data(), x.size());
    return x;
}

std::vector<float> renderChain(const size_t factor, const Pots& pots, std::vector<float> x)
{
    Chain chain{factor, pots};
    for (float& v : x)
    {
        v = chain.process(v);
    }
    return x;
}

double db(const double x)
{
    return 20.0 * std::log10(std::max(x, 1e-12));
}

double peakOf(const std::vector<float>& x, const size_t from = 0)
{
    double peak = 0.0;
    for (size_t n = from; n < x.size(); ++n)
    {
        peak = std::max(peak, static_cast<double>(std::abs(x[n])));
    }
    return peak;
}

/// Amplitude of the component at hz over the last length samples.
double amplitudeAt(const std::vector<float>& x, const double hz, const size_t length)
{
    Complex sum{};
    for (size_t n = x.size() - length; n < x.size(); ++n)
    {
        sum += static_cast<double>(x[n]) * std::polar(1.0, -2.0 * c_pi * hz * static_cast<double>(n) / c_fs);
    }
    return 2.0 * std::abs(sum) / static_cast<double>(length);
}

/// In place radix-2 transform; the size is a power of two.
void fft(std::vector<Complex>& a)
{
    const size_t n = a.size();
    for (size_t i = 1, j = 0; i < n; ++i)
    {
        size_t bit = n >> 1;
        for (; (j & bit) != 0; bit >>= 1)
        {
            j ^= bit;
        }
        j ^= bit;
        if (i < j)
        {
            std::swap(a[i], a[j]);
        }
    }
    for (size_t length = 2; length <= n; length <<= 1)
    {
        const Complex step = std::polar(1.0, -2.0 * c_pi / static_cast<double>(length));
        for (size_t start = 0; start < n; start += length)
        {
            Complex w{1.0, 0.0};
            for (size_t k = 0; k < length / 2; ++k)
            {
                const Complex even = a[start + k];
                const Complex odd = a[start + k + length / 2] * w;
                a[start + k] = even + odd;
                a[start + k + length / 2] = even - odd;
                w *= step;
            }
        }
    }
}

Panels readPanels(const std::string& path)
{
    std::ifstream in(path);
    if (!in)
    {
        std::cerr << "cannot read " << path << ": run reference.py first\n";
        std::exit(1);
    }
    Panels panels;
    std::string line;
    std::string panel;
    std::string name;
    while (std::getline(in, line))
    {
        if (line.rfind("@New plot:", 0) == 0)
        {
            const size_t from = line.find("title=\"") + 7;
            panel = line.substr(from, line.find('"', from) - from);
        }
        else if (!line.empty() && line[0] == '#')
        {
            name = line.substr(1);
        }
        else if (!line.empty())
        {
            std::istringstream values(line);
            double x = 0.0;
            double y = 0.0;
            values >> x >> y;
            panels[panel][name].emplace_back(x, y);
        }
    }
    return panels;
}

const Curve& curveOf(const Panels& panels, const std::string& panel, const std::string& name)
{
    const auto found = panels.find(panel);
    if (found == panels.end() || found->second.count(name) == 0)
    {
        std::cerr << "reference.py wrote no curve '" << name << "' in '" << panel << "'\n";
        std::exit(1);
    }
    return found->second.at(name);
}

void plot(std::ofstream& out, const std::string& title, const std::string& labelx, const std::string& labely,
          const std::string& options = "")
{
    out << "@New plot: title=\"" << title << "\" labelx=\"" << labelx << "\" labely=\"" << labely << "\" " << options
        << "\n";
}

void curve(std::ofstream& out, const std::string& name, const Curve& points)
{
    out << "#" << name << "\n";
    for (const auto& [x, y] : points)
    {
        out << x << " " << y << "\n";
    }
}

/// The circuit's small signal gain in dB (volts out per volt in) at the frequencies of the reference curve, from the
/// response to a small impulse.
Curve response(const size_t factor, const Pots& pots, const Curve& frequencies)
{
    constexpr float impulse{1e-5f};
    std::vector<float> x(static_cast<size_t>(3.0 * c_fs), 0.0f);
    x[0] = impulse;
    x = factor == 4 ? render(pots, x) : renderChain(factor, pots, x);
    Curve result;
    for (const auto& point : frequencies)
    {
        const Complex step = std::polar(1.0, -2.0 * c_pi * point.first / c_fs);
        Complex w{1.0, 0.0};
        Complex sum{};
        for (const float v : x)
        {
            sum += static_cast<double>(v) * w;
            w *= step;
        }
        result.emplace_back(point.first, db(std::abs(sum) / impulse * Pedal::c_outputVolts));
    }
    return result;
}

Curve difference(const Curve& a, const Curve& b)
{
    Curve result;
    for (size_t i = 0; i < a.size(); ++i)
    {
        result.emplace_back(a[i].first, a[i].second - b[i].second);
    }
    return result;
}

double largestUpTo(const Curve& c, const double hz)
{
    double largest = 0.0;
    for (const auto& [x, y] : c)
    {
        if (x <= hz)
        {
            largest = std::max(largest, std::abs(y));
        }
    }
    return largest;
}

void responseChart(const std::string& dir, const Panels& reference, std::ofstream& summary)
{
    std::ofstream out(dir + "/jd_pedal_response.txt");
    struct Set
    {
        std::string label;
        std::string panel;
        std::vector<std::pair<std::string, Pots>> settings;
    };
    const std::vector<Set> sets{{"Gain",
                                 "Small signal, Treble and Output mid, anchored",
                                 {{"gain 0", {0, 5, 5}},
                                  {"gain 0.25", {2.5f, 5, 5}},
                                  {"gain 0.5", {5, 5, 5}},
                                  {"gain 0.75", {7.5f, 5, 5}},
                                  {"gain 1", {10, 5, 5}}}},
                                {"Treble",
                                 "Treble, Gain and Output mid, anchored",
                                 {{"treble 0", {5, 0, 5}}, {"treble 0.5", {5, 5, 5}}, {"treble 1", {5, 10, 5}}}}};
    const std::string options = "logx=true hzticks=true";
    for (const Set& set : sets)
    {
        std::vector<std::pair<std::string, Curve>> pedal;
        std::vector<std::pair<std::string, Curve>> error;
        for (const auto& [name, pots] : set.settings)
        {
            const Curve& theory = curveOf(reference, set.panel, name);
            pedal.emplace_back(name, response(4, pots, theory));
            error.emplace_back(name, difference(pedal.back().second, theory));
            summary << "response, " << name << ": pedal minus reference up to 1 / 4 / 8 / 16 kHz at most "
                    << largestUpTo(error.back().second, 1000.0) << " / " << largestUpTo(error.back().second, 4000.0)
                    << " / " << largestUpTo(error.back().second, 8000.0) << " / "
                    << largestUpTo(error.back().second, 16000.0) << " dB\n";
        }
        // the pedal's gain: c_outputVolts below the circuit's
        plot(out, "Pedal at 48 kHz, " + set.label, "frequency (Hz)", "dB", options + " miny=-20 maxy=60");
        for (const auto& [name, points] : pedal)
        {
            Curve shifted = points;
            for (auto& point : shifted)
            {
                point.second -= db(Pedal::c_outputVolts);
            }
            curve(out, name, shifted);
        }
        plot(out, "Pedal minus reference, " + set.label, "frequency (Hz)", "dB",
             options + " miny=-4 maxy=1 legendpos=\"lower left\"");
        for (const auto& [name, points] : error)
        {
            curve(out, name, points);
        }
    }
    summary << "\n";
}

void waveformChart(const std::string& dir, const Panels& reference, std::ofstream& summary)
{
    std::ofstream out(dir + "/jd_pedal_waveforms.txt");
    constexpr double hz{1000.0};
    constexpr size_t period{48};
    // as reference.py: the last two cycles of 80 ms from rest, so that both carry the same slow transient
    constexpr size_t first{78 * period};
    for (const double volts : {0.1, 0.5})
    {
        for (const auto& [name, gain] :
             std::vector<std::pair<std::string, float>>{{"gain 0", 0.0f}, {"gain 0.5", 5.0f}, {"gain 1", 10.0f}})
        {
            std::ostringstream panel;
            panel << "1 kHz " << volts << " V, anchored, Treble and Output mid";
            const Curve& theory = curveOf(reference, panel.str(), name);
            const auto y = render({gain, 5, 5}, sine(hz, volts, first + 3 * period));
            Curve pedal;
            double error = 0.0;
            double power = 0.0;
            for (size_t n = 0; n < 2 * period; ++n)
            {
                const double value = y[first + Pedal::c_latencySamples + n] * Pedal::c_outputVolts;
                pedal.emplace_back(1e3 * static_cast<double>(n) / c_fs, value);
                // reference.py stores every fourth sample of 768 kHz: four of them per sample of 48 kHz
                const double expected = theory[4 * n].second;
                error += (value - expected) * (value - expected);
                power += expected * expected;
            }
            std::ostringstream title;
            title << volts << " V, " << name;
            plot(out, title.str(), "time (ms)", "volts");
            curve(out, "reference", theory);
            curve(out, "pedal", pedal);
            summary << "waveform, " << volts << " V, " << name << ": difference to the reference "
                    << 10.0 * std::log10(error / power) << " dB\n";
        }
    }
    summary << "\n";
}

void harmonicsChart(const std::string& dir, std::ofstream& summary)
{
    std::ofstream out(dir + "/jd_harmonics.txt");
    double largestEven = -300.0;
    for (const double hz : {200.0, 1000.0})
    {
        std::array<Curve, 5> harmonics;
        for (int step = 0; step <= 40; ++step)
        {
            const float gain = static_cast<float>(step) / 4.0f;
            const auto y = render({gain, 5, 5}, sine(hz, 0.2, static_cast<size_t>(2.0 * c_fs)));
            const size_t length = 4800;
            for (size_t i = 0; i < harmonics.size(); ++i)
            {
                const double level = db(amplitudeAt(y, static_cast<double>(2 * i + 1) * hz, length));
                harmonics[i].emplace_back(gain, level);
            }
            const double fundamental = amplitudeAt(y, hz, length);
            largestEven = std::max(largestEven, db(amplitudeAt(y, 2.0 * hz, length) / fundamental));
        }
        std::ostringstream title;
        title << "Odd harmonics of a " << hz << " Hz sine, 0.2 V, Treble and Output mid";
        plot(out, title.str(), "Gain", "dBFS", "miny=-80 maxy=60 legendpos=\"upper left\"");
        for (size_t i = 0; i < harmonics.size(); ++i)
        {
            curve(out, "harmonic " + std::to_string(2 * i + 1), harmonics[i]);
        }
    }
    summary << "harmonics: the second is at most " << largestEven << " dB under the fundamental\n\n";
}

/// Everything from 30 Hz to 20 kHz that is not a harmonic of the sine of odd bin k, in dB under the fundamental. Above
/// 20 kHz lies the transition of the half-band filters, which fold around Nyquist by design.
double aliasDb(const size_t factor, const Pots& pots, const size_t k, const double volts)
{
    constexpr size_t size{65536};
    constexpr size_t settle{2 * size};
    const double hz = static_cast<double>(k) * c_fs / static_cast<double>(size);
    const auto y = renderChain(factor, pots, sine(hz, volts, settle + size));
    std::vector<Complex> spectrum(y.begin() + static_cast<std::ptrdiff_t>(settle), y.end());
    fft(spectrum);
    const size_t lowest = static_cast<size_t>(30.0 * size / c_fs) + 1;
    const size_t highest = static_cast<size_t>(20000.0 * size / c_fs);
    double alias = 0.0;
    for (size_t bin = lowest; bin <= highest; ++bin)
    {
        if (bin % k != 0)
        {
            alias += std::norm(spectrum[bin]);
        }
    }
    return 10.0 * std::log10(alias / std::norm(spectrum[k]) + 1e-30);
}

void aliasingChart(const std::string& dir, std::ofstream& summary)
{
    std::ofstream out(dir + "/jd_aliasing.txt");
    struct Case
    {
        std::string title;
        Pots pots;
        double volts;
    };
    const std::vector<Case> cases{{"0.2 V, default knobs", {5, 5, 5}, 0.2},
                                  {"0.2 V, Gain 10", {10, 5, 5}, 0.2},
                                  {"0.2 V, Gain and Treble 10", {10, 10, 5}, 0.2},
                                  {"1 V, Gain and Treble 10", {10, 10, 5}, 1.0}};
    const std::vector<double> frequencies{110,  196,  330,  440,  660,  880,  1047, 1319,
                                          1760, 2500, 3500, 5000, 6500, 8000, 10000};
    for (const Case& c : cases)
    {
        plot(out, "Aliasing, " + c.title, "sine frequency (Hz)", "dB under the fundamental",
             "logx=true hzticks=true miny=-120 maxy=0");
        for (const size_t factor : {1u, 2u, 4u})
        {
            Curve points;
            double guitar = -300.0;
            double all = -300.0;
            for (const double wanted : frequencies)
            {
                const size_t k = static_cast<size_t>(wanted * 65536.0 / c_fs) | 1u;
                const double level = aliasDb(factor, c.pots, k, c.volts);
                points.emplace_back(static_cast<double>(k) * c_fs / 65536.0, level);
                all = std::max(all, level);
                if (wanted <= 1319.0)
                {
                    guitar = std::max(guitar, level);
                }
            }
            curve(out, std::to_string(factor) + "x", points);
            summary << "aliasing, " << c.title << ", " << factor << "x: at most " << guitar
                    << " dB for fundamentals to 1319 Hz, " << all << " dB to 10 kHz\n";
        }
    }
    summary << "\n";
}

void oversamplingCost(const std::string& dir, const Panels& reference, std::ofstream& summary)
{
    // the replica at 4x is the pedal
    const Pots pots{7, 6, 5};
    const auto input = sine(523.0, 0.4, static_cast<size_t>(c_fs));
    const auto pedal = render(pots, input);
    const auto replica = renderChain(4, pots, input);
    double largest = 0.0;
    for (size_t n = 0; n < pedal.size(); ++n)
    {
        largest = std::max(largest, static_cast<double>(std::abs(pedal[n] - replica[n])));
    }
    summary << "replica at 4x against the pedal: largest difference " << largest << "\n";

    std::array<double, 3> seconds{};
    const std::array<size_t, 3> factors{1, 2, 4};
    const auto longInput = sine(220.0, 0.3, static_cast<size_t>(10.0 * c_fs));
    for (size_t i = 0; i < factors.size(); ++i)
    {
        seconds[i] = 1e9;
        for (int run = 0; run < 3; ++run)
        {
            const auto start = std::chrono::steady_clock::now();
            const auto y = renderChain(factors[i], {}, longInput);
            const std::chrono::duration<double> taken = std::chrono::steady_clock::now() - start;
            seconds[i] = std::min(seconds[i], taken.count() + (peakOf(y) > 1e9 ? 1.0 : 0.0));
        }
    }
    summary << "cost against 4x: 1x " << seconds[0] / seconds[2] << ", 2x " << seconds[1] / seconds[2] << "\n";

    std::ofstream out(dir + "/jd_oversampling.txt");
    const Curve& theory = curveOf(reference, "Small signal, Treble and Output mid, anchored", "gain 1");
    plot(out, "Pedal minus reference at Gain 10", "frequency (Hz)", "dB", "logx=true hzticks=true miny=-5 maxy=1");
    for (const size_t factor : {1u, 2u, 4u})
    {
        const Curve error = difference(response(factor, {10, 5, 5}, theory), theory);
        curve(out, std::to_string(factor) + "x", error);
        summary << "response at Gain 10, " << factor << "x: off by at most " << largestUpTo(error, 8000.0)
                << " dB up to 8 kHz, " << largestUpTo(error, 16000.0) << " dB up to 16 kHz\n";
    }
    summary << "\n";
}

void levelChart(const std::string& dir, std::ofstream& summary)
{
    std::ofstream out(dir + "/jd_level.txt");
    plot(out, "Peak output of a full scale sine", "sine frequency (Hz)", "dBFS", "logx=true hzticks=true maxy=30");
    const std::vector<std::pair<std::string, Pots>> settings{
        {"default knobs", {5, 5, 5}}, {"Gain 0, Treble and Output 10", {0, 10, 10}}, {"all 10", {10, 10, 10}}};
    for (const auto& [name, pots] : settings)
    {
        Curve points;
        double loudest = 0.0;
        for (int i = 0; i <= 45; ++i)
        {
            const double hz = 30.0 * std::pow(16000.0 / 30.0, i / 45.0);
            const double peak = peakOf(render(pots, sine(hz, 1.0, static_cast<size_t>(0.5 * c_fs))));
            points.emplace_back(hz, db(peak));
            loudest = std::max(loudest, peak);
        }
        curve(out, name, points);
        summary << "level, " << name << ": a full scale sine peaks at most at " << db(loudest) << " dBFS\n";
    }

    plot(out, "440 Hz sine: output against input, Output and Treble mid", "input (dBFS peak)", "output (dBFS peak)",
         "miny=-60 maxy=15");
    Curve bypass;
    for (int level = -60; level <= 0; level += 3)
    {
        bypass.emplace_back(level, level);
    }
    curve(out, "bypass", bypass);
    for (const float gain : {0.0f, 5.0f, 10.0f})
    {
        Curve points;
        for (int level = -60; level <= 0; level += 3)
        {
            const double amplitude = std::pow(10.0, level / 20.0);
            const auto y = render({gain, 5, 5}, sine(440.0, amplitude, static_cast<size_t>(c_fs)));
            points.emplace_back(level, db(peakOf(y, y.size() / 2)));
        }
        std::ostringstream name;
        name << "gain " << gain;
        curve(out, name.str(), points);
    }

    // the table of docs/plugins/jaysdrive.md
    for (const float output : {5.0f, 10.0f})
    {
        for (const double level : {-26.0, -14.0})
        {
            summary << "level, 440 Hz at " << level << " dBFS peak, Output " << output
                    << ": against bypass at Gain 0 / 5 / 10";
            for (const float gain : {0.0f, 5.0f, 10.0f})
            {
                const auto y =
                    render({gain, 5, output}, sine(440.0, std::pow(10.0, level / 20.0), static_cast<size_t>(c_fs)));
                summary << " " << db(peakOf(y, y.size() / 2)) - level;
            }
            summary << " dB\n";
        }
    }

    // far over full scale the output stays finite and at the circuit's limits
    const auto hot = render({10, 10, 10}, sine(220.0, 30.0, static_cast<size_t>(c_fs)));
    summary << "level, 30 times full scale at all 10: peak " << peakOf(hot) * Pedal::c_outputVolts << " V\n";

    for (const double rate : {44100.0, 48000.0, 96000.0})
    {
        const auto y = render({5, 5, 5}, sine(1000.0, 0.001, static_cast<size_t>(2.0 * rate), rate), rate);
        summary << "level, 1 kHz small signal at " << rate << " Hz: " << db(peakOf(y, y.size() / 2) / 0.001) << " dB\n";
    }
}
/// The clipper's port resistance at 192 kHz, as JaysDriveBench prints it.
constexpr double c_clipperOhm{950.0};

/// The v with v + ohm i(v) = p by bisection with the math library.
double root(const jp::DiodePair& pair, const double p, const double ohm)
{
    double low = std::min(0.0, p);
    double high = std::max(0.0, p);
    for (int i = 0; i < 100; ++i)
    {
        const double mid = 0.5 * (low + high);
        double current = 0.0;
        double conductance = 0.0;
        pair.evaluate(mid, current, conductance);
        (mid + ohm * current - p > 0.0 ? high : low) = mid;
    }
    return 0.5 * (low + high);
}

/// The largest distance from the root for open circuit voltages between low and high of both signs, visited as a rising
/// sweep (an iterative solve starts next to the root, as in audio) and again in jumps (it starts far from it).
template <typename Port, typename Law>
double solveError(const Law& law, const double low, const double high, const double ohm, const int points)
{
    constexpr int jump{211}; // prime to every number of points used
    const jp::DiodePair exact = jp::JaysDriveValues{}.diodes;
    double worst = 1e-17;
    for (const int stride : {1, jump})
    {
        for (const double sign : {1.0, -1.0})
        {
            Port port;
            for (int k = 0; k < points; ++k)
            {
                const int n = static_cast<int>(static_cast<long>(k) * stride % points);
                const double p = sign * low * std::pow(high / low, static_cast<double>(n) / (points - 1));
                static_cast<void>(port.solve(law, p, ohm));
                worst = std::max(worst, std::abs(port.volts() - root(exact, p, ohm)));
            }
        }
    }
    return worst;
}

struct Solve
{
    std::string name;
    double (*error)(double low, double high, double ohm, int points);
};

template <typename Port, typename Math>
double errorOf(const double low, const double high, const double ohm, const int points)
{
    const jp::DiodePair today = jp::JaysDriveValues{}.diodes;
    const jp::BasicDiodePair<Math> pair{today.forward, today.backward};
    return solveError<Port>(pair, low, high, ohm, points);
}

void diodeSolveChart(const std::string& dir, std::ofstream& summary)
{
    std::ofstream out(dir + "/jd_diode_solve.txt");
    using Fewer = jp::BasicDiodePort<jp::NewtonFewerSteps>;
    const std::vector<Solve> solves{{"today", &errorOf<jp::DiodePort, jp::LibmMath>},
                                    {"B polynomial exp", &errorOf<jp::DiodePort, jp::PolynomialMath>},
                                    {"C table exp", &errorOf<jp::DiodePort, jp::TableMath>},
                                    {"D closed form", &errorOf<jp::DiodeClosedForm, jp::LibmMath>},
                                    {"B + E fewer steps", &errorOf<Fewer, jp::PolynomialMath>},
                                    {"C + E fewer steps", &errorOf<Fewer, jp::TableMath>}};
    plot(out, "Diode solve at 950 ohm", "open circuit voltage (V)", "distance from the root (V)",
         "logx=true logy=true miny=1e-17 maxy=1e-2");
    constexpr double step{1.2589254117941673}; // ten points a decade
    for (const Solve& solve : solves)
    {
        Curve points;
        for (double p = 1e-4; p < 10.0; p *= step)
        {
            points.emplace_back(p, solve.error(p, p * step, c_clipperOhm, 400));
        }
        curve(out, solve.name, points);
        summary << "diode solve, " << solve.name << ": at 950 ohm at most "
                << solve.error(1e-6, 10.0, c_clipperOhm, 20000) << " V from the root\n";
    }
    plot(out, "Diode solve over the port resistance, 0.1 mV to 10 V", "port resistance (ohm)",
         "distance from the root (V)", "logx=true logy=true miny=1e-17 maxy=1e3");
    for (const Solve& solve : solves)
    {
        Curve points;
        for (double ohm = 10.0; ohm < 1.1e6; ohm *= 1.7782794100389228)
        {
            points.emplace_back(ohm, solve.error(1e-4, 10.0, ohm, 2000));
        }
        curve(out, solve.name, points);
    }
    summary << "\n";
}
}

int main(int argc, char** argv)
{
    if (argc < 2)
    {
        std::cerr << "usage: " << argv[0] << " OUTDIR\n";
        return 1;
    }
    const std::string dir{argv[1]};
    std::ofstream summary(dir + "/summary_pedal.txt");
    const Panels responses = readPanels(dir + "/jd_response.txt");
    const Panels waveforms = readPanels(dir + "/jd_waveforms.txt");
    responseChart(dir, responses, summary);
    waveformChart(dir, waveforms, summary);
    harmonicsChart(dir, summary);
    aliasingChart(dir, summary);
    oversamplingCost(dir, responses, summary);
    levelChart(dir, summary);
    diodeSolveChart(dir, summary);
    return 0;
}
