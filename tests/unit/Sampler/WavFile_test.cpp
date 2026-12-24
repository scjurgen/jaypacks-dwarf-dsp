#include <gtest/gtest.h>

#include <algorithm>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <string>
#include <vector>

#include "dsp/Sampler/WavFile.h"

namespace jp::test
{

namespace
{
void append(std::vector<uint8_t>& out, const uint32_t value, const size_t bytes)
{
    for (size_t i = 0; i < bytes; ++i)
    {
        out.push_back(static_cast<uint8_t>(value >> (8 * i)));
    }
}

void append(std::vector<uint8_t>& out, const char* text)
{
    out.insert(out.end(), text, text + 4);
}

/// A WAVE file of the given samples (interleaved), with a chunk before the format as some writers have.
std::vector<uint8_t> wav(const std::vector<int16_t>& samples, const uint32_t channels, const uint32_t rate = 48000,
                         const uint32_t tag = 1, const uint32_t bits = 16)
{
    std::vector<uint8_t> out;
    append(out, "RIFF");
    append(out, 0, 4);
    append(out, "WAVE");
    append(out, "JUNK");
    append(out, 3, 4);
    append(out, 0, 4); // three bytes and the padding byte
    append(out, "fmt ");
    append(out, 16, 4);
    append(out, tag, 2);
    append(out, channels, 2);
    append(out, rate, 4);
    append(out, rate * channels * bits / 8, 4);
    append(out, channels * bits / 8, 2);
    append(out, bits, 2);
    append(out, "data");
    append(out, static_cast<uint32_t>(2 * samples.size()), 4);
    for (const int16_t sample : samples)
    {
        append(out, static_cast<uint16_t>(sample), 2);
    }
    return out;
}

bool parses(const std::vector<uint8_t>& bytes)
{
    StereoSound sound;
    return parseWav16(bytes.data(), bytes.size(), sound);
}
}

TEST(WavFile, ReadsStereo)
{
    const auto bytes = wav({16384, -32768, 32767, 0}, 2, 44100);
    StereoSound sound;
    ASSERT_TRUE(parseWav16(bytes.data(), bytes.size(), sound));
    EXPECT_EQ(sound.sampleRate, 44100.0f);
    EXPECT_EQ(sound.left, (std::vector<float>{0.5f, 32767.0f / 32768.0f}));
    EXPECT_EQ(sound.right, (std::vector<float>{-1.0f, 0.0f}));
}

TEST(WavFile, AMonoFileGoesToBothChannels)
{
    const auto bytes = wav({8192, -8192}, 1);
    StereoSound sound;
    ASSERT_TRUE(parseWav16(bytes.data(), bytes.size(), sound));
    EXPECT_EQ(sound.left, (std::vector<float>{0.25f, -0.25f}));
    EXPECT_EQ(sound.right, sound.left);
}

TEST(WavFile, RefusesWhatItCannotRead)
{
    EXPECT_TRUE(parses(wav({1, 2}, 2)));
    EXPECT_FALSE(parses(wav({1, 2}, 2, 48000, 3)));     // float
    EXPECT_FALSE(parses(wav({1, 2}, 2, 48000, 1, 24))); // 24 bit
    EXPECT_FALSE(parses(wav({1, 2, 3}, 3)));
    EXPECT_FALSE(parses(wav({}, 2)));
    EXPECT_FALSE(parses(wav({1, 2}, 2, 0)));
    auto truncated = wav({1, 2, 3, 4}, 2);
    truncated.resize(truncated.size() - 2);
    EXPECT_FALSE(parses(truncated));
    auto text = wav({1, 2}, 2);
    text[0] = 'X';
    EXPECT_FALSE(parses(text));
    EXPECT_FALSE(parses({}));
    StereoSound sound;
    EXPECT_FALSE(parseWav16(nullptr, 100, sound));
}

TEST(WavFile, EveryTruncationOfAFileIsSafe)
{
    const auto bytes = wav({1, 2, 3, 4}, 2);
    for (size_t size = 0; size < bytes.size(); ++size)
    {
        const std::vector<uint8_t> part(bytes.begin(), bytes.begin() + static_cast<std::ptrdiff_t>(size));
        EXPECT_FALSE(parses(part)) << size;
    }
}

TEST(WavFile, AMissingFileIsRefused)
{
    StereoSound sound;
    EXPECT_FALSE(readWav16(std::string{JP_SOURCE_DIR} + "/no-such-file.wav", sound));
}

TEST(WavFile, ReadsTheTakesOfTheHorsekick)
{
    for (const char* instrument : {"bd", "sd", "hhsoft", "wood"})
    {
        for (int take = 1; take <= 4; ++take)
        {
            const std::string name = std::string{instrument} + "_" + std::to_string(take) + ".wav";
            StereoSound sound;
            ASSERT_TRUE(readWav16(std::string{JP_SOURCE_DIR} + "/plugins/jayshorsekick/samples/" + name, sound))
                << name;
            EXPECT_EQ(sound.sampleRate, 48000.0f) << name;
            EXPECT_GT(sound.frames(), 4800u) << name;
            EXPECT_EQ(sound.left.size(), sound.right.size()) << name;
            float peak = 0.0f;
            for (size_t i = 0; i < sound.frames(); ++i)
            {
                peak = std::max({peak, std::abs(sound.left[i]), std::abs(sound.right[i])});
            }
            // -1 dBFS and a step of dither
            EXPECT_LE(peak, 0.8913f + 2.0f / 32768.0f) << name;
            EXPECT_GT(peak, 0.3f) << name;
        }
    }
}

}
