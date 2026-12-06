// The SysEx messages of lv2/JpSysex.h against golden bytes that tools/test_sysex.py checks as well, the packing, and
// that a damaged, cut or foreign message is refused.

#include <array>
#include <cstdint>
#include <gtest/gtest.h>
#include <vector>

#include "lv2/JpSysex.h"
#include "plugins/probe/ProbePedal.h"

namespace jp::test
{

namespace
{
using Bytes = std::vector<uint8_t>;

// checksum of the restart message, by hand: (7C + 4A + 50 + 01 + 10 + 2A) mod 128 = 337 mod 128 = 0x51
const Bytes c_goldenRestart{0xF0, 0x7C, 0x4A, 0x50, 0x01, 0x10, 0x00, 0x00, 0x00, 0x00, 0x2A, 0x51, 0xF7};
const Bytes c_goldenSweepEnd{0xF0, 0x7C, 0x4A, 0x50, 0x01, 0x03, 0x00, 0x00, 0x00, 0x00, 0x07,
                             0x00, 0x00, 0x00, 0x00, 0x01, 0x60, 0x00, 0x0A, 0x00, 0x0C, 0xF7};
// data 01 02 03 04 11 22 33 | 44 55 66 77 88 43 DC | 00 00; the second group has the top bits of 88 (byte 4) and DC
// (byte 6): 0x10 + 0x40 = 0x50
const Bytes c_goldenProgress{0xF0, 0x7C, 0x4A, 0x50, 0x01, 0x02, 0x00, 0x01, 0x02, 0x03, 0x04, 0x11, 0x22, 0x33,
                             0x50, 0x44, 0x55, 0x66, 0x77, 0x08, 0x43, 0x5C, 0x00, 0x00, 0x00, 0x76, 0xF7};

template <typename Message>
Bytes written(const Message& message)
{
    std::array<uint8_t, sysex::c_maxLength> out{};
    const uint32_t length = sysex::encodeMessage(message, out.data(), static_cast<uint32_t>(out.size()));
    return Bytes(out.begin(), out.begin() + length);
}

template <typename Message>
bool read(const Bytes& bytes, Message& message)
{
    sysex::Frame frame;
    return sysex::decode(bytes.data(), static_cast<uint32_t>(bytes.size()), frame) &&
           sysex::decodeMessage(frame, message);
}
}

TEST(JpSysexPack, SevenBytesBecomeEight)
{
    const Bytes data{0x80, 0x00, 0x81, 0x01, 0x00, 0x00, 0xFF};
    Bytes packed(8);
    EXPECT_EQ(sysex::pack(data.data(), 7, packed.data()), 8u);
    EXPECT_EQ(packed, (Bytes{0b1000101, 0, 0, 1, 1, 0, 0, 0x7F}));
}

TEST(JpSysexPack, APartialGroupHasItsOwnTopBitsByte)
{
    const Bytes data{0x80, 0x01};
    Bytes packed(3);
    EXPECT_EQ(sysex::pack(data.data(), 2, packed.data()), 3u);
    EXPECT_EQ(packed, (Bytes{0b01, 0, 1}));
    EXPECT_EQ(sysex::packedSize(0), 0u);
    EXPECT_EQ(sysex::packedSize(7), 8u);
    EXPECT_EQ(sysex::packedSize(8), 10u);
    EXPECT_EQ(sysex::packedSize(sysex::c_maxData), sysex::c_maxLength - sysex::c_overhead);
}

TEST(JpSysexPack, UnpackReversesPackForEveryLength)
{
    for (uint32_t length = 0; length <= sysex::c_maxData; ++length)
    {
        Bytes data(length);
        for (uint32_t i = 0; i < length; ++i)
        {
            data[i] = static_cast<uint8_t>(i * 37u + (i % 3 == 0 ? 0x80u : 0u));
        }
        Bytes packed(sysex::packedSize(length));
        ASSERT_EQ(sysex::pack(data.data(), length, packed.data()), packed.size());
        Bytes back(sysex::c_maxData);
        ASSERT_EQ(sysex::unpack(packed.data(), static_cast<uint32_t>(packed.size()), back.data()),
                  static_cast<int32_t>(length));
        back.resize(length);
        EXPECT_EQ(back, data) << length;
    }
}

TEST(JpSysexPack, UnpackRefusesMalformedInput)
{
    Bytes out(sysex::c_maxData);
    const Bytes topBitsOnly{0x01};
    EXPECT_EQ(sysex::unpack(topBitsOnly.data(), 1, out.data()), -1);
    const Bytes emptySecondGroup{0, 0, 0, 0, 0, 0, 0, 0, 0};
    EXPECT_EQ(sysex::unpack(emptySecondGroup.data(), 9, out.data()), -1);
    const Bytes topBitSet{0, 0x80};
    EXPECT_EQ(sysex::unpack(topBitSet.data(), 2, out.data()), -1);
}

TEST(JpSysex, TheGoldenMessagesAreWrittenAndRead)
{
    EXPECT_EQ(written(sysex::Restart{42}), c_goldenRestart);
    EXPECT_EQ(written(sysex::SweepEnd{7, 0x000160000A00ULL}), c_goldenSweepEnd);
    EXPECT_EQ(written(sysex::Progress{0x01020304, 0x1122334455667788ULL, 440.0f}), c_goldenProgress);

    sysex::Restart restart;
    ASSERT_TRUE(read(c_goldenRestart, restart));
    EXPECT_EQ(restart.restartId, 42u);
    sysex::SweepEnd end;
    ASSERT_TRUE(read(c_goldenSweepEnd, end));
    EXPECT_EQ(end.restartId, 7u);
    EXPECT_EQ(end.samples, 0x000160000A00ULL);
    sysex::Progress progress;
    ASSERT_TRUE(read(c_goldenProgress, progress));
    EXPECT_EQ(progress.restartId, 0x01020304u);
    EXPECT_EQ(progress.samples, 0x1122334455667788ULL);
    EXPECT_EQ(progress.frequency, 440.0f);
}

TEST(JpSysex, EveryMessageRoundTripsAndFitsTheLimit)
{
    sysex::Start start{16777215, 6, 1, -20.0f, 20.0f, 20000.0f, 5.0f};
    const auto startBytes = written(start);
    EXPECT_EQ(startBytes.size(), 34u);
    sysex::Start startBack;
    ASSERT_TRUE(read(startBytes, startBack));
    EXPECT_EQ(startBack.restartId, 16777215u);
    EXPECT_EQ(startBack.waveform, 6);
    EXPECT_EQ(startBack.sweepMode, 1);
    EXPECT_EQ(startBack.level, -20.0f);
    EXPECT_EQ(startBack.frequency, 20.0f);
    EXPECT_EQ(startBack.sweepEnd, 20000.0f);
    EXPECT_EQ(startBack.sweepTime, 5.0f);

    EXPECT_EQ(written(sysex::Progress{}).size(), 27u);
    EXPECT_EQ(written(sysex::SweepEnd{}).size(), 22u);
    EXPECT_EQ(written(sysex::Off{}).size(), 22u);
    EXPECT_EQ(written(sysex::Restart{}).size(), 13u);

    sysex::Off off{9, UINT64_MAX};
    sysex::Off offBack;
    ASSERT_TRUE(read(written(off), offBack));
    EXPECT_EQ(offBack.samples, UINT64_MAX);
}

TEST(JpSysex, TheLongestMessageHasExactlyTheLimit)
{
    const Bytes data(sysex::c_maxData, 0xAA);
    std::array<uint8_t, 200> out{};
    EXPECT_EQ(sysex::encode(sysex::Type::Start, data.data(), sysex::c_maxData, out.data(), 200), sysex::c_maxLength);
    EXPECT_EQ(sysex::encode(sysex::Type::Start, data.data(), sysex::c_maxData + 1, out.data(), 200), 0u);
}

TEST(JpSysex, AMessageThatDoesNotFitTheBufferIsNotWritten)
{
    std::array<uint8_t, 13> out{};
    EXPECT_EQ(sysex::encodeMessage(sysex::Restart{1}, out.data(), 12), 0u);
    EXPECT_EQ(sysex::encodeMessage(sysex::Restart{1}, out.data(), 13), 13u);
}

TEST(JpSysex, AnyChangedByteIsRefused)
{
    const auto message = written(sysex::Progress{3, 1000, 440.0f});
    for (size_t i = 0; i < message.size(); ++i)
    {
        auto changed = message;
        changed[i] = static_cast<uint8_t>(i == 0 || i + 1 == message.size() ? 0xF8 : (changed[i] + 1) & 0x7F);
        sysex::Progress progress;
        EXPECT_FALSE(read(changed, progress)) << "byte " << i;
    }
}

TEST(JpSysex, FragmentsAndForeignMessagesAreRefused)
{
    const auto message = written(sysex::Progress{3, 1000, 440.0f});
    sysex::Progress progress;
    EXPECT_FALSE(read(Bytes(message.begin(), message.end() - 1), progress));
    EXPECT_FALSE(read(Bytes(message.begin() + 10, message.end()), progress));
    EXPECT_FALSE(read(Bytes{}, progress));
    EXPECT_FALSE(read(Bytes{0x90, 60, 100}, progress));
    Bytes probeMessage(20);
    ProbePedal::SysexTest::make(1, 20, probeMessage.data());
    EXPECT_FALSE(read(probeMessage, progress)) << "the probe's test message has version 7F";
    Bytes tooLong(sysex::c_maxLength + 1, 0);
    EXPECT_FALSE(read(tooLong, progress));
}

TEST(JpSysex, AnotherVersionAnUnknownTypeAndTheWrongSizeAreRefused)
{
    sysex::Restart restart;
    auto build = [](const uint8_t version, const uint8_t type, const uint32_t dataSize)
    {
        const Bytes data(dataSize, 0);
        Bytes out(sysex::c_maxLength);
        const uint32_t length = sysex::encode(static_cast<sysex::Type>(type), data.data(), dataSize, out.data(),
                                              static_cast<uint32_t>(out.size()));
        out.resize(length);
        out[4] = version;
        out[length - 2] = sysex::checksum(out.data() + 1, length - 3);
        return out;
    };
    EXPECT_TRUE(read(build(1, 0x10, 4), restart));
    EXPECT_FALSE(read(build(2, 0x10, 4), restart)) << "version 2";
    EXPECT_FALSE(read(build(1, 0x55, 4), restart)) << "type 55";
    EXPECT_FALSE(read(build(1, 0x10, 5), restart)) << "five bytes for a restart";
    EXPECT_FALSE(read(build(1, 0x10, 3), restart)) << "three bytes for a restart";
    sysex::Frame frame;
    const auto other = build(2, 0x10, 4);
    ASSERT_TRUE(sysex::decode(other.data(), static_cast<uint32_t>(other.size()), frame));
    EXPECT_EQ(frame.version, 2) << "decode() leaves the version to the caller";
}

}
