#include <gtest/gtest.h>

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <vector>

#include "dsp/Generators/CarrierPhase.h"
#include "dsp/Wavetables/BankCarrierSource.h"

namespace jp::test
{

namespace
{
constexpr double c_sampleRate{48000.0};
constexpr double c_pi{3.14159265358979323846};
constexpr double c_rms{static_cast<double>(c_carrierRms)};
const double c_amplitude{c_rms * std::sqrt(2.0)};
constexpr std::array<BasicWave, 3> c_odd{BasicWave::Sine, BasicWave::Triangle, BasicWave::Square};
constexpr std::array<BasicWave, 3> c_full{BasicWave::Sine, BasicWave::RoundedSaw, BasicWave::Saw};

const WaveTableBank& bank()
{
    static const WaveTableBank shared(
        {BasicWave::Sine, BasicWave::Triangle, BasicWave::Square, BasicWave::RoundedSaw, BasicWave::Saw});
    return shared;
}

struct Measure
{
    double rms;
    double mean;
    double peak;
};

/// RMS, mean and largest absolute value of the equal-RMS output over whole periods at frequency f.
Measure measure(BankCarrierSource& source, const double f, const float shape)
{
    source.setShape(shape);
    source.setIncrement(f / c_sampleRate);
    // a whole number of periods in about one second
    const double periods = std::max(1.0, std::floor(f));
    const auto length = static_cast<size_t>(std::llround(periods * c_sampleRate / f));
    double sum = 0.0;
    double sumOfSquares = 0.0;
    double peak = 0.0;
    for (size_t n = 0; n < length; ++n)
    {
        const double phase = std::fmod(static_cast<double>(n) * f / c_sampleRate, 1.0);
        const double v = static_cast<double>(source.process(phase).equalRms);
        sum += v;
        sumOfSquares += v * v;
        peak = std::max(peak, std::abs(v));
    }
    const double count = static_cast<double>(length);
    return {std::sqrt(sumOfSquares / count), sum / count, peak};
}
}

TEST(BankCarrierSource, TheAnchorsOfTheOddRowAreSineTriangleAndSquare)
{
    BankCarrierSource source(bank(), c_odd);
    ASSERT_TRUE(source.valid());
    source.setIncrement(100.0 / c_sampleRate);
    for (const double phase : {0.05, 0.1, 0.2, 0.3, 0.45, 0.6, 0.8, 0.95})
    {
        source.setShape(0.0f);
        EXPECT_NEAR(static_cast<double>(source.process(phase).equalRms), c_amplitude * std::sin(2.0 * c_pi * phase),
                    2e-3)
            << phase;
        source.setShape(0.5f);
        EXPECT_NEAR(static_cast<double>(source.process(phase).equalRms),
                    c_rms * std::sqrt(3.0) * (2.0 * std::abs(2.0 * phase - 1.0) - 1.0), 5e-3)
            << phase;
    }
    source.setShape(1.0f);
    for (const double phase : {0.1, 0.25, 0.4})
    {
        EXPECT_NEAR(static_cast<double>(source.process(phase).equalRms), c_rms, 0.02) << phase;
        EXPECT_NEAR(static_cast<double>(source.process(phase + 0.5).equalRms), -c_rms, 0.02) << phase;
    }
}

TEST(BankCarrierSource, ASegmentMixesNeighboursInEqualPartsAtAQuarter)
{
    BankCarrierSource source(bank(), c_full);
    source.setIncrement(100.0 / c_sampleRate);
    const WaveTableSet& sine = *bank().find(BasicWave::Sine);
    const WaveTableSet& rounded = *bank().find(BasicWave::RoundedSaw);
    const size_t level = sine.levelFor(static_cast<float>(2.0 * 100.0 / c_sampleRate));
    double a = 0.0;
    double b = 0.0;
    double c = 0.0;
    for (size_t n = 0; n < sine.tables[level].size(); ++n)
    {
        const double x = static_cast<double>(sine.tables[level].data[n]);
        const double y = static_cast<double>(rounded.tables[level].data[n]);
        a += x * x;
        b += y * y;
        c += x * y;
    }
    const double size = static_cast<double>(sine.tables[level].size());
    // independent of the source: the power of the equal mix is a / 4 + b / 4 + c / 2
    const double gain = c_rms / std::sqrt((a + b + 2.0 * c) / 4.0 / size);
    source.setShape(0.25f);
    for (size_t n = 0; n < sine.tables[level].size(); n += 37)
    {
        const double expected =
            gain * 0.5 *
            (static_cast<double>(sine.tables[level].data[n]) + static_cast<double>(rounded.tables[level].data[n]));
        EXPECT_NEAR(static_cast<double>(source.process(static_cast<double>(n) / size).equalRms), expected, 1e-5) << n;
    }
}

TEST(BankCarrierSource, TheLevelIsTheSameAtEveryShapeAndFrequency)
{
    double lowest = 1e9;
    double highest = 0.0;
    double worstMean = 0.0;
    for (const auto& row : {c_odd, c_full})
    {
        BankCarrierSource source(bank(), row);
        // at a quarter of the sample rate a period has four samples, which cannot show a second harmonic
        for (const double f : {40.0, 100.0, 440.0, 2000.0, 5000.0, 9000.0, 11000.0})
        {
            for (int step = 0; step <= 10; ++step)
            {
                const auto m = measure(source, f, static_cast<float>(step) / 10.0f);
                lowest = std::min(lowest, m.rms);
                highest = std::max(highest, m.rms);
                worstMean = std::max(worstMean, std::abs(m.mean) / m.peak);
            }
        }
    }
    const double spreadDb = 20.0 * std::log10(highest / lowest);
    std::printf("[ source   ] bank rows, 40 Hz to 11 kHz, shape 0 to 100 %%: rms %.5f to %.5f (%.4f dB), largest mean "
                "%.2e of the peak\n",
                lowest, highest, spreadDb, worstMean);
    EXPECT_LT(spreadDb, 0.1);
    EXPECT_NEAR(lowest, c_rms, 0.003);
    EXPECT_LT(worstMean, 1e-4);
}

TEST(BankCarrierSource, WithoutTheGainTheLevelWouldVary)
{
    // the control of the test above: the plain tables of a saw lose power with the pitch
    const WaveTableSet& saw = *bank().find(BasicWave::Saw);
    double first = 0.0;
    double last = 0.0;
    for (const size_t level : {size_t{5}, size_t{13}})
    {
        double sum = 0.0;
        for (size_t n = 0; n < saw.tables[level].size(); ++n)
        {
            sum += static_cast<double>(saw.tables[level].data[n]) * static_cast<double>(saw.tables[level].data[n]);
        }
        (level == 5 ? first : last) = std::sqrt(sum / static_cast<double>(saw.tables[level].size()));
    }
    EXPECT_GT(20.0 * std::log10(first / last), 0.3);
}

TEST(BankCarrierSource, ThePeakNormalisedMorphStaysInsideOne)
{
    for (const auto& row : {c_odd, c_full})
    {
        BankCarrierSource source(bank(), row);
        for (const double f : {4.0, 100.0, 2000.0})
        {
            source.setIncrement(f / c_sampleRate);
            for (int step = 0; step <= 20; ++step)
            {
                source.setShape(static_cast<float>(step) / 20.0f);
                float highest = 0.0f;
                for (int n = 0; n < 2048; ++n)
                {
                    const auto out = source.process(static_cast<double>(n) / 2048.0 * 0.9999);
                    ASSERT_LE(std::abs(out.peakNormalised), 1.0f);
                    highest = std::max(highest, std::abs(out.peakNormalised));
                }
                // the waveforms of a row are not aligned in phase (the sine peaks at 0.25 of the cycle, the triangle at
                // 0, the rounded saw at 0.8), so a mix of two peaks lower: 0.47 at the lowest
                EXPECT_GT(highest, 0.4f) << "not silent or collapsed at shape " << step;
            }
        }
    }
}

TEST(BankCarrierSource, ASquareNormalisedToAPeakOfOneSitsOnItsPlateaus)
{
    BankCarrierSource source(bank(), c_odd);
    source.setIncrement(4.0 / c_sampleRate);
    source.setShape(1.0f);
    for (const double phase : {0.05, 0.2, 0.3, 0.45})
    {
        EXPECT_NEAR(static_cast<double>(source.process(phase).peakNormalised), 1.0, 0.01) << phase;
        EXPECT_NEAR(static_cast<double>(source.process(phase + 0.5).peakNormalised), -1.0, 0.01) << phase;
    }
}

TEST(BankCarrierSource, AShapeOutsideTheRangeIsClamped)
{
    BankCarrierSource source(bank(), c_odd);
    source.setIncrement(100.0 / c_sampleRate);
    source.setShape(5.0f);
    EXPECT_EQ(source.shape(), 1.0f);
    source.setShape(-3.0f);
    EXPECT_EQ(source.shape(), 0.0f);
    source.setShape(std::nanf(""));
    EXPECT_EQ(source.shape(), 0.0f);
}

TEST(BankCarrierSource, ARowWithAMissingWaveformIsSilent)
{
    const WaveTableBank small({BasicWave::Sine});
    BankCarrierSource source(small, c_odd);
    EXPECT_FALSE(source.valid());
    source.setIncrement(0.01);
    source.setShape(0.7f);
    EXPECT_EQ(source.process(0.3).equalRms, 0.0f);
}

}
