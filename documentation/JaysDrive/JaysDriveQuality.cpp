// What the cheaper ways to solve the diode pair (documentation/JaysDrive, "Diode solve variants") do to the sound of
// the whole pedal, against the reference solve (jp::DriveReferenceSolve): null test on guitar recordings, sines and a
// sweep, over Gain and input level, spectra, small signal response, harmonics, aliasing, ten minutes of signal and a
// long silence after it. Writes documentation/Plot/PyConPlot.py text files and summary_quality.txt into the directory
// given as first argument; the further arguments are WAV files of guitar (mono, 16 bit, 48 kHz).

#include <algorithm>
#include <array>
#include <cmath>
#include <complex>
#include <cstddef>
#include <cstdint>
#include <cstdlib>
#include <cstring>
#include <fstream>
#include <future>
#include <iostream>
#include <iterator>
#include <string>
#include <vector>

#include "JaysDriveShared.h"
#include "dsp/Circuit/DiodeClosedForm.h"

namespace
{
using jpdocs::c_fs;
using jpdocs::c_pi;
using jpdocs::Complex;
using jpdocs::curve;
using jpdocs::Curve;
using jpdocs::db;
using jpdocs::fft;
using jpdocs::Pedal;
using jpdocs::plot;
using jpdocs::Pots;
using Signal = std::vector<float>;

template <typename Port_, typename Math>
struct PairSolve
{
    using Port = Port_;
    using Law = jp::BasicDiodePair<Math>;
    static Law law(const jp::DiodePair& pair)
    {
        return {pair.forward, pair.backward};
    }
};

template <typename Port_, typename Math>
struct PreparedSolve
{
    using Port = Port_;
    using Law = jp::PreparedDiodePair<Math>;
    static Law law(const jp::DiodePair& pair)
    {
        return Law{jp::BasicDiodePair<Math>{pair.forward, pair.backward}};
    }
};

struct ClosedSolve
{
    using Port = jp::DiodeClosedForm;
    using Law = jp::DiodePair;
    static Law law(const jp::DiodePair& pair)
    {
        return pair;
    }
};

using Fewer = jp::BasicDiodePort<jp::NewtonFewerSteps>;

/// What one variant does: the pedal's output, or two chains run side by side for a long time.
struct Variant
{
    std::string name;
    Signal (*render)(const Pots& pots, const Signal& x);
    void (*longRun)(const Signal& loop, size_t loops, struct LongRun& result);
};

struct LongRun
{
    double firstDb{0.0}; ///< residual in the second pass of the loop, against the reference's output
    double lastDb{0.0};  ///< and in the last
    double drift{0.0};   ///< largest difference between the variant's second and last pass
};

template <typename Solve>
Signal render(const Pots& pots, const Signal& x)
{
    jpdocs::BasicChain<Solve> chain{4, pots};
    Signal y(x.size());
    for (size_t n = 0; n < x.size(); ++n)
    {
        y[n] = chain.process(x[n]);
    }
    return y;
}

double relativeDb(const double residual, const double reference)
{
    return 10.0 * std::log10(residual / std::max(reference, 1e-30) + 1e-30);
}

template <typename Solve>
void longRun(const Signal& loop, const size_t loops, LongRun& result)
{
    jpdocs::BasicChain<Solve> chain{4, {}};
    jpdocs::BasicChain<jp::DriveReferenceSolve> exact{4, {}};
    Signal second(loop.size());
    for (size_t pass = 0; pass < loops; ++pass)
    {
        double residual = 0.0;
        double reference = 0.0;
        for (size_t n = 0; n < loop.size(); ++n)
        {
            const float y = chain.process(loop[n]);
            const float a = exact.process(loop[n]);
            residual += static_cast<double>(y - a) * (y - a);
            reference += static_cast<double>(a) * a;
            if (pass == 1)
            {
                second[n] = y;
            }
            if (pass + 1 == loops)
            {
                result.drift = std::max(result.drift, static_cast<double>(std::abs(y - second[n])));
            }
        }
        if (pass == 1)
        {
            result.firstDb = relativeDb(residual, reference);
        }
        result.lastDb = relativeDb(residual, reference);
    }
}

template <typename Solve>
Variant variantOf(const std::string& name)
{
    return {name, &render<Solve>, &longRun<Solve>};
}

const std::vector<Variant>& variants()
{
    static const std::vector<Variant> result{
        variantOf<PairSolve<jp::DiodePort, jp::PolynomialMath>>("B polynomial exp"),
        variantOf<PairSolve<jp::DiodePort, jp::TableMath>>("C table exp"),
        variantOf<ClosedSolve>("D closed form"),
        variantOf<PairSolve<Fewer, jp::LibmMath>>("E fewer steps"),
        variantOf<PreparedSolve<Fewer, jp::PolynomialMath>>("B + E + F"),
        variantOf<jp::DriveDiodeSolve>("C + E + F, the pedal")};
    return result;
}

/// Runs work(variant index) for every variant at once.
template <typename Work>
void forEachVariant(Work&& work)
{
    std::vector<std::future<void>> running;
    for (size_t v = 0; v < variants().size(); ++v)
    {
        running.push_back(std::async(std::launch::async, [&work, v] { work(v); }));
    }
    for (auto& task : running)
    {
        task.get();
    }
}

/// A mono 16-bit PCM WAV file as floats.
Signal readWav(const std::string& path)
{
    std::ifstream in(path, std::ios::binary);
    const std::vector<char> data((std::istreambuf_iterator<char>(in)), std::istreambuf_iterator<char>());
    for (size_t i = 12; i + 8 <= data.size();)
    {
        uint32_t size = 0;
        std::memcpy(&size, &data[i + 4], 4);
        if (std::strncmp(&data[i], "data", 4) == 0)
        {
            Signal out(std::min<size_t>(size, data.size() - i - 8) / 2);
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

Signal sine(const double hz, const double amplitude, const size_t length)
{
    Signal x(length);
    for (size_t n = 0; n < length; ++n)
    {
        x[n] = static_cast<float>(amplitude * std::sin(2.0 * c_pi * hz * static_cast<double>(n) / c_fs));
    }
    return x;
}

Signal sweep()
{
    Signal x(static_cast<size_t>(4.0 * c_fs));
    const double seconds = static_cast<double>(x.size()) / c_fs;
    const double k = std::log(1000.0);
    for (size_t n = 0; n < x.size(); ++n)
    {
        const double t = static_cast<double>(n) / c_fs;
        x[n] = static_cast<float>(0.5 * std::sin(2.0 * c_pi * 20.0 * seconds / k * (std::exp(k * t / seconds) - 1.0)));
    }
    return x;
}

struct Residual
{
    double worstRmsDb{-300.0};
    double peakDb{-300.0};

    void add(const Signal& y, const Signal& exact)
    {
        double residual = 0.0;
        double reference = 0.0;
        double peak = 0.0;
        for (size_t n = 0; n < y.size(); ++n)
        {
            const double d = static_cast<double>(y[n]) - exact[n];
            residual += d * d;
            reference += static_cast<double>(exact[n]) * exact[n];
            peak = std::max(peak, std::abs(d));
        }
        worstRmsDb = std::max(worstRmsDb, relativeDb(residual, reference));
        peakDb = std::max(peakDb, db(peak));
    }
};

const std::vector<std::pair<std::string, Pots>> c_settings{{"all 5", {5, 5, 5}},
                                                           {"all 10", {10, 10, 10}},
                                                           {"Gain 0", {0, 10, 10}},
                                                           {"Gain 10, Treble 0", {10, 0, 5}}};

void nullTest(const std::vector<Signal>& recordings, std::ofstream& summary)
{
    std::vector<Signal> sines;
    for (const double hz : {82.41, 220.0, 440.0, 1000.0, 3000.0, 6000.0})
    {
        for (const double amplitude : {0.05, 0.2, 1.0})
        {
            sines.push_back(sine(hz, amplitude, static_cast<size_t>(0.5 * c_fs)));
        }
    }
    sines.push_back(sweep());
    const std::array<std::pair<const char*, const std::vector<Signal>*>, 2> kinds{
        {{"guitar recordings", &recordings}, {"sines and sweep", &sines}}};
    for (const auto& [kind, signals] : kinds)
    {
        std::vector<Residual> results(variants().size());
        for (const auto& [name, pots] : c_settings)
        {
            const std::vector<Signal>& inputs = *signals;
            std::vector<Signal> exact;
            for (const Signal& x : inputs)
            {
                exact.push_back(render<jp::DriveReferenceSolve>(pots, x));
            }
            forEachVariant(
                [&, &knobs = pots](const size_t v)
                {
                    for (size_t i = 0; i < inputs.size(); ++i)
                    {
                        results[v].add(variants()[v].render(knobs, inputs[i]), exact[i]);
                    }
                });
        }
        for (size_t v = 0; v < variants().size(); ++v)
        {
            summary << "null, " << kind << ", " << variants()[v].name << ": residual at most " << results[v].worstRmsDb
                    << " dB under the output (RMS), peak " << results[v].peakDb << " dBFS\n";
        }
    }
    summary << "\n";
}

void gainAndLevelChart(const std::string& dir, const std::vector<Signal>& recordings)
{
    // five seconds of each recording
    Signal guitar;
    for (const Signal& x : recordings)
    {
        guitar.insert(guitar.end(), x.begin(), x.begin() + std::min<std::ptrdiff_t>(5 * 48000, x.size()));
    }
    std::vector<Curve> overGain(variants().size());
    std::vector<Curve> overLevel(variants().size());
    for (int gain = 0; gain <= 10; ++gain)
    {
        const Pots pots{static_cast<float>(gain), 5, 5};
        const Signal exact = render<jp::DriveReferenceSolve>(pots, guitar);
        forEachVariant(
            [&](const size_t v)
            {
                Residual r;
                r.add(variants()[v].render(pots, guitar), exact);
                overGain[v].emplace_back(gain, r.worstRmsDb);
            });
    }
    for (int level = -80; level <= 0; level += 4)
    {
        const Signal x = sine(1000.0, std::pow(10.0, level / 20.0), 24000);
        const Signal exact = render<jp::DriveReferenceSolve>({}, x);
        forEachVariant(
            [&](const size_t v)
            {
                Residual r;
                r.add(variants()[v].render({}, x), exact);
                overLevel[v].emplace_back(level, r.worstRmsDb);
            });
    }
    std::ofstream out(dir + "/jd_quality_residual.txt");
    plot(out, "Residual over Gain, guitar recordings", "Gain", "dB under the output (RMS)", "miny=-200 maxy=-40");
    for (size_t v = 0; v < variants().size(); ++v)
    {
        curve(out, variants()[v].name, overGain[v]);
    }
    plot(out, "Residual over input level, 1 kHz", "input peak (dBFS)", "dB under the output (RMS)",
         "miny=-200 maxy=-40");
    for (size_t v = 0; v < variants().size(); ++v)
    {
        curve(out, variants()[v].name, overLevel[v]);
    }
}

constexpr size_t c_fftSize{65536};

/// Amplitudes in dBFS of the last c_fftSize samples.
std::vector<double> spectrum(const Signal& x)
{
    std::vector<Complex> a(x.end() - static_cast<std::ptrdiff_t>(c_fftSize), x.end());
    fft(a);
    std::vector<double> result(c_fftSize / 2);
    for (size_t bin = 0; bin < result.size(); ++bin)
    {
        result[bin] = db(2.0 * std::abs(a[bin]) / static_cast<double>(c_fftSize));
    }
    return result;
}

/// The largest bin of each of 300 logarithmic bands from 30 Hz to 20 kHz.
Curve bands(const std::vector<double>& s)
{
    constexpr int count{300};
    Curve result;
    for (int b = 0; b < count; ++b)
    {
        const double low = 30.0 * std::pow(20000.0 / 30.0, static_cast<double>(b) / count);
        const double high = 30.0 * std::pow(20000.0 / 30.0, static_cast<double>(b + 1) / count);
        const auto first = static_cast<size_t>(low * c_fftSize / c_fs);
        const auto last = std::max(first + 1, static_cast<size_t>(high * c_fftSize / c_fs));
        double most = -300.0;
        for (size_t bin = first; bin < last; ++bin)
        {
            most = std::max(most, s[bin]);
        }
        result.emplace_back(std::sqrt(low * high), most);
    }
    return result;
}

/// The frequency of bin k of the transform, k odd: its harmonics and aliases fall on different bins.
double binHz(const double wanted)
{
    return static_cast<double>(static_cast<size_t>(wanted * c_fftSize / c_fs) | 1u) * c_fs / c_fftSize;
}

void spectrumChart(const std::string& dir)
{
    std::ofstream out(dir + "/jd_quality_spectrum.txt");
    struct Case
    {
        std::string title;
        double hz;
        Pots pots;
    };
    for (const Case& c : {Case{"1 kHz at 0.2 V, Gain 10", 1000.0, {10, 5, 5}},
                          Case{"200 Hz at 0.2 V, default knobs", 200.0, {5, 5, 5}}})
    {
        const Signal x = sine(binHz(c.hz), 0.2, 3 * c_fftSize);
        const Signal exact = render<jp::DriveReferenceSolve>(c.pots, x);
        std::vector<Curve> residuals(variants().size());
        forEachVariant(
            [&](const size_t v)
            {
                Signal y = variants()[v].render(c.pots, x);
                for (size_t n = 0; n < y.size(); ++n)
                {
                    y[n] -= exact[n];
                }
                residuals[v] = bands(spectrum(y));
            });
        plot(out, "Output and residual spectra, " + c.title, "frequency (Hz)", "dBFS",
             "logx=true hzticks=true miny=-240 maxy=40");
        curve(out, "output, reference", bands(spectrum(exact)));
        for (size_t v = 0; v < variants().size(); ++v)
        {
            curve(out, variants()[v].name, residuals[v]);
        }
    }
}

/// Small signal gain in dB per bin, from the response to a small impulse.
std::vector<double> response(const Variant* variant, const Pots& pots)
{
    constexpr float impulse{1e-5f};
    constexpr size_t size{131072};
    Signal x(size, 0.0f);
    x[0] = impulse;
    const Signal y = variant != nullptr ? variant->render(pots, x) : render<jp::DriveReferenceSolve>(pots, x);
    std::vector<Complex> a(y.begin(), y.end());
    fft(a);
    std::vector<double> result;
    for (size_t bin = size_t{20 * size / 48000}; bin < size_t{20000 * size / 48000}; ++bin)
    {
        result.push_back(db(std::abs(a[bin]) / impulse));
    }
    return result;
}

void responseAndHarmonics(std::ofstream& summary)
{
    std::vector<double> off(variants().size(), 0.0);
    std::vector<double> offHz(variants().size(), 0.0);
    std::vector<double> offBelow(variants().size(), 0.0); // how far under its peak the response is there
    std::vector<double> harmonicsOff(variants().size(), 0.0);
    for (const Pots& pots : {Pots{5, 5, 5}, Pots{10, 10, 10}})
    {
        const auto exact = response(nullptr, pots);
        forEachVariant(
            [&](const size_t v)
            {
                const auto y = response(&variants()[v], pots);
                const double peak = *std::max_element(exact.begin(), exact.end());
                for (size_t i = 0; i < y.size(); ++i)
                {
                    if (std::abs(y[i] - exact[i]) > off[v])
                    {
                        off[v] = std::abs(y[i] - exact[i]);
                        offHz[v] = 20.0 + static_cast<double>(i) * c_fs / 131072.0;
                        offBelow[v] = peak - exact[i];
                    }
                }
            });
    }
    for (const double hz : {200.0, 1000.0})
    {
        const Pots pots{10, 5, 5};
        const size_t k = static_cast<size_t>(hz * c_fftSize / c_fs) | 1u;
        const Signal x = sine(binHz(hz), 0.2, 3 * c_fftSize);
        const auto exact = spectrum(render<jp::DriveReferenceSolve>(pots, x));
        forEachVariant(
            [&](const size_t v)
            {
                const auto y = spectrum(variants()[v].render(pots, x));
                for (size_t bin = k; bin < 15 * k && bin < y.size(); bin += k)
                {
                    if (exact[bin] > exact[k] - 90.0)
                    {
                        harmonicsOff[v] = std::max(harmonicsOff[v], std::abs(y[bin] - exact[bin]));
                    }
                }
            });
    }
    for (size_t v = 0; v < variants().size(); ++v)
    {
        summary << "small signal response 20 Hz to 20 kHz, " << variants()[v].name << ": off the reference by at most "
                << off[v] << " dB (at " << offHz[v] << " Hz, where the response is " << offBelow[v]
                << " dB under its peak); harmonics of 200 Hz and 1 kHz within 90 dB of the fundamental by at most "
                << harmonicsOff[v] << " dB\n";
    }
    summary << "\n";
}

/// Everything from 30 Hz to 20 kHz that is not a harmonic of the sine at bin k, in dB against the fundamental.
double aliasDb(const Signal& y, const size_t k)
{
    std::vector<Complex> a(y.end() - static_cast<std::ptrdiff_t>(c_fftSize), y.end());
    fft(a);
    double alias = 0.0;
    for (size_t bin = static_cast<size_t>(30.0 * c_fftSize / c_fs) + 1;
         bin <= static_cast<size_t>(20000.0 * c_fftSize / c_fs); ++bin)
    {
        if (bin % k != 0)
        {
            alias += std::norm(a[bin]);
        }
    }
    return 10.0 * std::log10(alias / std::norm(a[k]) + 1e-30);
}

void aliasing(std::ofstream& summary)
{
    const std::vector<std::pair<Pots, double>> cases{
        {{5, 5, 5}, 0.2}, {{10, 5, 5}, 0.2}, {{10, 10, 5}, 0.2}, {{10, 10, 5}, 1.0}};
    const std::vector<double> frequencies{110, 330, 880, 1319, 2500, 5000, 8000, 10000};
    std::vector<double> worst(variants().size(), -300.0);
    std::vector<double> more(variants().size(), -300.0);
    double worstReference = -300.0;
    for (const auto& [pots, volts] : cases)
    {
        for (const double wanted : frequencies)
        {
            const size_t k = static_cast<size_t>(wanted * c_fftSize / c_fs) | 1u;
            const Signal x = sine(binHz(wanted), volts, 3 * c_fftSize);
            const double exact = aliasDb(render<jp::DriveReferenceSolve>(pots, x), k);
            worstReference = std::max(worstReference, exact);
            forEachVariant(
                [&, &knobs = pots](const size_t v)
                {
                    const double level = aliasDb(variants()[v].render(knobs, x), k);
                    worst[v] = std::max(worst[v], level);
                    more[v] = std::max(more[v], level - exact);
                });
        }
    }
    summary << "aliasing and noise between the harmonics, reference: at most " << worstReference << " dB\n";
    for (size_t v = 0; v < variants().size(); ++v)
    {
        summary << "aliasing and noise between the harmonics, " << variants()[v].name << ": at most " << worst[v]
                << " dB, above the reference's at the same signal by at most " << more[v] << " dB\n";
    }
    summary << "\n";
}

void longRuns(const std::vector<Signal>& recordings, std::ofstream& summary)
{
    // ten minutes: ten seconds of guitar, sixty times
    Signal loop;
    for (const Signal& x : recordings)
    {
        loop.insert(loop.end(), x.begin(), x.begin() + std::min<std::ptrdiff_t>(48000 * 5 / 2, x.size()));
    }
    std::vector<LongRun> results(variants().size());
    forEachVariant([&](const size_t v) { variants()[v].longRun(loop, 60, results[v]); });
    for (size_t v = 0; v < variants().size(); ++v)
    {
        summary << "ten minutes, " << variants()[v].name << ": residual " << results[v].firstDb << " dB at the start, "
                << results[v].lastDb << " dB at the end; its own output moves by at most " << results[v].drift << "\n";
    }
    summary << "\n";
}

void silence(const std::vector<Signal>& recordings, std::ofstream& summary)
{
    Signal x(recordings.front().begin(), recordings.front().begin() + 2 * 48000);
    x.resize(x.size() + 60 * 48000, 0.0f);
    const Pots pots{10, 10, 10};
    const auto report = [&summary](const std::string& name, const Signal& y)
    {
        double peak = 0.0;
        size_t subnormal = 0;
        for (size_t n = 0; n < y.size(); ++n)
        {
            subnormal += std::fpclassify(y[n]) == FP_SUBNORMAL ? 1 : 0;
            if (n + 48000 >= y.size())
            {
                peak = std::max(peak, static_cast<double>(std::abs(y[n])));
            }
        }
        summary << "silence after signal at all 10, " << name << ": the last of 60 s peaks at " << db(peak) << " dBFS, "
                << subnormal << " subnormal samples\n";
    };
    report("reference", render<jp::DriveReferenceSolve>(pots, x));
    for (const Variant& variant : variants())
    {
        report(variant.name, variant.render(pots, x));
    }
}

/// The chain with the pedal's solve must be the pedal.
void check(const std::vector<Signal>& recordings, std::ofstream& summary)
{
    const Signal& x = recordings.front();
    Pedal pedal;
    pedal.setSampleRate(static_cast<float>(c_fs));
    pedal.reset();
    Signal y(x.size());
    pedal.process(x.data(), y.data(), x.size());
    const Signal chain = render<jp::DriveDiodeSolve>({}, x);
    float largest = 0.0f;
    for (size_t n = 0; n < x.size(); ++n)
    {
        largest = std::max(largest, std::abs(chain[n] - y[n]));
    }
    summary << "chain with the pedal's solve against the pedal: largest difference " << largest << "\n\n";
}
}

int main(int argc, char** argv)
{
    if (argc < 3)
    {
        std::cerr << "usage: " << argv[0] << " OUTDIR GUITAR.wav...\n";
        return 1;
    }
    const std::string dir{argv[1]};
    std::vector<Signal> recordings;
    for (int i = 2; i < argc; ++i)
    {
        recordings.push_back(readWav(argv[i]));
    }
    std::ofstream summary(dir + "/summary_quality.txt");
    check(recordings, summary);
    nullTest(recordings, summary);
    gainAndLevelChart(dir, recordings);
    spectrumChart(dir);
    responseAndHarmonics(summary);
    aliasing(summary);
    longRuns(recordings, summary);
    silence(recordings, summary);
    return 0;
}
