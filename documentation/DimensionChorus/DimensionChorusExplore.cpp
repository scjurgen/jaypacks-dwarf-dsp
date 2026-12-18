// Charts of jp::DimensionChorus (dsp/Modulation/DimensionChorus.h) for documentation/DimensionChorus: the two tap
// delays, the response against theory (own and cross path, a mono source and its sum), the level a fractional read
// loses, correlation and level over the depth, and the pitch movement. Writes documentation/Plot/PyConPlot.py text
// files and summary.txt into the directory given as first argument. Speed and depth are those of the Jays Twin knobs:
// 0.1 to 4 Hz, geometric, and up to 3 ms.

#include <algorithm>
#include <array>
#include <cmath>
#include <complex>
#include <cstddef>
#include <fstream>
#include <iomanip>
#include <iostream>
#include <string>
#include <vector>

#include "dsp/Modulation/DimensionChorus.h"
#include "dsp/Numbers/Random.h"

namespace
{
constexpr double c_fs{48000.0};
constexpr double c_twoPi{6.283185307179586476925286766559};

float speedHz(const double knob)
{
    return static_cast<float>(0.1 * std::pow(40.0, knob / 10.0));
}

float depthMs(const double knob)
{
    return static_cast<float>(0.3 * knob);
}

jp::DimensionChorus make(const float speed, const float depth)
{
    jp::DimensionChorus chorus(static_cast<float>(c_fs));
    chorus.setSpeedHz(speed);
    chorus.setDepthMs(depth);
    return chorus;
}

double toDb(const double gain)
{
    return 20.0 * std::log10(std::max(gain, 1e-9));
}

void writeTaps(const std::string& dir)
{
    std::ofstream file(dir + "/dc_taps.txt");
    file << "@New plot: title=\"tap delay in ms over s, Speed 5 and Depth 5\"\n";
    for (const size_t tap : {0u, 1u})
    {
        auto chorus = make(speedHz(5), depthMs(5));
        file << (tap == 0 ? "#left\n" : "#right\n");
        for (size_t n = 0; n < static_cast<size_t>(8 * c_fs); ++n)
        {
            static_cast<void>(chorus.step(0.f, 0.f));
            if (n % 480 == 0)
            {
                file << static_cast<double>(n) / c_fs << " " << chorus.getTapDelayMs(tap) << "\n";
            }
        }
    }
}

struct Impulse
{
    std::vector<double> left;
    std::vector<double> right;
};

/// Impulse response with the delays at rest (speed 0, at 9 and 14 ms), into the left input or into both.
Impulse impulse(jp::DimensionChorus chorus, const bool both)
{
    Impulse out;
    for (size_t n = 0; n < 4800; ++n)
    {
        const float x = n == 0 ? 1.f : 0.f;
        const auto [l, r] = chorus.step(x, both ? x : 0.f);
        out.left.push_back(l);
        out.right.push_back(r);
    }
    return out;
}

std::complex<double> transform(const std::vector<double>& x, const double hz)
{
    std::complex<double> sum{};
    for (size_t n = 0; n < x.size(); ++n)
    {
        sum += x[n] * std::polar(1.0, -c_twoPi * hz * static_cast<double>(n) / c_fs);
    }
    return sum;
}

void writeResponse(const std::string& dir, std::ofstream& summary)
{
    std::ofstream file(dir + "/dc_response.txt");
    const Impulse one = impulse(make(0.f, 1.f), false);
    const Impulse mono = impulse(make(0.f, 1.f), true);
    const double pole = jp::onePoleLowpassPole(jp::DimensionChorus::c_highpassHz, static_cast<float>(c_fs));
    const double gain = std::pow(10.0, jp::DimensionChorus::c_wetGainDb / 20.0);
    const std::array<std::string, 5> names{"left input, left output", "left input, right output (cross)",
                                           "mono source, left", "mono source, right", "mono source, sum (L+R)/2"};
    double worst = 0.0;
    for (size_t chart = 0; chart < names.size(); ++chart)
    {
        file << "@New plot: title=\"" << names[chart] << ": dB over Hz, delays at rest at 9 and 14 ms\" miny=-30 "
             << "maxy=10\n";
        std::string measured = "#measured\n";
        std::string theory = "#theory\n";
        for (int hz = 10; hz <= 1500; hz += 2)
        {
            const auto g = std::complex<double>(gain);
            const auto hp = jp::onePoleHighpassResponse(pole, hz, c_fs);
            const auto a = std::polar(1.0, -c_twoPi * hz * 0.009);
            const auto b = std::polar(1.0, -c_twoPi * hz * 0.014);
            const auto left = transform(mono.left, hz);
            const auto right = transform(mono.right, hz);
            const std::array<std::complex<double>, 5> is{transform(one.left, hz), transform(one.right, hz), left, right,
                                                         0.5 * (left + right)};
            const std::array<std::complex<double>, 5> wanted{1.0 + g * a, -g * hp * a, 1.0 + g * (a - hp * b),
                                                             1.0 + g * (b - hp * a),
                                                             1.0 + 0.5 * g * (1.0 - hp) * (a + b)};
            measured += std::to_string(hz) + " " + std::to_string(toDb(std::abs(is[chart]))) + "\n";
            theory += std::to_string(hz) + " " + std::to_string(toDb(std::abs(wanted[chart]))) + "\n";
            worst = std::max(worst, std::abs(is[chart] - wanted[chart]));
        }
        file << measured << theory;
    }
    summary << "Response against theory, 10 Hz to 1.5 kHz: largest difference " << std::setprecision(5) << worst
            << std::setprecision(1) << " (linear gain)\n";
}

void writeInterpolation(const std::string& dir, std::ofstream& summary)
{
    std::ofstream file(dir + "/dc_interpolation.txt");
    file << "@New plot: title=\"level of a delayed signal in dB over Hz: read on a sample and half way between two\" "
            "miny=-8 maxy=1\n";
    const double gain = std::pow(10.0, jp::DimensionChorus::c_wetGainDb / 20.0);
    for (const bool half : {false, true})
    {
        // 10 samples at this speed leave the left delay half a sample longer than 9 ms
        auto chorus = make(0.f, 3.f);
        if (half)
        {
            chorus.setSpeedHz(static_cast<float>(c_fs * (0.5 / 48.0) / 3.0 / 4.0 / 10.0));
            for (int n = 0; n < 10; ++n)
            {
                static_cast<void>(chorus.step(0.f, 0.f));
            }
            chorus.setSpeedHz(0.f);
        }
        Impulse h = impulse(chorus, false);
        h.left[0] -= 1.0; // the dry part
        file << (half ? "#half_way\n" : "#on_a_sample\n");
        for (int hz = 1000; hz <= 20000; hz += 250)
        {
            const double db = toDb(std::abs(transform(h.left, hz)) / gain);
            file << hz << " " << db << "\n";
            if (half && hz % 5000 == 0)
            {
                summary << "Read half way between samples at " << hz << " Hz: " << db << " dB\n";
            }
        }
    }
}

double correlation(const std::vector<double>& a, const std::vector<double>& b)
{
    double ab = 0.0;
    double aa = 0.0;
    double bb = 0.0;
    for (size_t i = 0; i < a.size(); ++i)
    {
        ab += a[i] * b[i];
        aa += a[i] * a[i];
        bb += b[i] * b[i];
    }
    return ab / std::sqrt(aa * bb);
}

void writeStereo(const std::string& dir, std::ofstream& summary)
{
    std::string correlations;
    std::array<std::string, 3> levels{"#left\n", "#right\n", "#mono_sum\n"};
    for (int step = 0; step <= 40; ++step)
    {
        const double knob = 0.25 * step;
        auto chorus = make(speedHz(5), depthMs(knob));
        jp::Random random(1);
        std::vector<double> in;
        std::array<std::vector<double>, 3> out;
        for (size_t n = 0; n < static_cast<size_t>(20 * c_fs); ++n)
        {
            const float x = 0.5f * random.gaussian();
            const auto [l, r] = chorus.step(x, x);
            in.push_back(x);
            out[0].push_back(l);
            out[1].push_back(r);
            out[2].push_back(0.5 * (static_cast<double>(l) + r));
        }
        const double between = correlation(out[0], out[1]);
        correlations += std::to_string(knob) + " " + std::to_string(between) + "\n";
        double inEnergy = 0.0;
        for (const double v : in)
        {
            inEnergy += v * v;
        }
        std::array<double, 3> db{};
        for (size_t c = 0; c < out.size(); ++c)
        {
            double energy = 0.0;
            for (const double v : out[c])
            {
                energy += v * v;
            }
            db[c] = 10.0 * std::log10(energy / inEnergy);
            levels[c] += std::to_string(knob) + " " + std::to_string(db[c]) + "\n";
        }
        if (knob == 1.0 || knob == 5.0 || knob == 10.0)
        {
            summary << "Mono white noise, Speed 5, Depth " << knob << ": correlation left/right "
                    << std::setprecision(2) << between << ", mono sum with the input " << correlation(out[2], in)
                    << std::setprecision(1) << "; level left " << db[0] << " dB, right " << db[1] << " dB, mono sum "
                    << db[2] << " dB\n";
        }
    }
    std::ofstream file(dir + "/dc_stereo.txt");
    file << "@New plot: title=\"mono white noise: correlation of left and right over Depth\" miny=-1 maxy=1.05\n"
         << "#correlation\n"
         << correlations << "@New plot: title=\"mono white noise: level against the input in dB over Depth\" miny=-3 "
         << "maxy=6\n"
         << levels[0] << levels[1] << levels[2];
}

/// The pitch shift of the two delays, from how fast they move: up on one side, down on the other.
void writePitch(const std::string& dir, std::ofstream& summary)
{
    std::ofstream file(dir + "/dc_pitch.txt");
    for (const bool up : {true, false})
    {
        file << "@New plot: title=\"pitch shift " << (up ? "upwards" : "downwards")
             << " in cent over Speed\" miny=0 maxy=100\n";
        for (const int depth : {2, 5, 10})
        {
            file << "#Depth_" << depth << "\n";
            for (int speed = 0; speed <= 10; ++speed)
            {
                const double slope = 4.0 * speedHz(speed) * depthMs(depth) * 0.001; // of the triangle
                auto chorus = make(speedHz(speed), depthMs(depth));
                static_cast<void>(chorus.step(0.f, 0.f));
                double last = chorus.getTapDelayMs(0);
                double fastest = 0.0;
                // the delay is read over 100 samples against its float steps
                for (size_t n = 1; n <= static_cast<size_t>(11 * c_fs); ++n)
                {
                    static_cast<void>(chorus.step(0.f, 0.f));
                    if (n % 100 == 0)
                    {
                        const double now = chorus.getTapDelayMs(0);
                        const double rate = (now - last) * 0.001 / (100.0 / c_fs);
                        fastest = std::max(fastest, up ? -rate : rate);
                        last = now;
                    }
                }
                const double cents = std::abs(1200.0 * std::log2(1.0 + (up ? fastest : -fastest)));
                file << speed << " " << cents << "\n";
                if (speed % 5 == 0)
                {
                    summary << "Speed " << speed << ", Depth " << depth << (up ? ", up: " : ", down: ") << cents
                            << " cent (triangle's slope " << std::abs(1200.0 * std::log2(1.0 + (up ? slope : -slope)))
                            << ")\n";
                }
            }
        }
    }
}
}

int main(const int argc, char** argv)
{
    if (argc < 2)
    {
        std::cerr << "usage: DimensionChorusExplore <output directory>\n";
        return 1;
    }
    const std::string dir{argv[1]};
    std::ofstream summary(dir + "/summary.txt");
    summary << std::fixed << std::setprecision(1);
    writeTaps(dir);
    writeResponse(dir, summary);
    writeInterpolation(dir, summary);
    writeStereo(dir, summary);
    writePitch(dir, summary);
    return 0;
}
