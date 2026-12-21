// Charts of the particle delay engine (dsp/Delays/ParticleDelay.h) for documentation/Particklelay: the shape of the
// fades against the raised cosine, what the read of a particle does to a tone at other rates (level and everything
// that is not the tone, the interpolator's price), the guard on the path of a request, the constant power pan over
// a life and the loudness of a cloud of random particles over the number of taps. Writes
// documentation/Plot/PyConPlot.py text files and summary.txt into the directory given as argument.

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

#include "dsp/Delays/ParticleDelay.h"
#include "dsp/Numbers/Random.h"
#include "tests/unit/TestHelpers.h"

namespace
{
using jp::ParticleDelay;
using jp::ParticleRequest;
using jp::test::c_pi;
using jp::test::toDb;
constexpr double c_fs{48000.0};
constexpr size_t c_line{768000};
const double c_centre = std::cos(c_pi / 4.0);

// ---- the fades ----

void writeFade(const std::string& dir, std::ofstream& summary)
{
    std::ofstream file(dir + "/pd_fade.txt");
    file << "@New plot: title=\"gain of a particle over its life (fade in 480 and 4800 samples, life 12000)\" miny=0 "
            "maxy=1.05\n";
    double worst = 0.0;
    for (const double fade : {480.0, 4800.0})
    {
        ParticleDelay sut(c_line);
        for (size_t n = 0; n < 20000; ++n)
        {
            (void) sut.process(1.0f);
        }
        ParticleRequest r;
        r.distance = 10000.0;
        r.life = 12000.0;
        r.fadeIn = fade;
        r.fadeOut = fade;
        sut.assign(0, r);
        file << "#fade_" << fade << "\n";
        double worstHere = 0.0;
        for (size_t n = 0; n < 12000; ++n)
        {
            const double gain = static_cast<double>(sut.process(1.0f).left) / c_centre;
            if (n % 20 == 0)
            {
                file << n << " " << gain << "\n";
            }
            double theory = 1.0;
            if (static_cast<double>(n) < fade)
            {
                theory = 0.5 * (1.0 - std::cos(c_pi * static_cast<double>(n) / fade));
            }
            else if (static_cast<double>(n) >= 12000.0 - fade)
            {
                theory = 0.5 * (1.0 - std::cos(c_pi * static_cast<double>(11999 - n) / fade));
            }
            worstHere = std::max(worstHere, std::abs(gain - theory));
        }
        worst = std::max(worst, worstHere);
    }
    summary << "Fade: largest difference between the gain of a particle and the raised cosine, fades of 480 and "
            << "4800 samples: " << worst << "\n";
}

// ---- what the read does to a tone ----

struct ToneResult
{
    bool valid;
    double gainDb;
    double residualDb;
};

/// A sine of inputHz is written into the line and a particle with the rate reads it back, so the output tone is at
/// inputHz * |rate| (not tested above 20 kHz). The result: the level of the tone against the level that should be
/// there, and everything else in the output against the tone.
ToneResult toneThroughRate(const double rate, const double inputHz)
{
    const double outputHz = inputHz * std::abs(rate);
    if (outputHz > 20000.0)
    {
        return {false, 0.0, 0.0};
    }
    constexpr double distance = 100000.37;
    constexpr size_t warm = 160000;
    constexpr uint32_t life = 24000;
    ParticleDelay sut(c_line);
    for (size_t n = 0; n < warm; ++n)
    {
        (void) sut.process(static_cast<float>(std::sin(2.0 * c_pi * inputHz * static_cast<double>(n) / c_fs)));
    }
    ParticleRequest r;
    r.distance = distance;
    r.rate = rate;
    r.life = life;
    r.fadeIn = 64.0;
    r.fadeOut = 64.0;
    const auto plan = sut.assign(0, r);
    std::vector<float> out;
    for (size_t n = 0; n < plan.life; ++n)
    {
        const double t = static_cast<double>(warm + n);
        const auto stereo = sut.process(static_cast<float>(std::sin(2.0 * c_pi * inputHz * t / c_fs)));
        if (n >= 2000 && n < 2000 + 16384)
        {
            out.push_back(stereo.left);
        }
    }
    const auto amplitude = jp::test::toneAmplitude(out, outputHz, c_fs);
    double residual = 0.0;
    double total = 0.0;
    for (size_t n = 0; n < out.size(); ++n)
    {
        const double fit =
            std::real(amplitude * std::polar(1.0, 2.0 * c_pi * outputHz * static_cast<double>(n) / c_fs));
        const double diff = static_cast<double>(out[n]) - fit;
        residual += diff * diff;
        total += fit * fit;
    }
    return {true, toDb(std::abs(amplitude) / c_centre), 10.0 * std::log10(std::max(residual / total, 1e-20))};
}

void writeRate(const std::string& dir, std::ofstream& summary)
{
    std::ofstream file(dir + "/pd_rate.txt");
    const std::array<double, 7> rates{0.5, 0.75, 1.0, 1.5, 3.3, -1.0, -1.5};
    const std::array<double, 10> hz{250.0, 500.0, 1000.0, 2000.0, 4000.0, 6000.0, 8000.0, 12000.0, 16000.0, 20000.0};
    std::vector<std::vector<ToneResult>> results;
    for (const double rate : rates)
    {
        std::vector<ToneResult> row;
        for (const double f : hz)
        {
            row.push_back(toneThroughRate(rate, f));
        }
        results.push_back(row);
    }
    file << "@New plot: title=\"level of the tone in dB against what it should be, over the frequency in Hz that was "
            "written (output tone up to 20 kHz)\" miny=-12 maxy=1 logx=true hzticks=true\n";
    for (size_t i = 0; i < rates.size(); ++i)
    {
        file << "#rate_" << rates[i] << "\n";
        for (size_t k = 0; k < hz.size(); ++k)
        {
            if (results[i][k].valid)
            {
                file << hz[k] << " " << results[i][k].gainDb << "\n";
            }
        }
    }
    file << "@New plot: title=\"everything but the tone in dB against the tone, over the frequency in Hz that was "
            "written\" miny=-150 maxy=0 logx=true hzticks=true\n";
    for (size_t i = 0; i < rates.size(); ++i)
    {
        file << "#rate_" << rates[i] << "\n";
        for (size_t k = 0; k < hz.size(); ++k)
        {
            if (results[i][k].valid)
            {
                file << hz[k] << " " << std::max(results[i][k].residualDb, -149.0) << "\n";
            }
        }
    }
    for (size_t i = 0; i < rates.size(); ++i)
    {
        summary << "Rate " << rates[i] << ", written tone: gain / rest in dB";
        for (const size_t k : {size_t{2}, size_t{4}, size_t{6}, size_t{7}, size_t{9}})
        {
            if (results[i][k].valid)
            {
                summary << "; " << hz[k] << " Hz: " << results[i][k].gainDb << " / " << results[i][k].residualDb;
            }
        }
        summary << "\n";
    }
}

// ---- the guard ----

void writeGuard(const std::string& dir, std::ofstream& summary)
{
    struct Case
    {
        const char* name;
        double distance;
        double rate;
        double life;
    };
    constexpr size_t line = 20000;
    const std::array<Case, 5> cases{{{"1000_rate_3", 1000.0, 3.0, 5000.0},
                                     {"10_rate_4", 10.0, 4.0, 5000.0},
                                     {"19000_rate_-1", 19000.0, -1.0, 5000.0},
                                     {"10000_rate_0.5", 10000.0, 0.5, 5000.0},
                                     {"15000_rate_-4", 15000.0, -4.0, 5000.0}}};
    std::ofstream file(dir + "/pd_guard.txt");
    file << "@New plot: title=\"read distance in samples over the life of a particle, line of 20000 samples\" miny=3 "
            "maxy=30000 logy=true\n";
    for (const Case& c : cases)
    {
        ParticleDelay sut(line);
        ParticleRequest r;
        r.distance = c.distance;
        r.rate = c.rate;
        r.life = c.life;
        const auto plan = sut.assign(0, r);
        file << "#" << c.name << "\n";
        double lowest = 1e9;
        double highest = 0.0;
        for (uint32_t n = 0; n < plan.life; ++n)
        {
            const double d = sut.distance(0);
            lowest = std::min(lowest, d);
            highest = std::max(highest, d);
            if (n % 8 == 0)
            {
                file << n << " " << d << "\n";
            }
            (void) sut.process(0.0f);
        }
        summary << "Guard, distance " << c.distance << " rate " << c.rate << " life " << c.life << ": life "
                << plan.life << ", rate " << plan.rate << ", read distance from " << lowest << " to " << highest
                << " samples\n";
    }
    file << "#minimum\n0 " << ParticleDelay::c_minDistance << "\n5000 " << ParticleDelay::c_minDistance << "\n";
    file << "#maximum\n0 " << line << "\n5000 " << line << "\n";

    ParticleDelay sut(c_line);
    jp::Random random(5);
    constexpr int requests = 1000000;
    int shortened = 0;
    int limited = 0;
    int moved = 0;
    int untouched = 0;
    double closest = 1e12;
    double farthest = 0.0;
    for (int i = 0; i < requests; ++i)
    {
        ParticleRequest r;
        r.distance = (random.uniformDouble() * 1.4 - 0.2) * static_cast<double>(c_line);
        r.rate = random.uniformDouble() * 12.0 - 6.0;
        r.life = std::pow(10.0, random.uniformDouble() * 5.5);
        const auto plan = sut.resolve(r);
        const double last = plan.distance + (1.0 - plan.rate) * static_cast<double>(plan.life);
        closest = std::min({closest, plan.distance, last});
        farthest = std::max({farthest, plan.distance, last});
        shortened += plan.lifeShortened ? 1 : 0;
        limited += plan.rateClamped ? 1 : 0;
        moved += plan.distanceClamped ? 1 : 0;
        untouched += !plan.lifeShortened && !plan.rateClamped && !plan.distanceClamped ? 1 : 0;
    }
    summary << "Guard over " << requests << " random requests (distance -20 to 120 % of the line, rate -6 to 6, life "
            << "1 to 316000 samples on a log scale): life shortened " << shortened << ", rate limited or clamped to 4 "
            << limited << ", distance clamped " << moved << ", nothing changed " << untouched
            << "; the path of every one stayed between " << closest << " and " << farthest << " samples (limits "
            << ParticleDelay::c_minDistance << " and " << c_line << ")\n";
}

// ---- the pan ----

void writePan(const std::string& dir, std::ofstream& summary)
{
    std::ofstream file(dir + "/pd_pan.txt");
    ParticleDelay sut(c_line);
    for (size_t n = 0; n < 20000; ++n)
    {
        (void) sut.process(1.0f);
    }
    ParticleRequest r;
    r.distance = 10000.0;
    r.life = 48000.0;
    r.pan = -1.0f;
    r.panEnd = 1.0f;
    r.fadeIn = 64.0;
    r.fadeOut = 64.0;
    sut.assign(0, r);
    std::vector<std::array<float, 2>> out;
    for (size_t n = 0; n < 48000; ++n)
    {
        const auto stereo = sut.process(1.0f);
        out.push_back({stereo.left, stereo.right});
    }
    file << "@New plot: title=\"left and right gain over the life of a particle, pan -1 to 1\" miny=0 maxy=1.05\n";
    file << "#left\n";
    for (size_t n = 0; n < out.size(); n += 100)
    {
        file << n << " " << out[n][0] << "\n";
    }
    file << "#right\n";
    for (size_t n = 0; n < out.size(); n += 100)
    {
        file << n << " " << out[n][1] << "\n";
    }
    file << "@New plot: title=\"power of left and right in dB over the life (should be 0)\" miny=-0.1 maxy=0.1\n";
    file << "#power\n";
    double worst = 0.0;
    for (size_t n = 64; n < out.size() - 64; ++n)
    {
        const double power = 10.0 * std::log10(static_cast<double>(out[n][0] * out[n][0] + out[n][1] * out[n][1]));
        worst = std::max(worst, std::abs(power));
        if (n % 100 == 0)
        {
            file << n << " " << power << "\n";
        }
    }
    summary << "Pan: a sweep from -1 to 1 over 48000 samples keeps the power within " << worst
            << " dB of 0 (gains computed every " << ParticleDelay::c_panBlock << " samples and ramped)\n";
}

// ---- a cloud ----

/// The wet power over the input power of a cloud of random particles that are answered at once.
double cloudPowerDb(const size_t taps, const bool normalised)
{
    ParticleDelay sut(c_line);
    jp::Random random(17);
    sut.setTaps(taps);
    const double level = normalised ? 1.0 / std::sqrt(static_cast<double>(taps)) : 1.0;
    double inputPower = 0.0;
    double outputPower = 0.0;
    size_t counted = 0;
    constexpr size_t total = 48000 * 12;
    for (size_t n = 0; n < total; ++n)
    {
        size_t tap = 0;
        while (sut.popFinished(tap))
        {
            ParticleRequest r;
            r.distance = 4800.0 + random.uniformDouble() * 90000.0;
            r.rate = 0.8 + random.uniformDouble() * 0.45;
            r.life = 9600.0 + random.uniformDouble() * 28800.0;
            r.level = static_cast<float>(level);
            r.pan = random.uniform() * 2.0f - 1.0f;
            r.panEnd = random.uniform() * 2.0f - 1.0f;
            sut.assign(tap, r);
        }
        const float input = random.uniform() - 0.5f;
        const auto out = sut.process(input);
        if (n >= 48000 * 4)
        {
            inputPower += static_cast<double>(input * input);
            outputPower += static_cast<double>(out.left * out.left + out.right * out.right);
            ++counted;
        }
    }
    (void) counted;
    return 10.0 * std::log10(outputPower / inputPower);
}

void writeCloud(const std::string& dir, std::ofstream& summary)
{
    std::ofstream file(dir + "/pd_cloud.txt");
    file << "@New plot: title=\"power of the wet over the power of the input in dB, over the number of taps\" "
            "miny=-12 maxy=20\n";
    std::array<double, 7> plain{};
    std::array<double, 7> scaled{};
    const std::array<size_t, 7> taps{1, 2, 4, 8, 16, 32, 64};
    for (size_t i = 0; i < taps.size(); ++i)
    {
        plain[i] = cloudPowerDb(taps[i], false);
        scaled[i] = cloudPowerDb(taps[i], true);
    }
    file << "#level_1\n";
    for (size_t i = 0; i < taps.size(); ++i)
    {
        file << taps[i] << " " << plain[i] << "\n";
    }
    file << "#level_1_over_sqrt_taps\n";
    for (size_t i = 0; i < taps.size(); ++i)
    {
        file << taps[i] << " " << scaled[i] << "\n";
    }
    summary << "Cloud (random distance 0.1 to 2 s, rate 0.8 to 1.25, life 0.2 to 0.8 s, random pans, white noise in): "
            << "level 1 gives " << plain[0] << " dB at 1 tap and " << plain[6] << " dB at 64 taps ("
            << plain[6] - plain[0] << " dB more, 10 log10 of 64 is " << 10.0 * std::log10(64.0)
            << "); level 1/sqrt(taps) gives " << scaled[0] << " dB at 1 tap and " << scaled[6]
            << " dB at 64 taps (spread of the seven values "
            << *std::max_element(scaled.begin(), scaled.end()) - *std::min_element(scaled.begin(), scaled.end())
            << " dB)\n";
}
}

int main(const int argc, char** argv)
{
    if (argc < 2)
    {
        std::cerr << "usage: ParticklelayExplore <output directory>\n";
        return 1;
    }
    const std::string dir{argv[1]};
    std::ofstream summary(dir + "/summary.txt");
    summary << std::fixed << std::setprecision(3);
    writeFade(dir, summary);
    writeRate(dir, summary);
    writeGuard(dir, summary);
    writePan(dir, summary);
    writeCloud(dir, summary);
    return 0;
}
