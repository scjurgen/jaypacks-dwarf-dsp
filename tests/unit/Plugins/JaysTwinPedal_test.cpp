#include <gtest/gtest.h>

#include <algorithm>
#include <array>
#include <cmath>
#include <complex>
#include <iostream>
#include <utility>
#include <vector>

#include "plugins/jaystwin/JaysTwinPedal.h"
#include "tests/unit/TestHelpers.h"

namespace jp::test
{

namespace
{
constexpr double c_fs{48000.0};

struct Knobs
{
    float bass{JaysTwinPedal::c_defaultBass};
    float mid{JaysTwinPedal::c_defaultMid};
    float treble{JaysTwinPedal::c_defaultTreble};
    float gain{JaysTwinPedal::c_defaultGain};
    float level{JaysTwinPedal::c_defaultLevel};
    float bright{JaysTwinPedal::c_defaultBright};
    /// Dry unless a test sets it: the chain tests are of the dry amp.
    float reverb{0.0f};
    float quality{JaysTwinPedal::c_defaultQuality};
};

void apply(JaysTwinPedal& pedal, const Knobs& k)
{
    pedal.setBass(k.bass);
    pedal.setMid(k.mid);
    pedal.setTreble(k.treble);
    pedal.setGain(k.gain);
    pedal.setLevel(k.level);
    pedal.setBright(k.bright);
    pedal.setReverb(k.reverb);
    pedal.setQuality(k.quality);
}

double highpassResponse(const OnePoleHighpass& filter, const double f)
{
    const std::complex<double> z = std::polar(1.0, -2.0 * c_pi * f / c_fs);
    const auto p = static_cast<double>(filter.getPole());
    return std::abs(0.5 * (1.0 + p) * (1.0 - z) / (1.0 - p * z));
}

/// The linear chain of a pedal at rest: stage gains x volume x tone stack x bright x inverter divider and highpass
/// x cabinet x level x output trim, plus the two-tap mean (cos(pi f / fs)) of the three triodes' ADAA.
double designedDb(const JaysTwinPedal& pedal, const double f, const Knobs& k)
{
    const JaysTwinPedal::Stages& s = pedal.getStages();
    const double power = (s.power.staticOutput(1e-3) - s.power.staticOutput(-1e-3)) / 2e-3;
    const double stages = s.v2a.smallSignalGain() * s.v2b.smallSignalGain() * s.v4b.smallSignalGain() * power *
                          static_cast<double>(pedal.getInverterDivider() * JaysTwinPedal::volumeForGain(k.gain));
    const double filters = std::abs(pedal.getToneStack().response(f) * pedal.getBright().response(f) *
                                    pedal.getCabinet().response(f, c_fs)) *
                           highpassResponse(pedal.getInverterHighpass(), f);
    const double adaa = std::pow(std::cos(c_pi * f / c_fs), 3.0);
    return toDb(std::abs(stages) * filters * adaa) +
           static_cast<double>(k.level + JaysTwinPedal::c_outputDb[static_cast<size_t>(pedal.getCabinetType())]);
}

double measuredDb(JaysTwinPedal& pedal, const double f)
{
    pedal.reset();
    return toDb(measureSineGain(
        [&pedal](const float x)
        {
            float y = 0.0f;
            pedal.process(&x, &y, 1);
            return y;
        },
        f, c_fs, 1e-5, 0.5, 0.5));
}

/// The test chord of the host tests (six open strings, eight harmonics each) at this peak and rate.
std::vector<float> chord(const size_t length, const double peak, const double sampleRate = c_fs)
{
    const double notes[] = {82.41, 110.0, 146.83, 196.0, 246.94, 329.63};
    std::vector<double> s(length);
    double top = 0.0;
    for (size_t i = 0; i < length; ++i)
    {
        for (const double f : notes)
        {
            for (int k = 1; k <= 8; ++k)
            {
                s[i] += std::sin(2.0 * c_pi * f * k * static_cast<double>(i) / sampleRate + k) / (0.5 * k * k + 0.5);
            }
        }
        top = std::max(top, std::abs(s[i]));
    }
    std::vector<float> out(length);
    for (size_t i = 0; i < length; ++i)
    {
        out[i] = static_cast<float>(s[i] * peak / top);
    }
    return out;
}

std::vector<float> run(const std::vector<float>& in, const Knobs& k, const float dwell = 0.0f,
                       const float sampleRate = 48000.0f)
{
    JaysTwinPedal pedal;
    pedal.setSampleRate(sampleRate);
    apply(pedal, k);
    pedal.setDwell(dwell);
    pedal.reset();
    std::vector<float> out(in.size());
    pedal.process(in.data(), out.data(), in.size());
    return out;
}

/// Level of the wet path in dB against the dry amp: the output at this reverb minus the dry output, from sample
/// `from` on (linear in the wet as long as V4B and the power section are).
double wetDb(const std::vector<float>& in, Knobs k, const size_t from, const float dwell = 0.0f,
             const float sampleRate = 48000.0f)
{
    const float reverb = k.reverb;
    k.reverb = 0.0f;
    const auto dry = run(in, k, dwell, sampleRate);
    k.reverb = reverb;
    const auto wet = run(in, k, dwell, sampleRate);
    double d = 0.0;
    double w = 0.0;
    for (size_t i = from; i < in.size(); ++i)
    {
        d += static_cast<double>(dry[i]) * dry[i];
        w += static_cast<double>(wet[i] - dry[i]) * (wet[i] - dry[i]);
    }
    return 10.0 * std::log10(w / d);
}

/// THD of a 440 Hz tone (110 periods after 0.5 s), harmonics up to Nyquist.
/// A short damped note: a 196 Hz sawtooth at -12 dBFS falling with this time constant, 2 s long.
std::vector<float> dampedNote(const double fallSeconds)
{
    std::vector<float> in(2 * 48000);
    for (size_t i = 0; i < in.size(); ++i)
    {
        const double t = static_cast<double>(i) / c_fs;
        in[i] = static_cast<float>(0.25 * (2.0 * std::fmod(196.0 * t, 1.0) - 1.0) * std::exp(-t / fallSeconds));
    }
    return in;
}

/// How strongly the envelope of a tail repeats at the springs' echo period: the log envelope in 2 ms windows from
/// 0.15 to 1.2 s, its straight decay removed, autocorrelated; the largest value at lags of 40 to 80 ms
/// (0 no repeat, 1 the same envelope every period).
double echoPeriodicity(const std::vector<float>& y)
{
    constexpr size_t window = 96;
    std::vector<double> envelope;
    for (size_t i = 7200; i + window < 57600; i += window)
    {
        double sum = 0.0;
        for (size_t k = 0; k < window; ++k)
        {
            sum += static_cast<double>(y[i + k]) * y[i + k];
        }
        envelope.push_back(std::log(std::sqrt(sum / window) + 1e-12));
    }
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
    double r0 = 0.0;
    for (size_t i = 0; i < envelope.size(); ++i)
    {
        envelope[i] -= offset + slope * static_cast<double>(i);
        r0 += envelope[i] * envelope[i];
    }
    double best = -1.0;
    for (size_t lag = 20; lag <= 40; ++lag)
    {
        double r = 0.0;
        for (size_t i = 0; i + lag < envelope.size(); ++i)
        {
            r += envelope[i] * envelope[i + lag];
        }
        best = std::max(best, r / r0);
    }
    return best;
}

double thd(const std::vector<float>& x)
{
    const std::vector<float> tail(x.begin() + 24000, x.begin() + 36000);
    const double fundamental = std::abs(toneAmplitude(tail, 440.0, c_fs));
    double sum = 0.0;
    for (int h = 2; h * 440 < 24000; ++h)
    {
        sum += std::pow(std::abs(toneAmplitude(tail, 440.0 * h, c_fs)), 2.0);
    }
    return 100.0 * std::sqrt(sum) / fundamental;
}
}

TEST(JaysTwinPedalTest, SmallSignalsFollowTheLinearChain)
{
    // 10 uV at the jack keeps every stage on its rest slope; below 2 kHz the coupling and cathode capacitors
    // (corners below 10 Hz) and the ADAA of the power stage inside its feedback loop stay below 0.1 dB
    for (const Knobs k :
         {Knobs{}, Knobs{2.0f, 8.0f, 7.0f, 0.0f, 3.0f, 1.0f}, Knobs{10.0f, 0.0f, 0.0f, 11.0f, -6.0f, 1.0f}})
    {
        JaysTwinPedal pedal;
        apply(pedal, k);
        for (const double f : {250.0, 1000.0})
        {
            EXPECT_NEAR(measuredDb(pedal, f), designedDb(pedal, f, k), 0.1)
                << "bass " << k.bass << " gain " << k.gain << " bright " << k.bright << " at " << f << " Hz";
        }
    }
}

TEST(JaysTwinPedalTest, CabinetSwitchExchangesTheChainAndStaysFinite)
{
    JaysTwinPedal pedal;
    const Knobs k{};
    apply(pedal, k);
    EXPECT_EQ(pedal.getCabinetType(), TwinCabinetType::Jensen);
    // switched while a loud chord rings: the output stays finite, the state is cleared
    std::vector<float> out(4800);
    std::vector<float> in(out.size());
    for (size_t i = 0; i < in.size(); ++i)
    {
        in[i] = 0.5f * static_cast<float>(std::sin(2.0 * c_pi * 110.0 * static_cast<double>(i) / c_fs));
    }
    pedal.process(in.data(), out.data(), in.size());
    pedal.setCabinet(1.0f);
    pedal.process(in.data(), out.data(), in.size());
    EXPECT_TRUE(std::all_of(out.begin(), out.end(), [](const float y) { return std::isfinite(y); }));
    EXPECT_EQ(pedal.getCabinetType(), TwinCabinetType::Bludotone);
    BiquadCascade<c_twinCabinetSections> bludotone;
    setTwinCabinet(bludotone, designTwinCabinet(TwinCabinetType::Bludotone, c_fs));
    for (const double f : {40.0, 115.0, 800.0, 6800.0})
    {
        EXPECT_DOUBLE_EQ(std::abs(pedal.getCabinet().response(f, c_fs)), std::abs(bludotone.response(f, c_fs))) << f;
    }
    // the small-signal chain with the other cabinet and its output trim
    for (const double f : {250.0, 1000.0})
    {
        EXPECT_NEAR(measuredDb(pedal, f), designedDb(pedal, f, k), 0.1) << f;
    }
    // out-of-range values clamp, back to the default
    pedal.setCabinet(5.0f);
    EXPECT_EQ(pedal.getCabinetType(), TwinCabinetType::Bludotone);
    pedal.setCabinet(-1.0f);
    EXPECT_EQ(pedal.getCabinetType(), TwinCabinetType::Jensen);
}

TEST(JaysTwinPedalTest, AntialiasingCostsTrebleLikeThreeToFourTwoTapMeans)
{
    // first-order ADAA averages the curve over a sample: for small signals the two-tap mean (1 + z^-1) / 2 per
    // stage, three triodes plus the power stage, the latter partly undone by its feedback
    JaysTwinPedal pedal;
    const Knobs k{};
    apply(pedal, k);
    const double f = 5000.0;
    const double loss = measuredDb(pedal, f) - designedDb(pedal, f, k) + 3.0 * toDb(std::cos(c_pi * f / c_fs));
    const double perMean = toDb(std::cos(c_pi * f / c_fs));
    std::cout << "[ twin     ] treble loss of the ADAA at 5 kHz: " << loss << " dB (" << loss / perMean
              << " two-tap means)\n";
    EXPECT_LT(loss, 3.0 * perMean);
    EXPECT_GT(loss, 4.0 * perMean);
}

TEST(JaysTwinPedalTest, VolumeIsThePotFromOneAndAHalfToTenAndBeyond)
{
    EXPECT_NEAR(JaysTwinPedal::potForGain(0.0f), 0.5f / 9.0f, 1e-7f);
    EXPECT_FLOAT_EQ(JaysTwinPedal::potForGain(10.0f), 1.0f);
    EXPECT_FLOAT_EQ(JaysTwinPedal::potForGain(11.0f), 1.0f);
    EXPECT_FLOAT_EQ(JaysTwinPedal::potForGain(-2.0f), JaysTwinPedal::potForGain(0.0f));
    EXPECT_NEAR(JaysTwinPedal::volumeForGain(5.0f),
                static_cast<float>(audioTaper(static_cast<double>(JaysTwinPedal::potForGain(5.0f)))), 1e-7f);
    EXPECT_FLOAT_EQ(JaysTwinPedal::volumeForGain(10.0f), 1.0f);
    EXPECT_FLOAT_EQ(JaysTwinPedal::volumeForGain(11.0f), 1.5f);
    EXPECT_FLOAT_EQ(JaysTwinPedal::volumeForGain(12.0f), 1.5f);
    // the knob's 0 is the amp's 1.5: quiet but not silent
    std::cout << "[ twin     ] volume at gain 0: " << toDb(static_cast<double>(JaysTwinPedal::volumeForGain(0.0f)))
              << " dB\n";
    EXPECT_GT(JaysTwinPedal::volumeForGain(0.0f), 0.003f);
    for (float g = 0.0f; g < 11.0f; g += 0.5f)
    {
        EXPECT_LT(JaysTwinPedal::volumeForGain(g), JaysTwinPedal::volumeForGain(g + 0.5f)) << g;
    }
}

TEST(JaysTwinPedalTest, PowerTubesBreakUpFirst)
{
    // the order of step 1: for 250 mV at the jack the power section reaches 10 % THD between gain 5 and 6, while
    // V4B and V2B stay below 2 %. The stages are copies of the pedal's own, run in its order.
    const auto run = [](const float gain)
    {
        JaysTwinPedal pedal;
        pedal.setGain(gain);
        pedal.reset();
        JaysTwinPedal::Stages s = pedal.getStages();
        FenderToneStack stack = pedal.getToneStack();
        VolumeBright bright = pedal.getBright();
        OnePoleHighpass highpass = pedal.getInverterHighpass();
        std::vector<float> v2b(36000);
        std::vector<float> v4b(36000);
        std::vector<float> power(36000);
        const float volume = JaysTwinPedal::volumeForGain(gain);
        for (size_t i = 0; i < power.size(); ++i)
        {
            const auto x = static_cast<float>(0.25 * std::sin(2.0 * c_pi * 440.0 * static_cast<double>(i) / c_fs));
            v2b[i] = s.v2b.process(bright.process(stack.process(s.v2a.process(x))) * volume);
            v4b[i] = s.v4b.process(v2b[i]);
            power[i] = s.power.process(highpass.process(v4b[i] * pedal.getInverterDivider()));
        }
        std::cout << "[ twin     ] 250 mV, gain " << gain << ": THD V2B " << thd(v2b) << " %, V4B " << thd(v4b)
                  << " %, power " << thd(power) << " %\n";
        return std::array<double, 3>{thd(v2b), thd(v4b), thd(power)};
    };
    const auto five = run(5.0f);
    const auto six = run(6.0f);
    EXPECT_LT(five[2], 10.0);
    EXPECT_GT(six[2], 10.0);
    EXPECT_LT(six[0], 2.0);
    EXPECT_LT(six[1], 2.0);
}

TEST(JaysTwinPedalTest, ALoudBurstLeavesTheProbeQuieterForAWhile)
{
    // power-grid bias shift: grid current charges the 0.1 uF during the burst, 220k discharges it (22 ms)
    JaysTwinPedal pedal;
    pedal.setGain(5.0f);
    pedal.setReverb(0.0f); // dry: the reverb of the burst would cover the probe
    pedal.reset();
    const size_t start = 24000;
    const size_t end = start + 9600;
    std::vector<float> x(start + 48000);
    for (size_t i = 0; i < x.size(); ++i)
    {
        const auto t = static_cast<double>(i) / c_fs;
        x[i] = static_cast<float>(i >= start && i < end ? 0.8 * std::sin(2.0 * c_pi * 110.0 * t)
                                                        : 0.01 * std::sin(2.0 * c_pi * 1000.0 * t));
    }
    std::vector<float> y(x.size());
    pedal.process(x.data(), y.data(), x.size());
    const auto probe = [&y](const size_t from)
    {
        const std::vector<float> w(y.begin() + static_cast<long>(from), y.begin() + static_cast<long>(from + 480));
        return std::abs(toneAmplitude(w, 1000.0, c_fs));
    };
    const double before = probe(start - 960);
    const double after10 = toDb(probe(end + 480) / before);
    const double after200 = toDb(probe(end + 9600) / before);
    std::cout << "[ twin     ] probe after the burst: " << after10 << " dB after 10 ms, " << after200
              << " dB after 200 ms\n";
    EXPECT_LT(after10, -6.0);
    EXPECT_NEAR(after200, 0.0, 0.2);
}

TEST(JaysTwinPedalTest, ElevenIsLouderThanTen)
{
    const auto at = [](const float gain, const double amplitude)
    {
        JaysTwinPedal pedal;
        pedal.setGain(gain);
        pedal.reset();
        std::vector<float> x(24000);
        for (size_t i = 0; i < x.size(); ++i)
        {
            x[i] = static_cast<float>(amplitude * std::sin(2.0 * c_pi * 220.0 * static_cast<double>(i) / c_fs));
        }
        pedal.process(x.data(), x.data(), x.size());
        const std::vector<float> tail(x.begin() + 12000, x.end());
        return std::abs(toneAmplitude(tail, 220.0, c_fs));
    };
    // small signals: exactly the 1.5 of the volume; driven: still louder, much less
    EXPECT_NEAR(at(11.0f, 1e-5) / at(10.0f, 1e-5), 1.5, 0.003);
    EXPECT_GT(at(11.0f, 0.25), at(10.0f, 0.25));
}

TEST(JaysTwinPedalTest, LevelIsExactInDecibels)
{
    std::vector<float> input(4800);
    for (size_t i = 0; i < input.size(); ++i)
    {
        input[i] = 0.3f * std::sin(0.03f * static_cast<float>(i));
    }
    std::vector<float> reference(input.size());
    std::vector<float> louder(input.size());
    JaysTwinPedal a;
    JaysTwinPedal b;
    b.setLevel(6.0f);
    b.reset();
    a.process(input.data(), reference.data(), input.size());
    b.process(input.data(), louder.data(), input.size());
    const float ratio = std::pow(10.0f, 6.0f / 20.0f);
    for (size_t i = 100; i < input.size(); ++i)
    {
        EXPECT_NEAR(louder[i], reference[i] * ratio, 1e-6f + 1e-5f * std::abs(louder[i])) << i;
    }
}

TEST(JaysTwinPedalTest, BrightLiftsTheTrebleAtLowGainOnly)
{
    const auto at = [](const float gain, const float bright, const double f)
    {
        JaysTwinPedal pedal;
        pedal.setGain(gain);
        pedal.setBright(bright);
        pedal.reset();
        return toDb(std::abs(pedal.getBright().response(f)));
    };
    std::cout << "[ twin     ] bright lift at 3 kHz: gain 2 " << at(2.0f, 1.0f, 3000.0) << " dB, gain 10 "
              << at(10.0f, 1.0f, 3000.0) << " dB\n";
    EXPECT_GT(at(2.0f, 1.0f, 3000.0), 6.0);
    EXPECT_LT(at(10.0f, 1.0f, 3000.0), 0.01);
    EXPECT_EQ(at(11.0f, 1.0f, 3000.0), at(10.0f, 1.0f, 3000.0));
    EXPECT_NEAR(at(2.0f, 0.0f, 3000.0), 0.0, 1e-12);
}

TEST(JaysTwinPedalTest, BlockSplitDoesNotChangeTheOutputWhileKnobsMove)
{
    std::vector<float> input(24000);
    for (size_t i = 0; i < input.size(); ++i)
    {
        input[i] = 0.4f * std::sin(0.021f * static_cast<float>(i)) + 0.1f * std::sin(0.31f * static_cast<float>(i));
    }
    const auto run = [&input](const size_t block)
    {
        JaysTwinPedal pedal;
        std::vector<float> out(input.size());
        for (size_t start = 0; start < input.size(); start += block)
        {
            if (start >= 4000 && start < 4000 + block)
            {
                pedal.setTreble(10.0f);
                pedal.setGain(8.0f);
                pedal.setBright(1.0f);
            }
            if (start >= 9000 && start < 9000 + block)
            {
                pedal.setBass(0.0f);
                pedal.setMid(10.0f);
                pedal.setReverb(8.0f);
                pedal.setDwell(6.0f);
                pedal.setDecay(2.0f);
                pedal.setSpring(1.0f);
                pedal.setKick(1.0f);
            }
            if (start >= 12000 && start < 12000 + block)
            {
                pedal.setKick(0.0f);
            }
            const size_t n = std::min(block, input.size() - start);
            pedal.process(input.data() + start, out.data() + start, n);
        }
        return out;
    };
    // the knobs change at the first block boundary at or after the sample, so compare blocks
    // that divide 4000, 9000 and 12000 alike
    const auto reference = run(1);
    EXPECT_EQ(run(1000), reference);
    EXPECT_EQ(run(40), reference);
}

TEST(JaysTwinPedalTest, ResetGivesTheRestState)
{
    JaysTwinPedal pedal;
    pedal.setGain(11.0f);
    std::vector<float> noise(4800);
    for (size_t i = 0; i < noise.size(); ++i)
    {
        noise[i] = (i % 3 == 0) ? 0.9f : -0.4f;
    }
    pedal.process(noise.data(), noise.data(), noise.size());
    pedal.reset();
    EXPECT_EQ(pedal.getStages().power.capacitorVoltageA(), 0.0);
    EXPECT_EQ(pedal.getStages().v4b.capacitorVoltage(), 0.0);
    std::vector<float> silence(4800, 0.0f);
    pedal.process(silence.data(), silence.data(), silence.size());
    for (const float y : silence)
    {
        EXPECT_EQ(y, 0.0f);
    }
}

TEST(JaysTwinPedalTest, ReverbZeroIsExactlyTheDryAmp)
{
    // the wiper at ground: nothing of the tank reaches V4B, whatever the send and the tank do
    const auto in = chord(24000, 0.25);
    const Knobs k{5.0f, 5.0f, 5.0f, 7.0f, 0.0f, 0.0f, 0.0f};
    JaysTwinPedal other;
    other.setSpring(1.0f);
    other.setDecay(4.0f);
    apply(other, k);
    other.setDwell(12.0f);
    other.reset();
    std::vector<float> otherOut(in.size());
    other.process(in.data(), otherOut.data(), in.size());
    EXPECT_EQ(run(in, k), otherOut);
    Knobs wet = k;
    wet.reverb = 2.0f;
    EXPECT_NE(run(in, wet), otherOut);
}

/// The wet at Reverb 10 against the dry amp for the clean chord, from c_tankGain: the author's Reverb 0.3 of the
/// first calibration (Reverb 10 as loud as the dry, +0.2 dB) is the new Reverb 2.
const double c_wetAtTenDb{0.2 + 20.0 * std::log10(0.3 / 2.0)};

TEST(JaysTwinPedalTest, WetAtReverbTenIsSixteenAndAHalfDbBelowTheDry)
{
    // c_tankGain: the clean chord at -12 dBFS peak, gain 3, once the tank is filled (3 to 6 s)
    Knobs k{};
    k.reverb = 10.0f;
    const double db = wetDb(chord(6 * 48000, 0.25), k, 3 * 48000);
    std::cout << "[ twin     ] wet at reverb 10 against the dry: " << db << " dB\n";
    EXPECT_NEAR(db, c_wetAtTenDb, 0.5);
}

TEST(JaysTwinPedalTest, ReverbKnobIsTheLinearPot)
{
    // small signals keep every stage linear: the wet follows the wiper's share
    const auto in = chord(2 * 48000, 0.0025);
    Knobs k{};
    k.reverb = 10.0f;
    const double full = wetDb(in, k, 48000);
    k.reverb = 5.0f;
    EXPECT_NEAR(wetDb(in, k, 48000) - full, 20.0 * std::log10(0.5), 0.05);
    k.reverb = 1.0f;
    EXPECT_NEAR(wetDb(in, k, 48000) - full, -20.0, 0.05);
}

TEST(JaysTwinPedalTest, DwellDrivesTheDriverIntoClipping)
{
    // small signals: dwell is a plain gain before the driver; a loud chord at gain 7 already drives the driver
    // hard at 0 dB, so 12 dB more dwell gives much less than 12 dB more reverb (measured 7.2 dB; the recovery and
    // V4B stay linear at the wet level of c_tankGain)
    Knobs k{};
    k.reverb = 10.0f;
    const auto quiet = chord(2 * 48000, 0.0025);
    EXPECT_NEAR(wetDb(quiet, k, 48000, 12.0f) - wetDb(quiet, k, 48000, 0.0f), 12.0, 0.2);
    k.gain = 7.0f;
    const auto loud = chord(2 * 48000, 0.25);
    const double rise = wetDb(loud, k, 48000, 12.0f) - wetDb(loud, k, 48000, 0.0f);
    std::cout << "[ twin     ] dwell +12 dB at gain 7, chord at -12 dBFS: wet rises " << rise << " dB\n";
    EXPECT_LT(rise, 9.0);
}

TEST(JaysTwinPedalTest, SettingsSetTheTank)
{
    JaysTwinPedal pedal;
    EXPECT_EQ(pedal.getSpring().tank().springCount, 2u);
    EXPECT_FLOAT_EQ(pedal.getSpring().decay().seconds, JaysTwinPedal::c_defaultDecay);
    pedal.setSpring(1.0f);
    EXPECT_EQ(pedal.getSpring().tank().springCount, 3u);
    pedal.setSpring(2.0f);
    EXPECT_EQ(pedal.getSpring().tank().springCount, 1u);
    pedal.setSpring(7.0f);
    EXPECT_EQ(pedal.getSpring().tank().springCount, 1u);
    pedal.setSpring(-1.0f);
    EXPECT_EQ(pedal.getSpring().tank().springCount, 2u);
    pedal.setDecay(0.5f);
    EXPECT_FLOAT_EQ(pedal.getSpring().decay().seconds, JaysTwinPedal::c_minDecay);
    pedal.setDecay(9.0f);
    EXPECT_FLOAT_EQ(pedal.getSpring().decay().seconds, JaysTwinPedal::c_maxDecay);
    const SpringReverb::Tank three = JaysTwinPedal::springType(1, JaysTwinPedal::c_highSections);
    EXPECT_FLOAT_EQ(three.springs[0].roundTripSeconds, 0.056f);
    EXPECT_FLOAT_EQ(three.springs[1].roundTripSeconds, 0.056f * 1.07f);
    EXPECT_FLOAT_EQ(three.springs[2].transitionHz, 4300.0f * 1.05f);
    // no wide-band series (it overran the Dwarf)
    for (size_t i = 0; i < 3; ++i)
    {
        EXPECT_EQ(three.springs[i].highSections, 0u);
        EXPECT_EQ(pedal.getSpring().tank().springs[i].highSections, 0u);
    }
}

TEST(JaysTwinPedalTest, TailDecaysAtTheDecaySetting)
{
    // after the chord stops the output is the tank's tail through linear stages: its level falls by about
    // 60 dB per decay time (the papers' undamped fC rings longer, the cabinet takes most of it away)
    for (const float decay : {1.5f, 3.0f})
    {
        std::vector<float> in = chord(4 * 48000, 0.25);
        std::fill(in.begin() + 48000, in.end(), 0.0f);
        JaysTwinPedal pedal;
        pedal.setReverb(10.0f);
        pedal.setDecay(decay);
        pedal.reset();
        std::vector<float> out(in.size());
        pedal.process(in.data(), out.data(), in.size());
        const auto level = [&out](const size_t from)
        {
            double sum = 0.0;
            for (size_t i = from; i < from + 9600; ++i)
            {
                sum += static_cast<double>(out[i]) * out[i];
            }
            return 10.0 * std::log10(sum / 9600.0);
        };
        const double perSecond = level(2 * 48000) - level(3 * 48000);
        const double t60 = 60.0 / perSecond;
        std::cout << "[ twin     ] decay " << decay << " s: tail T60 " << t60 << " s\n";
        EXPECT_NEAR(t60, decay, 0.15 * decay);
    }
}

TEST(JaysTwinPedalTest, DiffuserIsDattorrosInputDiffuserDoubled)
{
    // Dattorro 1997, figure 1: 142, 107, 379, 277 samples at 29761 Hz, doubled
    const size_t at48[] = {458, 345, 1223, 894};
    JaysTwinPedal pedal;
    for (size_t i = 0; i < JaysTwinPedal::c_diffuserStages; ++i)
    {
        EXPECT_EQ(pedal.getDiffuserLength(i), at48[i]) << i;
    }
    pedal.setSampleRate(96000.0f);
    for (size_t i = 0; i < JaysTwinPedal::c_diffuserStages; ++i)
    {
        EXPECT_EQ(pedal.getDiffuserLength(i), JaysTwinPedal::diffuserLength(i, 96000.0f)) << i;
        EXPECT_NEAR(static_cast<double>(pedal.getDiffuserLength(i)), 2.0 * static_cast<double>(at48[i]), 1.0) << i;
    }
}

TEST(JaysTwinPedalTest, ShortDampedNotesHaveNoFastRepeat)
{
    // without the diffuser the wet tail of a short damped note repeats at the springs' round trip: periodicity 0.60
    // (10 ms note) and 0.46 (30 ms); with it 0.18 and 0.15 (measured 2026-12-03)
    Knobs k{};
    k.reverb = 10.0f;
    for (const double fall : {0.01, 0.03})
    {
        const auto in = dampedNote(fall);
        k.reverb = 0.0f;
        const auto dry = run(in, k);
        k.reverb = 10.0f;
        auto wet = run(in, k);
        for (size_t i = 0; i < wet.size(); ++i)
        {
            wet[i] -= dry[i];
        }
        const double periodicity = echoPeriodicity(wet);
        std::cout << "[ twin     ] note falling with " << fall * 1000.0 << " ms: echo periodicity " << periodicity
                  << "\n";
        EXPECT_LT(periodicity, 0.3) << fall;
    }
}

/// The pedal on silence at this reverb, the kick port set to each value at its sample.
std::vector<float> kicked(const size_t length, const std::vector<std::pair<size_t, float>>& presses, const float reverb,
                          const float quality = JaysTwinPedal::c_defaultQuality)
{
    JaysTwinPedal pedal;
    pedal.setReverb(reverb);
    pedal.setQuality(quality);
    pedal.reset();
    std::vector<float> out(length);
    const float silence = 0.0f;
    for (size_t i = 0; i < length; ++i)
    {
        for (const auto& [at, value] : presses)
        {
            if (at == i)
            {
                pedal.setKick(value);
            }
        }
        pedal.process(&silence, &out[i], 1);
    }
    return out;
}

TEST(JaysTwinPedalTest, AKickCrashesThroughTheWetPath)
{
    // silence in: without a kick the output is silent; a kick crashes and its tail decays; at Reverb 0 the
    // crash does not reach V4B, the pedal is exactly the dry amp
    const size_t length = 3 * 48000;
    const auto quiet = kicked(length, {}, 10.0f);
    EXPECT_TRUE(std::all_of(quiet.begin(), quiet.end(), [](const float x) { return x == 0.0f; }));
    const auto crash = kicked(length, {{0, 1.0f}, {100, 0.0f}}, 10.0f);
    const auto peakOf = [&crash](const size_t from, const size_t to)
    {
        float peak = 0.0f;
        for (size_t i = from; i < to; ++i)
        {
            peak = std::max(peak, std::abs(crash[i]));
        }
        return toDb(static_cast<double>(peak));
    };
    const double first = peakOf(0, 48000);
    const double last = peakOf(2 * 48000, length);
    std::cout << "[ twin     ] kick at reverb 10: peak " << first << " dBFS in the first second, " << last
              << " dBFS in the third\n";
    EXPECT_GT(first, -40.0);
    EXPECT_LT(first, 6.0);
    EXPECT_LT(last, first - 20.0);
    EXPECT_EQ(kicked(length, {{0, 1.0f}, {100, 0.0f}}, 0.0f), kicked(length, {}, 0.0f));
}

TEST(JaysTwinPedalTest, OnlyARisingEdgeKicks)
{
    const size_t length = 2 * 48000;
    const auto once = kicked(length, {{0, 1.0f}}, 10.0f);
    // held: the second 1 is no edge
    EXPECT_EQ(kicked(length, {{0, 1.0f}, {48000, 1.0f}}, 10.0f), once);
    // released and pressed again: a second kick
    EXPECT_NE(kicked(length, {{0, 1.0f}, {24000, 0.0f}, {48000, 1.0f}}, 10.0f), once);
}

TEST(JaysTwinPedalTest, NewSampleRateRebuildsTheTank)
{
    // a new rate rebuilds the tank at that rate: the calibration holds at 44.1 and 96 kHz
    Knobs k{};
    k.reverb = 10.0f;
    for (const float rate : {44100.0f, 96000.0f})
    {
        const auto in = chord(static_cast<size_t>(5.0f * rate), 0.25, static_cast<double>(rate));
        const double db = wetDb(in, k, static_cast<size_t>(3.0f * rate), 0.0f, rate);
        std::cout << "[ twin     ] wet at reverb 10, " << rate << " Hz: " << db << " dB\n";
        EXPECT_NEAR(db, c_wetAtTenDb, 1.0) << rate;
    }
}

constexpr float c_off{0.0f};
constexpr float c_econ{1.0f};

TEST(JaysTwinPedalTest, QualityOffIsExactlyReverbZeroAndIgnoresTheKick)
{
    const auto in = chord(48000, 0.25);
    Knobs dry{};
    dry.gain = 7.0f;
    Knobs off = dry;
    off.reverb = 10.0f;
    off.quality = c_off;
    EXPECT_EQ(run(in, off, 12.0f), run(in, dry));
    const size_t length = 48000;
    EXPECT_EQ(kicked(length, {{0, 1.0f}, {100, 0.0f}}, 10.0f, c_off), kicked(length, {}, 0.0f));
}

TEST(JaysTwinPedalTest, EconRunsHalfTheSectionsAtHalfTheRate)
{
    JaysTwinPedal pedal;
    EXPECT_EQ(pedal.getQuality(), JaysTwinPedal::ReverbQuality::High);
    pedal.setQuality(c_econ);
    EXPECT_EQ(pedal.getQuality(), JaysTwinPedal::ReverbQuality::Econ);
    pedal.setQuality(9.0f);
    EXPECT_EQ(pedal.getQuality(), JaysTwinPedal::ReverbQuality::High);
    const SpringReverb& econ = pedal.getEconSpring();
    const SpringReverb& high = pedal.getSpring();
    EXPECT_EQ(econ.lowFilter(0).sections(), JaysTwinPedal::c_econSections);
    EXPECT_EQ(high.lowFilter(0).sections(), JaysTwinPedal::c_highSections);
    // the same transition at 24 kHz as at 48 kHz
    EXPECT_FLOAT_EQ(econ.lowFilter(0).stretch(), SpectralDelayFilter::stretchForTransition(4300.0f, 24000.0f));
    // the round trip in seconds is kept: the loop holds the same echo period at half the rate
    const double highTrip = (static_cast<double>(high.lowLineSamples(0)) + high.lowFilter(0).groupDelay(0.0)) / 48000.0;
    const double econTrip = (static_cast<double>(econ.lowLineSamples(0)) + econ.lowFilter(0).groupDelay(0.0)) / 24000.0;
    EXPECT_NEAR(econTrip, highTrip, 1.0 / 24000.0);
    // settings reach both tanks
    pedal.setSpring(1.0f);
    pedal.setDecay(2.0f);
    EXPECT_EQ(econ.tank().springCount, 3u);
    EXPECT_FLOAT_EQ(econ.decay().seconds, 2.0f);
    EXPECT_EQ(econ.lowFilter(2).sections(), JaysTwinPedal::c_econSections);
    // and a new rate rebuilds it at half that rate
    pedal.setSampleRate(96000.0f);
    EXPECT_FLOAT_EQ(pedal.getEconSpring().lowFilter(0).stretch(),
                    SpectralDelayFilter::stretchForTransition(4300.0f, 48000.0f));
    EXPECT_EQ(pedal.getEconSpring().tank().springCount, 3u);
}

TEST(JaysTwinPedalTest, EconWetLevelIsHighs)
{
    // fewer sections and half the rate keep the level: the allpasses have unity gain, the half-band pair is flat
    // up to 5 kHz and the tank's lowpass at 4.3 kHz ends the band
    // (Econ's level is trimmed by c_econTrimDb to High's)
    Knobs k{};
    k.reverb = 10.0f;
    const auto in = chord(6 * 48000, 0.25);
    const double high = wetDb(in, k, 3 * 48000);
    k.quality = c_econ;
    const double db = wetDb(in, k, 3 * 48000);
    std::cout << "[ twin     ] econ: wet at reverb 10 against the dry: " << db << " dB (high " << high << " dB)\n";
    EXPECT_NEAR(db, high, 0.2);
    for (const float rate : {44100.0f, 96000.0f})
    {
        const auto in = chord(static_cast<size_t>(5.0f * rate), 0.25, static_cast<double>(rate));
        const double atRate = wetDb(in, k, static_cast<size_t>(3.0f * rate), 0.0f, rate);
        std::cout << "[ twin     ] econ: wet at reverb 10, " << rate << " Hz: " << atRate << " dB\n";
        EXPECT_NEAR(atRate, c_wetAtTenDb, 1.0) << rate;
    }
}

TEST(JaysTwinPedalTest, EconTailDecaysAtTheDecaySettingWithoutFastRepeat)
{
    for (const float decay : {1.5f, 3.0f})
    {
        std::vector<float> in = chord(4 * 48000, 0.25);
        std::fill(in.begin() + 48000, in.end(), 0.0f);
        JaysTwinPedal pedal;
        pedal.setReverb(10.0f);
        pedal.setDecay(decay);
        pedal.setQuality(c_econ);
        pedal.reset();
        std::vector<float> out(in.size());
        pedal.process(in.data(), out.data(), in.size());
        const auto level = [&out](const size_t from)
        {
            double sum = 0.0;
            for (size_t i = from; i < from + 9600; ++i)
            {
                sum += static_cast<double>(out[i]) * out[i];
            }
            return 10.0 * std::log10(sum / 9600.0);
        };
        const double t60 = 60.0 / (level(2 * 48000) - level(3 * 48000));
        std::cout << "[ twin     ] econ, decay " << decay << " s: tail T60 " << t60 << " s\n";
        EXPECT_NEAR(t60, decay, 0.15 * decay);
    }
    Knobs k{};
    k.quality = c_econ;
    for (const double fall : {0.01, 0.03})
    {
        const auto in = dampedNote(fall);
        k.reverb = 0.0f;
        const auto dry = run(in, k);
        k.reverb = 10.0f;
        auto wet = run(in, k);
        for (size_t i = 0; i < wet.size(); ++i)
        {
            wet[i] -= dry[i];
        }
        const double periodicity = echoPeriodicity(wet);
        std::cout << "[ twin     ] econ, note falling with " << fall * 1000.0 << " ms: echo periodicity " << periodicity
                  << "\n";
        EXPECT_LT(periodicity, 0.3) << fall;
    }
}

TEST(JaysTwinPedalTest, EconKickCrashes)
{
    const size_t length = 3 * 48000;
    const auto crash = kicked(length, {{0, 1.0f}, {100, 0.0f}}, 10.0f, c_econ);
    float early = 0.0f;
    float late = 0.0f;
    for (size_t i = 0; i < length; ++i)
    {
        (i < 48000 ? early : late) = std::max(i < 48000 ? early : late, std::abs(crash[i]));
    }
    std::cout << "[ twin     ] econ kick at reverb 10: peak " << toDb(static_cast<double>(early))
              << " dBFS in the first second\n";
    EXPECT_GT(toDb(static_cast<double>(early)), -40.0);
    EXPECT_LT(toDb(static_cast<double>(early)), 6.0);
    EXPECT_LT(late, early);
}

TEST(JaysTwinPedalTest, QualitySwitchStopsTheTailAndStaysFinite)
{
    // a chord for 1 s at Reverb 10, silence after it; at 1.5 s the quality changes: the tank is cleared, so what
    // follows is only the dry amp's silence
    for (const auto& [from, to] : {std::pair<float, float>{2.0f, 1.0f}, {1.0f, 2.0f}, {2.0f, 0.0f}, {0.0f, 2.0f}})
    {
        std::vector<float> in = chord(3 * 48000, 0.25);
        std::fill(in.begin() + 48000, in.end(), 0.0f);
        JaysTwinPedal pedal;
        pedal.setReverb(10.0f);
        pedal.setQuality(from);
        pedal.reset();
        std::vector<float> out(in.size());
        const size_t at = 72000;
        pedal.process(in.data(), out.data(), at);
        pedal.setQuality(to);
        pedal.process(in.data() + at, out.data() + at, in.size() - at);
        float before = 0.0f;
        float after = 0.0f;
        for (size_t i = at - 4800; i < at; ++i)
        {
            before = std::max(before, std::abs(out[i]));
        }
        for (size_t i = at + 4800; i < out.size(); ++i)
        {
            ASSERT_TRUE(std::isfinite(out[i]));
            after = std::max(after, std::abs(out[i]));
        }
        std::cout << "[ twin     ] quality " << from << " to " << to << ": peak before the switch "
                  << toDb(static_cast<double>(before)) << " dBFS, from 0.1 s after it "
                  << toDb(static_cast<double>(after)) << " dBFS\n";
        EXPECT_LT(after, 1e-5f) << from << " " << to;
    }
}

TEST(JaysTwinPedalTest, ReverbInOffKeepsTheTailAndTakesNothingNew)
{
    constexpr size_t length{120000};
    constexpr size_t switched{24000};
    constexpr size_t second{48000};
    constexpr size_t from{84000}; // 0.5 s after the second burst: the amp itself has settled, the tail has not
    const auto note = chord(12000, 0.3);
    std::vector<float> first(length, 0.0f);
    std::copy(note.begin(), note.end(), first.begin());
    auto both = first;
    std::copy(note.begin(), note.end(), both.begin() + second);
    Knobs k{};
    k.reverb = 10.0f;

    const auto run10 = [&](const std::vector<float>& in, const bool switchOff)
    {
        JaysTwinPedal pedal;
        apply(pedal, k);
        pedal.reset();
        std::vector<float> out(in.size());
        pedal.process(in.data(), out.data(), switched);
        pedal.setReverbIn(switchOff ? 0.0f : 1.0f);
        pedal.process(in.data() + switched, out.data() + switched, in.size() - switched);
        return out;
    };
    const auto energy = [&](const std::vector<float>& a, const std::vector<float>& b)
    {
        double sum = 0.0;
        for (size_t i = from; i < length; ++i)
        {
            const double d = static_cast<double>(a[i]) - (b.empty() ? 0.0 : static_cast<double>(b[i]));
            sum += d * d;
        }
        return sum;
    };
    const auto offFirst = run10(first, true);
    const double tail = energy(offFirst, {});
    EXPECT_GT(tail, 0.0);
    EXPECT_LT(energy(run10(both, true), offFirst), 0.01 * tail) << "the second chord stays out of the tank";
    EXPECT_GT(energy(run10(both, false), run10(first, false)), 0.1 * tail) << "with the switch on it gets in";
}

}
