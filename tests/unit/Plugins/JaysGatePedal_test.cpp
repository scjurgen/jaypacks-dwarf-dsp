#include <algorithm>
#include <cmath>
#include <gtest/gtest.h>
#include <memory>
#include <vector>

#include "dsp/Numbers/Random.h"
#include "plugins/jaysgate/JaysGatePedal.h"

namespace jp::test
{

namespace
{
constexpr size_t c_second{48000};

/// Noise bursts of half a second, loud and near the threshold in turn, with silence between them.
std::vector<float> bursts(const size_t length, const uint32_t seed)
{
    Random random(seed);
    std::vector<float> out(length);
    for (size_t i = 0; i < length; ++i)
    {
        const size_t part = (i / (c_second / 2)) % 4;
        const float amplitude = part == 0 ? 0.5f : part == 2 ? 4.0e-4f : 1.0e-5f;
        out[i] = amplitude * (2.0f * random.uniform() - 1.0f);
    }
    return out;
}

std::vector<float> run(JaysGatePedal& pedal, const std::vector<float>& in, const size_t blockSize)
{
    std::vector<float> out(in.size());
    for (size_t at = 0; at < in.size(); at += blockSize)
    {
        pedal.process(in.data() + at, out.data() + at, std::min(blockSize, in.size() - at));
    }
    return out;
}

std::unique_ptr<JaysGatePedal> pedalAt48k()
{
    auto pedal = std::make_unique<JaysGatePedal>();
    pedal->setSampleRate(48000.0f);
    pedal->reset();
    return pedal;
}
}

TEST(JaysGatePedal, AnOpenGatePassesTheInputBitForBitAndAClosedOneGivesExactZero)
{
    const auto in = bursts(2 * c_second, 1);
    const auto out = run(*pedalAt48k(), in, 128);
    // 1 ms after the start of the loud burst until its end
    for (size_t i = 48; i < c_second / 2; ++i)
    {
        ASSERT_EQ(out[i], in[i]) << i;
    }
    // the silence between the bursts: the hold (0.1 s) and 1.5 release times (0.75 s) later
    const auto quiet = run(*pedalAt48k(), std::vector<float>(c_second, 1.0e-5f), 128);
    EXPECT_TRUE(std::all_of(quiet.begin(), quiet.end(), [](const float x) { return x == 0.0f; }));
}

TEST(JaysGatePedal, OutputDoesNotDependOnTheBlockSizeAndWorksInPlace)
{
    const auto in = bursts(3 * c_second, 2);
    const auto reference = run(*pedalAt48k(), in, 128);
    EXPECT_EQ(run(*pedalAt48k(), in, 1), reference);
    EXPECT_EQ(run(*pedalAt48k(), in, 4096), reference);
    auto inPlace = in;
    pedalAt48k()->process(inPlace.data(), inPlace.data(), inPlace.size());
    EXPECT_EQ(inPlace, reference);
}

TEST(JaysGatePedal, ThresholdDecidesWhatPasses)
{
    const std::vector<float> in(c_second, 1.0e-3f); // -60 dBFS
    auto pedal = pedalAt48k();
    EXPECT_EQ(run(*pedal, in, 128).back(), 1.0e-3f);
    pedal->setThreshold(-50.0f);
    pedal->reset();
    EXPECT_EQ(run(*pedal, in, 128).back(), 0.0f);
}

TEST(JaysGatePedal, ValuesOutsideTheRangesAreClamped)
{
    auto pedal = pedalAt48k();
    pedal->setThreshold(100.0f); // -20 dB
    EXPECT_GT(run(*pedal, std::vector<float>(c_second, 0.2f), 128).back(), 0.0f);
    pedal->reset();
    EXPECT_EQ(run(*pedal, std::vector<float>(c_second, 0.09f), 128).back(), 0.0f);
    pedal->setThreshold(-200.0f); // -90 dB
    EXPECT_EQ(run(*pedal, std::vector<float>(c_second, 2.0e-5f), 128).back(), 0.0f);
}

}
