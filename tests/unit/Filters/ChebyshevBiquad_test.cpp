#include <gtest/gtest.h>

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <vector>

#include "dsp/Filters/ChebyshevBiquad.h"
#include "tests/unit/TestHelpers.h"

namespace jp::test
{

namespace
{
constexpr float c_sampleRate{48000.0f};

/// Magnitude in dB of the two sections in series at the frequency in Hz.
double responseDb(const ChebyshevBiquad& filter, const double frequencyHz)
{
    const auto cf = static_cast<float>(frequencyHz / c_sampleRate);
    double db = 0.0;
    for (size_t i = 0; i < 2; ++i)
    {
        const BiquadSection& c = filter.section(i).getCurrent();
        db += toDb(static_cast<double>(biquadMagnitudeLinear(cf, c.b0, c.b1, c.b2, c.a1, c.a2)));
    }
    return db;
}

ChebyshevBiquad designed(const float cutoffHz, const float rippleDb)
{
    ChebyshevBiquad filter{c_sampleRate};
    filter.set(cutoffHz, rippleDb, true);
    return filter;
}
}

TEST(ChebyshevBiquad, PassbandRippleEqualsTheSetRipple)
{
    for (const float ripple : {0.1f, 1.0f, 3.0f})
    {
        const auto filter = designed(2000.0f, ripple);
        double highest = -1e9;
        double lowest = 1e9;
        for (int i = 1; i <= 400; ++i)
        {
            const double db = responseDb(filter, 2000.0 * i / 400.0);
            highest = std::max(highest, db);
            lowest = std::min(lowest, db);
        }
        std::printf("[ ripple   ] set %.1f dB: peak %.3f dB, lowest %.3f dB, measured ripple %.3f dB\n",
                    static_cast<double>(ripple), highest, lowest, highest - lowest);
        EXPECT_NEAR(highest, 0.0, 0.1);
        EXPECT_NEAR(highest - lowest, static_cast<double>(ripple), 0.1);
    }
}

TEST(ChebyshevBiquad, DcSitsAtMinusRippleAndThePassbandPeaksAtZero)
{
    for (const float ripple : {0.1f, 1.0f, 3.0f})
    {
        const auto filter = designed(1000.0f, ripple);
        EXPECT_NEAR(responseDb(filter, 0.01), -static_cast<double>(ripple), 0.01);
    }
}

TEST(ChebyshevBiquad, AttenuationAtOneAndAHalfTimesTheCutoffMatchesTheory)
{
    const auto filter = designed(2000.0f, 1.0f);
    const double db = responseDb(filter, 3000.0);
    // Analog prototype: -10 log10(1 + eps^2 T4(x)^2), eps^2 = 10^0.1 - 1, T4(x) = 8x^4 - 8x^2 + 1.
    // At x = 1.5 that is -21.58 dB. The bilinear transform warps the axis: 1.5 times the cutoff
    // in Hz is x = tan(pi 3000 / fs) / tan(pi 2000 / fs) = 1.5109 in the prototype.
    const double eps2 = std::pow(10.0, 0.1) - 1.0;
    const auto analog = [&](const double x)
    { return -10.0 * std::log10(1.0 + eps2 * std::pow(8.0 * x * x * x * x - 8.0 * x * x + 1.0, 2.0)); };
    const double warped = std::tan(c_pi * 3000.0 / 48000.0) / std::tan(c_pi * 2000.0 / 48000.0);
    std::printf("[ stopband ] 1.5 x cutoff at 1 dB ripple: %.3f dB (analog %.3f dB, warped x %.4f: %.3f dB)\n", db,
                analog(1.5), warped, analog(warped));
    EXPECT_NEAR(analog(1.5), -21.6, 0.05);
    EXPECT_NEAR(db, -21.6, 1.5);
    EXPECT_NEAR(db, analog(warped), 0.01);
}

TEST(ChebyshevBiquad, ProcessedSineHasTheDesignedGain)
{
    auto filter = designed(4000.0f, 1.0f);
    const double measured = toDb(measureSineGain([&](const float x) { return filter.process(x); }, 6000.0, 48000.0));
    EXPECT_NEAR(measured, responseDb(filter, 6000.0), 0.05);
}

TEST(ChebyshevBiquad, ResponseMatchesTheClosedFormOverTheWholeRange)
{
    // 1 / (1 + eps^2 T4(x)^2), x = tan(pi f / fs) / tan(pi fc / fs): exact for the bilinear design.
    double worst = 0.0;
    for (const float ripple : {0.1f, 0.5f, 1.0f, 2.0f, 3.0f})
    {
        const double eps2 = std::pow(10.0, static_cast<double>(ripple) / 10.0) - 1.0;
        for (double cutoff = ChebyshevBiquad::c_minCutoffRatio * c_sampleRate; cutoff < 0.45 * c_sampleRate;
             cutoff *= 1.3)
        {
            const auto filter = designed(static_cast<float>(cutoff), ripple);
            for (double f = 5.0; f < 0.499 * c_sampleRate; f *= 1.07)
            {
                const double x = std::tan(c_pi * f / c_sampleRate) / std::tan(c_pi * cutoff / c_sampleRate);
                const double t4 = 8.0 * x * x * x * x - 8.0 * x * x + 1.0;
                const double reference = -10.0 * std::log10(1.0 + eps2 * t4 * t4);
                if (reference > -70.0)
                {
                    worst = std::max(worst, std::abs(responseDb(filter, f) - reference));
                }
            }
        }
    }
    std::printf("[ design   ] largest error against the closed form, floor to 0.45 fs, 0.1 to 3 dB: %.4f dB\n", worst);
    EXPECT_LT(worst, 0.05);
}

TEST(ChebyshevBiquad, StableAtTheEndsOfTheCutoffRange)
{
    for (const float cutoff : {ChebyshevBiquad::c_minCutoffRatio * c_sampleRate, 0.449f * c_sampleRate})
    {
        for (const float ripple : {0.1f, 3.0f})
        {
            auto filter = designed(cutoff, ripple);
            for (size_t i = 0; i < 2; ++i)
            {
                const BiquadSection& c = filter.section(i).getCurrent();
                EXPECT_LT(c.a2, 1.0f);
                EXPECT_LT(std::abs(c.a1), 1.0f + c.a2);
            }
            float peak = 0.0f;
            float tail = 0.0f;
            const size_t length = 200000;
            for (size_t n = 0; n < length; ++n)
            {
                const float y = filter.process(n == 0 ? 1.0f : 0.0f);
                ASSERT_TRUE(std::isfinite(y));
                peak = std::max(peak, std::abs(y));
                if (n >= length - 1000)
                {
                    tail = std::max(tail, std::abs(y));
                }
            }
            EXPECT_LT(tail, 1e-6f * std::max(peak, 1e-3f))
                << "cutoff " << static_cast<double>(cutoff) << " ripple " << static_cast<double>(ripple);
        }
    }
}

namespace
{
/// An A minor chord, peak about 0.6, for the sweep tests.
float chord(const size_t n)
{
    const double t = static_cast<double>(n) / static_cast<double>(c_sampleRate);
    return static_cast<float>(
        0.2 * (std::sin(2.0 * c_pi * 110.0 * t) + std::sin(2.0 * c_pi * 165.0 * t) + std::sin(2.0 * c_pi * 220.0 * t)) +
        0.1 * std::sin(2.0 * c_pi * 1320.0 * t));
}

float largestStep(const std::vector<float>& signal, const size_t from)
{
    float step = 0.0f;
    for (size_t i = from + 1; i < signal.size(); ++i)
    {
        step = std::max(step, std::abs(signal[i] - signal[i - 1]));
    }
    return step;
}

constexpr size_t c_warmUp{4800};

/// Chord through a cutoff swept logarithmically from 20 kHz to 200 Hz over sweepSamples after a
/// warm-up at 20 kHz, the target updated every block samples and the coefficients ramped over
/// ramp samples. The warm-up is part of the result and is left out when the steps are measured.
std::vector<float> sweptChord(const size_t block, const size_t ramp, const size_t sweepSamples)
{
    ChebyshevBiquad filter{c_sampleRate};
    filter.setRampSamples(ramp);
    filter.set(20000.0f, 1.0f, true);
    const size_t length = c_warmUp + sweepSamples + 4800;
    std::vector<float> out(length);
    for (size_t n = 0; n < length; ++n)
    {
        if (n >= c_warmUp && (n - c_warmUp) % block == 0)
        {
            const double position =
                std::min(1.0, static_cast<double>(n - c_warmUp) / static_cast<double>(sweepSamples));
            filter.set(static_cast<float>(20000.0 * std::pow(0.01, position)), 1.0f);
        }
        out[n] = filter.process(chord(n));
    }
    return out;
}
}

TEST(ChebyshevBiquad, CutoffSweepOnAChordStaysWithinOneAndAHalfSteadySteps)
{
    std::vector<float> steady(48000);
    ChebyshevBiquad fixed{c_sampleRate};
    fixed.set(20000.0f, 1.0f, true);
    for (size_t n = 0; n < steady.size(); ++n)
    {
        steady[n] = fixed.process(chord(n));
    }
    const float steadyStep = largestStep(steady, c_warmUp);
    const float slowStep = largestStep(sweptChord(16, 16, 48000), c_warmUp);
    const float fastStep = largestStep(sweptChord(128, 128, 960), c_warmUp);
    const float fastAtOnceStep = largestStep(sweptChord(128, 0, 960), c_warmUp);
    std::printf("[ sweep    ] steady step %.5f; 1 s sweep with ramps %.5f (%.3f x); 20 ms sweep in blocks of 128: "
                "ramped %.5f (%.3f x), at once %.5f (%.3f x)\n",
                static_cast<double>(steadyStep), static_cast<double>(slowStep),
                static_cast<double>(slowStep / steadyStep), static_cast<double>(fastStep),
                static_cast<double>(fastStep / steadyStep), static_cast<double>(fastAtOnceStep),
                static_cast<double>(fastAtOnceStep / steadyStep));
    EXPECT_LT(slowStep, 1.5f * steadyStep);
    EXPECT_LT(fastStep, 1.5f * steadyStep);
    EXPECT_GT(fastAtOnceStep, 1.5f * steadyStep) << "the control must click, or the test proves nothing";
}

TEST(ChebyshevBiquad, ARippleSweepStaysWithinOneAndAHalfSteadySteps)
{
    ChebyshevBiquad filter{c_sampleRate};
    filter.setRampSamples(16);
    filter.set(1500.0f, 0.1f, true);
    float steadyStep = 0.0f;
    float previous = 0.0f;
    const size_t length = 48000;
    for (size_t n = 0; n < length; ++n)
    {
        if (n % 16 == 0)
        {
            filter.set(1500.0f, 0.1f + 2.9f * static_cast<float>(n) / static_cast<float>(length));
        }
        const float y = filter.process(chord(n));
        if (n > 0)
        {
            steadyStep = std::max(steadyStep, std::abs(y - previous));
        }
        previous = y;
    }
    ChebyshevBiquad fixed{c_sampleRate};
    fixed.set(1500.0f, 3.0f, true);
    float referenceStep = 0.0f;
    previous = 0.0f;
    for (size_t n = 0; n < length; ++n)
    {
        const float y = fixed.process(chord(n));
        if (n > 4800)
        {
            referenceStep = std::max(referenceStep, std::abs(y - previous));
        }
        previous = y;
    }
    std::printf("[ sweep    ] ripple 0.1 to 3 dB: %.5f against the steady %.5f (%.3f x)\n",
                static_cast<double>(steadyStep), static_cast<double>(referenceStep),
                static_cast<double>(steadyStep / referenceStep));
    EXPECT_LT(steadyStep, 1.5f * referenceStep);
}

TEST(ChebyshevBiquad, ClampsCutoffAndRipple)
{
    const auto low = designed(1.0f, 0.0f);
    const auto atLimit = designed(ChebyshevBiquad::c_minCutoffRatio * c_sampleRate, ChebyshevBiquad::c_minRippleDb);
    EXPECT_EQ(low.section(0).getCurrent().a1, atLimit.section(0).getCurrent().a1);
    EXPECT_EQ(low.section(1).getCurrent().a2, atLimit.section(1).getCurrent().a2);
    const auto high = designed(1e6f, 100.0f);
    EXPECT_TRUE(high.isOpen());
}

TEST(ChebyshevBiquad, AnOpenFilterIsBitIdentical)
{
    ChebyshevBiquad filter{c_sampleRate};
    filter.set(1e6f, 1.0f, true);
    ASSERT_TRUE(filter.isOpen());
    for (int i = 0; i < 1000; ++i)
    {
        const auto x = static_cast<float>(std::sin(0.37 * i) * 0.8);
        EXPECT_EQ(filter.process(x), x);
    }
}

TEST(ChebyshevBiquad, LeavingTheOpenStateClearsTheFilter)
{
    ChebyshevBiquad filter{c_sampleRate};
    filter.set(1e6f, 1.0f, true);
    for (int i = 0; i < 100; ++i)
    {
        static_cast<void>(filter.process(1.0f));
    }
    filter.set(1000.0f, 1.0f, true);
    ASSERT_FALSE(filter.isOpen());
    // a rested filter answers an impulse like a fresh one
    ChebyshevBiquad fresh = designed(1000.0f, 1.0f);
    for (int i = 0; i < 50; ++i)
    {
        const float x = i == 0 ? 1.0f : 0.0f;
        EXPECT_EQ(filter.process(x), fresh.process(x));
    }
}

}
