// Charts of the three plugins split from Jays Twin for documentation/JaysTwin (README section "The split"): the
// output level of Jays TwinPreamp against Gain (plugins/jaystwinpreamp/JaysTwinPreampPedal.h), the Tone shelves of
// Jays SpringTank (plugins/twinparts/TwinSpringTankBlock.h) as designed, the wet of a noise burst per Tone and per
// Length and the tails of two tanks for a stereo pair (plugins/jaysspringtank/JaysSpringTankPedal.h; split_tanks.py
// turns them into spectra and coherence), and the two speakers of Jays TwinCab against the fit per Spread
// (dsp/Filters/TwinCabinet.h). Also checks the chain of the three pedals against Jays Twin and the tank's Wet output
// against its Out minus In. Filter responses are those
// of the designed digital sections at 48 kHz. Writes documentation/Plot/PyConPlot.py text files and the raw tails into
// the directory given as argument, the numbers into split_summary.txt there.

#include <algorithm>
#include <array>
#include <cmath>
#include <complex>
#include <cstddef>
#include <fstream>
#include <iostream>
#include <string>
#include <vector>

#include "dsp/Filters/BiquadCascade.h"
#include "dsp/Filters/RampedBiquad.h"
#include "dsp/Filters/TwinCabinet.h"
#include "dsp/Numbers/Random.h"
#include "plugins/jaysspringtank/JaysSpringTankPedal.h"
#include "plugins/jaystwin/JaysTwinPedal.h"
#include "plugins/jaystwincab/JaysTwinCabPedal.h"
#include "plugins/jaystwinpreamp/JaysTwinPreampPedal.h"
#include "tests/unit/Plugins/TwinTestSignals.h"

namespace
{
constexpr float c_fs{48000.0f};
constexpr size_t c_burst{2400};
constexpr double c_burstAmplitude{0.1};

double toDb(const double gain)
{
    return 20.0 * std::log10(std::max(std::abs(gain), 1e-12));
}

std::vector<double> frequencies(const double from, const double to, const int perOctave = 24)
{
    std::vector<double> out;
    for (double f = from; f <= to * 1.0001; f *= std::pow(2.0, 1.0 / perOctave))
    {
        out.push_back(f);
    }
    return out;
}

/// The seeded noise burst of the tank charts (50 ms at line level), then silence.
std::vector<float> burst(const size_t length)
{
    jp::Random random{7};
    std::vector<float> x(length, 0.0f);
    for (size_t i = 0; i < c_burst; ++i)
    {
        x[i] = static_cast<float>(c_burstAmplitude * (2.0 * random.uniform() - 1.0));
    }
    return x;
}

/// One SpringTank at Reverb 10 for in: its outputs Out and Wet (Wet level 0 dB).
struct TankOutputs
{
    std::vector<float> out;
    std::vector<float> wet;
};

TankOutputs runTank(const std::vector<float>& in, const float tone, const float length, const float decay = 3.4f)
{
    jp::JaysSpringTankPedal pedal;
    pedal.setSampleRate(c_fs);
    pedal.setReverb(10.0f);
    pedal.setTone(tone);
    pedal.setLength(length);
    pedal.setDecay(decay);
    pedal.reset();
    TankOutputs y{std::vector<float>(in.size()), std::vector<float>(in.size())};
    const float* ins[] = {in.data()};
    float* outs[] = {y.out.data(), y.wet.data()};
    pedal.process(ins, outs, in.size());
    return y;
}

/// The wet of one SpringTank (output minus input) for in, at Reverb 10.
std::vector<float> tankWet(const std::vector<float>& in, const float tone, const float length)
{
    auto out = runTank(in, tone, length).out;
    for (size_t i = 0; i < out.size(); ++i)
    {
        out[i] -= in[i];
    }
    return out;
}

void writeColumns(const std::string& path, const std::vector<std::vector<float>>& columns)
{
    std::ofstream out(path);
    for (size_t i = 0; i < columns[0].size(); ++i)
    {
        for (size_t c = 0; c < columns.size(); ++c)
        {
            out << (c == 0 ? "" : " ") << columns[c][i];
        }
        out << "\n";
    }
}

double correlation(const std::vector<float>& a, const std::vector<float>& b, const size_t from)
{
    double ab = 0.0;
    double aa = 0.0;
    double bb = 0.0;
    for (size_t i = from; i < a.size(); ++i)
    {
        ab += static_cast<double>(a[i]) * b[i];
        aa += static_cast<double>(a[i]) * a[i];
        bb += static_cast<double>(b[i]) * b[i];
    }
    return ab / std::sqrt(aa * bb);
}

void writeLevels(const std::string& dir, std::ofstream& summary)
{
    // the test chord at -12 dBFS peak through Jays TwinPreamp at Level 0 dB: rms and peak of the output against Gain
    const auto in = jp::test::twin::chord(96000, 0.25);
    const double inputDb = jp::test::twin::rmsDb(in, 48000, in.size());
    std::ofstream out(dir + "/jt_split_levels.txt");
    out << "@New plot: title=\"Jays TwinPreamp at Level 0 dB, the test chord at -12 dBFS peak\" "
           "labelx=\"Gain\" labely=\"dBFS\" miny=-40 maxy=30\n";
    std::vector<std::array<double, 3>> rows;
    for (int g = 0; g <= 11; ++g)
    {
        jp::JaysTwinPreampPedal pedal;
        pedal.setSampleRate(c_fs);
        pedal.setGain(static_cast<float>(g));
        pedal.reset();
        std::vector<float> y(in.size());
        pedal.process(in.data(), y.data(), in.size());
        float peak = 0.0f;
        for (size_t i = 48000; i < y.size(); ++i)
        {
            peak = std::max(peak, std::abs(y[i]));
        }
        rows.push_back({static_cast<double>(g), jp::test::twin::rmsDb(y, 48000, y.size()), toDb(peak)});
    }
    out << "#output rms\n";
    for (const auto& r : rows)
    {
        out << r[0] << " " << r[1] << "\n";
    }
    out << "#output peak\n";
    for (const auto& r : rows)
    {
        out << r[0] << " " << r[2] << "\n";
    }
    out << "#input rms\n0 " << inputDb << "\n11 " << inputDb << "\n";
    out << "#full scale\n0 0\n11 0\n";
    summary << "TwinPreamp, chord at -12 dBFS peak (" << inputDb << " dBFS rms), Level 0 dB:";
    for (const auto& r : rows)
    {
        summary << " gain " << r[0] << " rms " << r[1] << " peak " << r[2] << ";";
    }
    summary << "\n";
}

void writeTone(const std::string& dir, std::ofstream& summary)
{
    using Block = jp::TwinSpringTankBlock;
    std::ofstream out(dir + "/jt_split_tone.txt");
    out << "@New plot: title=\"Jays SpringTank: the Tone shelves as designed\" labelx=\"frequency (Hz)\" "
           "labely=\"dB\" logx=true hzticks=true miny=-14 maxy=2\n";
    for (const float tone : {0.0f, 1.0f, 2.5f, 5.0f, 7.5f, 9.0f, 10.0f})
    {
        const auto db = Block::toneShelvesDb(tone);
        const jp::BiquadSection high =
            jp::designBiquad({jp::BiquadFilterType::HiShelf, Block::c_toneHighHz, Block::c_toneQ, db[0]}, c_fs);
        const jp::BiquadSection low =
            jp::designBiquad({jp::BiquadFilterType::LoShelf, Block::c_toneLowHz, Block::c_toneQ, db[1]}, c_fs);
        out << "#tone " << tone << "\n";
        for (const double f : frequencies(20.0, 20000.0))
        {
            const double h =
                std::abs(jp::biquadSectionResponse(high, f, c_fs) * jp::biquadSectionResponse(low, f, c_fs));
            out << f << " " << toDb(h) << "\n";
        }
        summary << "tone " << tone << ": high shelf " << db[0] << " dB, low shelf " << db[1] << " dB; at 100 Hz "
                << toDb(std::abs(jp::biquadSectionResponse(high, 100.0, c_fs) *
                                 jp::biquadSectionResponse(low, 100.0, c_fs)))
                << " dB, 1 kHz "
                << toDb(std::abs(jp::biquadSectionResponse(high, 1000.0, c_fs) *
                                 jp::biquadSectionResponse(low, 1000.0, c_fs)))
                << " dB, 8 kHz "
                << toDb(std::abs(jp::biquadSectionResponse(high, 8000.0, c_fs) *
                                 jp::biquadSectionResponse(low, 8000.0, c_fs)))
                << " dB\n";
    }
    // the wet of the burst at Tone 0, 5 and 10 for split_tanks.py (spectra against the burst's)
    const size_t length = 3 * 48000;
    const auto in = burst(length);
    writeColumns(dir + "/split_tone_wet.txt",
                 {in, tankWet(in, 0.0f, 0.0f), tankWet(in, 5.0f, 0.0f), tankWet(in, 10.0f, 0.0f)});
}

void writeTanks(const std::string& dir, std::ofstream& summary)
{
    // two tanks after one burst: one tank twice (Length 0 on both) and the pair at -3 and +3 %, AbacDsp's stereo Twin
    const size_t length = 4 * 48000;
    const size_t from = 3 * c_burst;
    const auto in = burst(length);
    const auto centre = tankWet(in, 5.0f, 0.0f);
    const auto left = tankWet(in, 5.0f, -3.0f);
    const auto right = tankWet(in, 5.0f, 3.0f);
    writeColumns(dir + "/split_tails.txt", {centre, centre, left, right});
    // correlation of the tails against the distance of the pair (Length -d and +d)
    std::ofstream out(dir + "/jt_split_correlation.txt");
    out << "@New plot: title=\"Two SpringTanks at Length -d and +d after one noise burst\" "
           "labelx=\"d (% of the spring length)\" labely=\"correlation of the tails\" miny=0 maxy=1.05\n";
    out << "#correlation\n";
    summary << "tails at Length -d and +d, correlation:";
    for (const float d : {0.0f, 0.1f, 0.25f, 0.5f, 1.0f, 1.5f, 2.0f, 3.0f, 4.0f, 6.0f, 8.0f, 12.0f})
    {
        const double c = d == 0.0f ? 1.0 : correlation(tankWet(in, 5.0f, -d), tankWet(in, 5.0f, d), from);
        out << d << " " << c << "\n";
        summary << " d " << d << " % " << c << ";";
    }
    summary << "\n";
    const double centreDb = jp::test::twin::rmsDb(centre, from, length);
    summary << "tails at Length -3 and +3 %: levels " << jp::test::twin::rmsDb(left, from, length) - centreDb << " and "
            << jp::test::twin::rmsDb(right, from, length) - centreDb << " dB against Length 0\n";
    // the echoes against Length: autocorrelation of the wet's energy envelope (1 ms means, 0.1 to 2 s after a 1 ms
    // click), whose peaks sit at the springs' round trips; and the level of the burst's tail against Length 0
    std::vector<float> click(2 * 48000, 0.0f);
    std::fill(click.begin(), click.begin() + 48, static_cast<float>(c_burstAmplitude));
    std::ofstream echoes(dir + "/jt_split_length.txt");
    echoes << "@New plot: title=\"Echo periodicity per Length: autocorrelation of the wet's envelope after a click\" "
              "labelx=\"lag (ms)\" labely=\"autocorrelation\" miny=-0.2 maxy=0.5\n";
    for (const float lengthPercent : {-50.0f, 0.0f, 100.0f})
    {
        const auto wet = tankWet(click, 5.0f, lengthPercent);
        std::vector<double> envelope;
        for (size_t i = 4800; i + 48 <= wet.size(); i += 48)
        {
            double sum = 0.0;
            for (size_t k = i; k < i + 48; ++k)
            {
                sum += static_cast<double>(wet[k]) * wet[k];
            }
            envelope.push_back(std::log(sum + 1e-30));
        }
        // the log envelope minus its straight-line decay, so the decay does not dominate the autocorrelation
        const auto n = static_cast<double>(envelope.size());
        double sx = 0.0;
        double sy = 0.0;
        double sxx = 0.0;
        double sxy = 0.0;
        for (size_t i = 0; i < envelope.size(); ++i)
        {
            const auto x = static_cast<double>(i);
            sx += x;
            sy += envelope[i];
            sxx += x * x;
            sxy += x * envelope[i];
        }
        const double slope = (n * sxy - sx * sy) / (n * sxx - sx * sx);
        const double offset = (sy - slope * sx) / n;
        for (size_t i = 0; i < envelope.size(); ++i)
        {
            envelope[i] -= offset + slope * static_cast<double>(i);
        }
        double zero = 0.0;
        for (const double e : envelope)
        {
            zero += e * e;
        }
        echoes << "#length " << lengthPercent << " %\n";
        size_t bestLag = 0;
        double best = -1.0;
        for (size_t lag = 1; lag <= 300; ++lag)
        {
            double sum = 0.0;
            for (size_t i = lag; i < envelope.size(); ++i)
            {
                sum += envelope[i] * envelope[i - lag];
            }
            const double r = sum / zero;
            echoes << lag << " " << r << "\n";
            if (lag >= 15 && r > best)
            {
                best = r;
                bestLag = lag;
            }
        }
        const auto tail = tankWet(in, 5.0f, lengthPercent);
        summary << "length " << lengthPercent << " %: envelope autocorrelation largest at " << bestLag << " ms ("
                << best << "); tail of the burst, 0.15 to 1 s, "
                << jp::test::twin::rmsDb(tail, from, 48000) - jp::test::twin::rmsDb(centre, from, 48000)
                << " dB against Length 0, 1 to 2 s "
                << jp::test::twin::rmsDb(tail, 48000, 96000) - jp::test::twin::rmsDb(centre, 48000, 96000) << " dB\n";
    }
}

void writeLengthDecay(std::ofstream& summary)
{
    // T60 of the burst's tail per Length and Decay, below 1 kHz (two Butterworth lowpass sections) and broadband;
    // from the level 1.0 to 1.1 s against the level one span later
    const size_t length = 6 * 48000;
    const auto in = burst(length);
    const jp::BiquadSection lowpass =
        jp::designBiquad({jp::BiquadFilterType::LowPass, 1000.0f, jp::TwinSpringTankBlock::c_toneQ, 0.0f}, c_fs);
    const auto at = [](const double seconds) { return static_cast<size_t>(seconds * 48000.0); };
    for (const float decay : {1.0f, 3.4f})
    {
        const double span = decay < 2.0f ? 1.0 : 3.0;
        summary << "decay " << decay << " s, T60 below 1 kHz and broadband:";
        for (const float lengthPercent : {-50.0f, 0.0f, 100.0f})
        {
            std::vector<float> wet = runTank(in, 5.0f, lengthPercent, decay).out;
            for (size_t i = 0; i < length; ++i)
            {
                wet[i] -= in[i];
            }
            std::vector<float> low(wet);
            for (int section = 0; section < 2; ++section)
            {
                jp::RampedBiquad filter;
                filter.setTarget(lowpass);
                filter.snapToTarget();
                for (float& y : low)
                {
                    y = filter.process(y);
                }
            }
            const auto t60 = [&](const std::vector<float>& x)
            {
                const double fall = jp::test::twin::rmsDb(x, at(1.0), at(1.1)) -
                                    jp::test::twin::rmsDb(x, at(1.0 + span), at(1.1 + span));
                return 60.0 * span / fall;
            };
            summary << " length " << lengthPercent << " % " << t60(low) << " s and " << t60(wet) << " s;";
        }
        summary << "\n";
    }
}

void writeSides(const std::string& dir, std::ofstream& summary)
{
    const auto curve = [](const jp::TwinCabinetDesign& design, const double f)
    {
        jp::BiquadCascade<jp::c_twinCabinetSections> cascade;
        jp::setTwinCabinet(cascade, design);
        return toDb(std::abs(cascade.response(f, c_fs)));
    };
    std::ofstream out(dir + "/jt_split_sides.txt");
    const char* names[] = {"Jensen", "Bludotone"};
    const auto freqs = frequencies(35.0, 16000.0, 48);
    for (size_t t = 0; t < jp::c_twinCabinetTypes; ++t)
    {
        const auto type = static_cast<jp::TwinCabinetType>(t);
        const auto fit = jp::designTwinCabinet(type, c_fs);
        out << "@New plot: title=\"" << names[t] << ": left and right speaker at Spread 1 against the fit\" "
            << "labelx=\"frequency (Hz)\" labely=\"dB\" logx=true hzticks=true miny=-40 maxy=15\n";
        out << "#fit (Spread 0)\n";
        for (const double f : freqs)
        {
            out << f << " " << curve(fit, f) << "\n";
        }
        for (const auto side : {jp::TwinCabinetSide::Left, jp::TwinCabinetSide::Right})
        {
            const auto design = jp::designTwinCabinet(type, side, 1.0f, c_fs);
            out << "#" << (side == jp::TwinCabinetSide::Left ? "left" : "right") << "\n";
            for (const double f : freqs)
            {
                out << f << " " << curve(design, f) << "\n";
            }
        }
        out << "@New plot: title=\"" << names[t] << ": left minus right per Spread\" labelx=\"frequency (Hz)\" "
            << "labely=\"dB\" logx=true hzticks=true miny=-6 maxy=6\n";
        for (const float spread : {0.5f, 1.0f, 2.0f})
        {
            const auto left = jp::designTwinCabinet(type, jp::TwinCabinetSide::Left, spread, c_fs);
            const auto right = jp::designTwinCabinet(type, jp::TwinCabinetSide::Right, spread, c_fs);
            out << "#spread " << spread << "\n";
            double sum = 0.0;
            double worst = 0.0;
            double meanWorst = 0.0;
            size_t n = 0;
            for (const double f : freqs)
            {
                const double l = curve(left, f);
                const double r = curve(right, f);
                out << f << " " << l - r << "\n";
                if (f <= 8000.0)
                {
                    sum += (l - r) * (l - r);
                    worst = std::max(worst, std::abs(l - r));
                    meanWorst = std::max(meanWorst, std::abs(0.5 * (l + r) - curve(fit, f)));
                    ++n;
                }
            }
            summary << "cabinet " << names[t] << ", spread " << spread << ": left minus right rms "
                    << std::sqrt(sum / static_cast<double>(n)) << " dB, worst " << worst
                    << " dB, mean of the sides against the fit worst " << meanWorst << " dB (35 Hz to 8 kHz)\n";
        }
    }
}

void checkChain(std::ofstream& summary)
{
    // the three pedals chained at Level 0, Tone 5, Length 0, Spread 0 against Jays Twin at the defaults
    const auto in = jp::test::twin::chord(96000, 0.25);
    jp::JaysTwinPedal twin;
    jp::JaysTwinPreampPedal preamp;
    jp::JaysSpringTankPedal tank;
    jp::JaysTwinCabPedal cab;
    twin.setSampleRate(c_fs);
    preamp.setSampleRate(c_fs);
    tank.setSampleRate(c_fs);
    cab.setSampleRate(c_fs);
    cab.setSpread(0.0f);
    twin.reset();
    preamp.reset();
    tank.reset();
    cab.reset();
    std::vector<float> expected(in.size());
    twin.process(in.data(), expected.data(), in.size());
    std::vector<float> left(in);
    std::vector<float> right(in.size());
    preamp.process(left.data(), left.data(), left.size());
    const float* tankIns[] = {left.data()};
    float* tankOuts[] = {left.data(), right.data()};
    tank.process(tankIns, tankOuts, left.size());
    right = left;
    const float* ins[] = {left.data(), right.data()};
    float* outs[] = {left.data(), right.data()};
    cab.process(ins, outs, left.size());
    double worst = 0.0;
    for (size_t i = 0; i < in.size(); ++i)
    {
        worst = std::max({worst, static_cast<double>(std::abs(left[i] - expected[i])),
                          static_cast<double>(std::abs(right[i] - expected[i]))});
    }
    summary << "chain of the three pedals against Jays Twin, defaults, 2 s of the chord: largest difference " << worst
            << "\n";
}

void checkWet(std::ofstream& summary)
{
    // the tank's Wet output at Wet level 0 dB against Out minus In at Reverb 10, Tone 0, 5 and 10
    const auto in = jp::test::twin::chord(96000, 0.25);
    double worst = 0.0;
    double peak = 0.0;
    for (const float tone : {0.0f, 5.0f, 10.0f})
    {
        const auto y = runTank(in, tone, 0.0f);
        for (size_t i = 0; i < in.size(); ++i)
        {
            worst = std::max(worst, static_cast<double>(std::abs(y.wet[i] - (y.out[i] - in[i]))));
            peak = std::max(peak, static_cast<double>(std::abs(y.wet[i])));
        }
    }
    summary << "SpringTank Wet against Out - In, Reverb 10, Tone 0, 5 and 10, 2 s of the chord: largest difference "
            << worst << " (Wet peak " << peak << ")\n";
}
}

int main(int argc, char** argv)
{
    if (argc < 2)
    {
        std::cerr << "usage: TwinSplitExplore <output directory>\n";
        return 1;
    }
    const std::string dir = argv[1];
    std::ofstream summary(dir + "/split_summary.txt");
    writeLevels(dir, summary);
    writeTone(dir, summary);
    writeTanks(dir, summary);
    writeLengthDecay(summary);
    writeSides(dir, summary);
    checkChain(summary);
    checkWet(summary);
    return 0;
}
