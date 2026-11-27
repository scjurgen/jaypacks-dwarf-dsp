// Views of Chronochroma for documentation/Chronochroma. Through the pedal: the consecutive tap times (the defaults at
// three tempos, a chain with a silent tap and with a shorter first tap, arrivals of many chains on their exact sample),
// the stereo spread of the defaults, the Filter with its gain, the BS.1770 loudness of a tap per module and Amount on
// two guitar recordings (samples/), which the level curves are fitted to, and All Sound Off. Built from the blocks: the
// feedback head's arrivals, a tempo change (crossfade against a jump), the comb and the odd comb against their closed
// form, the LP24 at four Amounts, the ring carrier and the ring product across the morph, and the feedback decay per
// percent with the clamp of the line. Writes documentation/Plot/PyConPlot.py text files and summary.txt into the
// directory given as the first argument; the second is the folder of the recordings.

#include <algorithm>
#include <array>
#include <cmath>
#include <complex>
#include <cstdint>
#include <cstring>
#include <cstdio>
#include <fstream>
#include <iostream>
#include <memory>
#include <string>
#include <tuple>
#include <vector>

#include "dsp/Delays/MultiTapDelay.h"
#include "dsp/Filters/PoleMixingFilter.h"
#include "dsp/Filters/TunedComb.h"
#include "dsp/Numbers/NoteValue.h"
#include "dsp/Numbers/Random.h"
#include "dsp/Wavetables/BankCarrierSource.h"
#include "dsp/Wavetables/WaveTableBank.h"
#include "plugins/chronochroma/ChronochromaPedal.h"
#include "tests/unit/TestHelpers.h"

namespace
{
using jp::test::c_pi;
using jp::test::toDb;

constexpr float c_sampleRate{48000.0f};
constexpr double c_fs{48000.0};
constexpr size_t c_feedbackHead{4};

/// Index of a note value by its label (the list is fixed; an unknown label is a bug in this program).
size_t noteIndex(const char* label)
{
    for (size_t i = 0; i < jp::c_noteValueCount; ++i)
    {
        if (std::string(jp::c_noteValues[i].label) == label)
        {
            return i;
        }
    }
    std::cerr << "unknown note value " << label << "\n";
    std::exit(1);
}

size_t samplesOf(const char* label, const double bpm)
{
    return jp::noteValueSamples(noteIndex(label), bpm, c_fs);
}

/// The line of the plan: four taps and a feedback head on one MultiTapDelay; the write is input + feedback x the
/// feedback head, clamped to [-1, 1]. The taps read the line, nothing of theirs feeds back.
struct Line
{
    explicit Line(const size_t maxDelay)
        : delay(maxDelay)
    {
    }

    /// Returns the sum of the taps with the given levels (no modules, no pan).
    float process(const float input, const std::array<float, 4>& levels)
    {
        float taps = 0.0f;
        for (size_t t = 0; t < 4; ++t)
        {
            taps += levels[t] * delay.read(t);
        }
        delay.write(std::clamp(input + feedback * delay.read(c_feedbackHead), -1.0f, 1.0f));
        return taps;
    }

    jp::MultiTapDelay<5> delay;
    float feedback{0.0f};
};

std::ofstream open(const std::string& dir, const char* name)
{
    std::ofstream out(dir + "/" + name);
    if (!out)
    {
        std::cerr << "cannot write " << dir << "/" << name << "\n";
        std::exit(1);
    }
    return out;
}

/// Hann-windowed amplitude of one frequency, with a rotating phasor instead of a trig call per sample.
double toneAmplitude(const std::vector<float>& signal, const double hz)
{
    const size_t n = signal.size();
    const std::complex<double> stepTone = std::polar(1.0, -2.0 * c_pi * hz / c_fs);
    const std::complex<double> stepWindow = std::polar(1.0, 2.0 * c_pi / static_cast<double>(n));
    std::complex<double> tone{1.0, 0.0};
    std::complex<double> window{1.0, 0.0};
    std::complex<double> sum{};
    double windowSum = 0.0;
    for (size_t i = 0; i < n; ++i)
    {
        const double w = 0.5 - 0.5 * window.real();
        sum += w * static_cast<double>(signal[i]) * tone;
        windowSum += w;
        tone *= stepTone;
        window *= stepWindow;
    }
    return 2.0 * std::abs(sum) / windowSum;
}

/// A stem per non-zero sample, so that PyConPlot draws impulses as lines from 0.
void writeStems(std::ofstream& out, const std::vector<float>& signal)
{
    for (size_t n = 0; n < signal.size(); ++n)
    {
        if (std::abs(signal[n]) > 1e-6f)
        {
            const double t = static_cast<double>(n) / c_fs;
            out << t << " 0\n" << t << " " << signal[n] << "\n" << t << " 0\n";
        }
    }
}

// ---- Feedback head arrivals ----

/// Every note value at the slowest, a middle and the fastest tempo on one head of the line (the feedback head's
/// values, 1/32 T to 4/1): the impulse arrives on its exact sample.
void feedbackHeadArrivals(std::ofstream& summary)
{
    size_t checked = 0;
    size_t wrong = 0;
    for (const double bpm : {40.0, 120.0, 300.0})
    {
        for (size_t i = 0; i < jp::c_noteValueCount; ++i)
        {
            const size_t expected = jp::noteValueSamples(i, bpm, c_fs);
            jp::MultiTapDelay<1> delay(samplesOf("4/1", 40.0));
            delay.jumpDelay(0, expected);
            size_t arrival = 0;
            for (size_t n = 0; n <= expected; ++n)
            {
                if (delay.read(0) == 1.0f)
                {
                    arrival = n;
                }
                delay.write(n == 0 ? 1.0f : 0.0f);
            }
            ++checked;
            wrong += arrival == expected ? 0 : 1;
        }
    }
    summary << "feedback head arrivals: " << checked << " note values at 40, 120 and 300 bpm, " << wrong
            << " off their sample; line for 4/1 at 40 bpm " << samplesOf("4/1", 40.0) << " samples ("
            << static_cast<double>(samplesOf("4/1", 40.0)) * 4.0 / 1e6 << " MB of floats)\n";
}

// ---- Tempo change ----

/// Tap 1/4 over a 220 Hz sine, the tempo moves from 120 to 126 bpm at 1.5 s; returns the output around the change.
std::vector<float> tempoChange(const bool fade, const std::vector<float>& input, const size_t change)
{
    jp::MultiTapDelay<1> delay(samplesOf("4/1", 40.0));
    delay.jumpDelay(0, samplesOf("1/4", 120.0));
    std::vector<float> out(input.size());
    for (size_t n = 0; n < input.size(); ++n)
    {
        if (n == change)
        {
            fade ? delay.setDelay(0, samplesOf("1/4", 126.0)) : delay.jumpDelay(0, samplesOf("1/4", 126.0));
        }
        out[n] = delay.read(0);
        delay.write(input[n]);
    }
    return out;
}

void tempoChangeCharts(const std::string& dir, std::ofstream& summary)
{
    auto out = open(dir, "cc_tempo.txt");
    const auto change = static_cast<size_t>(1.5 * c_fs);
    const auto total = static_cast<size_t>(1.6 * c_fs);
    constexpr double hz{220.0};
    std::vector<float> sine(total);
    for (size_t n = 0; n < total; ++n)
    {
        sine[n] = static_cast<float>(0.5 * std::sin(2.0 * c_pi * hz * static_cast<double>(n) / c_fs));
    }
    const auto faded = tempoChange(true, sine, change);
    const auto jumped = tempoChange(false, sine, change);
    const size_t fadeLength = jp::MultiTapDelay<1>::c_defaultFadeSamples;
    out << "@New plot: title=\"1/4 tap over a 220 Hz sine, 120 to 126 bpm at 1.5 s\" labelx=\"time (s)\" "
           "labely=\"amplitude\"\n";
    for (const auto& [name, signal] :
         {std::pair<const char*, const std::vector<float>*>{"crossfade (30 ms)", &faded}, {"jump", &jumped}})
    {
        out << "#" << name << "\n";
        for (size_t n = change - 480; n < change + fadeLength + 480; ++n)
        {
            out << static_cast<double>(n) / c_fs << " " << (*signal)[n] << "\n";
        }
    }
    // the largest step between samples, steady and in the change
    auto largestStep = [&](const std::vector<float>& s, const size_t from, const size_t to)
    {
        float step = 0.0f;
        for (size_t n = from + 1; n < to; ++n)
        {
            step = std::max(step, std::abs(s[n] - s[n - 1]));
        }
        return step;
    };
    const float steady = largestStep(faded, change - 24000, change);
    // the amplitude through the fade: the two reads of a sine differ in phase by 2 pi f (d1 - d2) / fs
    float lowest = 1.0f;
    const size_t period = static_cast<size_t>(c_fs / hz) + 1;
    for (size_t n = change; n + period < change + fadeLength; n += period / 4)
    {
        float peak = 0.0f;
        for (size_t k = n; k < n + period; ++k)
        {
            peak = std::max(peak, std::abs(faded[k]));
        }
        lowest = std::min(lowest, peak);
    }
    const double shift =
        2.0 * c_pi * hz * static_cast<double>(samplesOf("1/4", 120.0) - samplesOf("1/4", 126.0)) / c_fs;
    summary << "tempo change 120 -> 126 bpm on a 220 Hz sine: largest step steady " << steady << ", in the fade "
            << largestStep(faded, change, change + fadeLength + 10) << ", jump "
            << largestStep(jumped, change - 1, change + 10) << "; lowest amplitude in the fade " << toDb(lowest / 0.5)
            << " dB (theory |cos(phase shift / 2)| " << toDb(std::abs(std::cos(shift / 2.0))) << " dB)\n";

    // white noise through the same change: two uncorrelated reads, so a linear fade dips in power at its middle;
    // the power per sample is averaged over 64 noise signals
    constexpr size_t runs{64};
    std::vector<double> power(total, 0.0);
    jp::Random random(11);
    std::vector<float> noise(total);
    for (size_t r = 0; r < runs; ++r)
    {
        for (auto& x : noise)
        {
            x = 2.0f * random.uniform() - 1.0f;
        }
        const auto read = tempoChange(true, noise, change);
        for (size_t n = 0; n < total; ++n)
        {
            power[n] += static_cast<double>(read[n]) * static_cast<double>(read[n]) / static_cast<double>(runs);
        }
    }
    auto meanPower = [&](const size_t from, const size_t length)
    {
        double sum = 0.0;
        for (size_t n = from; n < from + length; ++n)
        {
            sum += power[n];
        }
        return sum / static_cast<double>(length);
    };
    const double reference = meanPower(change - 24000, 24000);
    constexpr size_t window{96};
    out << "@New plot: title=\"White noise through the same change (64 signals): level in 2 ms windows\" "
           "labelx=\"time (s)\" labely=\"level (dB)\" miny=-6 maxy=2\n#crossfade (30 ms)\n";
    for (size_t n = change - 960; n < change + fadeLength + 960; n += window / 2)
    {
        out << static_cast<double>(n + window / 2) / c_fs << " " << 10.0 * std::log10(meanPower(n, window) / reference)
            << "\n";
    }
    out << "#theory: 10 log10((1 - k)^2 + k^2)\n";
    for (size_t n = 0; n <= fadeLength; n += 24)
    {
        const double k = static_cast<double>(n) / static_cast<double>(fadeLength);
        out << static_cast<double>(change + n) / c_fs << " " << 10.0 * std::log10((1 - k) * (1 - k) + k * k) << "\n";
    }
    const double dip = 10.0 * std::log10(meanPower(change + fadeLength / 2 - 24, 48) / reference);
    summary << "white noise through the fade (64 signals): " << dip << " dB at its middle (1 ms), theory -3.01 dB\n";
}

// ---- Comb and Comb Odd ----

void combCharts(const std::string& dir, std::ofstream& summary)
{
    auto out = open(dir, "cc_comb.txt");
    constexpr float pitch{110.0f};
    constexpr float decay{0.5f};
    std::vector<std::array<double, 3>> rows[2];
    double worst = 0.0;
    for (const bool negative : {false, true})
    {
        for (double hz = 20.0; hz <= 900.0; hz += 1.1)
        {
            jp::TunedComb<> comb(c_sampleRate);
            comb.setNegative(negative);
            comb.setFrequency(pitch);
            comb.setDecay(decay);
            const double closed = toDb(std::abs(comb.response(hz)));
            const auto settle = static_cast<size_t>(1.2 * c_fs);
            const auto measure = static_cast<size_t>(0.25 * c_fs);
            std::vector<float> y;
            y.reserve(measure);
            const std::complex<double> step = std::polar(1.0, 2.0 * c_pi * hz / c_fs);
            std::complex<double> phasor{1.0, 0.0};
            for (size_t n = 0; n < settle + measure; ++n)
            {
                const float v = comb.process(static_cast<float>(0.01 * phasor.imag()));
                phasor *= step;
                if (n >= settle)
                {
                    y.push_back(v);
                }
            }
            const double measured = toDb(toneAmplitude(y, hz) / 0.01);
            worst = std::max(worst, std::abs(measured - closed));
            rows[negative ? 1 : 0].push_back({hz, closed, measured});
        }
    }
    for (const bool negative : {false, true})
    {
        out << "@New plot: title=\"" << (negative ? "Comb Odd" : "Comb")
            << " at A2 (110 Hz), T60 0.5 s\" labelx=\"frequency (Hz)\" labely=\"magnitude (dB)\" miny=-30 maxy=15\n";
        out << "#closed form\n";
        for (const auto& r : rows[negative ? 1 : 0])
        {
            out << r[0] << " " << r[1] << "\n";
        }
        out << "#measured (sine, 1.1 Hz steps)\n";
        for (const auto& r : rows[negative ? 1 : 0])
        {
            out << r[0] << " " << r[2] << "\n";
        }
    }
    out << "@New plot: title=\"Measured minus closed form\" labelx=\"frequency (Hz)\" labely=\"difference (dB)\" "
           "miny=-0.05 maxy=0.05\n";
    for (const bool negative : {false, true})
    {
        out << "#" << (negative ? "Comb Odd" : "Comb") << "\n";
        for (const auto& r : rows[negative ? 1 : 0])
        {
            out << r[0] << " " << r[2] - r[1] << "\n";
        }
    }
    summary << "comb and comb odd at 110 Hz, T60 0.5 s, 20 to 900 Hz: measured against the closed form within " << worst
            << " dB\n";
}

// ---- LP24 ----

void lp24Charts(const std::string& dir, std::ofstream& summary)
{
    auto out = open(dir, "cc_lp24.txt");
    const size_t index = jp::findPoleMixingPreset("4 pole lp");
    const jp::PoleMixingPreset& preset = jp::c_poleMixingPresets[index];
    constexpr float peak{440.0f};
    const jp::PoleMixingTuning tuning = jp::poleMixingTuningForPeak(peak, c_sampleRate);
    out << "@New plot: title=\"Filter (LP24) at A4, Amount as % of the self-oscillation threshold\" "
           "labelx=\"frequency (Hz)\" labely=\"magnitude (dB)\" logx=true hzticks=true miny=-60 maxy=30\n";
    for (const float amount : {0.0f, 50.0f, 85.0f, 95.0f})
    {
        const double resonance =
            static_cast<double>(amount / 100.0f * tuning.oscillationThreshold / preset.resonanceFeedback);
        out << "#Amount " << amount << " %\n";
        double highest = -1e9;
        double atPeak = 0.0;
        for (double hz = 20.0; hz <= 20000.0; hz *= 1.01)
        {
            const double level =
                toDb(std::abs(jp::poleMixingResponse(preset, static_cast<double>(tuning.pole), resonance, hz, c_fs)));
            out << hz << " " << level << "\n";
            if (level > highest)
            {
                highest = level;
                atPeak = hz;
            }
        }
        const double at440 =
            toDb(std::abs(jp::poleMixingResponse(preset, static_cast<double>(tuning.pole), resonance, 440.0, c_fs)));
        const double at20 =
            toDb(std::abs(jp::poleMixingResponse(preset, static_cast<double>(tuning.pole), resonance, 20.0, c_fs)));
        summary << "LP24 at A4, Amount " << amount << " %: " << at20 << " dB at 20 Hz, " << at440
                << " dB at 440 Hz, largest " << highest << " dB at " << atPeak << " Hz\n";
    }
}

// ---- Ring ----

/// The carrier at RMS 1 / sqrt(2) (a sine of peak 1 at Amount 0).
constexpr float c_ringGain{0.70710678f / jp::BankCarrierSource::c_rms};

void ringCharts(const std::string& dir, std::ofstream& summary)
{
    const jp::WaveTableBank bank({jp::BasicWave::Sine, jp::BasicWave::Square});
    jp::BankCarrierSource source(bank, {jp::BasicWave::Sine, jp::BasicWave::Square, jp::BasicWave::Square});
    auto out = open(dir, "cc_ring.txt");

    // harmonics of a 100 Hz carrier across Amount (shape 0 to 0.5: sine to square)
    constexpr size_t period{480};
    source.setIncrement(100.0 / c_fs);
    std::array<std::vector<std::pair<double, double>>, 5> harmonics;
    std::vector<std::pair<double, double>> rmsCurve;
    double rmsLow = 1e9;
    double rmsHigh = 0.0;
    for (int amount = 0; amount <= 100; amount += 5)
    {
        source.setShape(0.005f * static_cast<float>(amount));
        std::vector<double> cycle(period);
        double power = 0.0;
        for (size_t n = 0; n < period; ++n)
        {
            cycle[n] = static_cast<double>(
                c_ringGain * source.process(static_cast<double>(n) / static_cast<double>(period)).equalRms);
            power += cycle[n] * cycle[n];
        }
        const double rms = std::sqrt(power / static_cast<double>(period));
        rmsLow = std::min(rmsLow, rms);
        rmsHigh = std::max(rmsHigh, rms);
        rmsCurve.emplace_back(amount, toDb(rms / 0.70710678));
        for (size_t h = 0; h < harmonics.size(); ++h)
        {
            const size_t k = 2 * h + 1;
            std::complex<double> sum{};
            for (size_t n = 0; n < period; ++n)
            {
                sum +=
                    cycle[n] * std::polar(1.0, -2.0 * c_pi * static_cast<double>(k * n) / static_cast<double>(period));
            }
            harmonics[h].emplace_back(amount, toDb(2.0 * std::abs(sum) / static_cast<double>(period)));
        }
    }
    out << "@New plot: title=\"Ring carrier harmonics across Amount (sine to square, RMS held)\" "
           "labelx=\"Amount (%)\" labely=\"amplitude (dB)\" miny=-30 maxy=3\n";
    for (size_t h = 0; h < harmonics.size(); ++h)
    {
        out << "#harmonic " << 2 * h + 1 << "\n";
        for (const auto& [x, y] : harmonics[h])
        {
            out << x << " " << y << "\n";
        }
    }
    out << "#RMS against a sine of peak 1\n";
    for (const auto& [x, y] : rmsCurve)
    {
        out << x << " " << y << "\n";
    }
    summary << "ring carrier (gain 0.7071 / 0.57): RMS " << rmsLow << " to " << rmsHigh << " over Amount 0 to 100 %, "
            << "fundamental " << harmonics[0].front().second << " dB at 0 %, " << harmonics[0].back().second
            << " dB at 100 %, third harmonic " << harmonics[1].back().second << " dB at 100 %\n";

    // the product: a 300 Hz sine of peak 1 times a 440 Hz carrier at three Amounts
    constexpr size_t length{1 << 15};
    // both on FFT bins (300 and 205 bins), so that every product line lies on a bin
    constexpr double carrierHz{300.0 * c_fs / static_cast<double>(length)};
    constexpr double inputHz{205.0 * c_fs / static_cast<double>(length)};
    source.setIncrement(carrierHz / c_fs);
    for (const int amount : {0, 50, 100})
    {
        source.setShape(0.005f * static_cast<float>(amount));
        std::vector<float> product(length);
        for (size_t n = 0; n < length; ++n)
        {
            const double t = static_cast<double>(n) / c_fs;
            const double phase = std::fmod(carrierHz * t, 1.0);
            product[n] =
                static_cast<float>(std::sin(2.0 * c_pi * inputHz * t)) * c_ringGain * source.process(phase).equalRms;
        }
        const auto magnitude = jp::test::hannMagnitudeSpectrum(product);
        const auto line = [&](const size_t bin) { return toDb(magnitude[bin] * 4.0 / static_cast<double>(length)); };
        summary << "ring product at Amount " << amount << " %: difference line " << line(95) << " dB, sum line "
                << line(505) << " dB, 3 x carrier - input " << line(695) << " dB\n";
        out << "@New plot: title=\"300.3 Hz sine ring modulated at 439.5 Hz, Amount " << amount
            << " %\" labelx=\"frequency (Hz)\" labely=\"level (dB)\" miny=-80 maxy=0\n#Amount " << amount << " %\n";
        for (size_t i = 1; i < magnitude.size(); ++i)
        {
            const double hz = static_cast<double>(i) * c_fs / static_cast<double>(length);
            if (hz > 5000.0)
            {
                break;
            }
            out << hz << " " << toDb(magnitude[i] * 4.0 / static_cast<double>(length)) << "\n";
        }
    }
}

// ---- Feedback ----

void feedbackCharts(const std::string& dir, std::ofstream& summary)
{
    auto out = open(dir, "cc_feedback.txt");
    const size_t beat = samplesOf("1/4", 120.0);
    out << "@New plot: title=\"Feedback 1/4 at 120 bpm: level of each repeat of an impulse\" labelx=\"pass of the "
           "feedback head (1 is the original)\" "
           "labely=\"level (dB)\" miny=-80 maxy=3\n";
    for (const float percent : {25.0f, 50.0f, 75.0f, 90.0f, 100.0f})
    {
        const size_t repeats = percent < 100.0f ? 30 : 200;
        Line line(beat + 1);
        line.delay.jumpDelay(c_feedbackHead, beat);
        line.feedback = percent / 100.0f;
        out << "#" << percent << " %\n";
        std::vector<float> levels;
        for (size_t n = 0; n <= repeats * beat; ++n)
        {
            if (n > 0 && n % beat == 0)
            {
                levels.push_back(line.delay.read(c_feedbackHead));
            }
            std::ignore = line.process(n == 0 ? 0.5f : 0.0f, {0.0f, 0.0f, 0.0f, 0.0f});
        }
        for (size_t k = 0; k < levels.size() && k < 30; ++k)
        {
            out << k + 1 << " " << toDb(static_cast<double>(levels[k]) / 0.5) << "\n";
        }
        // over the first ten repeats (the later ones of 25 % fall below the floor of toDb())
        const double perRepeat = (toDb(static_cast<double>(levels[9])) - toDb(static_cast<double>(levels[0]))) / 9.0;
        summary << "feedback " << percent << " %: " << perRepeat << " dB per repeat (theory "
                << toDb(static_cast<double>(percent) / 100.0) << ")";
        if (percent == 100.0f)
        {
            summary << ", repeat 200 equals repeat 1: " << (levels.back() == levels.front() ? "yes" : "no");
        }
        summary << "\n";
    }

    // a 220 Hz sine (a whole number of periods per beat) at 0.3 into feedback 100 %: the line grows and clamps
    Line line(beat + 1);
    line.delay.jumpDelay(c_feedbackHead, beat);
    line.feedback = 1.0f;
    out << "@New plot: title=\"Feedback 100 %, a 220 Hz sine of 0.3 keeps coming in: peak of the line per beat\" "
           "labelx=\"beat\" labely=\"peak\" miny=0 maxy=1.1\n#peak written\n";
    size_t clampBeat = 0;
    for (size_t b = 0; b < 8; ++b)
    {
        float peak = 0.0f;
        for (size_t n = b * beat; n < (b + 1) * beat; ++n)
        {
            const auto x = static_cast<float>(0.3 * std::sin(2.0 * c_pi * 220.0 * static_cast<double>(n) / c_fs));
            const float written = std::clamp(x + line.delay.read(c_feedbackHead), -1.0f, 1.0f);
            peak = std::max(peak, std::abs(written));
            std::ignore = line.process(x, {0.0f, 0.0f, 0.0f, 0.0f});
        }
        if (clampBeat == 0 && peak >= 1.0f)
        {
            clampBeat = b + 1;
        }
        out << b + 1 << " " << peak << "\n";
    }
    summary << "feedback 100 % with a 0.3 sine coming in: the line reaches the clamp in beat " << clampBeat << "\n";
}
}

namespace
{
// ---- The pedal: stereo spread of the defaults, Filter with make-up ----

void stereoCharts(const std::string& dir, std::ofstream& summary)
{
    auto out = open(dir, "cc_stereo.txt");
    auto pedal = std::make_unique<jp::ChronochromaPedal>();
    pedal->setMix(100.0f);
    pedal->reset();
    const auto length = static_cast<size_t>(2.5 * c_fs);
    std::vector<float> input(length, 0.0f);
    input[0] = 1.0f;
    std::vector<float> left(length);
    std::vector<float> right(length);
    for (size_t pos = 0; pos < length; pos += 128)
    {
        const size_t n = std::min<size_t>(128, length - pos);
        const float* in[1] = {input.data() + pos};
        float* outs[2] = {left.data() + pos, right.data() + pos};
        pedal->process(in, outs, n);
    }
    // the dry part of Mix 100 % is cos(pi / 2) in float: drop it
    left[0] = 0.0f;
    right[0] = 0.0f;
    out << "@New plot: title=\"Defaults at 120 bpm (Mix 100 %): an impulse, left up, right down\" labelx=\"time (s)\" "
           "labely=\"amplitude\" miny=-1 maxy=1\n#left\n";
    writeStems(out, left);
    std::vector<float> negated(right.size());
    std::transform(right.begin(), right.end(), negated.begin(), [](const float y) { return -y; });
    out << "#right\n";
    writeStems(out, negated);
    summary << "defaults at 120 bpm, Mix 100 %, an impulse of 1:";
    for (size_t t = 0; t < 3; ++t)
    {
        const size_t at = pedal->headDelay(t);
        summary << " tap " << t + 1 << " at " << static_cast<double>(at) / c_fs << " s L " << left[at] << " R "
                << right[at] << ";";
    }
    summary << "\n";
}

void makeUpCharts(const std::string& dir, std::ofstream& summary)
{
    auto out = open(dir, "cc_makeup.txt");
    const size_t index = jp::findPoleMixingPreset("4 pole lp");
    const jp::PoleMixingPreset& preset = jp::c_poleMixingPresets[index];
    const jp::PoleMixingTuning tuning = jp::poleMixingTuningForPeak(440.0f, c_sampleRate);
    out << "@New plot: title=\"Filter tap at A4 with the gain of the pedal (make-up and level curve)\" "
           "labelx=\"frequency (Hz)\" "
           "labely=\"magnitude (dB)\" logx=true hzticks=true miny=-60 maxy=36\n";
    for (const float amount : {0.0f, 50.0f, 85.0f, 95.0f})
    {
        auto pedal = std::make_unique<jp::ChronochromaPedal>();
        pedal->setT1Module(static_cast<float>(jp::ChronochromaPedal::Module::Filter));
        pedal->setT1Amount(amount);
        pedal->reset();
        const double makeUp = static_cast<double>(pedal->filterGain(0));
        const double resonance =
            static_cast<double>(amount / 100.0f * tuning.oscillationThreshold / preset.resonanceFeedback);
        out << "#Amount " << amount << " %\n";
        double highest = -1e9;
        for (double hz = 20.0; hz <= 20000.0; hz *= 1.01)
        {
            const double level = toDb(makeUp * std::abs(jp::poleMixingResponse(preset, static_cast<double>(tuning.pole),
                                                                               resonance, hz, c_fs)));
            out << hz << " " << level << "\n";
            highest = std::max(highest, level);
        }
        const double at20 = toDb(
            makeUp * std::abs(jp::poleMixingResponse(preset, static_cast<double>(tuning.pole), resonance, 20.0, c_fs)));
        summary << "Filter with its gain, Amount " << amount << " %: gain " << toDb(makeUp) << " dB, 20 Hz " << at20
                << " dB, largest " << highest << " dB\n";
    }
}
}

namespace
{
// ---- BS.1770-4 loudness of a tap per module on two guitar recordings ----

struct Biquad
{
    double b0, b1, b2, a1, a2;
    double z1{0.0};
    double z2{0.0};
    double process(const double x)
    {
        const double y = b0 * x + z1;
        z1 = b1 * x - a1 * y + z2;
        z2 = b2 * x - a2 * y;
        return y;
    }
};

// ---- The pedal: consecutive tap times, All Sound Off ----

using Pedal = jp::ChronochromaPedal;

/// The pedal at a tempo with tap times (indices of the tap list), the taps that sound at level 100 % hard left (gain 1
/// on the left output), the others at level 0; Mix 100 %.
std::unique_ptr<Pedal> chainPedal(const double bpm, const std::array<const char*, 4>& times,
                                  const std::array<bool, 4>& sounding, const float feedback, const char* fbTime)
{
    auto pedal = std::make_unique<Pedal>();
    pedal->setTempo(static_cast<float>(bpm));
    pedal->setMix(100.0f);
    pedal->setFeedback(feedback);
    pedal->setFbTime(static_cast<float>(noteIndex(fbTime)));
    for (size_t t = 0; t < 4; ++t)
    {
        pedal->setTapTime(t, static_cast<float>(noteIndex(times[t])));
        pedal->setTapLevel(t, sounding[t] ? 100.0f : 0.0f);
        pedal->setTapPan(t, -100.0f);
    }
    pedal->reset();
    return pedal;
}

/// The left output for an input, in blocks of 128; a MIDI message (3 bytes) at a frame if one is given.
std::vector<float> runLeft(Pedal& pedal, const std::vector<float>& input, const size_t midiFrame = SIZE_MAX,
                           const std::array<uint8_t, 3>& midi = {})
{
    std::vector<float> left(input.size());
    std::vector<float> right(input.size());
    size_t pos = 0;
    while (pos < input.size())
    {
        size_t n = std::min<size_t>(128, input.size() - pos);
        if (midiFrame > pos && midiFrame < pos + n)
        {
            n = midiFrame - pos;
        }
        if (pos == midiFrame)
        {
            pedal.midi(midi.data(), 3);
        }
        const float* in[1] = {input.data() + pos};
        float* outs[2] = {left.data() + pos, right.data() + pos};
        pedal.process(in, outs, n);
        pos += n;
    }
    return left;
}

/// Samples from the input to the end of a chain of tap times: summed in beats, rounded once (as the pedal does).
size_t chainSamples(const std::array<const char*, 4>& times, const size_t taps, const double bpm)
{
    double beats = 0.0;
    for (size_t t = 0; t < taps; ++t)
    {
        beats += jp::c_noteValues[noteIndex(times[t])].beats;
    }
    return static_cast<size_t>(beats * 60.0 / bpm * c_fs + 0.5);
}

void tapArrivals(const std::string& dir, std::ofstream& summary)
{
    auto out = open(dir, "cc_taps.txt");
    const std::array<const char*, 4> defaults{"1/8", "1/8", "1/8", "1/8"};
    for (const double bpm : {60.0, 120.0, 180.0})
    {
        auto pedal = chainPedal(bpm, defaults, {true, true, true, false}, 35.0f, "1/4");
        std::vector<float> impulse(static_cast<size_t>(3.0 * c_fs), 0.0f);
        impulse[0] = 1.0f;
        out << "@New plot: title=\"Default taps, 1/8 each after the one before (at 1/8, 1/4, 1/4 D), feedback 1/4 at "
               "35 %, "
            << bpm << " bpm\" labelx=\"time (s)\" labely=\"amplitude\" miny=0 maxy=1.5\n#" << bpm << " bpm\n";
        writeStems(out, runLeft(*pedal, impulse));
    }

    // a chain with a silent tap, and the same chain with tap 1 shorter: every later tap moves with it
    auto chart = open(dir, "cc_chain.txt");
    chart
        << "@New plot: title=\"Times 1/4, 1/8 T (Level 0), 1/16, 1/8 D at 120 bpm (up), the same with T1 1/8 (down)\" "
           "labelx=\"time (s)\" labely=\"amplitude\" miny=-1.2 maxy=1.2\n";
    const std::array<const char*, 4> chain{"1/4", "1/8 T", "1/16", "1/8 D"};
    const std::array<const char*, 4> shorter{"1/8", "1/8 T", "1/16", "1/8 D"};
    std::vector<float> impulse(static_cast<size_t>(1.4 * c_fs), 0.0f);
    impulse[0] = 1.0f;
    auto first = chainPedal(120.0, chain, {true, false, true, true}, 0.0f, "1/4");
    chart << "#T1 1/4\n";
    writeStems(chart, runLeft(*first, impulse));
    auto second = chainPedal(120.0, shorter, {true, false, true, true}, 0.0f, "1/4");
    auto moved = runLeft(*second, impulse);
    std::transform(moved.begin(), moved.end(), moved.begin(), [](const float y) { return -y; });
    chart << "#T1 1/8\n";
    writeStems(chart, moved);
    summary << "chain 1/4, 1/8 T (Level 0), 1/16, 1/8 D at 120 bpm: taps at";
    for (size_t t = 0; t < 4; ++t)
    {
        summary << " " << static_cast<double>(first->headDelay(t)) / c_fs << " s";
    }
    summary << "; with T1 1/8 at";
    for (size_t t = 0; t < 4; ++t)
    {
        summary << " " << static_cast<double>(second->headDelay(t)) / c_fs << " s";
    }
    summary << "\n";

    // consecutive chains through the pedal: four equal values of every tap time and 20 random chains per tempo, an
    // impulse on every tap; each must land on the sample of its total
    size_t checked = 0;
    size_t wrong = 0;
    jp::Random random(11u);
    for (const double bpm : {40.0, 120.0, 300.0})
    {
        for (size_t c = 0; c < Pedal::c_tapTimeCount + 20; ++c)
        {
            std::array<const char*, 4> times{};
            for (size_t t = 0; t < 4; ++t)
            {
                const size_t index = c < Pedal::c_tapTimeCount ? c
                                                               : std::min(static_cast<size_t>(random.uniform() * 17.0f),
                                                                          Pedal::c_tapTimeCount - 1);
                times[t] = jp::c_noteValues[index].label;
            }
            auto pedal = chainPedal(bpm, times, {true, true, true, true}, 0.0f, "1/4");
            std::vector<float> input(chainSamples(times, 4, bpm) + 1, 0.0f);
            input[0] = 1.0f;
            const auto left = runLeft(*pedal, input);
            for (size_t t = 0; t < 4; ++t)
            {
                const size_t expected = chainSamples(times, t + 1, bpm);
                ++checked;
                const bool hit =
                    pedal->headDelay(t) == expected && left[expected] > 0.999f && std::abs(left[expected - 1]) < 1e-6f;
                wrong += hit ? 0 : 1;
            }
        }
    }
    std::vector<float> longest(chainSamples({"1/1", "1/1", "1/1", "1/1"}, 4, 40.0) + 1, 0.0f);
    summary << "consecutive taps through the pedal: " << checked
            << " arrivals (four equal values of each of the 17 tap times and 20 random chains, at 40, 120 and 300 "
               "bpm), "
            << wrong << " off their sample; four times 1/1 at 40 bpm end at " << longest.size() - 1
            << " samples, the line for 4/1 at 40 bpm is " << samplesOf("4/1", 40.0) << "\n";
}

void soundOffCharts(const std::string& dir, std::ofstream& summary)
{
    // tap 1 (1/4) through a Comb on A3 that rings for 10 s, feedback 80 % at 1/4; a 220 Hz sine of 0.05 for 0.5 s, then
    // silence; CC 120 at 1.5 s (in the middle of a block)
    const auto make = []
    {
        auto pedal = chainPedal(120.0, {"1/4", "1/8", "1/8", "1/8"}, {true, false, false, false}, 80.0f, "1/4");
        pedal->setTapModule(0, static_cast<float>(Pedal::Module::Comb));
        pedal->setTapNote(0, 9.0f);
        pedal->setTapOctave(0, 2.0f);
        pedal->setTapAmount(0, 100.0f);
        pedal->reset();
        return pedal;
    };
    std::vector<float> input(static_cast<size_t>(2.5 * c_fs), 0.0f);
    for (size_t n = 0; n < static_cast<size_t>(0.5 * c_fs); ++n)
    {
        input[n] = static_cast<float>(0.05 * std::sin(2.0 * c_pi * 220.0 * static_cast<double>(n) / c_fs));
    }
    const size_t off = static_cast<size_t>(1.5 * c_fs) + 37;
    const auto ringing = runLeft(*make(), input);
    const auto cleared = runLeft(*make(), input, off, {0xB0, 120, 0});
    auto out = open(dir, "cc_soundoff.txt");
    out << "@New plot: title=\"Comb on A3 (Amount 100 %) with feedback 80 %: without and with All Sound Off at 1.5 s\" "
           "labelx=\"time (s)\" labely=\"left output\" miny=-1 maxy=1\n#without\n";
    for (size_t n = 0; n < ringing.size(); n += 24)
    {
        out << static_cast<double>(n) / c_fs << " " << ringing[n] << "\n";
    }
    out << "#with CC 120\n";
    for (size_t n = 0; n < cleared.size(); n += 24)
    {
        out << static_cast<double>(n) / c_fs << " " << cleared[n] << "\n";
    }
    out << "@New plot: title=\"The 5 ms fade around the CC (every sample)\" labelx=\"time (ms after the CC)\" "
           "labely=\"left output\"\n#without\n";
    for (size_t n = off - 240; n < off + 480; ++n)
    {
        out << (static_cast<double>(n) - static_cast<double>(off)) / c_fs * 1000.0 << " " << ringing[n] << "\n";
    }
    out << "#with CC 120\n";
    for (size_t n = off - 240; n < off + 480; ++n)
    {
        out << (static_cast<double>(n) - static_cast<double>(off)) / c_fs * 1000.0 << " " << cleared[n] << "\n";
    }
    float steady = 0.0f;
    for (size_t n = off - 4800; n < off; ++n)
    {
        steady = std::max(steady, std::abs(cleared[n] - cleared[n - 1]));
    }
    float fading = 0.0f;
    for (size_t n = off; n <= off + 240; ++n)
    {
        fading = std::max(fading, std::abs(cleared[n] - cleared[n - 1]));
    }
    size_t lastSound = off;
    for (size_t n = off; n < cleared.size(); ++n)
    {
        lastSound = cleared[n] != 0.0f ? n : lastSound;
    }
    double after = 0.0;
    for (size_t n = off + 240; n < ringing.size(); ++n)
    {
        after += static_cast<double>(ringing[n]) * static_cast<double>(ringing[n]);
    }
    summary << "All Sound Off at 1.5 s: largest step " << fading << " in the fade, " << steady
            << " in the 0.1 s before; last non-zero sample " << (static_cast<double>(lastSound - off) / c_fs * 1000.0)
            << " ms after the CC; without the CC the rest rings at "
            << toDb(std::sqrt(after / static_cast<double>(ringing.size() - off - 240))) << " dB RMS\n";
}

/// Integrated loudness after ITU-R BS.1770-4 of a stereo signal (left and right weight 1): K-weighting with the
/// standard's 48 kHz coefficients, 400 ms blocks at 75 % overlap, absolute gate -70 LUFS, relative gate -10 LU.
double integratedLufs(const std::vector<float>& left, const std::vector<float>& right)
{
    std::vector<double> power(left.size(), 0.0);
    for (const auto* channel : {&left, &right})
    {
        Biquad shelf{1.53512485958697, -2.69169618940638, 1.19839281085285, -1.69065929318241, 0.73248077421585};
        Biquad highpass{1.0, -2.0, 1.0, -1.99004745483398, 0.99007225036621};
        for (size_t n = 0; n < channel->size(); ++n)
        {
            const double z = highpass.process(shelf.process(static_cast<double>((*channel)[n])));
            power[n] += z * z;
        }
    }
    constexpr size_t block{19200};
    constexpr size_t step{4800};
    std::vector<double> blocks;
    for (size_t start = 0; start + block <= power.size(); start += step)
    {
        double sum = 0.0;
        for (size_t n = start; n < start + block; ++n)
        {
            sum += power[n];
        }
        blocks.push_back(sum / static_cast<double>(block));
    }
    const auto loudness = [](const double meanPower) { return -0.691 + 10.0 * std::log10(meanPower); };
    const auto gatedMean = [&](const double gate)
    {
        double sum = 0.0;
        size_t count = 0;
        for (const double p : blocks)
        {
            if (loudness(p) > -70.0 && loudness(p) > gate)
            {
                sum += p;
                ++count;
            }
        }
        return count == 0 ? 0.0 : sum / static_cast<double>(count);
    };
    return loudness(gatedMean(loudness(gatedMean(-70.0)) - 10.0));
}

/// A mono 16-bit PCM WAV file as floats (the format of samples/).
std::vector<float> readWav16Mono(const std::string& path)
{
    std::ifstream in(path, std::ios::binary);
    const std::vector<char> data((std::istreambuf_iterator<char>(in)), std::istreambuf_iterator<char>());
    for (size_t i = 12; i + 8 <= data.size();)
    {
        uint32_t size = 0;
        std::memcpy(&size, &data[i + 4], 4);
        if (std::strncmp(&data[i], "data", 4) == 0)
        {
            std::vector<float> out(size / 2);
            for (size_t f = 0; f < out.size(); ++f)
            {
                int16_t sample = 0;
                std::memcpy(&sample, &data[i + 8 + 2 * f], 2);
                out[f] = static_cast<float>(sample) / 32767.0f;
            }
            return out;
        }
        i += 8 + size + (size & 1u);
    }
    std::cerr << "no audio in " << path << "\n";
    std::exit(1);
}

/// Loudness of tap 1 alone (1/8, level 100 %, centre, wet only, no feedback) with a module, input then 1 s of silence.
double tapLoudness(const std::vector<float>& input, const int module, const float amount, const float note,
                   const float octave)
{
    auto pedal = std::make_unique<jp::ChronochromaPedal>();
    pedal->setMix(100.0f);
    pedal->setFeedback(0.0f);
    pedal->setT1Time(7.0f); // 1/8
    pedal->setT1Level(100.0f);
    pedal->setT1Pan(0.0f);
    pedal->setT1Module(static_cast<float>(module));
    pedal->setT1Amount(amount);
    pedal->setT1Note(note);
    pedal->setT1Octave(octave);
    pedal->setT2Level(0.0f);
    pedal->setT3Level(0.0f);
    pedal->setT4Level(0.0f);
    pedal->reset();
    std::vector<float> x(input);
    x.resize(input.size() + 48000, 0.0f);
    std::vector<float> left(x.size());
    std::vector<float> right(x.size());
    for (size_t pos = 0; pos < x.size(); pos += 128)
    {
        const size_t n = std::min<size_t>(128, x.size() - pos);
        const float* in[1] = {x.data() + pos};
        float* outs[2] = {left.data() + pos, right.data() + pos};
        pedal->process(in, outs, n);
    }
    return integratedLufs(left, right);
}

double median(std::vector<double> values)
{
    std::sort(values.begin(), values.end());
    const size_t half = values.size() / 2;
    return values.size() % 2 == 1 ? values[half] : 0.5 * (values[half - 1] + values[half]);
}

void levelCharts(const std::string& dir, const std::string& samples, std::ofstream& summary)
{
    {
        std::vector<float> sine(10 * 48000);
        for (size_t n = 0; n < sine.size(); ++n)
        {
            sine[n] = static_cast<float>(std::sin(2.0 * c_pi * 1000.0 * static_cast<double>(n) / c_fs));
        }
        summary << "loudness meter: a full-scale 1 kHz sine in one channel "
                << integratedLufs(sine, std::vector<float>(sine.size(), 0.0f)) << " LUFS (BS.1770: -3.01)\n";
    }
    struct Material
    {
        const char* file;
        const char* name;
        std::array<bool, 12> inKey;
    };
    const std::array<Material, 2> materials{{
        {"guitar-c-major-scale-c3-c5.wav",
         "C major scale C3 to C5",
         {true, false, true, false, true, true, false, true, false, true, false, true}},
        {"guitar-a-minor-pentatonic-palm-muted.wav",
         "A minor pentatonic, palm muted",
         {true, false, true, false, true, false, false, true, false, true, false, false}},
    }};
    struct Module
    {
        int index;
        const char* name;
    };
    const std::array<Module, 3> modules{{{3, "Comb"}, {4, "Comb Odd"}, {1, "Filter"}}};
    // [module][material][amount step]: median over the notes in key (octaves 3 and 4); out of key for the summary
    std::array<std::array<std::array<double, 11>, 2>, 3> inKey{};
    std::array<std::array<std::array<double, 11>, 2>, 3> outOfKey{};
    auto out = open(dir, "cc_levels.txt");
    for (size_t m = 0; m < materials.size(); ++m)
    {
        const auto input = readWav16Mono(samples + "/" + materials[m].file);
        const double plain = tapLoudness(input, 0, 50.0f, 9.0f, 3.0f);
        for (size_t k = 0; k < modules.size(); ++k)
        {
            for (int step = 0; step <= 10; ++step)
            {
                std::vector<double> in;
                std::vector<double> off;
                for (int octave = 2; octave <= 3; ++octave)
                {
                    for (int note = 0; note < 12; ++note)
                    {
                        const double level = tapLoudness(input, modules[k].index, 10.0f * static_cast<float>(step),
                                                         static_cast<float>(note), static_cast<float>(octave)) -
                                             plain;
                        (materials[m].inKey[static_cast<size_t>(note)] ? in : off).push_back(level);
                    }
                }
                inKey[k][m][static_cast<size_t>(step)] = median(in);
                outOfKey[k][m][static_cast<size_t>(step)] = median(off);
            }
        }
        out << "@New plot: title=\"" << materials[m].name
            << ": tap with the module note in key (median), against the plain tap\" labelx=\"Amount (%)\" "
               "labely=\"loudness (LU)\" miny=-25 maxy=25\n";
        for (size_t k = 0; k < modules.size(); ++k)
        {
            for (const bool withCurve : {true, false})
            {
                out << "#" << modules[k].name << (withCurve ? "" : " without its level curve") << "\n";
                for (int step = 0; step <= 10; ++step)
                {
                    const float amount = 0.1f * static_cast<float>(step);
                    const double curve =
                        modules[k].index == 1
                            ? static_cast<double>(jp::ChronochromaPedal::filterLevelDb(amount))
                            : static_cast<double>(jp::ChronochromaPedal::combLevelDb(amount, modules[k].index == 4));
                    out << 10 * step << " " << inKey[k][m][static_cast<size_t>(step)] - (withCurve ? 0.0 : curve)
                        << "\n";
                }
            }
        }
    }
    out << "@New plot: title=\"The level curves of the pedal\" labelx=\"Amount (%)\" labely=\"gain (dB)\"\n";
    for (const auto& [name, odd, filter] : {std::tuple<const char*, bool, bool>{"Comb", false, false},
                                            {"Comb Odd", true, false},
                                            {"Filter", false, true}})
    {
        out << "#" << name << "\n";
        for (int a = 0; a <= 100; ++a)
        {
            const float amount = 0.01f * static_cast<float>(a);
            out << a << " "
                << (filter ? jp::ChronochromaPedal::filterLevelDb(amount)
                           : jp::ChronochromaPedal::combLevelDb(amount, odd))
                << "\n";
        }
    }
    for (size_t k = 0; k < modules.size(); ++k)
    {
        summary << modules[k].name
                << ", note in key, average of the two recordings (LU against the plain tap), Amount 0 to 100 % in "
                   "steps of 10:";
        for (size_t step = 0; step <= 10; ++step)
        {
            summary << " " << std::round(5.0 * (inKey[k][0][step] + inKey[k][1][step])) / 10.0;
        }
        summary << "; out of key:";
        for (size_t step = 0; step <= 10; ++step)
        {
            summary << " " << std::round(5.0 * (outOfKey[k][0][step] + outOfKey[k][1][step])) / 10.0;
        }
        summary << "\n";
    }
}
}

int main(const int argc, char* argv[])
{
    if (argc < 3)
    {
        std::cerr << "usage: ChronochromaExplore <output directory> <samples directory>\n";
        return 1;
    }
    const std::string dir = argv[1];
    auto summary = open(dir, "summary.txt");
    tapArrivals(dir, summary);
    feedbackHeadArrivals(summary);
    tempoChangeCharts(dir, summary);
    combCharts(dir, summary);
    lp24Charts(dir, summary);
    ringCharts(dir, summary);
    feedbackCharts(dir, summary);
    stereoCharts(dir, summary);
    makeUpCharts(dir, summary);
    levelCharts(dir, argv[2], summary);
    soundOffCharts(dir, summary);
    return 0;
}
