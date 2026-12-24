// Charts of Jays Copycat (plugins/jayscopycat/JaysCopycatPedal.h, dsp/Delays/HoldLoop.h, dsp/Filters/TapeRepeat.h) for
// documentation/JaysCopycat: what one Analog pass takes away against the transfer function, the ageing of a held loop
// per Age, a frozen loop and the layering of Feed against the level guard, the diffusion of the input, the stereo wet
// over Width, the arrival of the first repeat over Time and note values, Serial and Parallel Loop FX against the
// loop gain they should give, and what the switches Echo In and Feed In keep out of the loop. Writes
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

#include "dsp/Delays/HoldLoop.h"
#include "dsp/Filters/TapeRepeat.h"
#include "dsp/Numbers/NoteValue.h"
#include "dsp/Numbers/Random.h"
#include "plugins/jayscopycat/JaysCopycatPedal.h"
#include "tests/unit/TestHelpers.h"

namespace
{
using jp::JaysCopycatPedal;
using jp::test::c_pi;
using jp::test::toDb;
constexpr double c_fs{48000.0};
constexpr auto c_rate{static_cast<float>(c_fs)};

struct Out
{
    std::vector<float> left;
    std::vector<float> right;
    std::vector<float> send;
};

Out makeOut(const size_t length)
{
    return {std::vector<float>(length), std::vector<float>(length), std::vector<float>(length)};
}

/// The pedal over input and Return, in blocks of 128.
Out run(JaysCopycatPedal& pedal, const std::vector<float>& input, const std::vector<float>& returnIn)
{
    Out out = makeOut(input.size());
    for (size_t pos = 0; pos < input.size(); pos += 128)
    {
        const size_t n = std::min<size_t>(128, input.size() - pos);
        const float* in[2] = {input.data() + pos, returnIn.data() + pos};
        float* outs[3] = {out.left.data() + pos, out.right.data() + pos, out.send.data() + pos};
        pedal.process(in, outs, n);
    }
    return out;
}

Out run(JaysCopycatPedal& pedal, const std::vector<float>& input)
{
    return run(pedal, input, std::vector<float>(input.size(), 0.0f));
}

/// One sample per call, the Return being the Send of the sample before times gain: an effect that costs one sample.
Out runPatched(JaysCopycatPedal& pedal, const std::vector<float>& input, const float gain)
{
    Out out = makeOut(input.size());
    float previousSend = 0.0f;
    for (size_t i = 0; i < input.size(); ++i)
    {
        const float ret = gain * previousSend;
        const float* in[2] = {input.data() + i, &ret};
        float* outs[3] = {out.left.data() + i, out.right.data() + i, out.send.data() + i};
        pedal.process(in, outs, 1);
        previousSend = out.send[i];
    }
    return out;
}

/// Wet only, both sides the same.
void wetOnly(JaysCopycatPedal& pedal, const float timeMs)
{
    pedal.setSampleRate(c_rate);
    pedal.setMix(100.0f);
    pedal.setWidth(0.0f);
    pedal.setTime(timeMs);
}

std::vector<float> noise(const size_t length, const float amplitude, const uint64_t seed = 3)
{
    jp::Random random(seed);
    std::vector<float> out(length);
    for (auto& x : out)
    {
        x = amplitude * (2.0f * random.uniform() - 1.0f);
    }
    return out;
}

std::vector<float> sineBurst(const size_t length, const size_t burstLength, const double hz, const float amplitude)
{
    std::vector<float> out(length, 0.0f);
    for (size_t i = 0; i < burstLength; ++i)
    {
        out[i] = static_cast<float>(amplitude * std::sin(2.0 * c_pi * hz * static_cast<double>(i) / c_fs));
    }
    return out;
}

double rms(const std::vector<float>& x, const size_t from, const size_t to)
{
    double sum = 0.0;
    for (size_t i = from; i < to; ++i)
    {
        sum += static_cast<double>(x[i]) * x[i];
    }
    return std::sqrt(sum / static_cast<double>(to - from));
}

double peak(const std::vector<float>& x, const size_t from, const size_t to)
{
    double result = 0.0;
    for (size_t i = from; i < to && i < x.size(); ++i)
    {
        result = std::max(result, static_cast<double>(std::abs(x[i])));
    }
    return result;
}

// ---- one Analog pass against the transfer function of its filters ----

/// Gain of one pass in dB for a sine, through the pedal (held loop at Feedback 100, small signal).
double measuredPassDb(const double age, const double hz)
{
    JaysCopycatPedal pedal;
    wetOnly(pedal, 400.0f);
    pedal.setFeedback(100.0f);
    pedal.setRepeats(1.0f);
    pedal.setAge(static_cast<float>(age * 100.0));
    pedal.reset();
    constexpr size_t n{19200};
    const auto out = run(pedal, sineBurst(n * 3, 16000, hz, 0.05f));
    return toDb(rms(out.left, 2 * n + 4000, 2 * n + 12000) / rms(out.left, n + 4000, n + 12000));
}

void writeAge(const std::string& dir, std::ofstream& summary)
{
    std::ofstream file(dir + "/jc_age.txt");
    jp::TapeRepeat tape;
    tape.setSampleRate(c_rate);
    file
        << "@New plot: title=\"gain of one Analog pass in dB over Hz, theory (the transfer function)\" miny=-30 maxy=3 "
           "logx=true hzticks=true\n";
    for (const double age : {0.0, 0.25, 0.5, 0.75, 1.0})
    {
        tape.setAge(static_cast<float>(age));
        file << "#age_" << age * 100.0 << "\n";
        for (double hz = 20.0; hz <= 20000.0; hz *= std::exp2(1.0 / 6.0))
        {
            file << hz << " " << toDb(std::abs(tape.response(hz))) << "\n";
        }
    }
    file << "@New plot: title=\"measured through the pedal against the theory at Age 50 and 100, dB over Hz\" miny=-30 "
            "maxy=3 logx=true hzticks=true\n";
    for (const double age : {0.5, 1.0})
    {
        tape.setAge(static_cast<float>(age));
        file << "#theory_" << age * 100.0 << "\n";
        for (double hz = 25.0; hz <= 12600.0; hz *= std::cbrt(2.0))
        {
            file << hz << " " << toDb(std::abs(tape.response(hz))) << "\n";
        }
        file << "#measured_" << age * 100.0 << "\n";
        double worst = 0.0;
        for (double hz = 25.0; hz <= 12600.0; hz *= std::cbrt(2.0))
        {
            const double measured = measuredPassDb(age, hz);
            worst = std::max(worst, std::abs(measured - toDb(std::abs(tape.response(hz)))));
            file << hz << " " << measured << "\n";
        }
        summary << "Age " << age * 100.0 << ": largest difference between a pass through the pedal and the transfer "
                << "function, 25 Hz to 12.5 kHz: " << worst << " dB\n";
    }
    tape.setAge(0.7f);
    summary << "Age 70 at 9 kHz: " << toDb(std::abs(tape.response(9000.0))) << " dB per pass\n";
}

// ---- ageing, a frozen loop, layering and the guard ----

void writeAgeing(const std::string& dir, std::ofstream& summary)
{
    std::ofstream file(dir + "/jc_ageing.txt");
    constexpr size_t n{960};
    constexpr size_t c_passes{16};
    file << "@New plot: title=\"level of a held loop per pass in dB against the first pass (noise, 20 ms loop)\" "
            "miny=-40 maxy=3\n";
    const std::array<std::pair<const char*, std::pair<float, float>>, 5> settings{{{"1:1", {0.0f, 0.0f}},
                                                                                   {"Analog_age_25", {1.0f, 25.0f}},
                                                                                   {"Analog_age_50", {1.0f, 50.0f}},
                                                                                   {"Analog_age_75", {1.0f, 75.0f}},
                                                                                   {"Analog_age_100", {1.0f, 100.0f}}}};
    for (const auto& [name, setting] : settings)
    {
        JaysCopycatPedal pedal;
        wetOnly(pedal, 20.0f);
        pedal.setFeedback(100.0f);
        pedal.setRepeats(setting.first);
        pedal.setAge(setting.second);
        pedal.reset();
        // one pass of noise, then silence
        std::vector<float> input(n * (c_passes + 2), 0.0f);
        const auto burst = noise(n, 0.05f);
        std::copy(burst.begin(), burst.end(), input.begin());
        const auto held = run(pedal, input);
        file << "#" << name << "\n";
        const double first = rms(held.left, n, 2 * n);
        for (size_t pass = 1; pass <= c_passes; ++pass)
        {
            file << pass << " " << toDb(rms(held.left, pass * n, (pass + 1) * n) / first) << "\n";
        }
        if (std::string(name) == "1:1")
        {
            double difference = 0.0;
            for (size_t i = 0; i < n; ++i)
            {
                difference =
                    std::max(difference, static_cast<double>(std::abs(held.left[n + i] - held.left[c_passes * n + i])));
            }
            summary << "Feedback 100, Repeats 1:1: largest sample difference between pass 1 and pass " << c_passes
                    << ": " << difference << "\n";
        }
        else
        {
            summary << name << ": pass " << c_passes
                    << " against pass 1: " << toDb(rms(held.left, c_passes * n, (c_passes + 1) * n) / first) << " dB\n";
        }
    }

    file << "@New plot: title=\"peak of a held loop per pass, a 1 kHz tone layered in at Feed 100\" miny=0 maxy=1\n";
    for (const float amplitude : {0.05f, 0.1f, 0.2f})
    {
        JaysCopycatPedal pedal;
        wetOnly(pedal, 20.0f);
        pedal.setHold(1.0f);
        pedal.setFeed(100.0f);
        pedal.setRepeats(0.0f);
        pedal.reset();
        constexpr size_t passes{60};
        const auto out = run(pedal, sineBurst(n * (passes + 1), n * (passes + 1), 1000.0, amplitude));
        file << "#amplitude_" << amplitude << "\n";
        double last = 0.0;
        for (size_t pass = 0; pass < passes; ++pass)
        {
            last = peak(out.left, pass * n, (pass + 1) * n);
            file << pass + 1 << " " << last << "\n";
        }
        summary << "Hold, Feed 100, a tone of " << amplitude << " each pass: peak after " << passes << " passes "
                << last << " (the unguarded sum would be " << amplitude * passes << ")\n";
    }

    file << "@New plot: title=\"peak of a frozen loop (Hold, then Feed 0) per pass, loud noise\" miny=0 "
            "maxy=1\n#frozen\n";
    {
        JaysCopycatPedal pedal;
        wetOnly(pedal, 20.0f);
        pedal.setHold(1.0f);
        pedal.setFeed(100.0f);
        pedal.setRepeats(0.0f);
        pedal.reset();
        auto input = noise(n, 1.0f, 9);
        const double biggest = peak(input, 0, n);
        for (auto& x : input)
        {
            x = static_cast<float>(x * 0.83 / biggest);
        }
        input.resize(n * 6, 0.0f);
        run(pedal, input);
        pedal.setFeed(0.0f);
        run(pedal, std::vector<float>(n * 40, 0.0f));
        const auto frozen = run(pedal, std::vector<float>(n * 300, 0.0f));
        double first = 0.0;
        double lastPeak = 0.0;
        double difference = 0.0;
        for (size_t pass = 0; pass < 300; ++pass)
        {
            const double p = peak(frozen.left, pass * n, (pass + 1) * n);
            file << pass + 1 << " " << p << "\n";
            first = pass == 0 ? p : first;
            lastPeak = p;
        }
        for (size_t i = 0; i < n; ++i)
        {
            difference = std::max(difference, static_cast<double>(std::abs(frozen.left[i] - frozen.left[299 * n + i])));
        }
        summary << "Frozen loop (Hold, Feed 0) of noise with a peak of 0.83 at the input: peak in the first pass "
                << first << ", in the 300th " << lastPeak << ", largest sample difference " << difference << "\n";
    }

    std::ofstream guard(dir + "/jc_guard.txt");
    guard << "@New plot: title=\"level guard: output over input\" miny=-1.1 maxy=1.1\n#guard\n";
    for (int i = -150; i <= 150; ++i)
    {
        const float x = static_cast<float>(i) * 0.01f;
        guard << x << " " << jp::HoldLoop::softLimit(x) << "\n";
    }
    guard << "#identity\n";
    for (int i = -110; i <= 110; ++i)
    {
        guard << i * 0.01 << " " << i * 0.01 << "\n";
    }
    summary << "Guard: 0.5 -> " << jp::HoldLoop::softLimit(0.5f) << ", 0.75 -> " << jp::HoldLoop::softLimit(0.75f)
            << ", 1 -> " << jp::HoldLoop::softLimit(1.0f) << ", 10 -> " << jp::HoldLoop::softLimit(10.0f) << "\n";
}

// ---- diffusion, stereo ----

void writeDiffusion(const std::string& dir, std::ofstream& summary)
{
    std::ofstream file(dir + "/jc_diffusion.txt");
    constexpr size_t n{4800};
    file
        << "@New plot: title=\"first repeat of an impulse: energy per ms in dB against the whole, over ms after Time\" "
           "miny=-80 maxy=0\n";
    for (const float diffusion : {0.0f, 25.0f, 50.0f, 100.0f})
    {
        JaysCopycatPedal pedal;
        wetOnly(pedal, 100.0f);
        pedal.setFeedback(0.0f);
        pedal.setDiffusion(diffusion);
        pedal.reset();
        std::vector<float> input(n + 4800, 0.0f);
        input[0] = 0.5f;
        const auto out = run(pedal, input);
        double total = 0.0;
        for (size_t i = n - 96; i < out.left.size(); ++i)
        {
            total += static_cast<double>(out.left[i]) * out.left[i];
        }
        file << "#diffusion_" << diffusion << "\n";
        double cumulative = 0.0;
        double ninety = -1.0;
        for (int ms = -2; ms < 100; ++ms)
        {
            double energy = 0.0;
            for (size_t i = 0; i < 48; ++i)
            {
                const double v = out.left[static_cast<size_t>(static_cast<int>(n) + ms * 48 + static_cast<int>(i))];
                energy += v * v;
            }
            cumulative += energy;
            if (ninety < 0.0 && cumulative > 0.9 * total)
            {
                ninety = ms + 1;
            }
            file << ms << " " << std::max(toDb(std::sqrt(energy / total)), -120.0) << "\n";
        }
        summary << "Diffusion " << diffusion << ": 90 % of the energy of the first repeat within " << ninety
                << " ms after Time\n";
    }
}

void writeStereo(const std::string& dir, std::ofstream& summary)
{
    std::ofstream file(dir + "/jc_stereo.txt");
    constexpr size_t n{4800};
    constexpr size_t burst{2400};
    std::vector<std::pair<double, double>> correlation;
    std::vector<std::pair<double, double>> power;
    for (int width = 0; width <= 100; width += 10)
    {
        JaysCopycatPedal pedal;
        wetOnly(pedal, 100.0f);
        pedal.setFeedback(0.0f);
        pedal.setWidth(static_cast<float>(width));
        pedal.reset();
        std::vector<float> input(n + burst + 3000, 0.0f);
        const auto source = noise(burst, 0.3f, 11);
        std::copy(source.begin(), source.end(), input.begin());
        const auto out = run(pedal, input);
        double ll = 0.0;
        double rr = 0.0;
        double lr = 0.0;
        double xx = 0.0;
        for (size_t i = 0; i < burst; ++i)
        {
            xx += static_cast<double>(source[i]) * source[i];
        }
        for (size_t i = n; i < out.left.size(); ++i)
        {
            ll += static_cast<double>(out.left[i]) * out.left[i];
            rr += static_cast<double>(out.right[i]) * out.right[i];
            lr += static_cast<double>(out.left[i]) * out.right[i];
        }
        correlation.emplace_back(width, lr / std::sqrt(ll * rr));
        power.emplace_back(width, toDb(std::sqrt(0.5 * (ll + rr) / xx)));
    }
    file << "@New plot: title=\"correlation of left and right over Width in percent\" miny=-0.2 "
            "maxy=1.05\n#correlation\n";
    for (const auto& [width, value] : correlation)
    {
        file << width << " " << value << "\n";
    }
    file << "@New plot: title=\"level of the wet over Width in dB (left and right power against the input burst)\" "
            "miny=-6 maxy=1\n#level\n";
    double lowest = 0.0;
    for (const auto& [width, value] : power)
    {
        file << width << " " << value << "\n";
        lowest = std::min(lowest, value);
    }
    summary << "Width 0: correlation " << correlation.front().second << ", Width 100: " << correlation.back().second
            << ", lowest correlation "
            << std::min_element(correlation.begin(), correlation.end(),
                                [](auto a, auto b) { return a.second < b.second; })
                   ->second
            << "\n";
    summary << "Wet level over Width: Width 0 " << power.front().second << " dB, Width 100 " << power.back().second
            << " dB, lowest " << lowest << " dB\n";
}

// ---- time ----

void writeTime(const std::string& dir, std::ofstream& summary)
{
    std::ofstream file(dir + "/jc_time.txt");
    file << "@New plot: title=\"arrival of the first repeat minus Time in samples, over Time in ms\" miny=-5 maxy=5 "
            "logx=true\n#error\n";
    double worst = 0.0;
    for (const float ms : {20.0f, 30.0f, 50.0f, 75.0f, 100.0f, 150.0f, 200.0f, 300.0f, 500.0f, 750.0f, 1000.0f, 1500.0f,
                           2000.0f, 3000.0f, 5000.0f, 7500.0f, 8000.0f})
    {
        JaysCopycatPedal pedal;
        wetOnly(pedal, ms);
        pedal.setFeedback(0.0f);
        pedal.reset();
        const auto expected = static_cast<size_t>(std::lround(static_cast<double>(ms) * 48.0));
        std::vector<float> input(expected + 300, 0.0f);
        input[0] = 0.5f;
        const auto out = run(pedal, input);
        size_t at = 1;
        for (size_t i = 1; i < out.left.size(); ++i)
        {
            if (std::abs(out.left[i]) > std::abs(out.left[at]))
            {
                at = i;
            }
        }
        const double error = static_cast<double>(at) - static_cast<double>(expected);
        worst = std::max(worst, std::abs(error));
        file << ms << " " << error << "\n";
    }
    summary << "Time 20 ms to 8 s: largest error of the first repeat " << worst << " samples\n";

    size_t exact = 0;
    size_t total = 0;
    for (const double bpm : {60.0, 120.0, 180.0})
    {
        for (size_t note = 0; note < JaysCopycatPedal::c_noteCount; ++note)
        {
            JaysCopycatPedal pedal;
            wetOnly(pedal, 500.0f);
            pedal.setSync(1.0f);
            pedal.setTempo(static_cast<float>(bpm));
            pedal.setNote(static_cast<float>(note));
            const auto wanted = std::min(jp::noteValueSamples(note, bpm, c_fs), static_cast<size_t>(8 * 48000));
            ++total;
            exact += pedal.delaySamples() == wanted ? 1 : 0;
        }
    }
    summary << "Note values at 60, 120 and 180 bpm: " << exact << " of " << total
            << " equal to the note value in samples (clamped to 8 s)\n";
}

// ---- switches ----

/// Feeds input[from, to) to the pedal and appends the left output to out.
void append(JaysCopycatPedal& pedal, const std::vector<float>& input, const size_t from, const size_t to,
            std::vector<float>& out)
{
    const std::vector<float> part(input.begin() + static_cast<std::ptrdiff_t>(from),
                                  input.begin() + static_cast<std::ptrdiff_t>(to));
    const auto y = run(pedal, part);
    out.insert(out.end(), y.left.begin(), y.left.end());
}

void writeSwitches(const std::string& dir, std::ofstream& summary)
{
    std::ofstream file(dir + "/jc_switches.txt");
    constexpr size_t n{4800}; // the 100 ms loop, one point of the charts
    const auto level = [&file](const std::vector<float>& x)
    {
        for (size_t pass = 0; pass < x.size() / n; ++pass)
        {
            file << 0.1 * static_cast<double>(pass) << " " << std::max(toDb(rms(x, pass * n, (pass + 1) * n)), -80.0)
                 << "\n";
        }
    };

    // Echo In: a burst at 0 s and at 1 s, the switch goes off at 0.6 s
    constexpr size_t length{n * 20};
    constexpr size_t switched{n * 6};
    constexpr size_t burstLength{1920};
    const auto burst = noise(burstLength, 0.1f);
    std::vector<float> first(length, 0.0f);
    std::copy(burst.begin(), burst.end(), first.begin());
    auto both = first;
    std::copy(burst.begin(), burst.end(), both.begin() + static_cast<std::ptrdiff_t>(n * 10));
    const auto echo = [&](const std::vector<float>& input, const bool switchOff)
    {
        JaysCopycatPedal pedal;
        wetOnly(pedal, 100.0f);
        pedal.setFeedback(70.0f);
        pedal.reset();
        std::vector<float> out;
        append(pedal, input, 0, switched, out);
        pedal.setEchoIn(switchOff ? 0.0f : 1.0f);
        append(pedal, input, switched, length, out);
        return out;
    };
    const auto open = echo(both, false);
    const auto closed = echo(both, true);
    const auto alone = echo(first, false);
    file << "@New plot: title=\"Echo In: wet level in dB over s; bursts at 0 and 1 s, Feedback 70, the switch off at "
            "0.6 s\" miny=-80 maxy=-20\n#switch_on\n";
    level(open);
    file << "#switched_off\n";
    level(closed);
    double difference = 0.0;
    for (size_t i = 0; i < length; ++i)
    {
        difference = std::max(difference, static_cast<double>(std::abs(closed[i] - alone[i])));
    }
    summary << "Echo In off at 0.6 s: largest sample difference to a run without the second burst " << difference
            << "; repeats " << toDb(rms(closed, 15 * n, 16 * n) / rms(closed, 14 * n, 15 * n))
            << " dB per pass at Feedback 70\n";

    // Feed In: noise the whole time into a held loop, the switch off from 1 to 2 s
    constexpr size_t held{n * 30};
    const auto playing = noise(held, 0.05f, 13);
    const auto feed = [&](const bool switches)
    {
        JaysCopycatPedal pedal;
        wetOnly(pedal, 100.0f);
        pedal.setHold(1.0f);
        pedal.setFeed(50.0f);
        pedal.reset();
        std::vector<float> out;
        append(pedal, playing, 0, 10 * n, out);
        pedal.setFeedIn(switches ? 0.0f : 1.0f);
        append(pedal, playing, 10 * n, 20 * n, out);
        pedal.setFeedIn(1.0f);
        append(pedal, playing, 20 * n, held, out);
        return out;
    };
    const auto kept = feed(false);
    const auto paused = feed(true);
    file << "@New plot: title=\"Feed In: level of a held loop in dB over s; playing all the time, Feed 50, the switch "
            "off from 1 to 2 s\" miny=-40 maxy=-10\n#switch_on\n";
    level(kept);
    file << "#switched_off\n";
    level(paused);
    double drift = 0.0;
    for (size_t i = 0; i < n; ++i)
    {
        drift = std::max(drift, static_cast<double>(std::abs(paused[15 * n + i] - paused[20 * n + i])));
    }
    summary << "Feed In off: largest sample difference between the passes at 1.5 and 2 s " << drift << "; level "
            << toDb(rms(paused, 15 * n, 16 * n)) << " dB, with the switch on " << toDb(rms(kept, 15 * n, 16 * n))
            << " dB at 1.5 s\n";
}

// ---- Loop FX ----

void writeLoopFx(const std::string& dir, std::ofstream& summary)
{
    std::ofstream file(dir + "/jc_loopfx.txt");
    constexpr size_t n{960};
    constexpr size_t period{n + 1};
    file << "@New plot: title=\"Serial: level of the repeats in dB per pass, an effect of gain g and one sample delay "
            "in "
            "the loop\" miny=-60 maxy=3\n";
    for (const float gain : {0.8f, 0.95f, 1.0f})
    {
        JaysCopycatPedal pedal;
        wetOnly(pedal, 20.0f);
        pedal.setFeedback(100.0f);
        pedal.setLoopFx(1.0f);
        pedal.reset();
        std::vector<float> input(period * 70, 0.0f);
        input[0] = 0.5f;
        const auto out = runPatched(pedal, input, gain);
        file << "#measured_g_" << gain << "\n";
        double worst = 0.0;
        for (size_t pass = 1; pass <= 60; ++pass)
        {
            const double level = toDb(std::abs(out.left[pass * period]) / 0.5);
            const double theory = 20.0 * std::log10(static_cast<double>(gain)) * static_cast<double>(pass);
            worst = std::max(worst, std::abs(level - theory));
            file << pass << " " << std::max(level, -80.0) << "\n";
        }
        file << "#theory_g_" << gain << "\n";
        for (size_t pass = 1; pass <= 60; ++pass)
        {
            file << pass << " " << 20.0 * std::log10(static_cast<double>(gain)) * static_cast<double>(pass) << "\n";
        }
        summary << "Serial, effect gain " << gain << ": repeats against gain^pass, largest difference over 60 passes "
                << worst << " dB\n";
    }

    file
        << "@New plot: title=\"Parallel: level of a held tone in dB per pass, an effect of gain g and one sample delay "
           "(the guard takes over)\" miny=0 maxy=50\n";
    const double omega = 2.0 * c_pi * 1000.0 / c_fs;
    for (const float gain : {0.1f, 0.3f, 0.5f})
    {
        JaysCopycatPedal pedal;
        wetOnly(pedal, 20.0f);
        pedal.setFeedback(100.0f);
        pedal.setLoopFx(2.0f);
        pedal.reset();
        constexpr size_t passes{40};
        const auto out = runPatched(pedal, sineBurst(n * (passes + 1), n, 1000.0, 0.01f), gain);
        const double loopGain = std::abs(1.0 + static_cast<double>(gain) * std::polar(1.0, -omega));
        file << "#measured_g_" << gain << "\n";
        double growth = 0.0;
        double final = 0.0;
        for (size_t pass = 1; pass <= passes; ++pass)
        {
            const double level = toDb(rms(out.left, pass * n, (pass + 1) * n) * std::sqrt(2.0) / 0.01);
            file << pass << " " << level << "\n";
            if (pass == 8)
            {
                growth = (level - toDb(rms(out.left, n, 2 * n) * std::sqrt(2.0) / 0.01)) / 7.0;
            }
            final = level;
        }
        file << "#theory_g_" << gain << "\n";
        for (size_t pass = 1; pass <= passes; ++pass)
        {
            const double theory = toDb(loopGain) * static_cast<double>(pass);
            if (theory <= 50.0)
            {
                file << pass << " " << theory << "\n";
            }
        }
        summary << "Parallel, effect gain " << gain << ": loop gain |1 + g e^-jw| = " << toDb(loopGain)
                << " dB per pass, measured " << growth << " dB per pass over passes 1 to 8; after " << passes
                << " passes " << final << " dB against the 0.01 start\n";
    }
}
}

int main(const int argc, char** argv)
{
    if (argc < 2)
    {
        std::cerr << "usage: JaysCopycatExplore <output directory>\n";
        return 1;
    }
    const std::string dir{argv[1]};
    std::ofstream summary(dir + "/summary.txt");
    summary << std::fixed << std::setprecision(3);
    writeAge(dir, summary);
    writeAgeing(dir, summary);
    writeDiffusion(dir, summary);
    writeStereo(dir, summary);
    writeTime(dir, summary);
    writeLoopFx(dir, summary);
    writeSwitches(dir, summary);
    return 0;
}
