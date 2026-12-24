#pragma once

#include <cstddef>
#include <cstdint>
#include <cstring>
#include <fstream>
#include <iterator>
#include <string>
#include <utility>
#include <vector>

namespace jp
{

/// A sound in memory: two channels of equal length and their sample rate.
struct StereoSound
{
    float sampleRate{0.0f};
    std::vector<float> left;
    std::vector<float> right;

    [[nodiscard]] size_t frames() const noexcept
    {
        return left.size();
    }
};

namespace detail
{

[[nodiscard]] inline uint32_t littleEndian(const uint8_t* bytes, const size_t count) noexcept
{
    uint32_t value = 0;
    for (size_t i = 0; i < count; ++i)
    {
        value |= static_cast<uint32_t>(bytes[i]) << (8 * i);
    }
    return value;
}

}

/**
 * @brief Reads a RIFF WAVE file of 16 bit integer PCM, mono or stereo (mono goes to both channels), full scale 1.
 *
 * False, with sound untouched, for anything else: another format or width, no data, a chunk that claims more than
 * the file holds before both chunks were found. Allocates: not for the audio thread.
 * @see https://en.wikipedia.org/wiki/WAV
 */
[[nodiscard]] inline bool parseWav16(const uint8_t* data, const size_t size, StereoSound& sound)
{
    if (data == nullptr || size < 12 || std::memcmp(data, "RIFF", 4) != 0 || std::memcmp(data + 8, "WAVE", 4) != 0)
    {
        return false;
    }
    uint32_t channels = 0;
    uint32_t rate = 0;
    const uint8_t* payload = nullptr;
    size_t payloadSize = 0;
    size_t position = 12;
    while (position + 8 <= size && (channels == 0 || payload == nullptr))
    {
        const uint8_t* chunk = data + position;
        const size_t length = detail::littleEndian(chunk + 4, 4);
        if (length > size - position - 8)
        {
            return false;
        }
        if (std::memcmp(chunk, "fmt ", 4) == 0)
        {
            if (length < 16 || detail::littleEndian(chunk + 8, 2) != 1 || detail::littleEndian(chunk + 22, 2) != 16)
            {
                return false;
            }
            channels = detail::littleEndian(chunk + 10, 2);
            rate = detail::littleEndian(chunk + 12, 4);
            if (channels < 1 || channels > 2 || rate == 0)
            {
                return false;
            }
        }
        else if (std::memcmp(chunk, "data", 4) == 0)
        {
            payload = chunk + 8;
            payloadSize = length;
        }
        position += 8 + length + (length & 1);
    }
    const size_t frames = channels == 0 ? 0 : payloadSize / (2 * channels);
    if (payload == nullptr || frames == 0)
    {
        return false;
    }
    StereoSound result{static_cast<float>(rate), std::vector<float>(frames), std::vector<float>(frames)};
    const auto value = [](const uint8_t* bytes)
    { return static_cast<float>(static_cast<int16_t>(detail::littleEndian(bytes, 2))) / 32768.0f; };
    for (size_t i = 0; i < frames; ++i)
    {
        const uint8_t* frame = payload + i * 2 * channels;
        result.left[i] = value(frame);
        result.right[i] = value(frame + 2 * (channels - 1));
    }
    sound = std::move(result);
    return true;
}

/// parseWav16() of a file's content; false also if it cannot be read. File I/O: not for the audio thread.
[[nodiscard]] inline bool readWav16(const std::string& path, StereoSound& sound)
{
    std::ifstream file(path, std::ios::binary);
    if (!file)
    {
        return false;
    }
    const std::vector<char> bytes{std::istreambuf_iterator<char>(file), std::istreambuf_iterator<char>()};
    return parseWav16(reinterpret_cast<const uint8_t*>(bytes.data()), bytes.size(), sound);
}

}
