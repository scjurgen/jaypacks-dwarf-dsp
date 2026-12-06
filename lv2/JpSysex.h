#pragma once

#include <array>
#include <cstdint>
#include <cstring>

namespace jp::sysex
{

/**
 * @brief The SysEx messages between the jaypacks test plugins and the Mac (docs/midi-sysex.md); the Python side is
 * tools/sysex.py, and both are tested against the same golden messages.
 *
 *   F0 7C 4A 50 vv tt p0 ... pn-1 cc F7
 *
 * 7C is the MIDI 1.0 ID for public products without financial gain (MIDI Association, "New MIDI Association SysEx Id
 * Policies as of Oct 15, 2025", docs/references.md), 4A 50 is "JP", vv the format version (c_version; 7F is the
 * probe's test message, plugins/probe/ProbePedal.h), tt the type, p0 ... the data of the message packed 7 bytes into
 * 8, cc the sum of the bytes from 7C to the last packed byte modulo 128, F7 the end. Numbers are big-endian, floats
 * IEEE 754 single precision. A message has at most c_maxLength = 127 bytes: the author wants no long SysEx (older
 * devices), and the Dwarf's DIN jack passes none at all while the path inside the device passes up to 1024 bytes
 * (docs/device.md).
 *
 * Packing: per group of up to 7 data bytes one byte with their top bits (bit i for byte i), then the data bytes
 * without their top bit, so n data bytes take n + ceil(n / 7) bytes and a MIDI data byte never has its top bit set.
 *
 * Real-time safe: no allocation, no exceptions; everything works on caller memory. decode() accepts a message only
 * if it is complete and intact (header, length, end, no byte with its top bit set between F0 and F7, checksum,
 * packing); the version and the meaning of the data are the caller's (decodeMessage()).
 */
inline constexpr std::array<uint8_t, 4> c_header{0xF0, 0x7C, 0x4A, 0x50};
inline constexpr uint8_t c_end{0xF7};
inline constexpr uint8_t c_version{1};
inline constexpr uint32_t c_maxLength{127};
/// Header, version, type, checksum and F7.
inline constexpr uint32_t c_overhead{8};
/// The data bytes of the longest message: 119 packed bytes are 14 groups of 7 and one of 6.
inline constexpr uint32_t c_maxData{104};

enum class Type : uint8_t
{
    Start = 0x01,
    Progress = 0x02,
    SweepEnd = 0x03,
    Off = 0x04,
    Restart = 0x10,
};

/// Bytes that n data bytes take once packed.
[[nodiscard]] constexpr uint32_t packedSize(const uint32_t n) noexcept
{
    return n + (n + 6) / 7;
}

/// Packs n data bytes into out (packedSize(n) bytes); returns that size.
inline uint32_t pack(const uint8_t* data, const uint32_t n, uint8_t* out) noexcept
{
    uint32_t written = 0;
    for (uint32_t start = 0; start < n; start += 7)
    {
        const uint32_t count = n - start < 7 ? n - start : 7;
        uint8_t topBits = 0;
        for (uint32_t i = 0; i < count; ++i)
        {
            topBits = static_cast<uint8_t>(topBits | ((data[start + i] >> 7) << i));
        }
        out[written++] = topBits;
        for (uint32_t i = 0; i < count; ++i)
        {
            out[written++] = data[start + i] & 0x7Fu;
        }
    }
    return written;
}

/// Unpacks size packed bytes into out (at most c_maxData for a message of c_maxLength); returns the number of data
/// bytes, or -1 if a byte has its top bit set or a group has a top bits byte and no data.
inline int32_t unpack(const uint8_t* packed, const uint32_t size, uint8_t* out) noexcept
{
    uint32_t written = 0;
    for (uint32_t start = 0; start < size; start += 8)
    {
        const uint32_t count = size - start < 8 ? size - start : 8;
        if (count < 2)
        {
            return -1;
        }
        for (uint32_t i = 0; i < count; ++i)
        {
            if (packed[start + i] >= 0x80)
            {
                return -1;
            }
        }
        for (uint32_t i = 1; i < count; ++i)
        {
            out[written++] = static_cast<uint8_t>(packed[start + i] | (((packed[start] >> (i - 1)) & 1u) << 7));
        }
    }
    return static_cast<int32_t>(written);
}

[[nodiscard]] inline uint8_t checksum(const uint8_t* body, const uint32_t size) noexcept
{
    uint32_t sum = 0;
    for (uint32_t i = 0; i < size; ++i)
    {
        sum += body[i];
    }
    return static_cast<uint8_t>(sum & 0x7Fu);
}

/// The message of a type with n data bytes written to out; returns its length, 0 if it does not fit into capacity
/// or into c_maxLength.
inline uint32_t encode(const Type type, const uint8_t* data, const uint32_t n, uint8_t* out,
                       const uint32_t capacity) noexcept
{
    const uint32_t length = c_overhead + packedSize(n);
    if (length > c_maxLength || length > capacity)
    {
        return 0;
    }
    std::memcpy(out, c_header.data(), c_header.size());
    out[4] = c_version;
    out[5] = static_cast<uint8_t>(type);
    pack(data, n, out + 6);
    out[length - 2] = checksum(out + 1, length - 3);
    out[length - 1] = c_end;
    return length;
}

/// A decoded message: version, type and the unpacked data.
struct Frame
{
    uint8_t version{0};
    uint8_t type{0};
    uint32_t size{0};
    std::array<uint8_t, c_maxData> data{};
};

/// True and the frame filled if the message is a complete, intact message of this format (any version).
[[nodiscard]] inline bool decode(const uint8_t* message, const uint32_t size, Frame& frame) noexcept
{
    if (size < c_overhead || size > c_maxLength || std::memcmp(message, c_header.data(), c_header.size()) != 0 ||
        message[size - 1] != c_end)
    {
        return false;
    }
    for (uint32_t i = 1; i + 1 < size; ++i)
    {
        if (message[i] >= 0x80)
        {
            return false;
        }
    }
    if (message[size - 2] != checksum(message + 1, size - 3))
    {
        return false;
    }
    const int32_t count = unpack(message + 6, size - c_overhead, frame.data.data());
    if (count < 0)
    {
        return false;
    }
    frame.version = message[4];
    frame.type = message[5];
    frame.size = static_cast<uint32_t>(count);
    return true;
}

/// Writes numbers big-endian into a buffer of the right size (the message's c_dataSize).
class FieldWriter
{
  public:
    explicit FieldWriter(uint8_t* out) noexcept
        : m_out(out)
    {
    }

    void put8(const uint8_t value) noexcept
    {
        m_out[m_size++] = value;
    }

    void put32(const uint32_t value) noexcept
    {
        for (int shift = 24; shift >= 0; shift -= 8)
        {
            put8(static_cast<uint8_t>(value >> shift));
        }
    }

    void put64(const uint64_t value) noexcept
    {
        put32(static_cast<uint32_t>(value >> 32));
        put32(static_cast<uint32_t>(value));
    }

    void putFloat(const float value) noexcept
    {
        uint32_t bits{};
        std::memcpy(&bits, &value, sizeof(bits));
        put32(bits);
    }

  private:
    uint8_t* m_out;
    uint32_t m_size{0};
};

/// Reads numbers big-endian; a read past the end gives 0 and makes ok() false.
class FieldReader
{
  public:
    FieldReader(const uint8_t* data, const uint32_t size) noexcept
        : m_data(data)
        , m_size(size)
    {
    }

    uint8_t get8() noexcept
    {
        if (m_position >= m_size)
        {
            m_ok = false;
            return 0;
        }
        return m_data[m_position++];
    }

    uint32_t get32() noexcept
    {
        uint32_t value = 0;
        for (int i = 0; i < 4; ++i)
        {
            value = (value << 8) | get8();
        }
        return value;
    }

    uint64_t get64() noexcept
    {
        const uint64_t high = get32();
        return (high << 32) | get32();
    }

    float getFloat() noexcept
    {
        const uint32_t bits = get32();
        float value{};
        std::memcpy(&value, &bits, sizeof(value));
        return value;
    }

    /// True if every read was inside the data and all of it was read.
    [[nodiscard]] bool done() const noexcept
    {
        return m_ok && m_position == m_size;
    }

  private:
    const uint8_t* m_data;
    uint32_t m_size;
    uint32_t m_position{0};
    bool m_ok{true};
};

/// A generator starts: what it is set to. Data: restartId u32, waveform u8, sweepMode u8, level, frequency,
/// sweepEnd, sweepTime as float.
struct Start
{
    static constexpr Type c_type{Type::Start};
    static constexpr uint32_t c_dataSize{22};
    uint32_t restartId{0};
    uint8_t waveform{0};
    uint8_t sweepMode{0};
    float level{0.0f};
    float frequency{0.0f};
    float sweepEnd{0.0f};
    float sweepTime{0.0f};

    void write(FieldWriter& writer) const noexcept
    {
        writer.put32(restartId);
        writer.put8(waveform);
        writer.put8(sweepMode);
        writer.putFloat(level);
        writer.putFloat(frequency);
        writer.putFloat(sweepEnd);
        writer.putFloat(sweepTime);
    }

    void read(FieldReader& reader) noexcept
    {
        restartId = reader.get32();
        waveform = reader.get8();
        sweepMode = reader.get8();
        level = reader.getFloat();
        frequency = reader.getFloat();
        sweepEnd = reader.getFloat();
        sweepTime = reader.getFloat();
    }
};

/// Every 100 ms: samples since the restart and the current frequency (the set one but for a sweep). Data: restartId
/// u32, samples u64, frequency float.
struct Progress
{
    static constexpr Type c_type{Type::Progress};
    static constexpr uint32_t c_dataSize{16};
    uint32_t restartId{0};
    uint64_t samples{0};
    float frequency{0.0f};

    void write(FieldWriter& writer) const noexcept
    {
        writer.put32(restartId);
        writer.put64(samples);
        writer.putFloat(frequency);
    }

    void read(FieldReader& reader) noexcept
    {
        restartId = reader.get32();
        samples = reader.get64();
        frequency = reader.getFloat();
    }
};

/// A one shot sweep has ended. Data: restartId u32, samples u64.
struct SweepEnd
{
    static constexpr Type c_type{Type::SweepEnd};
    static constexpr uint32_t c_dataSize{12};
    uint32_t restartId{0};
    uint64_t samples{0};

    void write(FieldWriter& writer) const noexcept
    {
        writer.put32(restartId);
        writer.put64(samples);
    }

    void read(FieldReader& reader) noexcept
    {
        restartId = reader.get32();
        samples = reader.get64();
    }
};

/// The generator was switched off. Data: restartId u32, samples u64.
struct Off
{
    static constexpr Type c_type{Type::Off};
    static constexpr uint32_t c_dataSize{12};
    uint32_t restartId{0};
    uint64_t samples{0};

    void write(FieldWriter& writer) const noexcept
    {
        writer.put32(restartId);
        writer.put64(samples);
    }

    void read(FieldReader& reader) noexcept
    {
        restartId = reader.get32();
        samples = reader.get64();
    }
};

/// To the generator: restart with this restart id (the value the restart port takes). Data: restartId u32.
struct Restart
{
    static constexpr Type c_type{Type::Restart};
    static constexpr uint32_t c_dataSize{4};
    uint32_t restartId{0};

    void write(FieldWriter& writer) const noexcept
    {
        writer.put32(restartId);
    }

    void read(FieldReader& reader) noexcept
    {
        restartId = reader.get32();
    }
};

/// The SysEx message of a Start, Progress, SweepEnd, Off or Restart written to out (c_maxLength bytes are enough);
/// returns its length, 0 if capacity is too small.
template <typename Message>
[[nodiscard]] uint32_t encodeMessage(const Message& message, uint8_t* out, const uint32_t capacity) noexcept
{
    std::array<uint8_t, Message::c_dataSize> data{};
    FieldWriter writer(data.data());
    message.write(writer);
    return encode(Message::c_type, data.data(), Message::c_dataSize, out, capacity);
}

/// True and message filled if the frame is a version 1 message of this type with exactly its data.
template <typename Message>
[[nodiscard]] bool decodeMessage(const Frame& frame, Message& message) noexcept
{
    if (frame.version != c_version || frame.type != static_cast<uint8_t>(Message::c_type) ||
        frame.size != Message::c_dataSize)
    {
        return false;
    }
    FieldReader reader(frame.data.data(), frame.size);
    message.read(reader);
    return reader.done();
}

}
