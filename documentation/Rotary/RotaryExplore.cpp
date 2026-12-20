// Charts of the rotary speaker blocks (dsp/Modulation/RotorMotor.h, RotaryHorn.h, RotaryDrum.h) for
// documentation/Rotary: the speeds over a switch from slow to fast to stop, the same with the ramp curve, an aligned
// stop, the delay and gain of the horn over one turn, the pitch deviation against radius * 2 pi * f / c, the horn's
// angle filter and reflections, the drum's Doppler, and the sum of horn and drum behind the crossover. Writes
// documentation/Plot/PyConPlot.py text files and summary.txt into the directory given as first argument.

#include <algorithm>
#include <cmath>
#include <complex>
#include <cstddef>
#include <fstream>
#include <iomanip>
#include <iostream>
#include <string>
#include <tuple>
#include <vector>

#include "dsp/Filters/LinkwitzRileySplit.h"
#include "dsp/Modulation/RotaryDrum.h"
#include "dsp/Modulation/RotaryHorn.h"
#include "dsp/Modulation/RotorMotor.h"

namespace
{
using Mode = jp::RotorMotor::Mode;
constexpr double c_fs{48000.0};
constexpr double c_pi{3.14159265358979323846};

jp::RotorMotor rotor(const bool drum)
{
    jp::RotorMotor m;
    m.setSampleRate(static_cast<float>(c_fs));
    m.setSlowHz(drum ? 0.67f : 0.8f);
    m.setFastHz(drum ? 5.7f : 6.7f);
    m.setAccelSeconds(drum ? 6.f : 1.2f);
    m.setBrakeSeconds(drum ? 7.f : 1.8f);
    m.reset();
    return m;
}

void writeSpeeds(const std::string& dir)
{
    std::ofstream file(dir + "/rotor_speed.txt");
    file << "@New plot: title=\"slow, fast at 1 s, stop at 9 s\" labelx=\"s\" labely=\"Hz\"\n";
    for (const bool drum : {false, true})
    {
        file << (drum ? "#drum\n" : "#horn\n");
        auto m = rotor(drum);
        for (size_t i = 0; i < 17 * 48000; ++i)
        {
            if (i == 48000)
            {
                m.setMode(Mode::Fast);
            }
            if (i == 9 * 48000)
            {
                m.setMode(Mode::Stop);
            }
            std::ignore = m.step();
            if (i % 480 == 0)
            {
                file << static_cast<double>(i) / c_fs << " " << m.speedHz() << "\n";
            }
        }
    }
}

/// Slow, fast at 1 s, stop at 9 s for the horn with the ramp curve at 0, 0.5 and 1.
void writeCurve(const std::string& dir, std::ofstream& summary)
{
    std::ofstream file(dir + "/rotor_curve.txt");
    file << "@New plot: title=\"horn, rest to fast at 1 s, to rest at 6 s\" labelx=\"s\" labely=\"Hz\"\n";
    for (const float curve : {0.f, 0.5f, 1.f})
    {
        auto m = rotor(false);
        m.setMode(Mode::Stop);
        m.reset();
        m.setCurve(curve);
        file << "#curve " << curve << "\n";
        double reachedAt = 0.0;
        for (size_t i = 0; i < 10 * 48000; ++i)
        {
            if (i == 48000)
            {
                m.setMode(Mode::Fast);
            }
            if (i == 6 * 48000)
            {
                m.setMode(Mode::Stop);
            }
            std::ignore = m.step();
            if (reachedAt == 0.0 && i > 48000 && m.speedHz() >= 0.99f * 6.7f)
            {
                reachedAt = static_cast<double>(i - 48000) / c_fs;
            }
            if (i % 480 == 0)
            {
                file << static_cast<double>(i) / c_fs << " " << m.speedHz() << "\n";
            }
        }
        summary << "ramp curve " << curve << ": horn at 99 percent of fast after " << reachedAt << " s\n";
    }
}

void writeAlignedStop(const std::string& dir, std::ofstream& summary)
{
    std::ofstream file(dir + "/rotor_stop.txt");
    std::string speeds = "@New plot: title=\"aligned stop from fast, stop angle 90 degrees: speed\" labelx=\"s\" "
                         "labely=\"Hz\"\n";
    std::string angles = "@New plot: title=\"angle\" labelx=\"s\" labely=\"degrees\"\n";
    for (const bool drum : {false, true})
    {
        auto m = rotor(drum);
        m.setMode(Mode::Fast);
        m.reset();
        m.setStopAligned(true);
        m.setStopAngle(0.25f);
        m.setMode(Mode::Stop);
        speeds += drum ? "#drum\n" : "#horn\n";
        angles += drum ? "#drum\n" : "#horn\n";
        size_t i = 0;
        for (; i < 30 * 48000 && !(i > 0 && m.isAtRest()); ++i)
        {
            std::ignore = m.step();
            if (i % 480 == 0 || m.isAtRest())
            {
                const std::string t = std::to_string(static_cast<double>(i) / c_fs);
                speeds += t + " " + std::to_string(m.speedHz()) + "\n";
                angles += t + " " + std::to_string(360.f * m.angle()) + "\n";
            }
        }
        summary << (drum ? "drum" : "horn") << " aligned stop from fast: rests after " << static_cast<double>(i) / c_fs
                << " s at " << 360.f * m.angle() << " degrees\n";
    }
    file << speeds << angles;
}

void writeHorn(const std::string& dir)
{
    std::ofstream file(dir + "/horn_turn.txt");
    const float swing = 0.15f / jp::RotaryMics::c_speedOfSound;
    const double base = static_cast<double>(jp::RotaryMics::baseDelaySamples(static_cast<float>(c_fs))) / c_fs;
    for (const bool gainChart : {false, true})
    {
        file << "@New plot: title=\""
             << (gainChart ? "gain over one turn, depth 0.5" : "delay over one turn, radius 0.15 m")
             << "\" labelx=\"rotor angle in degrees\" labely=\"" << (gainChart ? "gain" : "ms") << "\"\n";
        for (const float phi : {-0.125f, 0.125f})
        {
            file << (phi < 0.f ? "#left mic\n" : "#right mic\n");
            for (int degrees = 0; degrees <= 360; degrees += 2)
            {
                const float facing = jp::RotaryMics::facing(static_cast<float>(degrees) / 360.f, phi);
                const double value = gainChart ? 1.0 - 0.25 * (1.0 - static_cast<double>(facing))
                                               : 1000.0 * (base - static_cast<double>(swing * facing));
                file << degrees << " " << value << "\n";
            }
        }
    }
}

/// The frequency of a tone through a turning horn, from each period between two rising zero crossings.
void writeDoppler(const std::string& dir, std::ofstream& summary)
{
    std::ofstream file(dir + "/horn_doppler.txt");
    file << "@New plot: title=\"2 kHz through the horn at 6.7 Hz, radius 0.15 m\" labelx=\"s\" labely=\"Hz\"\n";
    jp::RotaryHorn horn;
    horn.setRadius(0.15f);
    horn.setDepth(0.f);
    horn.setMicAngle(0.f);
    horn.setCrosstalk(0.f);
    horn.setSampleRate(static_cast<float>(c_fs));
    const double rotorHz = 6.7;
    const double tone = 2000.0;
    const double expected = tone * 0.15 * 2.0 * c_pi * rotorHz / jp::RotaryMics::c_speedOfSound;
    const double base = static_cast<double>(jp::RotaryMics::baseDelaySamples(static_cast<float>(c_fs))) / c_fs;
    std::vector<double> out;
    for (size_t i = 0; i < 24000; ++i)
    {
        const double turns = rotorHz * static_cast<double>(i) / c_fs;
        const auto in = static_cast<float>(std::sin(2.0 * c_pi * tone * static_cast<double>(i) / c_fs));
        out.push_back(horn.step(in, static_cast<float>(turns - std::floor(turns))).left);
    }
    std::string theory = "#theory\n";
    file << "#measured\n";
    double previous = -1.0;
    double lowest = 1e9;
    double highest = 0.0;
    for (size_t i = 200; i < out.size(); ++i)
    {
        if (out[i - 1] < 0.0 && out[i] >= 0.0)
        {
            const double crossing = static_cast<double>(i - 1) + out[i - 1] / (out[i - 1] - out[i]);
            if (previous >= 0.0)
            {
                const double hz = c_fs / (crossing - previous);
                const double t = 0.5 * (crossing + previous) / c_fs;
                lowest = std::min(lowest, hz);
                highest = std::max(highest, hz);
                file << t << " " << hz << "\n";
                // delay = base - (r / c) cos(w t): the read rate is 1 - d delay / dt = 1 - (r / c) w sin(w t)
                theory += std::to_string(t) + " " +
                          std::to_string(tone - expected * std::sin(2.0 * c_pi * rotorHz * t)) + "\n";
            }
            previous = crossing;
        }
    }
    file << theory;
    summary << "base delay " << 1000.0 * base << " ms\n";
    summary << "pitch deviation at 2 kHz: measured +-" << 0.5 * (highest - lowest) << " Hz, theory +-" << expected
            << " Hz\n";
}

/// Magnitude in dB of an impulse response at hz.
double magnitudeDb(const std::vector<double>& response, const double hz)
{
    const auto turn = std::polar(1.0, -2.0 * c_pi * hz / c_fs);
    std::complex<double> phasor{1.0, 0.0};
    std::complex<double> sum{};
    for (const double v : response)
    {
        sum += v * phasor;
        phasor *= turn;
    }
    return 20.0 * std::log10(std::max(std::abs(sum), 1e-6));
}

/// The horn's left mic at rest: its impulse response at the angle theta.
std::vector<double> hornResponse(const float amount, const float reflections, const float theta, const size_t length)
{
    jp::RotaryHorn horn;
    horn.setRadius(0.15f);
    horn.setDepth(0.5f);
    horn.setMicAngle(90.f);
    horn.setCrosstalk(0.f);
    horn.setAngleFilter(amount);
    horn.setReflections(reflections);
    horn.setSampleRate(static_cast<float>(c_fs));
    std::vector<double> response;
    for (size_t i = 0; i < length; ++i)
    {
        response.push_back(static_cast<double>(horn.step(i == 0 ? 1.f : 0.f, theta).left));
    }
    return response;
}

/// Level against frequency of the left mic, facing it and turned directly away, with the angle filter at 0, 0.5, 1.
void writeAngleFilter(const std::string& dir, std::ofstream& summary)
{
    std::ofstream file(dir + "/horn_filter.txt");
    file << "@New plot: title=\"angle filter: horn at rest, left mic, relative to the same angle without it\" "
            "logx=true hzticks=true "
            "labelx=\"Hz\" labely=\"dB\"\n";
    const float facing = 0.875f; // the left mic is at -0.125 turns
    const float away = 0.375f;
    for (const auto& [name, amount, theta] : {std::tuple{"facing the mic, any amount", 1.f, facing},
                                              std::tuple{"away, 0.5", 0.5f, away}, std::tuple{"away, 1", 1.f, away}})
    {
        const auto response = hornResponse(amount, 0.f, theta, 4800);
        const auto reference = hornResponse(0.f, 0.f, theta, 4800);
        file << "#" << name << "\n";
        for (double hz = 100.0; hz < 12000.0; hz *= 1.03)
        {
            file << hz << " " << magnitudeDb(response, hz) - magnitudeDb(reference, hz) << "\n";
        }
        if (amount == 1.f && theta == away)
        {
            summary << "angle filter 1, turned away: " << magnitudeDb(response, 200.0) - magnitudeDb(reference, 200.0)
                    << " dB at 200 Hz, " << magnitudeDb(response, 2000.0) - magnitudeDb(reference, 2000.0)
                    << " dB at 2 kHz, " << magnitudeDb(response, 8000.0) - magnitudeDb(reference, 8000.0)
                    << " dB at 8 kHz\n";
        }
    }
}

/// The left mic's level with the reflections off and on: the comb they add.
void writeReflections(const std::string& dir, std::ofstream& summary)
{
    std::ofstream file(dir + "/horn_reflections.txt");
    file << "@New plot: title=\"horn at rest, left mic, depth 0.5, reflections\" logx=true hzticks=true "
            "labelx=\"Hz\" labely=\"dB\"\n";
    for (const auto& [name, reflections, theta] :
         {std::tuple{"off", 0.f, 0.f}, std::tuple{"on, horn at the front", 1.f, 0.f},
          std::tuple{"on, horn away from the mic", 1.f, 0.375f}})
    {
        const auto response = hornResponse(0.f, reflections, theta, 4800);
        file << "#" << name << "\n";
        double highest = -1e9;
        double lowest = 1e9;
        for (double hz = 100.0; hz < 12000.0; hz *= 1.01)
        {
            const double db = magnitudeDb(response, hz);
            file << hz << " " << db << "\n";
            if (hz >= 300.0 && hz <= 6000.0)
            {
                highest = std::max(highest, db);
                lowest = std::min(lowest, db);
            }
        }
        summary << "reflections " << name << ": level between 300 Hz and 6 kHz from " << lowest << " to " << highest
                << " dB\n";
    }
}

/// The frequency of a tone through the turning drum against the Doppler setting.
void writeDrumDoppler(const std::string& dir, std::ofstream& summary)
{
    std::ofstream file(dir + "/drum_doppler.txt");
    file << "@New plot: title=\"1 kHz through the drum at 5.7 Hz: peak pitch deviation\" labelx=\"Doppler setting in "
            "ms\" "
            "labely=\"Hz\"\n";
    const double rotorHz = 5.7;
    const double tone = 1000.0;
    std::string theory = "#theory f 2 pi f_rot swing\n";
    file << "#measured\n";
    double worst = 0.0;
    for (double ms = 0.05; ms <= 0.7501; ms += 0.05)
    {
        jp::RotaryDrum drum;
        drum.setDepth(0.f);
        drum.setMicAngle(0.f);
        drum.setCrosstalk(0.f);
        drum.setDoppler(static_cast<float>(ms));
        drum.setSampleRate(static_cast<float>(c_fs));
        std::vector<double> out;
        for (size_t i = 0; i < 48000; ++i)
        {
            const double turns = rotorHz * static_cast<double>(i) / c_fs;
            const auto in = static_cast<float>(std::sin(2.0 * c_pi * tone * static_cast<double>(i) / c_fs));
            out.push_back(drum.step(in, static_cast<float>(turns - std::floor(turns))).left);
        }
        double previous = -1.0;
        double lowest = 1e9;
        double highest = 0.0;
        for (size_t i = 4800; i < out.size(); ++i)
        {
            if (out[i - 1] < 0.0 && out[i] >= 0.0)
            {
                const double crossing = static_cast<double>(i - 1) + out[i - 1] / (out[i - 1] - out[i]);
                if (previous >= 0.0)
                {
                    const double hz = c_fs / (crossing - previous);
                    lowest = std::min(lowest, hz);
                    highest = std::max(highest, hz);
                }
                previous = crossing;
            }
        }
        const double expected = tone * ms * 1e-3 * 2.0 * c_pi * rotorHz;
        const double measured = 0.5 * (highest - lowest);
        file << ms << " " << measured << "\n";
        theory += std::to_string(ms) + " " + std::to_string(expected) + "\n";
        worst = std::max(worst, std::abs(measured - expected) / expected);
    }
    file << theory;
    summary << "drum Doppler: peak deviation within " << 100.0 * worst
            << " percent of f 2 pi f_rot swing, 0.05 to 0.75 ms\n";
}

/// Level of left mic horn + drum behind the 800 Hz crossover, both rotors at rest at the front, depths 0.
void writeSum(const std::string& dir, std::ofstream& summary)
{
    std::ofstream file(dir + "/band_sum.txt");
    file << "@New plot: title=\"horn + drum at rest behind the 800 Hz split, both at 0 dB\" logx=true hzticks=true "
            "labelx=\"Hz\" labely=\"dB\"\n";
    for (const float radius : {0.05f, 0.15f, 0.3f})
    {
        jp::LinkwitzRileySplit split;
        split.setSampleRate(static_cast<float>(c_fs));
        split.setFrequency(800.f);
        jp::RotaryHorn horn;
        horn.setRadius(radius);
        horn.setDepth(0.f);
        horn.setMicAngle(90.f);
        horn.setCrosstalk(0.f);
        horn.setSampleRate(static_cast<float>(c_fs));
        jp::RotaryDrum drum;
        drum.setDepth(0.f);
        drum.setCrosstalk(0.f);
        drum.setSampleRate(static_cast<float>(c_fs));
        std::vector<double> response;
        for (size_t i = 0; i < 24000; ++i)
        {
            const auto bands = split.step(i == 0 ? 1.f : 0.f);
            response.push_back(static_cast<double>(horn.step(bands.high, 0.f).left + drum.step(bands.low, 0.f).left));
        }
        file << "#radius " << radius << " m\n";
        double deepest = 0.0;
        for (double hz = 100.0; hz < 8000.0; hz *= 1.02)
        {
            const double db = magnitudeDb(response, hz);
            deepest = std::min(deepest, db);
            file << hz << " " << std::max(db, -12.0) << "\n";
        }
        summary << "band sum, radius " << radius << " m: deepest " << deepest << " dB\n";
    }
}

/// The band sum at radius 0.15 m with the drum's Doppler set to the swing that puts the drum's delay where the horn's
/// is, and with the horn's reflections on.
void writeSumVariants(std::ofstream& summary)
{
    for (const auto& [name, drumMs, reflections] :
         {std::tuple{"drum Doppler 0.31 ms", 0.31f, 0.f}, std::tuple{"horn reflections on", 0.f, 1.f}})
    {
        jp::LinkwitzRileySplit split;
        split.setSampleRate(static_cast<float>(c_fs));
        split.setFrequency(800.f);
        jp::RotaryHorn horn;
        horn.setRadius(0.15f);
        horn.setDepth(0.f);
        horn.setMicAngle(90.f);
        horn.setCrosstalk(0.f);
        horn.setReflections(reflections);
        horn.setSampleRate(static_cast<float>(c_fs));
        jp::RotaryDrum drum;
        drum.setDepth(0.f);
        drum.setMicAngle(90.f);
        drum.setCrosstalk(0.f);
        drum.setDoppler(drumMs);
        drum.setSampleRate(static_cast<float>(c_fs));
        std::vector<double> response;
        for (size_t i = 0; i < 24000; ++i)
        {
            const auto bands = split.step(i == 0 ? 1.f : 0.f);
            response.push_back(static_cast<double>(horn.step(bands.high, 0.f).left + drum.step(bands.low, 0.f).left));
        }
        double deepest = 0.0;
        for (double hz = 100.0; hz < 8000.0; hz *= 1.02)
        {
            deepest = std::min(deepest, magnitudeDb(response, hz));
        }
        summary << "band sum, radius 0.15 m, " << name << ": deepest " << deepest << " dB\n";
    }
}
}

int main(const int argc, char** argv)
{
    if (argc < 2)
    {
        std::cerr << "usage: RotaryExplore <output directory>\n";
        return 1;
    }
    const std::string dir{argv[1]};
    std::ofstream summary(dir + "/summary.txt");
    summary << std::fixed << std::setprecision(3);
    writeSpeeds(dir);
    writeCurve(dir, summary);
    writeAlignedStop(dir, summary);
    writeHorn(dir);
    writeDoppler(dir, summary);
    writeAngleFilter(dir, summary);
    writeReflections(dir, summary);
    writeDrumDoppler(dir, summary);
    writeSum(dir, summary);
    writeSumVariants(summary);
    return 0;
}
