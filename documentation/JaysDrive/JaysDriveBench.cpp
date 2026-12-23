// Cost of the Jays Drive pedal and of each block of its signal path per 128 frames at 48 kHz, for
// documentation/JaysDrive (the section "Cost per block"), and the reference output that a change of the arithmetic is
// compared against. Not a chart program: built by hand for the Mac and cross-built for the Dwarf (the routine "Timing
// DSP on the device" in docs/working-with-claude-code.md); the numbers in the README are from the Dwarf run.
//
//   JaysDriveBench               prints the table
//   JaysDriveBench golden DIR    writes the pedal's output for a set of signals and knob settings as raw float32

#include <algorithm>
#include <array>
#include <chrono>
#include <cmath>
#include <cstddef>
#include <cstdio>
#include <cstring>
#include <memory>
#include <string>
#include <tuple>
#include <type_traits>
#include <vector>

#include "dsp/Circuit/DiodeClosedForm.h"
#include "dsp/Numbers/Random.h"
#include "plugins/jaysdrive/JaysDrivePedal.h"

namespace
{
using Pedal = jp::JaysDrivePedal;

constexpr double c_fs{48000.0};
constexpr double c_pi{3.14159265358979323846};
constexpr size_t c_samples{48000};
constexpr size_t c_high{4 * c_samples};
constexpr int c_runs{5};

volatile double g_sink{0.0};

struct Pots
{
    float gain{5.0f};
    float treble{5.0f};
    float output{5.0f};
};

/// White noise at -12 dBFS peak, the signal of tools/jp.py perf.
std::vector<float> noise(const size_t length)
{
    jp::Random random(7);
    std::vector<float> x(length);
    for (float& v : x)
    {
        v = 0.5f * (random.uniform() - 0.5f);
    }
    return x;
}

/// Decaying notes with eight harmonics, two a second.
std::vector<float> pluck(const size_t length)
{
    const std::array<double, 6> notes{82.41, 110.0, 146.83, 196.0, 246.94, 329.63};
    std::vector<float> x(length);
    const size_t note = static_cast<size_t>(c_fs / 2.0);
    for (size_t n = 0; n < length; ++n)
    {
        const double t = static_cast<double>(n % note) / c_fs;
        const double hz = notes[(n / note) % notes.size()];
        double v = 0.0;
        for (int h = 1; h <= 8; ++h)
        {
            v += std::sin(2.0 * c_pi * hz * h * t) / h;
        }
        x[n] = static_cast<float>(0.2 * std::exp(-6.0 * t) * v);
    }
    return x;
}

/// An exponential sine sweep from 20 Hz to 20 kHz at -6 dBFS.
std::vector<float> sweep(const size_t length)
{
    std::vector<float> x(length);
    const double seconds = static_cast<double>(length) / c_fs;
    const double k = std::log(1000.0);
    for (size_t n = 0; n < length; ++n)
    {
        const double t = static_cast<double>(n) / c_fs;
        x[n] = static_cast<float>(0.5 * std::sin(2.0 * c_pi * 20.0 * seconds / k * (std::exp(k * t / seconds) - 1.0)));
    }
    return x;
}

std::unique_ptr<Pedal> pedalAt(const Pots& pots)
{
    auto pedal = std::make_unique<Pedal>();
    pedal->setSampleRate(static_cast<float>(c_fs));
    pedal->setGain(pots.gain);
    pedal->setTreble(pots.treble);
    pedal->setOutput(pots.output);
    pedal->reset();
    return pedal;
}

/// work() with everything it calls inlined. Left to itself the compiler inlines less the more variants this file holds,
/// and a row then pays for calls that the next one does not.
template <typename Work>
__attribute__((flatten, noinline)) double inlined(Work&& work)
{
    return work();
}

/// The smallest time of c_runs calls, in microseconds per 128 frames for c_samples frames of work.
template <typename Work>
double time(Work&& work)
{
    double best = 1e12;
    for (int run = 0; run < c_runs; ++run)
    {
        const auto start = std::chrono::steady_clock::now();
        g_sink = inlined(work);
        const std::chrono::duration<double> taken = std::chrono::steady_clock::now() - start;
        best = std::min(best, taken.count());
    }
    return best * 1e6 / (static_cast<double>(c_samples) / 128.0);
}

/// The netlist of jp::DriveClipper, so that the bench can time its arithmetic and its diode solve apart; record()
/// checks that both give the same current.
struct ClipperParts
{
    jp::LinearNetwork<8, 10, 6, 2, 3> network;

    explicit ClipperParts(const jp::JaysDriveValues& v, const double gain)
    {
        const int buffer = network.inputNode(0);
        const int gainStage = network.inputNode(1);
        const int ground = network.c_ground;
        network.resistor(0, buffer, 0, v.r5);
        network.capacitor(0, buffer, 0, v.c4);
        network.resistor(1, 0, ground, v.r8);
        network.capacitor(1, 0, 1, v.c6);
        network.resistor(2, 1, ground, v.r9);
        network.resistor(3, 0, 2, gain * v.gainPot);
        network.resistor(4, 2, ground, (1.0 - gain) * v.gainPot);
        network.resistor(5, 2, ground, v.r17);
        network.capacitor(2, 2, 3, v.c12);
        network.resistor(6, 3, ground, v.r18);
        network.capacitor(3, gainStage, 5, v.c9);
        network.resistor(7, 5, 6, v.r13);
        network.capacitor(4, 6, 7, v.c10);
        network.resistor(8, 7, ground, v.r16);
        network.capacitor(5, 2, 4, v.c11);
        network.resistor(9, 4, 7, v.r15);
        network.port(6, ground);
        network.currentOutput(0, 5);
        network.currentOutput(1, 6);
        network.currentOutput(2, 8);
        network.setSampleRate(4.0 * c_fs);
        network.update();
    }
};

/// A diode pair that computes one more exp, or one more log1p, each depending on the first: the difference in the
/// solve's time is what one of them costs where it is.
struct Twice
{
    jp::DiodePair pair;
    bool logarithm{false};

    void evaluate(const double v, double& current, double& conductance) const noexcept
    {
        pair.evaluate(v, current, conductance);
        if (!logarithm)
        {
            current += 1e-30 * std::exp(v / pair.forward.emissionVolts + 1e-30 * current);
        }
    }

    [[nodiscard]] double voltageBound(const double sign, const double amps) const noexcept
    {
        const double bound = pair.voltageBound(sign, amps);
        return logarithm ? bound + 1e-30 * pair.voltageBound(sign, amps + 1e-30 * bound) : bound;
    }
};

/// The blocks of the pedal at fixed knobs, and what each of them sees in one second of a signal.
struct Recorded
{
    Pots pots;
    std::vector<float> in;
    std::vector<double> buffered;
    std::vector<float> high;
    std::vector<jp::DriveInputNetwork::Out> network;
    std::vector<double> amplified;
    std::vector<double> openVolts;
    std::vector<double> diodeAmps;
    std::vector<double> sumAmps;
    std::vector<float> summed;
    std::vector<double> toneIn;
    std::vector<double> dry;
    std::vector<double> toneOut;
    double ohm{0.0};
    double steps{0.0};
};

struct Blocks
{
    jp::DriveInputBuffer buffer;
    jp::DriveInputNetwork input;
    jp::DriveGainStage stage;
    jp::DriveClipper clipper;
    jp::DriveSummingStage summing;
    jp::DriveToneStage tone;
    jp::DriveOutputNetwork out;

    explicit Blocks(const Pots& pots)
    {
        const jp::JaysDriveValues values;
        buffer.setValues(values);
        input.setValues(values);
        stage.setValues(values);
        clipper.setValues(values);
        summing.setValues(values);
        tone.setValues(values);
        out.setValues(values);
        buffer.setSampleRate(c_fs);
        input.setSampleRate(4.0 * c_fs);
        stage.setSampleRate(4.0 * c_fs);
        clipper.setSampleRate(4.0 * c_fs);
        summing.setSampleRate(4.0 * c_fs);
        tone.setSampleRate(c_fs);
        out.setSampleRate(c_fs);
        const double gain = pots.gain / 10.0f;
        input.setGain(gain);
        input.update();
        stage.setGain(gain);
        clipper.setGain(gain);
        clipper.update();
        tone.setTreble(pots.treble / 10.0f);
        out.setLevel(pots.output / 10.0f);
        out.update();
    }
};

/// The half-band filters around the circuit and the pedal's one sample delays, with `drive` for the circuit.
struct Resampling
{
    jp::HalfbandKernel<Pedal::c_halfbandTaps> kernel{
        jp::designHalfband<Pedal::c_halfbandTaps>(Pedal::c_halfbandAttenuationDb)};
    jp::HalfbandInterpolator<Pedal::c_halfbandTaps> up2{kernel};
    jp::HalfbandInterpolator<Pedal::c_halfbandTaps> up4{kernel};
    jp::HalfbandDecimator<Pedal::c_halfbandTaps> down4{kernel};
    jp::HalfbandDecimator<Pedal::c_halfbandTaps> down2{kernel};
    float held2{0.0f};
    float held4{0.0f};
    float late{0.0f};

    template <typename Drive>
    float process(const float buffered, Drive&& drive)
    {
        float first = 0.0f;
        float second = 0.0f;
        up2.process(buffered, first, second);
        const auto twice = [&](const float sample)
        {
            float a = 0.0f;
            float b = 0.0f;
            up4.process(sample, a, b);
            const float x = drive(a);
            const float y = drive(b);
            const float value = down4.process(held4, x);
            held4 = y;
            const float out = late;
            late = value;
            return out;
        };
        const float a = twice(first);
        const float b = twice(second);
        const float summed = down2.process(held2, a);
        held2 = b;
        return summed;
    }
};

Recorded record(const Pots& pots, const std::vector<float>& x)
{
    Recorded r;
    r.pots = pots;
    r.in = x;
    Blocks blocks{pots};
    Resampling resampling;
    const jp::JaysDriveValues values;
    ClipperParts parts{values, pots.gain / 10.0f};
    jp::DiodePort port;
    r.ohm = parts.network.portResistance();
    double largest = 0.0;
    std::array<double, Pedal::c_latencySamples> dry{};
    size_t dryPos = 0;
    double steps = 0.0;
    std::vector<float> out;
    for (const float in : x)
    {
        const double buffered = blocks.buffer.process(static_cast<double>(in * Pedal::c_inputVolts));
        r.buffered.push_back(buffered);
        const float summed =
            resampling.process(static_cast<float>(buffered),
                               [&](const float u)
                               {
                                   r.high.push_back(u);
                                   const auto network = blocks.input.process(u);
                                   r.network.push_back(network);
                                   const double amplified = blocks.stage.process(network.gainStageVolts);
                                   r.amplified.push_back(amplified);
                                   const std::array<double, 2> both{u, amplified};
                                   const double open = parts.network.openCircuitVolts(both);
                                   const double diode = port.solve(values.diodes, open, r.ohm);
                                   steps += port.iterations();
                                   std::array<double, 3> currents{};
                                   parts.network.process(both, diode, currents);
                                   const double clipped = blocks.clipper.process(u, amplified);
                                   largest =
                                       std::max(largest, std::abs(clipped - (currents[0] + currents[1] + currents[2])));
                                   r.openVolts.push_back(open);
                                   r.diodeAmps.push_back(diode);
                                   r.sumAmps.push_back(network.sumAmps + clipped);
                                   const auto y = static_cast<float>(blocks.summing.process(network.sumAmps + clipped));
                                   r.summed.push_back(y);
                                   return y;
                               });
        const double delayed = dry[dryPos];
        dry[dryPos] = buffered;
        dryPos = (dryPos + 1) % dry.size();
        r.toneIn.push_back(summed);
        r.dry.push_back(delayed);
        const double toned = blocks.tone.process(summed);
        r.toneOut.push_back(toned);
        out.push_back(static_cast<float>(blocks.out.process(toned, delayed)) / Pedal::c_outputVolts);
    }
    r.steps = steps / static_cast<double>(r.high.size());

    std::vector<float> pedal = x;
    pedalAt(pots)->process(pedal.data(), pedal.data(), pedal.size());
    float off = 0.0f;
    for (size_t n = 0; n < out.size(); ++n)
    {
        off = std::max(off, std::abs(out[n] - pedal[n]));
    }
    std::printf("# check: bench path against the pedal %g, clipper parts against the clipper %g A\n",
                static_cast<double>(off), largest);
    return r;
}

struct Row
{
    const char* name;
    double us;
};

std::vector<Row> measure(const Recorded& r)
{
    const jp::JaysDriveValues values;
    const double gain = r.pots.gain / 10.0f;
    std::vector<Row> rows;

    rows.push_back({"whole pedal", time(
                                       [&]
                                       {
                                           auto pedal = pedalAt(r.pots);
                                           std::vector<float> out(r.in.size());
                                           pedal->process(r.in.data(), out.data(), r.in.size());
                                           return static_cast<double>(out.back());
                                       })});
    rows.push_back({"input buffer", time(
                                        [&]
                                        {
                                            Blocks blocks{r.pots};
                                            double sum = 0.0;
                                            for (const float v : r.in)
                                            {
                                                sum += blocks.buffer.process(v);
                                            }
                                            return sum;
                                        })});
    rows.push_back({"half-band filters", time(
                                             [&]
                                             {
                                                 Resampling resampling;
                                                 double sum = 0.0;
                                                 size_t k = 0;
                                                 for (const double v : r.buffered)
                                                 {
                                                     sum += resampling.process(static_cast<float>(v),
                                                                               [&](float) { return r.summed[k++]; });
                                                 }
                                                 return sum;
                                             })});
    rows.push_back({"input network", time(
                                         [&]
                                         {
                                             Blocks blocks{r.pots};
                                             double sum = 0.0;
                                             for (const float u : r.high)
                                             {
                                                 sum += blocks.input.process(u).sumAmps;
                                             }
                                             return sum;
                                         })});
    rows.push_back({"gain stage", time(
                                      [&]
                                      {
                                          Blocks blocks{r.pots};
                                          double sum = 0.0;
                                          for (const auto& n : r.network)
                                          {
                                              sum += blocks.stage.process(n.gainStageVolts);
                                          }
                                          return sum;
                                      })});
    rows.push_back({"clipper, whole", time(
                                          [&]
                                          {
                                              Blocks blocks{r.pots};
                                              double sum = 0.0;
                                              for (size_t k = 0; k < c_high; ++k)
                                              {
                                                  sum += blocks.clipper.process(r.high[k], r.amplified[k]);
                                              }
                                              return sum;
                                          })});
    rows.push_back({"  its matrix arithmetic", time(
                                                   [&]
                                                   {
                                                       ClipperParts parts{values, gain};
                                                       double sum = 0.0;
                                                       std::array<double, 3> out{};
                                                       for (size_t k = 0; k < c_high; ++k)
                                                       {
                                                           const std::array<double, 2> in{r.high[k], r.amplified[k]};
                                                           sum += parts.network.openCircuitVolts(in);
                                                           parts.network.process(in, r.diodeAmps[k], out);
                                                           sum += out[0] + out[1] + out[2];
                                                       }
                                                       return sum;
                                                   })});
    const auto solve = [&](const auto& law)
    {
        return time(
            [&]
            {
                jp::DiodePort port;
                double sum = 0.0;
                for (const double open : r.openVolts)
                {
                    sum += port.solve(law, open, r.ohm);
                }
                return sum;
            });
    };
    const double once = solve(values.diodes);
    rows.push_back({"  its diode solve", once});
    // one more call per Newton step, and one more per sample
    rows.push_back({"    of it exp", (solve(Twice{values.diodes, false}) - once)});
    rows.push_back({"    of it log1p", (solve(Twice{values.diodes, true}) - once)});
    rows.push_back({"summing stage", time(
                                         [&]
                                         {
                                             Blocks blocks{r.pots};
                                             double sum = 0.0;
                                             for (const double amps : r.sumAmps)
                                             {
                                                 sum += blocks.summing.process(amps);
                                             }
                                             return sum;
                                         })});
    rows.push_back({"tone stage", time(
                                      [&]
                                      {
                                          Blocks blocks{r.pots};
                                          double sum = 0.0;
                                          for (const double v : r.toneIn)
                                          {
                                              sum += blocks.tone.process(v);
                                          }
                                          return sum;
                                      })});
    rows.push_back({"output network", time(
                                          [&]
                                          {
                                              Blocks blocks{r.pots};
                                              double sum = 0.0;
                                              for (size_t n = 0; n < c_samples; ++n)
                                              {
                                                  sum += blocks.out.process(r.toneOut[n], r.dry[n]);
                                              }
                                              return sum;
                                          })});
    return rows;
}

/// The math library's exp with the cheap bound, and the two halves of jp::NewtonFewerSteps.
struct LibmCheapBound : jp::LibmMath
{
    [[nodiscard]] static double log1p(const double x) noexcept
    {
        return jp::PolynomialMath::log1p(x);
    }
};

struct WideStop
{
    static constexpr double c_lastStepVolts{jp::NewtonFewerSteps::c_lastStepVolts};
    static constexpr bool c_extrapolate{false};
};

struct Extrapolate
{
    static constexpr double c_lastStepVolts{jp::NewtonDefaults::c_lastStepVolts};
    static constexpr bool c_extrapolate{true};
};

struct Variant
{
    const char* name;
    double us{0.0};
    double steps{0.0};
    double volts{0.0}; ///< largest distance from the root
};

/// The root for every c_every-th recorded open circuit voltage, by bisection with the math library.
constexpr size_t c_every{8};

std::vector<double> roots(const Recorded& r)
{
    const jp::DiodePair pair = jp::JaysDriveValues{}.diodes;
    std::vector<double> result;
    for (size_t n = 0; n < r.openVolts.size(); n += c_every)
    {
        const double p = r.openVolts[n];
        double low = std::min(0.0, p);
        double high = std::max(0.0, p);
        for (int i = 0; i < 60; ++i)
        {
            const double mid = 0.5 * (low + high);
            double current = 0.0;
            double conductance = 0.0;
            pair.evaluate(mid, current, conductance);
            (mid + r.ohm * current - p > 0.0 ? high : low) = mid;
        }
        result.push_back(0.5 * (low + high));
    }
    return result;
}

template <typename Port, typename Law>
Variant variant(const char* name, const Law& law, const Recorded& r, const std::vector<double>& exact)
{
    Variant result{name};
    result.us = time(
        [&]
        {
            Port port;
            double sum = 0.0;
            for (const double open : r.openVolts)
            {
                sum += port.solve(law, open, r.ohm);
            }
            return sum;
        });
    Port port;
    for (size_t n = 0; n < r.openVolts.size(); ++n)
    {
        std::ignore = port.solve(law, r.openVolts[n], r.ohm);
        if constexpr (!std::is_same_v<Port, jp::DiodeClosedForm>)
        {
            result.steps += port.iterations();
        }
        if (n % c_every == 0)
        {
            result.volts = std::max(result.volts, std::abs(port.volts() - exact[n / c_every]));
        }
    }
    result.steps /= static_cast<double>(r.openVolts.size());
    return result;
}

std::vector<Variant> variants(const Recorded& r)
{
    const jp::DiodePair today = jp::JaysDriveValues{}.diodes;
    const jp::BasicDiodePair<LibmCheapBound> cheapBound{today.forward, today.backward};
    const jp::BasicDiodePair<jp::PolynomialMath> polynomial{today.forward, today.backward};
    const jp::BasicDiodePair<jp::TableMath> table{today.forward, today.backward};
    const auto exact = roots(r);
    const jp::PreparedDiodePair<jp::LibmMath> todayPrepared{today};
    const jp::PreparedDiodePair<jp::PolynomialMath> polynomialPrepared{polynomial};
    const jp::PreparedDiodePair<jp::TableMath> tablePrepared{table};
    return {variant<jp::DiodePort>("today", today, r, exact),
            variant<jp::DiodePort>("cheap bound only", cheapBound, r, exact),
            variant<jp::DiodePort>("B polynomial exp", polynomial, r, exact),
            variant<jp::DiodePort>("C table exp", table, r, exact),
            variant<jp::DiodeClosedForm>("D closed form", today, r, exact),
            variant<jp::BasicDiodePort<WideStop>>("E wider stop step", today, r, exact),
            variant<jp::BasicDiodePort<Extrapolate>>("E extrapolated start", today, r, exact),
            variant<jp::BasicDiodePort<jp::NewtonFewerSteps>>("E both", today, r, exact),
            variant<jp::BasicDiodePort<jp::NewtonFewerSteps>>("B + E", polynomial, r, exact),
            variant<jp::BasicDiodePort<jp::NewtonFewerSteps>>("C + E", table, r, exact),
            variant<jp::DiodePort>("F fewer divisions", todayPrepared, r, exact),
            variant<jp::DiodePort>("B + F", polynomialPrepared, r, exact),
            variant<jp::DiodePort>("C + F", tablePrepared, r, exact),
            variant<jp::BasicDiodePort<jp::NewtonFewerSteps>>("B + E + F", polynomialPrepared, r, exact),
            variant<jp::BasicDiodePort<jp::NewtonFewerSteps>>("C + E + F", tablePrepared, r, exact)};
}

/// The pedal while one knob never settles: the circuit is solved again every Pedal::c_controlSamples samples.
double moving(const std::vector<float>& x, void (Pedal::*set)(float))
{
    return time(
        [&]
        {
            auto pedal = pedalAt({});
            std::vector<float> out(x.size());
            float value = 2.0f;
            for (size_t at = 0; at < x.size(); at += 128)
            {
                (pedal.get()->*set)(value);
                value = 10.0f - value;
                pedal->process(x.data() + at, out.data() + at, std::min<size_t>(128, x.size() - at));
            }
            return static_cast<double>(out.back());
        });
}

void table()
{
    const std::array<const char*, 3> columns{"noise, mid", "notes, mid", "noise, all 10"};
    const std::array<Recorded, 3> recorded{record({}, noise(c_samples)), record({}, pluck(c_samples)),
                                           record({10.0f, 10.0f, 10.0f}, noise(c_samples))};
    std::array<std::vector<Row>, 3> results;
    for (size_t i = 0; i < recorded.size(); ++i)
    {
        results[i] = measure(recorded[i]);
    }
    std::printf("us per 128 frames at 48 kHz (a block is 2667 us)\n");
    std::printf("%-26s %14s %14s %14s\n", "", columns[0], columns[1], columns[2]);
    for (size_t row = 0; row < results[0].size(); ++row)
    {
        std::printf("%-26s %14.1f %14.1f %14.1f\n", results[0][row].name, results[0][row].us, results[1][row].us,
                    results[2][row].us);
    }
    std::printf("%-26s %14.2f %14.2f %14.2f\n", "Newton steps per sample", recorded[0].steps, recorded[1].steps,
                recorded[2].steps);
    std::printf("pedal while Gain moves %.1f, while Output moves %.1f (noise, mid)\n",
                moving(recorded[0].in, &Pedal::setGain), moving(recorded[0].in, &Pedal::setOutput));

    std::array<std::vector<Variant>, 3> solves;
    for (size_t i = 0; i < recorded.size(); ++i)
    {
        solves[i] = variants(recorded[i]);
    }
    std::printf(
        "\ndiode solve alone, port resistance %.0f ohm; Newton steps of noise, mid; largest error of the three\n",
        recorded[0].ohm);
    std::printf("%-26s %14s %14s %14s %7s %12s\n", "", columns[0], columns[1], columns[2], "steps", "error V");
    for (size_t row = 0; row < solves[0].size(); ++row)
    {
        const double error = std::max({solves[0][row].volts, solves[1][row].volts, solves[2][row].volts});
        std::printf("%-26s %14.1f %14.1f %14.1f %7.2f %12.2g\n", solves[0][row].name, solves[0][row].us,
                    solves[1][row].us, solves[2][row].us, solves[0][row].steps, error);
    }
}

bool golden(const std::string& dir)
{
    constexpr size_t length{2 * c_samples};
    const std::array<std::pair<const char*, std::vector<float>>, 3> signals{
        {{"noise", noise(length)}, {"notes", pluck(length)}, {"sweep", sweep(length)}}};
    const std::array<std::pair<const char*, Pots>, 4> settings{
        {{"mid", {}}, {"min", {0, 0, 10}}, {"max", {10, 10, 10}}, {"dark", {10, 0, 5}}}};
    const auto write = [&dir](const std::string& name, const std::vector<float>& data)
    {
        const std::string path = dir + "/" + name + ".f32";
        std::FILE* file = std::fopen(path.c_str(), "wb");
        if (file == nullptr)
        {
            std::printf("cannot write %s\n", path.c_str());
            return false;
        }
        const bool all = std::fwrite(data.data(), sizeof(float), data.size(), file) == data.size();
        std::fclose(file);
        return all;
    };
    bool ok = true;
    for (const auto& [signalName, signal] : signals)
    {
        for (const auto& [settingName, pots] : settings)
        {
            std::vector<float> out = signal;
            pedalAt(pots)->process(out.data(), out.data(), out.size());
            ok = write(std::string{signalName} + "_" + settingName, out) && ok;
        }
        // every knob moves eight times
        auto pedal = pedalAt({});
        std::vector<float> out = signal;
        for (size_t step = 0; step < 8; ++step)
        {
            pedal->setGain(static_cast<float>((step * 7) % 11));
            pedal->setTreble(static_cast<float>((step * 4) % 11));
            pedal->setOutput(static_cast<float>(3 + (step * 5) % 8));
            const size_t at = step * length / 8;
            pedal->process(signal.data() + at, out.data() + at, length / 8);
        }
        ok = write(std::string{signalName} + "_moving", out) && ok;
    }
    return ok;
}
}

int main(int argc, char** argv)
{
    if (argc == 3 && std::strcmp(argv[1], "golden") == 0)
    {
        return golden(argv[2]) ? 0 : 1;
    }
    table();
    return 0;
}
