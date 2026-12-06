// The SysEx test message of plugins/probe/ProbePedal.h: the bytes against a message worked out by hand, and that
// check() accepts every message make() writes and refuses any changed byte.

#include <cstdint>
#include <gtest/gtest.h>
#include <vector>

#include "plugins/probe/ProbePedal.h"

namespace jp::test
{

using SysexTest = ProbePedal::SysexTest;

namespace
{
std::vector<uint8_t> made(const uint32_t sequence, const uint32_t length)
{
    std::vector<uint8_t> message(length);
    SysexTest::make(sequence, length, message.data());
    return message;
}
}

TEST(ProbeSysexTest, TheBytesAreTheDocumentedOnes)
{
    // sequence 0x12345 = 4 * 2^14 + 70 * 2^7 + 69; payload (sequence + i) mod 128 = 69, 70;
    // checksum (7C + 4A + 50 + 7F + 04 + 46 + 45 + 45 + 46) mod 128 = 687 mod 128 = 0x2F
    const std::vector<uint8_t> expected{0xF0, 0x7C, 0x4A, 0x50, 0x7F, 0x04, 0x46, 0x45, 0x45, 0x46, 0x2F, 0xF7};
    EXPECT_EQ(made(0x12345, 12), expected);
    EXPECT_EQ(SysexTest::check(expected.data(), 12), 0x12345);
}

TEST(ProbeSysexTest, TheShortestMessageHasNoPayload)
{
    const auto message = made(1, SysexTest::c_minLength);
    // checksum (7C + 4A + 50 + 7F + 0 + 0 + 1) mod 128 = 406 mod 128 = 0x16
    EXPECT_EQ(message, (std::vector<uint8_t>{0xF0, 0x7C, 0x4A, 0x50, 0x7F, 0, 0, 1, 0x16, 0xF7}));
}

TEST(ProbeSysexTest, CheckAcceptsWhatMakeWritesAtEveryLength)
{
    for (const uint32_t sequence : {0u, 1u, 127u, 128u, 16383u, 16384u, SysexTest::c_sequenceModulo - 1u})
    {
        for (uint32_t length = SysexTest::c_minLength; length <= SysexTest::c_maxLength; length += 61)
        {
            const auto message = made(sequence, length);
            ASSERT_EQ(SysexTest::check(message.data(), length), static_cast<int32_t>(sequence)) << length;
        }
        const auto longest = made(sequence, SysexTest::c_maxLength);
        EXPECT_EQ(SysexTest::check(longest.data(), SysexTest::c_maxLength), static_cast<int32_t>(sequence));
    }
}

TEST(ProbeSysexTest, AnyChangedByteIsRefused)
{
    const auto message = made(300, 40);
    for (size_t i = 0; i < message.size(); ++i)
    {
        auto changed = message;
        changed[i] = static_cast<uint8_t>(i == 0 || i + 1 == message.size() ? 0xF8 : (changed[i] + 1) & 0x7F);
        EXPECT_EQ(SysexTest::check(changed.data(), 40), -1) << "byte " << i;
    }
}

TEST(ProbeSysexTest, FragmentsAndWrongLengthsAreRefused)
{
    const auto message = made(7, 64);
    EXPECT_EQ(SysexTest::check(message.data(), 63), -1) << "cut before F7";
    EXPECT_EQ(SysexTest::check(message.data() + 32, 32), -1) << "the second half";
    const std::vector<uint8_t> tooShort{0xF0, 0x7C, 0x4A, 0x50, 0x7F, 0, 0, 0xF7};
    EXPECT_EQ(SysexTest::check(tooShort.data(), static_cast<uint32_t>(tooShort.size())), -1);
    std::vector<uint8_t> tooLong(SysexTest::c_maxLength + 1, 0);
    SysexTest::make(7, SysexTest::c_maxLength, tooLong.data());
    EXPECT_EQ(SysexTest::check(tooLong.data(), SysexTest::c_maxLength + 1), -1);
}

}
