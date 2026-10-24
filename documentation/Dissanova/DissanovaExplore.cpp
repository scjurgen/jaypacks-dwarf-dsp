// Views of the carrier of Dissanova (dsp/Generators/*CarrierSource.h, dsp/Wavetables/BankCarrierSource.h) for
// documentation/Dissanova: the Pulse source against the exact pulse width of the wavetable oscillator, the level
// and the mean of the four families, the family crossfade, the sum and difference lines of two sines, the offset
// gate, aliasing, and the loudness of a gate against a ring modulator. Writes documentation/Plot/PyConPlot.py text
// files and summary.txt into the directory given as the only argument.

#include <algorithm>
#include <array>
#include <cmath>
#include <complex>
#include <fstream>
#include <iostream>
#include <string>
#include <vector>

#include "dsp/Generators/DissanovaCarrier.h"
#include "dsp/Generators/PulseCarrierSource.h"
#include "dsp/Generators/RingModulator.h"
#include "tests/unit/TestHelpers.h"
#include "dsp/Wavetables/WaveTableBank.h"
#include "dsp/Wavetables/WaveTableOscillator.h"

namespace
{
constexpr double c_pi{3.14159265358979323846};
constexpr float c_sampleRate{48000.0f};
constexpr size_t c_period{480}; // 100 Hz at 48 kHz

/// Amplitude of harmonic k of one period (exact single-bin DFT over a whole period).
double harmonic(const std::vector<float>& period, const size_t k)
{
    std::complex<double> sum{};
    for (size_t n = 0; n < period.size(); ++n)
    {
        sum += static_cast<double>(period[n]) *
               std::polar(1.0, -2.0 * c_pi * static_cast<double>(k * n) / static_cast<double>(period.size()));
    }
    return 2.0 * std::abs(sum) / static_cast<double>(period.size());
}

/// One period of the bank's exact pulse: a saw minus its copy shifted by the duty (the oscillator's strong PWM).
std::vector<float> exactPulse(const jp::WaveTableBank& bank, const float duty)
{
    jp::WaveTableOscillator oscillator(c_sampleRate, bank);
    oscillator.setWave(jp::BasicWave::Saw);
    oscillator.setPwmMode(jp::WaveTableOscillator::PwmMode::Strong);
    oscillator.setPwm(duty);
    oscillator.setFrequency(100.0f);
    std::vector<float> settle(48000);
    oscillator.processBlock(settle.data(), settle.size());
    // start at the phase 0 of a period so that the DFT sees whole periods
    oscillator.setPhase(0.0);
    std::vector<float> period(c_period);
    oscillator.processBlock(period.data(), period.size());
    return period;
}

std::vector<float> softPulse(const float shape)
{
    jp::PulseCarrierSource source;
    source.setShape(shape);
    source.setIncrement(100.0 / static_cast<double>(c_sampleRate));
    std::vector<float> period(c_period);
    for (size_t n = 0; n < c_period; ++n)
    {
        period[n] = source.process(static_cast<double>(n) / static_cast<double>(c_period)).equalRms;
    }
    return period;
}

double db(const double ratio)
{
    return 20.0 * std::log10(std::max(ratio, 1e-12));
}

const jp::WaveTableBank& carrierBank()
{
    static const jp::WaveTableBank bank({jp::BasicWave::Sine, jp::BasicWave::Triangle, jp::BasicWave::Square,
                                         jp::BasicWave::RoundedSaw, jp::BasicWave::Saw});
    return bank;
}

const char* familyName(const jp::CarrierFamily family)
{
    switch (family)
    {
        case jp::CarrierFamily::Odd:
            return "Odd";
        case jp::CarrierFamily::Full:
            return "Full";
        case jp::CarrierFamily::Pulse:
            return "Pulse";
        default:
            return "Noise";
    }
}

/// The carrier of a family at a frequency, shape and offset, settled for 2000 samples, then `samples` samples.
std::vector<float> runCarrier(const jp::CarrierFamily family, const float hz, const float shape, const float offset,
                              const size_t samples)
{
    jp::DissanovaCarrier carrier(carrierBank());
    carrier.setSampleRate(c_sampleRate);
    carrier.reset();
    carrier.setFrequency(hz, 0);
    carrier.setFamily(family);
    carrier.setShape(shape, 0);
    carrier.setDcOffset(offset, 0);
    for (size_t n = 0; n < 2000; ++n)
    {
        static_cast<void>(carrier.next());
    }
    std::vector<float> out(samples);
    for (auto& v : out)
    {
        v = carrier.next();
    }
    return out;
}

struct Moments
{
    double rms;
    double mean;
    double peak;
};

Moments moments(const std::vector<float>& x)
{
    double sum = 0.0;
    double sumOfSquares = 0.0;
    double peak = 0.0;
    for (const float v : x)
    {
        sum += static_cast<double>(v);
        sumOfSquares += static_cast<double>(v) * static_cast<double>(v);
        peak = std::max(peak, std::abs(static_cast<double>(v)));
    }
    const double n = static_cast<double>(x.size());
    return {std::sqrt(sumOfSquares / n), sum / n, peak};
}

/// Number of samples that holds a whole number of periods of f (at least one second, rounded to the sample).
size_t wholePeriods(const double f)
{
    return static_cast<size_t>(std::llround(std::floor(f) * 48000.0 / f));
}

/// dB of the largest bin more than 40 bins away from every unfolded line f_in +- h f_c (h up to the carrier's
/// harmonics), re the strongest line.
struct Aliasing
{
    double strongestDb;
    double worstDb;
    double worstHz;
};

Aliasing aliasing(const std::vector<float>& wet, const double inputHz, const double carrierHz)
{
    const auto magnitude = jp::test::hannMagnitudeSpectrum(wet);
    const double binHz = 48000.0 / static_cast<double>(wet.size());
    constexpr double guard = 40.0; // Hann sidelobes are below -100 dB at 40 bins
    // the carrier has the harmonics of its mipmap level, 0.3 of the sample rate at most: no line beyond that
    const int harmonics = static_cast<int>(std::floor(0.3 * 48000.0 / carrierHz));
    std::vector<bool> onLine(magnitude.size(), false);
    double strongest = 0.0;
    for (int h = 0; h <= harmonics; ++h)
    {
        for (const double sign : {-1.0, 1.0})
        {
            const double f = std::abs(inputHz + sign * h * carrierHz);
            if (f >= 24000.0)
            {
                continue; // folded: it is aliasing, not a line
            }
            const double centre = f / binHz;
            const auto first = static_cast<size_t>(std::max(0.0, centre - guard));
            const auto last = static_cast<size_t>(std::min(static_cast<double>(magnitude.size() - 1), centre + guard));
            for (size_t k = first; k <= last; ++k)
            {
                onLine[k] = true;
                strongest = std::max(strongest, magnitude[k]);
            }
        }
    }
    double worst = 0.0;
    size_t worstBin = 0;
    for (size_t k = 0; k < magnitude.size(); ++k)
    {
        if (!onLine[k] && magnitude[k] > worst)
        {
            worst = magnitude[k];
            worstBin = k;
        }
    }
    return {20.0 * std::log10(strongest), 20.0 * std::log10(std::max(worst, 1e-12) / strongest),
            static_cast<double>(worstBin) * binHz};
}
}

int main(int argc, char** argv)
{
    if (argc < 2)
    {
        std::cerr << "usage: DissanovaExplore <output directory>\n";
        return 1;
    }
    const std::string dir{argv[1]};
    const jp::WaveTableBank bank({jp::BasicWave::Saw});
    std::ofstream summary(dir + "/summary.txt");

    // 1. The Pulse source against the exact pulse width, harmonics in dB re the fundamental, 100 Hz.
    {
        std::ofstream out(dir + "/dz_pulse_spectrum.txt");
        for (const auto& [shape, duty] : {std::pair{0.5f, 0.2f}, std::pair{1.0f, 0.05f}})
        {
            const auto exact = exactPulse(bank, duty);
            const auto soft = softPulse(shape);
            const double exactFundamental = harmonic(exact, 1);
            const double softFundamental = harmonic(soft, 1);
            out << "@New plot: title=\"Pulse, duty " << static_cast<int>(duty * 100.0f + 0.5f)
                << " %, 100 Hz\" labelx=\"harmonic\" labely=\"dB re fundamental\" miny=-80 maxy=5\n";
            out << "#exact pulse width (saw minus saw)\n";
            for (size_t k = 1; k <= 200; ++k)
            {
                out << k << " " << db(harmonic(exact, k) / exactFundamental) << "\n";
            }
            out << "#Pulse source, soft edges\n";
            double worstLow = 0.0;
            double softHigh = -200.0;
            double exactHigh = -200.0;
            double softBeyond = -200.0;
            for (size_t k = 1; k <= 239; ++k)
            {
                const double level = db(harmonic(soft, k) / softFundamental);
                const double exactLevel = db(harmonic(exact, k) / exactFundamental);
                if (k <= 200)
                {
                    out << k << " " << level << "\n";
                }
                // the exact pulse has zeros where k times the duty is a whole number: compare where it has content
                if (k <= 20 && exactLevel > -40.0)
                {
                    worstLow = std::max(worstLow, std::abs(level - exactLevel));
                }
                if (k >= 60 && k <= 135)
                {
                    softHigh = std::max(softHigh, level);
                    exactHigh = std::max(exactHigh, exactLevel);
                }
                if (k > 135)
                {
                    softBeyond = std::max(softBeyond, level);
                }
            }
            out << "\n";
            summary << "pulse duty " << duty << " at 100 Hz: harmonics 1 to 20 (where the exact pulse is above -40 dB) "
                    << "differ from the exact pulse by at most " << worstLow
                    << " dB; the highest of harmonics 60 to 135 "
                    << "is " << softHigh << " dB (exact " << exactHigh << " dB), the highest above harmonic 135 (the "
                    << "bank's limit, 13.5 kHz) is " << softBeyond << " dB, all re the fundamental\n";
        }
    }


    // 2. Level and mean of the families across the shape.
    {
        std::ofstream out(dir + "/dz_level.txt");
        double lowest = 1e9;
        double highest = 0.0;
        double worstMean = 0.0;
        for (const float hz : {100.0f, 2000.0f})
        {
            out << "@New plot: title=\"Carrier RMS across the shape, " << static_cast<int>(hz)
                << " Hz\" labelx=\"shape (%)\" labely=\"dB re the carrier RMS\" miny=-1 maxy=1\n";
            for (const auto family :
                 {jp::CarrierFamily::Odd, jp::CarrierFamily::Full, jp::CarrierFamily::Pulse, jp::CarrierFamily::Noise})
            {
                out << "#" << familyName(family) << "\n";
                for (int step = 0; step <= 20; ++step)
                {
                    const float shape = static_cast<float>(step) / 20.0f;
                    const bool noise = family == jp::CarrierFamily::Noise;
                    const auto x = runCarrier(family, hz, shape, 0.0f, noise ? 1000000 : wholePeriods(hz));
                    const auto m = moments(x);
                    out << step * 5 << " " << db(m.rms / static_cast<double>(jp::c_carrierRms)) << "\n";
                    if (!noise)
                    {
                        lowest = std::min(lowest, m.rms);
                        highest = std::max(highest, m.rms);
                        worstMean = std::max(worstMean, std::abs(m.mean) / m.peak);
                    }
                }
            }
            out << "\n";
        }
        summary << "level of Odd, Full and Pulse at 100 Hz and 2 kHz, shape 0 to 100 % in steps of 5 %: RMS " << lowest
                << " to " << highest << " (" << db(highest / lowest) << " dB apart), largest mean " << worstMean
                << " of the peak (Noise: a statistical level, 1e6 samples)\n";
    }

    // 3. The family crossfade: Odd to Full at 440 Hz, shape 60 %.
    {
        jp::DissanovaCarrier carrier(carrierBank());
        carrier.setSampleRate(c_sampleRate);
        carrier.reset();
        carrier.setShape(0.6f, 0);
        std::vector<float> trace;
        for (size_t n = 0; n < 4000; ++n)
        {
            static_cast<void>(carrier.next());
        }
        for (size_t n = 0; n < 240; ++n)
        {
            trace.push_back(carrier.next());
        }
        carrier.setFamily(jp::CarrierFamily::Full);
        for (size_t n = 0; n < 1920; ++n)
        {
            trace.push_back(carrier.next());
        }
        std::ofstream out(dir + "/dz_crossfade.txt");
        out << "@New plot: title=\"Odd to Full at 440 Hz, shape 60 %, the change at 5 ms\" labelx=\"time (ms)\" "
               "labely=\"carrier\"\n#carrier\n";
        for (size_t n = 0; n < trace.size(); ++n)
        {
            out << static_cast<double>(n) / 48.0 << " " << trace[n] << "\n";
        }
        const auto steadyOdd = moments(runCarrier(jp::CarrierFamily::Odd, 440.0f, 0.6f, 0.0f, 20000));
        float steady = 0.0f;
        for (const auto family : {jp::CarrierFamily::Odd, jp::CarrierFamily::Full})
        {
            const auto x = runCarrier(family, 440.0f, 0.6f, 0.0f, 20000);
            for (size_t n = 1; n < x.size(); ++n)
            {
                steady = std::max(steady, std::abs(x[n] - x[n - 1]));
            }
        }
        float change = 0.0f;
        for (size_t n = 241; n < trace.size(); ++n)
        {
            change = std::max(change, std::abs(trace[n] - trace[n - 1]));
        }
        summary << "family change Odd to Full at 440 Hz, shape 60 %: largest step during the 15 ms fade and after "
                << change << ", steady " << steady << " (" << change / steady << " x); RMS of the Odd carrier "
                << steadyOdd.rms << "\n";
    }

    // 4. Sum and difference lines of two sines, and the gate.
    {
        jp::RingModulator ring(carrierBank());
        ring.setSampleRate(c_sampleRate);
        ring.reset();
        ring.carrier().setFrequency(300.0f, 0);
        std::vector<float> wet;
        for (size_t n = 0; n < 65536 + 2000; ++n)
        {
            static_cast<void>(ring.process(
                static_cast<float>(0.5 * std::sin(2.0 * c_pi * 1000.0 * static_cast<double>(n) / 48000.0))));
            if (n >= 2000)
            {
                wet.push_back(ring.lastWet());
            }
        }
        const auto magnitude = jp::test::hannMagnitudeSpectrum(wet);
        const double binHz = 48000.0 / static_cast<double>(wet.size());
        double strongest = 0.0;
        for (const double m : magnitude)
        {
            strongest = std::max(strongest, m);
        }
        std::ofstream out(dir + "/dz_lines.txt");
        out << "@New plot: title=\"1 kHz x 300 Hz sine\" labelx=\"frequency (Hz)\" labely=\"dB re the strongest line\" "
               "miny=-140 "
               "maxy=5\n#wet spectrum (Hann)\n";
        double floorDb = -300.0;
        for (size_t k = 0; k < magnitude.size() && static_cast<double>(k) * binHz < 3000.0; ++k)
        {
            const double level = 20.0 * std::log10(std::max(magnitude[k], 1e-12) / strongest);
            out << static_cast<double>(k) * binHz << " " << level << "\n";
            const double f = static_cast<double>(k) * binHz;
            if (std::abs(f - 700.0) > 20.0 && std::abs(f - 1300.0) > 20.0)
            {
                floorDb = std::max(floorDb, level);
            }
        }
        summary << "1 kHz sine times a 300 Hz sine: the highest bin more than 20 Hz from 700 and 1300 Hz is " << floorDb
                << " dB re the strongest line (Hann window; the exact projection in the unit test gives 96 dB)\n";

        std::ofstream gate(dir + "/dz_gate.txt");
        gate << "@New plot: title=\"Square carrier at 4 Hz\" labelx=\"time (s)\" labely=\"carrier\" miny=-1.2 "
                "maxy=1.2\n";
        for (const float offset : {0.0f, 0.5f, 1.0f})
        {
            const auto x = runCarrier(jp::CarrierFamily::Odd, 4.0f, 1.0f, offset, 24000);
            gate << "#offset " << offset << "\n";
            for (size_t n = 0; n < x.size(); n += 8)
            {
                gate << static_cast<double>(n) / 48000.0 << " " << x[n] << "\n";
            }
        }
        const auto x = runCarrier(jp::CarrierFamily::Odd, 4.0f, 1.0f, 1.0f, 48000);
        size_t ones = 0;
        size_t zeros = 0;
        double lowest = 1e9;
        double highest = -1e9;
        for (const float v : x)
        {
            ones += v > 0.99f ? 1 : 0;
            zeros += v < 0.01f ? 1 : 0;
            lowest = std::min(lowest, static_cast<double>(v));
            highest = std::max(highest, static_cast<double>(v));
        }
        summary << "square at 4 Hz, offset 1, one second: range " << lowest << " to " << highest << ", " << ones
                << " samples above 0.99, " << zeros << " below 0.01, " << x.size() - ones - zeros << " on the edges\n";
    }

    // 5. Aliasing: a sine at 0.2 of the sample rate (and a bright one at 0.4) times carriers of several kinds.
    {
        std::ofstream out(dir + "/dz_aliasing.txt");
        out << "@New plot: title=\"Aliased components against the strongest sideband\" labelx=\"carrier frequency "
               "(Hz)\" "
               "labely=\"dB\" logx=true miny=-120 maxy=0\n";
        struct Case
        {
            const char* name;
            jp::CarrierFamily family;
            float shape;
            double inputRatio;
        };
        double worstOddFull = -300.0;
        for (const Case& c : {Case{"Odd square, input 0.2 fs", jp::CarrierFamily::Odd, 1.0f, 0.2},
                              Case{"Full saw, input 0.2 fs", jp::CarrierFamily::Full, 1.0f, 0.2},
                              Case{"Odd triangle, input 0.2 fs", jp::CarrierFamily::Odd, 0.5f, 0.2},
                              Case{"Pulse 5 %, input 0.2 fs", jp::CarrierFamily::Pulse, 1.0f, 0.2},
                              Case{"Odd square, bright input 0.4 fs", jp::CarrierFamily::Odd, 1.0f, 0.4}})
        {
            out << "#" << c.name << "\n";
            const double inputHz = c.inputRatio * 48000.0;
            for (const double carrierHz : {100.0, 250.0, 500.0, 1000.0, 1732.0, 2500.0, 3317.0, 5000.0, 7000.0})
            {
                const auto carrierSamples = runCarrier(c.family, static_cast<float>(carrierHz), c.shape, 0.0f, 65536);
                std::vector<float> wet(carrierSamples.size());
                // the product with the input sine, at the same sample indices as the carrier run (after its settling)
                for (size_t n = 0; n < wet.size(); ++n)
                {
                    wet[n] = carrierSamples[n] *
                             static_cast<float>(
                                 0.5 * std::sin(2.0 * c_pi * inputHz * static_cast<double>(n + 2000) / 48000.0));
                }
                const auto a = aliasing(wet, inputHz, carrierHz);
                out << carrierHz << " " << a.worstDb << "\n";
                if (c.inputRatio == 0.2 && (c.family == jp::CarrierFamily::Odd || c.family == jp::CarrierFamily::Full))
                {
                    worstOddFull = std::max(worstOddFull, a.worstDb);
                }
                summary << "aliasing " << c.name << ", carrier " << carrierHz << " Hz: " << a.worstDb
                        << " dB re the strongest line (at " << a.worstHz << " Hz)\n";
            }
        }
        summary << "aliasing, Odd and Full, input at 0.2 of the sample rate: worst " << worstOddFull
                << " dB re the strongest sideband (spec: at most -60 dB)\n";
    }

    // 6. A gate against a ring modulator: loudness of (c_p + 1) / 2 re the equal-RMS carrier.
    {
        std::ofstream out(dir + "/dz_gate_level.txt");
        out << "@New plot: title=\"RMS of the gate (offset 1) re the ring carrier (offset 0)\" labelx=\"shape "
               "(%)\" "
               "labely=\"dB\"\n";
        double sumOfDb = 0.0;
        int count = 0;
        double lowest = 1e9;
        double highest = -1e9;
        double pulseLowest = 1e9;
        double pulseHighest = -1e9;
        for (const auto family : {jp::CarrierFamily::Odd, jp::CarrierFamily::Full, jp::CarrierFamily::Pulse})
        {
            out << "#" << familyName(family) << "\n";
            for (int step = 0; step <= 20; ++step)
            {
                const auto gate = moments(runCarrier(family, 100.0f, static_cast<float>(step) / 20.0f, 1.0f, 48000));
                const double level = db(gate.rms / static_cast<double>(jp::c_carrierRms));
                out << step * 5 << " " << level << "\n";
                if (family != jp::CarrierFamily::Pulse)
                {
                    sumOfDb += level;
                    ++count;
                    lowest = std::min(lowest, level);
                    highest = std::max(highest, level);
                }
                else
                {
                    pulseLowest = std::min(pulseLowest, level);
                    pulseHighest = std::max(pulseHighest, level);
                }
            }
        }
        summary << "gate loudness re the ring carrier: Odd and Full " << lowest << " to " << highest << " dB, mean "
                << sumOfDb / count << " dB; Pulse " << pulseLowest << " to " << pulseHighest
                << " dB (it follows the square root of its duty)\n";
    }

    // 7. The ratios of the Interval script: a harmonic input at f0 = 220 Hz (12 partials of 1 / n) times a sine carrier
    // at r f0 has its partials at |n +- r| f0. Where do they lie: on the harmonic series of f0, on the odd multiples of
    // f0 / 2, or elsewhere? Measured from the carrier and a Hann FFT.
    {
        constexpr double f0 = 220.0;
        constexpr int partials = 12;
        constexpr size_t length = 65536;
        std::ofstream out(dir + "/dz_interval.txt");
        out << "@New plot: title=\"Where the partials of a harmonic tone lie after ring modulation by r times its "
               "pitch\" "
               "labelx=\"ratio r\" labely=\"share of the power (%)\" miny=-5 maxy=105\n";
        std::vector<std::array<double, 4>> rows;
        // every quarter from 1/2 to 5, so that the curves show what happens between the ratios the script offers (1/2,
        // 1, 3/2, 2, 5/2, 3, 4 and 5)
        for (int quarter = 2; quarter <= 20; ++quarter)
        {
            const double ratio = static_cast<double>(quarter) / 4.0;
            jp::DissanovaCarrier carrier(carrierBank());
            carrier.setSampleRate(c_sampleRate);
            carrier.reset();
            static_cast<void>(carrier.setFrequency(static_cast<float>(ratio * f0), 0));
            for (size_t n = 0; n < 2000; ++n)
            {
                static_cast<void>(carrier.next());
            }
            std::vector<float> wet(length);
            for (size_t n = 0; n < length; ++n)
            {
                double input = 0.0;
                for (int k = 1; k <= partials; ++k)
                {
                    input += std::sin(2.0 * c_pi * f0 * k * static_cast<double>(n + 2000) / 48000.0) / k;
                }
                wet[n] = static_cast<float>(0.1 * input) * carrier.next();
            }
            const auto magnitude = jp::test::hannMagnitudeSpectrum(wet);
            const double binHz = 48000.0 / static_cast<double>(length);
            // the unique line positions in units of f0 (DC left out), and the power around each
            std::vector<double> positions;
            for (int k = 1; k <= partials; ++k)
            {
                for (const double sign : {-1.0, 1.0})
                {
                    const double position = std::abs(static_cast<double>(k) + sign * ratio);
                    if (position > 1e-9 && !std::any_of(positions.begin(), positions.end(),
                                                        [&](const double q) { return std::abs(q - position) < 1e-9; }))
                    {
                        positions.push_back(position);
                    }
                }
            }
            double total = 0.0;
            double integer = 0.0;
            double half = 0.0;
            double strongest = 0.0;
            std::vector<std::pair<double, double>> lines;
            for (const double position : positions)
            {
                const double centre = position * f0 / binHz;
                double power = 0.0;
                for (long bin = std::lround(centre) - 4; bin <= std::lround(centre) + 4; ++bin)
                {
                    power += magnitude[static_cast<size_t>(bin)] * magnitude[static_cast<size_t>(bin)];
                }
                lines.emplace_back(position, power);
                total += power;
                strongest = std::max(strongest, power);
                if (std::abs(position - std::round(position)) < 1e-6)
                {
                    integer += power;
                }
                else if (std::abs(position - std::floor(position) - 0.5) < 1e-6)
                {
                    half += power;
                }
            }
            // the lowest line within 20 dB of the strongest, and the level of the line at f0
            double lowest = 1e9;
            double levelOfF0 = -300.0;
            for (const auto& [position, power] : lines)
            {
                if (power > strongest * 0.01)
                {
                    lowest = std::min(lowest, position);
                }
                if (std::abs(position - 1.0) < 1e-9)
                {
                    levelOfF0 = 10.0 * std::log10(power / strongest);
                }
            }
            rows.push_back(
                {ratio, 100.0 * integer / total, 100.0 * half / total, 100.0 * (total - integer - half) / total});
            const bool offered = quarter == 2 || quarter == 4 || quarter == 6 || quarter == 8 || quarter == 10 ||
                                 quarter == 12 || quarter == 16 || quarter == 20;
            summary << "interval ratio " << ratio << (offered ? " (offered)" : "")
                    << ": lowest line within 20 dB of the strongest " << lowest << " f0 (" << lowest * f0
                    << " Hz), line at f0 " << levelOfF0 << " dB re the strongest, power on the harmonic series of f0 "
                    << 100.0 * integer / total << " %, on odd multiples of f0 / 2 " << 100.0 * half / total
                    << " %, elsewhere " << 100.0 * (total - integer - half) / total << " %\n";
        }
        out << "#on the harmonic series of f0 (integer multiples)\n";
        for (const auto& row : rows)
        {
            out << row[0] << " " << row[1] << "\n";
        }
        out << "#on odd multiples of f0 / 2\n";
        for (const auto& row : rows)
        {
            out << row[0] << " " << row[2] << "\n";
        }
        out << "#elsewhere\n";
        for (const auto& row : rows)
        {
            out << row[0] << " " << row[3] << "\n";
        }
    }

    std::cout << "written to " << dir << "\n";
    return 0;
}
