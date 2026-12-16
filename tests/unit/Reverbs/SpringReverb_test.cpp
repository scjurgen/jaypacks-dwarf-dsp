#include <gtest/gtest.h>

#include <array>
#include <cmath>
#include <complex>
#include <cstdint>
#include <random>
#include <tuple>
#include <utility>
#include <vector>

#include "dsp/Filters/Biquad.h"
#include "dsp/Reverbs/SpringReverb.h"
#include "tests/unit/TestHelpers.h"

namespace jp::test
{

namespace
{
constexpr float kSampleRate{48000.f};

SpringReverb::Tank oneSpring()
{
    SpringReverb::Tank tank{};
    tank.springCount = 1;
    return tank;
}

std::vector<float> impulseResponse(SpringReverb& sut, const size_t length)
{
    std::vector<float> h(length);
    for (size_t n = 0; n < length; ++n)
    {
        h[n] = sut.process(n == 0 ? 1.f : 0.f);
    }
    return h;
}

/// Energy around 1 kHz (three bandpass sections, Q 6, 1 ms smoothing) in dB; the chirp near fC rings longest and
/// must stay out (one section lets it in at -27 dB).
std::vector<double> envelopeDb(const std::vector<float>& x, const float sampleRate)
{
    std::array<Biquad<BiquadFilterType::BandPass>, 3> band{};
    for (auto& section : band)
    {
        section.computeCoefficients(sampleRate, 1000.f, 6.f, 0.f);
    }
    const double k = 1.0 - std::exp(-1.0 / (0.001 * static_cast<double>(sampleRate)));
    double smooth{0.0};
    std::vector<double> env(x.size());
    for (size_t n = 0; n < x.size(); ++n)
    {
        double v = x[n];
        for (auto& section : band)
        {
            v = section.process(static_cast<float>(v));
        }
        smooth += k * (v * v - smooth);
        env[n] = 10.0 * std::log10(smooth + 1e-30);
    }
    return env;
}

/// Group delay at w of h in a Hann window of 1200 samples around centre: the arrival of one echo at w. The window
/// keeps the long chirp near fC from leaking into w.
double arrival(const std::vector<float>& h, const double w, const double centre)
{
    constexpr double half{600.0};
    std::complex<double> sum{};
    std::complex<double> weighted{};
    for (auto n = static_cast<size_t>(centre - half); n < static_cast<size_t>(centre + half); ++n)
    {
        const double x = (static_cast<double>(n) - centre) / half;
        const double hann = 0.5 + 0.5 * std::cos(c_pi * x);
        const std::complex<double> e = hann * static_cast<double>(h[n]) * std::polar(1.0, -w * static_cast<double>(n));
        sum += e;
        weighted += static_cast<double>(n) * e;
    }
    return (weighted / sum).real();
}

/// Least-squares slope of e over [from, to) per sample.
double slope(const std::vector<double>& e, const size_t from, const size_t to)
{
    double sx{0.0};
    double sy{0.0};
    double sxx{0.0};
    double sxy{0.0};
    const auto n = static_cast<double>(to - from);
    for (size_t i = from; i < to; ++i)
    {
        const auto x = static_cast<double>(i);
        sx += x;
        sy += e[i];
        sxx += x * x;
        sxy += x * e[i];
    }
    return (n * sxy - sx * sy) / (n * sxx - sx * sx);
}

/// Springs that differ in round trip and transition, so that no two cascades have the same delay.
SpringReverb::Tank distinctSprings(const size_t count, const bool highSeries)
{
    SpringReverb::Tank tank{};
    tank.springCount = count;
    tank.highLevelDb = 0.f;
    for (size_t i = 0; i < count; ++i)
    {
        const auto step = static_cast<float>(i);
        tank.springs[i].roundTripSeconds = 0.056f * (1.f + 0.07f * step);
        tank.springs[i].transitionHz = 4300.f - 400.f * step;
        tank.springs[i].highSections = highSeries ? 200 : 0;
    }
    return tank;
}

/// Output for seeded noise summed against a second noise: any changed sample moves it.
double probedOutput(const SpringReverb::Tank& tank)
{
    SpringReverb sut{kSampleRate, {}};
    sut.setTank(tank);
    std::mt19937 engine{1};
    std::mt19937 probe{2};
    const auto noise = [](std::mt19937& source) { return static_cast<float>(source() >> 8) * 0x1p-23f - 1.f; };
    double sum{0.0};
    for (size_t n = 0; n < 16384; ++n)
    {
        const float y = sut.process(noise(engine));
        sum += static_cast<double>(y) * static_cast<double>(noise(probe));
    }
    return sum;
}

}

TEST(SpringReverbTest, CouplingIsOrthogonal)
{
    SpringReverb sut{kSampleRate, {}};
    for (size_t count = 1; count <= SpringReverb::c_maxSprings; ++count)
    {
        for (const float angle : {0.f, 0.1f, 0.785f})
        {
            auto tank = oneSpring();
            tank.springCount = count;
            tank.couplingRadians = angle;
            sut.setTank(tank);
            const auto& m = sut.coupling();
            for (size_t i = 0; i < count; ++i)
            {
                for (size_t j = 0; j < count; ++j)
                {
                    double dot{0.0};
                    for (size_t k = 0; k < count; ++k)
                    {
                        dot += static_cast<double>(m[i][k]) * m[j][k];
                    }
                    EXPECT_NEAR(dot, i == j ? 1.0 : 0.0, 1e-6) << count << " springs, angle " << angle;
                }
            }
        }
    }
}

TEST(SpringReverbTest, EchoPeriodIsTheRoundTripAtThatFrequency)
{
    // echo k arrives at (k - 1) P(f) + const, P(f) = delay line plus one pass of the cascade at f; the DC blocker
    // adds 0.3 samples at 1 kHz
    SpringReverb sut{kSampleRate, {}};
    for (const float roundTrip : {0.04f, 0.056f, 0.09f})
    {
        auto tank = oneSpring();
        tank.springs[0].roundTripSeconds = roundTrip;
        tank.springs[0].highSections = 0;
        sut.setTank(tank);
        const auto h = impulseResponse(sut, 57600 * 2);
        for (const double hz : {1000.0, 3000.0})
        {
            const double w = 2.0 * c_pi * hz / static_cast<double>(kSampleRate);
            const double period = static_cast<double>(sut.lowLineSamples(0)) + sut.lowFilter(0).groupDelay(w);
            std::vector<double> times;
            for (int k = 2; k <= 10; ++k)
            {
                times.push_back(arrival(h, w, (k - 1) * period + sut.lowFilter(0).groupDelay(w)));
            }
            EXPECT_NEAR(slope(times, 0, times.size()), period, 0.6) << roundTrip << " s at " << hz << " Hz";
        }
    }
}

TEST(SpringReverbTest, LoopGainsGiveTheTwoDecayTimes)
{
    // T60 = -3 pass / log10(loop gain) at 1 kHz and at fC; a flat loop gain leaves T60 proportional to the pass,
    // the ratio scales it at fC; the DC blocker takes up to 0.26 % per pass
    SpringReverb sut{kSampleRate, {}};
    sut.setTank(oneSpring());
    const auto& spring = sut.tank().springs[0];
    const double fs = static_cast<double>(kSampleRate);
    const double td = static_cast<double>(spring.roundTripSeconds);
    const auto t60 = [&](const double hz)
    {
        const double w = 2.0 * c_pi * hz / fs;
        const double pass = td + (sut.lowFilter(0).groupDelay(w) - sut.lowFilter(0).groupDelay(0.0)) / fs;
        return std::pair{-3.0 * pass / std::log10(sut.lowLoopGain(0, hz)), pass};
    };
    for (const auto& [seconds, ratio] : {std::pair{1.73f, 1.f}, std::pair{3.f, 0.5f}, std::pair{0.5f, 0.2f}})
    {
        sut.setDecay({seconds, ratio, 1.3f});
        const auto [atTransition, passAtTransition] = t60(static_cast<double>(spring.transitionHz));
        EXPECT_NEAR(atTransition, static_cast<double>(ratio * seconds) * passAtTransition / td, 2e-3 * seconds);
        if (ratio == 1.f)
        {
            const auto [atKilohertz, passAtKilohertz] = t60(1000.0);
            EXPECT_NEAR(atKilohertz, static_cast<double>(seconds) * passAtKilohertz / td, 0.015 * seconds);
        }
        // Gamper et al.: the wide-band series decays 1.3 times slower per pass
        EXPECT_NEAR(sut.highLoopGain(0), -std::pow(std::pow(10.0, -3.0 * td / seconds), 1.0 / 1.3), 1e-6);
    }
}

TEST(SpringReverbTest, LoopIsPassiveAtEveryFrequency)
{
    // the scaled DC blocker and the damping never lift the loop gain above the setting, so a decay of 100 s on a
    // 1 ms loop stays below 1
    SpringReverb sut{kSampleRate, {}};
    auto tank = oneSpring();
    tank.springs[0].roundTripSeconds = 0.001f;
    sut.setTank(tank);
    sut.setDecay({100.f, 1.f, 1.3f});
    const double g0 = std::pow(10.0, -3.0 * 0.001 / 100.0);
    for (double hz = 1.0; hz < 24000.0; hz *= 1.1)
    {
        EXPECT_LE(sut.lowLoopGain(0, hz), g0 * (1.0 + 1e-9)) << hz;
    }
}

TEST(SpringReverbTest, MeasuredDecayFollowsTheSetting)
{
    // energy around 1 kHz per round trip, over 0.1 to 2.3 s: its slope against the loop gain and pass at 1 kHz
    SpringReverb sut{kSampleRate, {}};
    auto tank = oneSpring();
    tank.springs[0].highSections = 0;
    sut.setTank(tank);
    const double fs = static_cast<double>(kSampleRate);
    const double w = 2.0 * c_pi * 1000.0 / fs;
    const double pass = static_cast<double>(sut.lowLineSamples(0)) + sut.lowFilter(0).groupDelay(w);
    for (const float seconds : {0.8f, 1.73f, 3.f})
    {
        sut.setDecay({seconds, 1.f, 1.3f});
        sut.reset();
        const auto env = envelopeDb(impulseResponse(sut, 115200), kSampleRate);
        std::vector<double> windows;
        for (auto start = static_cast<double>(4800); start + pass < 110400.0; start += pass)
        {
            double energy{0.0};
            for (auto n = static_cast<size_t>(start); n < static_cast<size_t>(start + pass); ++n)
            {
                energy += std::pow(10.0, env[n] / 10.0);
            }
            windows.push_back(10.0 * std::log10(energy));
        }
        const double dbPerPass = slope(windows, 0, windows.size());
        const double t60 = -60.0 / dbPerPass * pass / fs;
        const double theory = -3.0 * pass / fs / std::log10(sut.lowLoopGain(0, 1000.0));
        EXPECT_NEAR(t60, theory, 0.01 * theory) << seconds;
        // at 1 kHz the pass is 0.4 ms longer than at DC
        EXPECT_NEAR(t60, static_cast<double>(seconds), 0.015 * seconds);
    }
}

TEST(SpringReverbTest, StableAtTheLimitsOfEverySetting)
{
    constexpr float fs{16000.f};
    const SpringReverb::Limits limits{0.1f, 1000.f, 60, 60};
    SpringReverb sut{fs, limits};
    uint32_t noise{12345};
    for (const size_t count : {size_t{1}, size_t{2}, size_t{4}})
    {
        for (const float angle : {0.f, 0.785f})
        {
            for (const float decay : {0.05f, 100.f})
            {
                for (const auto& [sections, transition, roundTrip] :
                     {std::tuple{size_t{1}, 1000.f, 0.001f}, std::tuple{size_t{60}, 7000.f, 0.1f}})
                {
                    SpringReverb::Tank tank{};
                    tank.springCount = count;
                    tank.couplingRadians = angle;
                    tank.polarity = angle > 0.f ? 1.f : -1.f;
                    for (size_t i = 0; i < count; ++i)
                    {
                        tank.springs[i] = {roundTrip * (1.f - 0.05f * static_cast<float>(i)),
                                           transition,
                                           sections,
                                           0.9f,
                                           sections,
                                           -0.9f};
                    }
                    sut.setTank(tank);
                    sut.setDecay({decay, 0.5f, 1.3f});
                    // a loop gain close to 1 is a near-lossless resonator: no bound on the level, and its window
                    // energy beats; an unstable loop would grow exponentially past a factor of 2 in 1.5 s
                    double early{0.0};
                    double late{0.0};
                    for (size_t n = 0; n < 32000; ++n)
                    {
                        noise = noise * 1664525u + 1013904223u;
                        const float in = n < 3200 ? static_cast<float>(noise >> 8) / 8388608.f - 1.f : 0.f;
                        const float y = sut.process(in);
                        ASSERT_TRUE(std::isfinite(y));
                        const double e = static_cast<double>(y) * y;
                        early += n >= 4000 && n < 8000 ? e : 0.0;
                        late += n >= 28000 ? e : 0.0;
                    }
                    EXPECT_LE(late, 2.0 * early + 1e-20)
                        << count << " springs, angle " << angle << ", decay " << decay << ", " << sections;
                }
            }
        }
    }
}

TEST(SpringReverbTest, DecayingTailStaysOutOfSubnormals)
{
    constexpr float fs{16000.f};
    SpringReverb sut{fs, {}};
    auto tank = oneSpring();
    tank.springCount = 2;
    sut.setTank(tank);
    sut.setDecay({0.2f, 0.5f, 1.3f});
    size_t subnormals{0};
    float last{1.f};
    for (size_t n = 0; n < 80000; ++n)
    {
        last = sut.process(n == 0 ? 1.f : 0.f);
        subnormals += std::fpclassify(last) == FP_SUBNORMAL ? 1 : 0;
    }
    EXPECT_EQ(subnormals, 0u);
    // what is left is the offset that keeps the loops out of subnormals
    EXPECT_LT(std::abs(last), 1e-15f);
}

TEST(SpringReverbTest, ResetClearsTheState)
{
    SpringReverb sut{kSampleRate, {}};
    for (int n = 0; n < 4800; ++n)
    {
        static_cast<void>(sut.process(n % 7 == 0 ? 1.f : 0.f));
    }
    sut.reset();
    for (int n = 0; n < 4800; ++n)
    {
        EXPECT_LT(std::abs(sut.process(0.f)), 1e-15f);
    }
}

// Golden master: measured with this test, it guards against changes and says nothing about correctness.
TEST(SpringReverbTest, OutputMatchesTheRecordedValues)
{
    constexpr double tolerance{1e-3};
    EXPECT_NEAR(probedOutput(distinctSprings(2, true)), 31.368731, tolerance);
    EXPECT_NEAR(probedOutput(distinctSprings(3, false)), -31.026732, tolerance);
    EXPECT_NEAR(probedOutput(distinctSprings(4, true)), 56.720916, tolerance);

    auto unequal = distinctSprings(4, true);
    unequal.springs[1].lowSections = 60;
    unequal.springs[1].highSections = 0;
    unequal.springs[2].lowSections = 80;
    unequal.springs[2].highSections = 120;
    EXPECT_NEAR(probedOutput(unequal), 44.861241, tolerance);

    // a transition above a quarter of the sample rate: a stretch below 2
    auto shortStretch = distinctSprings(2, true);
    shortStretch.springs[1].transitionHz = 14000.f;
    EXPECT_NEAR(probedOutput(shortStretch), 63.524505, tolerance);
}

TEST(SpringReverbTest, BlockProcessingEqualsSampleProcessing)
{
    SpringReverb a{kSampleRate, {}};
    SpringReverb b{kSampleRate, {}};
    std::vector<float> in(1000);
    for (size_t n = 0; n < in.size(); ++n)
    {
        in[n] = std::sin(0.05f * static_cast<float>(n));
    }
    std::vector<float> out(in.size());
    b.processBlock(in.data(), out.data(), in.size());
    for (size_t n = 0; n < in.size(); ++n)
    {
        EXPECT_EQ(a.process(in[n]), out[n]);
    }
}

}
