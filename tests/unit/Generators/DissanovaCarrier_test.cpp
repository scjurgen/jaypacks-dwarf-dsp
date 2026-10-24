#include <gtest/gtest.h>

#include <algorithm>
#include <atomic>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <memory>
#include <new>
#include <vector>

#include "dsp/Generators/DissanovaCarrier.h"
#include "tests/unit/TestHelpers.h"

// Counts every allocation of the program, so a test can show that a stretch of code made none.
namespace
{
std::atomic<size_t> g_allocations{0};
}

void* operator new(const std::size_t size)
{
    g_allocations.fetch_add(1, std::memory_order_relaxed);
    if (void* pointer = std::malloc(size))
    {
        return pointer;
    }
    throw std::bad_alloc();
}

void operator delete(void* pointer) noexcept
{
    std::free(pointer);
}

void operator delete(void* pointer, std::size_t) noexcept
{
    std::free(pointer);
}

namespace jp::test
{

namespace
{
constexpr float c_sampleRate{48000.0f};

const WaveTableBank& bank()
{
    static const WaveTableBank shared(
        {BasicWave::Sine, BasicWave::Triangle, BasicWave::Square, BasicWave::RoundedSaw, BasicWave::Saw});
    return shared;
}

std::unique_ptr<DissanovaCarrier> makeCarrier()
{
    auto carrier = std::make_unique<DissanovaCarrier>(bank());
    carrier->setSampleRate(c_sampleRate);
    carrier->reset();
    return carrier;
}

std::vector<float> run(DissanovaCarrier& carrier, const size_t samples)
{
    std::vector<float> out(samples);
    for (auto& v : out)
    {
        v = carrier.next();
    }
    return out;
}

float largestStep(const std::vector<float>& signal, const size_t from = 0)
{
    float step = 0.0f;
    for (size_t i = from + 1; i < signal.size(); ++i)
    {
        step = std::max(step, std::abs(signal[i] - signal[i - 1]));
    }
    return step;
}

/// The largest step of a family at a shape, steady, after a settling time.
float steadyStep(const CarrierFamily family, const float shape, const float hz)
{
    auto carrier = makeCarrier();
    carrier->setFrequency(hz, 0);
    carrier->setFamily(family);
    carrier->setShape(shape, 0);
    static_cast<void>(run(*carrier, 4000));
    return largestStep(run(*carrier, 20000));
}
}

TEST(DissanovaCarrier, StartsAsASineAt440Hz)
{
    auto carrier = makeCarrier();
    const auto out = run(*carrier, 200);
    for (size_t n = 0; n < out.size(); ++n)
    {
        EXPECT_NEAR(static_cast<double>(out[n]),
                    static_cast<double>(c_carrierRms) * std::sqrt(2.0) *
                        std::sin(2.0 * c_pi * 440.0 * static_cast<double>(n) / 48000.0),
                    2e-3)
            << n;
    }
}

TEST(DissanovaCarrier, AFamilyChangeIsAFadeOfFifteenMilliseconds)
{
    auto carrier = makeCarrier();
    static_cast<void>(run(*carrier, 100));
    carrier->setFamily(CarrierFamily::Full);
    EXPECT_EQ(carrier->weight(CarrierFamily::Odd), 1.0f) << "the fade starts with the next sample";
    size_t samples = 0;
    float previousFull = 0.0f;
    while (carrier->weight(CarrierFamily::Full) < 1.0f && samples < 5000)
    {
        static_cast<void>(carrier->next());
        ++samples;
        const float sum = carrier->weight(CarrierFamily::Odd) + carrier->weight(CarrierFamily::Full);
        EXPECT_NEAR(static_cast<double>(sum), 1.0, 1e-5) << samples;
        EXPECT_GE(carrier->weight(CarrierFamily::Full), previousFull);
        previousFull = carrier->weight(CarrierFamily::Full);
    }
    EXPECT_NEAR(static_cast<double>(samples), 0.015 * 48000.0, 2.0);
    EXPECT_EQ(carrier->weight(CarrierFamily::Odd), 0.0f);
}

TEST(DissanovaCarrier, AFamilySwitchMidNoteStaysWithinOneAndAHalfSteadySteps)
{
    for (const float shape : {0.3f, 0.6f, 1.0f})
    {
        for (const auto& [from, to] :
             {std::pair{CarrierFamily::Odd, CarrierFamily::Full}, std::pair{CarrierFamily::Full, CarrierFamily::Pulse},
              std::pair{CarrierFamily::Pulse, CarrierFamily::Odd}})
        {
            const float steady = std::max(steadyStep(from, shape, 440.0f), steadyStep(to, shape, 440.0f));
            auto carrier = makeCarrier();
            carrier->setFrequency(440.0f, 0);
            carrier->setFamily(from);
            carrier->setShape(shape, 0);
            static_cast<void>(run(*carrier, 4000));
            carrier->setFamily(to);
            const float change = largestStep(run(*carrier, 3000));
            std::printf("[ carrier  ] shape %.1f, family %zu to %zu: largest step %.4f, steady %.4f (%.3f x)\n",
                        static_cast<double>(shape), static_cast<size_t>(from), static_cast<size_t>(to),
                        static_cast<double>(change), static_cast<double>(steady), static_cast<double>(change / steady));
            EXPECT_LT(change, 1.5f * steady);
        }
    }
}

TEST(DissanovaCarrier, ANewFamilyDuringAFadeContinuesFromTheWeightsItIsAt)
{
    const float steady =
        std::max({steadyStep(CarrierFamily::Odd, 0.6f, 440.0f), steadyStep(CarrierFamily::Full, 0.6f, 440.0f),
                  steadyStep(CarrierFamily::Pulse, 0.6f, 440.0f)});
    auto carrier = makeCarrier();
    carrier->setFrequency(440.0f, 0);
    carrier->setShape(0.6f, 0);
    static_cast<void>(run(*carrier, 4000));
    carrier->setFamily(CarrierFamily::Full);
    std::vector<float> out = run(*carrier, 300);
    carrier->setFamily(CarrierFamily::Pulse);
    for (int i = 0; i < 2000; ++i)
    {
        const float sum = carrier->weight(CarrierFamily::Odd) + carrier->weight(CarrierFamily::Full) +
                          carrier->weight(CarrierFamily::Pulse);
        ASSERT_NEAR(static_cast<double>(sum), 1.0, 1e-5);
        out.push_back(carrier->next());
    }
    EXPECT_LT(largestStep(out), 1.5f * steady);
    EXPECT_EQ(carrier->weight(CarrierFamily::Pulse), 1.0f);
}

TEST(DissanovaCarrier, OnlyTheFamiliesWithWeightAreComputed)
{
    // a Noise carrier that is not in use does not advance its random stream: switching to it later gives the
    // sequence of a fresh noise source
    auto used = makeCarrier();
    used->setShape(1.0f, 0);
    static_cast<void>(run(*used, 10000));
    used->setFamily(CarrierFamily::Noise);
    static_cast<void>(run(*used, 800));
    auto fresh = makeCarrier();
    fresh->setShape(1.0f, 0);
    fresh->setFamily(CarrierFamily::Noise);
    static_cast<void>(run(*fresh, 800));
    // after the fade only the noise remains and it has produced the same number of samples in both
    // (it started with the fade): the streams agree sample by sample from there on, up to the weights of the others
    EXPECT_EQ(used->weight(CarrierFamily::Noise), 1.0f);
    for (int i = 0; i < 1000; ++i)
    {
        EXPECT_EQ(used->next(), fresh->next()) << i;
    }
}

TEST(DissanovaCarrier, TheMeanIsZeroAtOffsetZeroInEveryToneFamily)
{
    double worst = 0.0;
    for (const CarrierFamily family : {CarrierFamily::Odd, CarrierFamily::Full, CarrierFamily::Pulse})
    {
        for (const float shape : {0.0f, 0.25f, 0.5f, 0.75f, 1.0f})
        {
            for (const float hz : {40.0f, 100.0f, 1000.0f, 2000.0f, 3000.0f, 5000.0f, 8000.0f})
            {
                auto carrier = makeCarrier();
                if (family == CarrierFamily::Pulse && hz > 1000.0f)
                {
                    // a narrow pulse above a kilohertz aliases, and with a whole number of samples per period a folded
                    // harmonic can land on DC (2e-4 of the peak at 2 kHz, 1e-2 at 8 kHz): measured in
                    // documentation/Dissanova
                    continue;
                }
                carrier->setFrequency(hz, 0);
                carrier->setFamily(family);
                carrier->setShape(shape, 0);
                static_cast<void>(run(*carrier, 2000));
                const double frequency = static_cast<double>(carrier->frequencyPath().frequency());
                const auto periods = std::floor(frequency);
                const auto length = static_cast<size_t>(std::llround(periods * 48000.0 / frequency));
                const auto out = run(*carrier, length);
                double sum = 0.0;
                float peak = 0.0f;
                for (const float v : out)
                {
                    sum += static_cast<double>(v);
                    peak = std::max(peak, std::abs(v));
                }
                const double relative = std::abs(sum / static_cast<double>(out.size())) / static_cast<double>(peak);
                if (relative > worst)
                {
                    worst = relative;
                    std::printf("[ carrier  ] new worst mean %.2e: family %zu shape %.2f %.0f Hz\n", relative,
                                static_cast<size_t>(family), static_cast<double>(shape), static_cast<double>(hz));
                }
            }
        }
    }
    std::printf(
        "[ carrier  ] mean of the carrier at offset 0 over whole periods, Odd, Full and Pulse: %.2e of the peak\n",
        worst);
    EXPECT_LT(worst, 1e-4);
}

TEST(DissanovaCarrier, TheGateStaysInsideZeroAndOneInEveryFamily)
{
    for (const CarrierFamily family :
         {CarrierFamily::Odd, CarrierFamily::Full, CarrierFamily::Pulse, CarrierFamily::Noise})
    {
        for (const float shape : {0.0f, 0.3f, 0.5f, 0.8f, 1.0f})
        {
            auto carrier = makeCarrier();
            carrier->setFrequency(220.0f, 0);
            carrier->setFamily(family);
            carrier->setShape(shape, 0);
            carrier->setDcOffset(1.0f, 0);
            static_cast<void>(run(*carrier, 2000));
            for (const float v : run(*carrier, 20000))
            {
                ASSERT_GE(v, 0.0f);
                ASSERT_LE(v, 1.0f);
            }
        }
    }
}

TEST(DissanovaCarrier, ASquareAtFourHertzWithOffsetOneGivesZeroAndOneApartFromTheEdges)
{
    auto carrier = makeCarrier();
    carrier->setFrequency(4.0f, 0);
    carrier->setShape(1.0f, 0);
    carrier->setDcOffset(1.0f, 0);
    static_cast<void>(run(*carrier, 100));
    const auto out = run(*carrier, 48000);
    size_t between = 0;
    size_t ones = 0;
    size_t zeros = 0;
    for (const float v : out)
    {
        if (v > 0.99f)
        {
            ++ones;
        }
        else if (v < 0.01f)
        {
            ++zeros;
        }
        else
        {
            ++between;
        }
    }
    std::printf(
        "[ carrier  ] square at 4 Hz, offset 1, one second: %zu samples at 1, %zu at 0, %zu in between (edges)\n", ones,
        zeros, between);
    EXPECT_GT(ones, 20000u);
    EXPECT_GT(zeros, 20000u);
    EXPECT_LT(between, 500u) << "eight edges of a band-limited square";
}

TEST(DissanovaCarrier, APartialOffsetIsTheExactBlendOfRingAndGate)
{
    for (const CarrierFamily family : {CarrierFamily::Odd, CarrierFamily::Pulse})
    {
        std::vector<std::vector<float>> runs;
        for (const float offset : {0.0f, 0.5f, 1.0f})
        {
            auto carrier = makeCarrier();
            carrier->setFrequency(330.0f, 0);
            carrier->setFamily(family);
            carrier->setShape(0.7f, 0);
            carrier->setDcOffset(offset, 0);
            runs.push_back(run(*carrier, 3000));
        }
        for (size_t n = 0; n < 3000; ++n)
        {
            EXPECT_NEAR(static_cast<double>(runs[1][n]), 0.5 * static_cast<double>(runs[0][n] + runs[2][n]), 1e-6) << n;
        }
    }
}

TEST(DissanovaCarrier, ShapeAndOffsetGlideLinearly)
{
    auto carrier = makeCarrier();
    carrier->setShape(1.0f, 1000);
    carrier->setDcOffset(0.8f, 500);
    static_cast<void>(run(*carrier, 500));
    EXPECT_NEAR(static_cast<double>(carrier->shape()), 0.5, 1e-5);
    EXPECT_NEAR(static_cast<double>(carrier->dcOffset()), 0.8, 1e-6);
    static_cast<void>(run(*carrier, 500));
    EXPECT_NEAR(static_cast<double>(carrier->shape()), 1.0, 1e-6);
}

TEST(DissanovaCarrier, OutOfRangeValuesAreClamped)
{
    auto carrier = makeCarrier();
    carrier->setShape(7.0f, 0);
    carrier->setDcOffset(-3.0f, 0);
    static_cast<void>(run(*carrier, 10));
    EXPECT_EQ(carrier->shape(), 1.0f);
    EXPECT_EQ(carrier->dcOffset(), 0.0f);
    carrier->setShape(std::nanf(""), 0);
    carrier->setDcOffset(std::nanf(""), 0);
    static_cast<void>(run(*carrier, 10));
    EXPECT_EQ(carrier->shape(), 0.0f);
    EXPECT_TRUE(carrier->setFrequency(1e9f, 0));
    EXPECT_FALSE(carrier->setFrequency(1000.0f, 0));
}

TEST(DissanovaCarrier, ResetPhaseStartsTheCycleOnTheNextSample)
{
    auto carrier = makeCarrier();
    carrier->setFrequency(1000.0f, 0);
    static_cast<void>(run(*carrier, 777));
    carrier->resetPhase();
    EXPECT_NEAR(static_cast<double>(carrier->next()), 0.0, 1e-6);
    EXPECT_GT(carrier->next(), 0.05f);
}

TEST(DissanovaCarrier, EveryParameterAtItsLimitsStaysFiniteAndMakesNoAllocation)
{
    auto carrier = makeCarrier();
    const size_t before = g_allocations.load();
    float sum = 0.0f;
    for (const CarrierFamily family :
         {CarrierFamily::Odd, CarrierFamily::Full, CarrierFamily::Pulse, CarrierFamily::Noise})
    {
        for (const float hz : {0.1f, 20.0f, 12000.0f})
        {
            for (const float shape : {0.0f, 0.5f, 1.0f})
            {
                for (const float offset : {0.0f, 0.4f, 1.0f})
                {
                    carrier->setFamily(family);
                    carrier->setFrequency(hz, 100);
                    carrier->setShape(shape, 50);
                    carrier->setDcOffset(offset, 50);
                    carrier->setDrift(12.0f, 20.0f);
                    carrier->resetPhase();
                    for (int n = 0; n < 1500; ++n)
                    {
                        const float v = carrier->next();
                        ASSERT_TRUE(std::isfinite(v));
                        ASSERT_NE(std::fpclassify(v), FP_SUBNORMAL);
                        sum += v;
                    }
                }
            }
        }
    }
    EXPECT_EQ(g_allocations.load(), before) << "next() and the setters allocate nothing";
    EXPECT_TRUE(std::isfinite(sum));
}

}
