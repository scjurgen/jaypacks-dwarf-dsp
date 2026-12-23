#include <algorithm>
#include <cmath>
#include <gtest/gtest.h>
#include <memory>
#include <vector>

#include "dsp/Numbers/Random.h"
#include "plugins/jayswah/JaysWahPedal.h"
#include "tests/unit/TestHelpers.h"

namespace jp::test
{

namespace
{
constexpr size_t c_second{48000};
constexpr double c_fs{48000.0};

std::vector<float> sine(const double frequency, const double amplitude, const size_t length)
{
    std::vector<float> out(length);
    for (size_t i = 0; i < length; ++i)
    {
        out[i] = static_cast<float>(amplitude * std::sin(2.0 * c_pi * frequency * static_cast<double>(i) / c_fs));
    }
    return out;
}

std::vector<float> noise(const size_t length, const uint32_t seed, const float amplitude = 0.25f)
{
    Random random(seed);
    std::vector<float> out(length);
    for (float& x : out)
    {
        x = amplitude * (2.0f * random.uniform() - 1.0f);
    }
    return out;
}

/// Three notes of a guitar as harmonics falling with 1/k: the kind of signal the compensation table was measured on.
std::vector<float> strings(const size_t length)
{
    std::vector<float> out(length, 0.0f);
    for (const double note : {82.4, 147.0, 330.0})
    {
        for (int k = 1; k * note < 5000.0; ++k)
        {
            const auto part = sine(k * note, 0.05 / k, length);
            for (size_t i = 0; i < length; ++i)
            {
                out[i] += part[i];
            }
        }
    }
    return out;
}

std::vector<float> run(JaysWahPedal& pedal, const std::vector<float>& in, const std::vector<float>& cv,
                       const size_t blockSize = 128)
{
    std::vector<float> out(in.size());
    for (size_t at = 0; at < in.size(); at += blockSize)
    {
        const size_t n = std::min(blockSize, in.size() - at);
        const float* const inputs[2]{in.data() + at, cv.data() + at};
        float* const outputs[1]{out.data() + at};
        pedal.process(inputs, outputs, n);
    }
    return out;
}

/// The settled cutoff for a constant CV.
float cutoffAt(JaysWahPedal& pedal, const float volts)
{
    const std::vector<float> silent(c_second, 0.0f);
    static_cast<void>(run(pedal, silent, std::vector<float>(c_second, volts)));
    return pedal.getCutoffHz();
}

float largestStep(const std::vector<float>& x, float previous)
{
    float largest = 0.0f;
    for (const float v : x)
    {
        largest = std::max(largest, std::abs(v - previous));
        previous = v;
    }
    return largest;
}
}

TEST(JaysWahPedal, TheCvSweepsFromStartToStop)
{
    auto pedal = std::make_unique<JaysWahPedal>();
    pedal->setStart(200.0f);
    pedal->setStop(3200.0f);
    pedal->setCvStart(2.0f);
    pedal->setCvStop(6.0f);
    pedal->reset();
    EXPECT_NEAR(cutoffAt(*pedal, 0.0f), 200.0f, 0.1f);
    EXPECT_NEAR(cutoffAt(*pedal, 2.0f), 200.0f, 0.1f);
    EXPECT_NEAR(cutoffAt(*pedal, 4.0f), 800.0f, 0.5f); // Log: the geometric middle
    EXPECT_NEAR(cutoffAt(*pedal, 6.0f), 3200.0f, 1.0f);
    EXPECT_NEAR(cutoffAt(*pedal, 10.0f), 3200.0f, 1.0f);
    pedal->setTaper(0.0f); // Linear
    EXPECT_NEAR(cutoffAt(*pedal, 4.0f), 1700.0f, 1.0f);
}

TEST(JaysWahPedal, StopBelowStartSweepsDownwards)
{
    auto pedal = std::make_unique<JaysWahPedal>();
    pedal->setStart(3200.0f);
    pedal->setStop(200.0f);
    pedal->reset();
    EXPECT_NEAR(cutoffAt(*pedal, 0.0f), 3200.0f, 1.0f);
    EXPECT_NEAR(cutoffAt(*pedal, 10.0f), 200.0f, 0.1f);
}

TEST(JaysWahPedal, TheSweepControlTakesOverFromTheCv)
{
    auto pedal = std::make_unique<JaysWahPedal>();
    pedal->setStart(200.0f);
    pedal->setStop(3200.0f);
    pedal->setSource(1.0f);
    pedal->reset();
    for (const auto& [sweep, hz] : {std::pair{0.0f, 200.0f}, {64.0f, 800.0f}, {127.0f, 3200.0f}})
    {
        pedal->setSweep(sweep);
        EXPECT_NEAR(cutoffAt(*pedal, 7.0f), hz, hz * 1e-3f) << sweep;
    }
}

TEST(JaysWahPedal, TheBandpassPeaksAtTheCutoff)
{
    auto pedal = std::make_unique<JaysWahPedal>();
    pedal->setSource(1.0f);
    pedal->setStart(1000.0f);
    pedal->setStop(1000.0f);
    pedal->reset();
    const std::vector<float> noCv(c_second, 0.0f);
    const auto level = [&pedal, &noCv](const double frequency)
    {
        const auto out = run(*pedal, sine(frequency, 0.05, c_second), noCv);
        return toDb(std::abs(toneAmplitude({out.begin() + 24000, out.end()}, frequency, c_fs)) / 0.05);
    };
    const double at = level(1000.0);
    EXPECT_GT(at - level(500.0), 10.0);
    EXPECT_GT(at - level(2000.0), 10.0);
}

TEST(JaysWahPedal, TheCompensationFollowsItsTable)
{
    for (size_t type = 0; type < JaysWahPedal::c_typeCount; ++type)
    {
        EXPECT_NE(JaysWahPedal::c_typePresets[type], c_poleMixingPresetNotFound) << type;
        for (size_t step = 0; step < JaysWahPedal::c_resonanceSteps; ++step)
        {
            EXPECT_FLOAT_EQ(JaysWahPedal::compensationDb(type, static_cast<float>(step) / 4.0f),
                            JaysWahPedal::c_compensationDb[type][step])
                << type << " " << step;
        }
    }
    EXPECT_FLOAT_EQ(JaysWahPedal::compensationDb(2, 0.875f),
                    0.5f * (JaysWahPedal::c_compensationDb[2][3] + JaysWahPedal::c_compensationDb[2][4]));
}

TEST(JaysWahPedal, TheLevelStaysNearWhereItIsWithoutResonance)
{
    const auto input = strings(c_second * 2);
    const std::vector<float> cv(input.size(), 5.0f);
    for (size_t type = 0; type < JaysWahPedal::c_typeCount; ++type)
    {
        const auto level = [&input, &cv, type](const float resonance)
        {
            auto pedal = std::make_unique<JaysWahPedal>();
            pedal->setType(static_cast<float>(type));
            pedal->setResonance(resonance);
            pedal->reset();
            double sum = 0.0;
            for (const float y : run(*pedal, input, cv))
            {
                sum += static_cast<double>(y) * static_cast<double>(y);
            }
            return 10.0 * std::log10(sum / static_cast<double>(input.size()));
        };
        const double flat = level(0.0f);
        // without compensation the bandpass rises by 13 dB on the guitar recordings
        EXPECT_NEAR(level(50.0f), flat, 3.0) << type;
        EXPECT_NEAR(level(100.0f), flat, 3.0) << type;
    }
}

TEST(JaysWahPedal, SwitchingTypeAndSourceDoesNotClick)
{
    auto pedal = std::make_unique<JaysWahPedal>();
    pedal->setStart(400.0f);
    pedal->setStop(1600.0f);
    pedal->setSweep(127.0f);
    pedal->reset();
    // a whole number of cycles: the input carries on from one run to the next
    const auto input = sine(240.0, 0.25, c_second / 4);
    const std::vector<float> noCv(input.size(), 0.0f);
    std::vector<float> steady;
    for (size_t type = 0; type < JaysWahPedal::c_typeCount; ++type)
    {
        for (const float source : {0.0f, 1.0f})
        {
            pedal->setType(static_cast<float>(type));
            pedal->setSource(source);
            static_cast<void>(run(*pedal, input, noCv));
            const auto settled = run(*pedal, input, noCv);
            steady.push_back(largestStep(settled, settled.front()));
        }
    }
    const float bound = 1.3f * *std::max_element(steady.begin(), steady.end());
    for (size_t type = 0; type < JaysWahPedal::c_typeCount; ++type)
    {
        for (const float source : {0.0f, 1.0f})
        {
            const auto before = run(*pedal, input, noCv);
            pedal->setType(static_cast<float>(type));
            pedal->setSource(source);
            EXPECT_LT(largestStep(run(*pedal, input, noCv), before.back()), bound) << type << " " << source;
        }
    }
}

TEST(JaysWahPedal, TheMeterShowsTheSweepPosition)
{
    auto pedal = std::make_unique<JaysWahPedal>();
    pedal->setCvStart(2.0f);
    pedal->setCvStop(6.0f);
    pedal->reset();
    EXPECT_EQ(pedal->getSweepPosition(), 0.0f);
    for (const auto& [volts, percent] : {std::pair{0.0f, 0.0f}, {3.0f, 25.0f}, {4.0f, 50.0f}, {10.0f, 100.0f}})
    {
        static_cast<void>(cutoffAt(*pedal, volts));
        EXPECT_NEAR(pedal->getSweepPosition(), percent, 0.01f) << volts;
    }
    // before the taper, and 0 is Start also where Stop is below Start
    pedal->setTaper(0.0f);
    pedal->setStart(3200.0f);
    pedal->setStop(200.0f);
    static_cast<void>(cutoffAt(*pedal, 3.0f));
    EXPECT_NEAR(pedal->getSweepPosition(), 25.0f, 0.01f);
    pedal->setSource(1.0f);
    pedal->setSweep(64.0f);
    static_cast<void>(cutoffAt(*pedal, 10.0f));
    EXPECT_NEAR(pedal->getSweepPosition(), 50.0f, 0.01f);
}

TEST(JaysWahPedal, TheMeterRisesAtOnceAndFallsAtAFixedRate)
{
    auto pedal = std::make_unique<JaysWahPedal>();
    pedal->reset();
    const std::vector<float> silent(JaysWahPedal::c_designInterval, 0.0f);
    static_cast<void>(run(*pedal, silent, std::vector<float>(silent.size(), 10.0f)));
    EXPECT_EQ(pedal->getSweepPosition(), 100.0f);
    const std::vector<float> quarter(c_second / 4, 0.0f);
    static_cast<void>(run(*pedal, quarter, quarter));
    EXPECT_NEAR(pedal->getSweepPosition(), 100.0f - 0.25f * JaysWahPedal::c_meterFallPercentPerSecond, 0.5f);
    static_cast<void>(run(*pedal, quarter, quarter));
    static_cast<void>(run(*pedal, quarter, quarter));
    EXPECT_EQ(pedal->getSweepPosition(), 0.0f);
    static_cast<void>(run(*pedal, silent, std::vector<float>(silent.size(), 10.0f)));
    pedal->reset();
    EXPECT_EQ(pedal->getSweepPosition(), 0.0f);
}

TEST(JaysWahPedal, TheOutputDoesNotDependOnTheBlockSizeAndResetClears)
{
    const auto input = noise(c_second, 1u);
    std::vector<float> cv = noise(c_second, 2u, 5.0f);
    for (float& volts : cv)
    {
        volts += 5.0f;
    }
    auto whole = std::make_unique<JaysWahPedal>();
    auto small = std::make_unique<JaysWahPedal>();
    const auto reference = run(*whole, input, cv, c_second);
    EXPECT_EQ(run(*small, input, cv, 7), reference);
    EXPECT_EQ(small->getSweepPosition(), whole->getSweepPosition());
    small->reset();
    const std::vector<float> silent(4800, 0.0f);
    EXPECT_EQ(run(*small, silent, silent), silent);
}

}
