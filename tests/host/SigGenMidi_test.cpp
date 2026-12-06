// Tests of the siggen test plugin's MIDI through its built LV2 binary (<build>/lv2/jaypacks-siggen.lv2): the status
// messages in the host's output sequence, and the restart command in the input, as docs/midi-sysex.md says.

#include <algorithm>
#include <gtest/gtest.h>
#include <memory>
#include <vector>

#include "Lv2Host.h"
#include "lv2/JpSysex.h"

namespace jp::host
{

namespace
{
constexpr float c_noise{4.0f};
constexpr float c_logSweep{6.0f};
constexpr float c_oneShot{1.0f};

template <typename Message>
std::vector<std::pair<uint64_t, Message>> messagesOf(const std::vector<SysexMessage>& sent)
{
    std::vector<std::pair<uint64_t, Message>> found;
    for (const SysexMessage& item : sent)
    {
        sysex::Frame frame;
        Message message;
        if (sysex::decode(item.bytes.data(), static_cast<uint32_t>(item.bytes.size()), frame) &&
            sysex::decodeMessage(frame, message))
        {
            found.emplace_back(item.sample, message);
        }
    }
    return found;
}

std::vector<uint8_t> restartCommand(const uint32_t id)
{
    std::array<uint8_t, sysex::c_maxLength> out{};
    const uint32_t length = sysex::encodeMessage(sysex::Restart{id}, out.data(), static_cast<uint32_t>(out.size()));
    return {out.begin(), out.begin() + length};
}
}

class SigGenMidi : public ::testing::Test
{
  protected:
    static void SetUpTestSuite()
    {
        s_bundle = std::make_unique<BundleInfo>(readBundle(fs::path(JP_LV2_DIR) / "jaypacks-siggen.lv2"));
        s_library = std::make_unique<Library>(*s_bundle);
    }

    static void TearDownTestSuite()
    {
        s_library.reset();
        s_bundle.reset();
    }

    static std::unique_ptr<Instance> instance()
    {
        return std::make_unique<Instance>(s_library->descriptor(), *s_bundle, 48000.0);
    }

    static std::unique_ptr<BundleInfo> s_bundle;
    static std::unique_ptr<Library> s_library;
};

std::unique_ptr<BundleInfo> SigGenMidi::s_bundle;
std::unique_ptr<Library> SigGenMidi::s_library;

TEST_F(SigGenMidi, HasAMidiInputAndOutput)
{
    const auto siggen = instance();
    EXPECT_TRUE(siggen->hasMidiInput());
    EXPECT_TRUE(siggen->hasMidiOutput());
}

TEST_F(SigGenMidi, ASweepSaysStartEveryHundredMillisecondsAndItsEnd)
{
    const auto siggen = instance();
    siggen->setControl("waveform", c_logSweep);
    siggen->setControl("frequency", 100.0f);
    siggen->setControl("sweepEnd", 1600.0f);
    siggen->setControl("sweepTime", 0.5f);
    siggen->setControl("sweepMode", c_oneShot);
    siggen->setControl("level", -12.0f);
    std::ignore = siggen->process(std::vector<float>(48000, 0.0f), 128);
    const auto sent = siggen->takeSysexOut();
    const auto starts = messagesOf<sysex::Start>(sent);
    ASSERT_EQ(starts.size(), 1u);
    EXPECT_EQ(starts[0].first, 0u);
    EXPECT_EQ(starts[0].second.waveform, 6);
    EXPECT_EQ(starts[0].second.sweepMode, 1);
    EXPECT_EQ(starts[0].second.level, -12.0f);
    EXPECT_EQ(starts[0].second.frequency, 100.0f);
    EXPECT_EQ(starts[0].second.sweepEnd, 1600.0f);
    EXPECT_EQ(starts[0].second.sweepTime, 0.5f);
    const auto progress = messagesOf<sysex::Progress>(sent);
    ASSERT_EQ(progress.size(), 4u);
    for (size_t k = 0; k < progress.size(); ++k)
    {
        EXPECT_EQ(progress[k].first, 4800u * (k + 1));
        EXPECT_EQ(progress[k].second.samples, 4800u * (k + 1));
    }
    const auto ends = messagesOf<sysex::SweepEnd>(sent);
    ASSERT_EQ(ends.size(), 1u);
    EXPECT_EQ(ends[0].first, 24000u);
    EXPECT_EQ(sent.size(), 6u) << "nothing else";
}

TEST_F(SigGenMidi, SwitchingOffAndOnSaysOffAndStart)
{
    const auto siggen = instance();
    siggen->setControl("waveform", 1.0f);
    std::ignore = siggen->process(std::vector<float>(1024, 0.0f), 128);
    EXPECT_EQ(siggen->takeSysexOut().size(), 1u) << "the start";
    siggen->setControl("on", 0.0f);
    std::ignore = siggen->process(std::vector<float>(1024, 0.0f), 128);
    const auto off = messagesOf<sysex::Off>(siggen->takeSysexOut());
    ASSERT_EQ(off.size(), 1u);
    EXPECT_EQ(off[0].first, 0u);
    EXPECT_EQ(off[0].second.samples, 1024u);
    siggen->setControl("on", 1.0f);
    std::ignore = siggen->process(std::vector<float>(1024, 0.0f), 128);
    EXPECT_EQ(messagesOf<sysex::Start>(siggen->takeSysexOut()).size(), 1u);
}

TEST_F(SigGenMidi, ARestartCommandRestartsAtItsSampleAndNothingElseDoes)
{
    const auto siggen = instance();
    const auto reference = instance();
    for (const auto& plugin : {siggen.get(), reference.get()})
    {
        plugin->setControl("waveform", c_noise);
        plugin->setControl("level", -6.0f);
    }
    siggen->sendMidi(10, 0x90, 60, 100);
    siggen->sendMidi(20, 0xB0, 7, 127);
    siggen->sendSysex(30, {0xF0, 0x7D, 0x01, 0xF7});
    siggen->sendSysex(40, {0xF0, 0xF7});
    siggen->sendSysex(300, restartCommand(7));
    const auto out = siggen->process(std::vector<float>(1024, 0.0f), 128);
    const auto before = reference->process(std::vector<float>(1024, 0.0f), 128);
    EXPECT_TRUE(std::equal(out.begin(), out.begin() + 300, before.begin())) << "other MIDI changes nothing";
    EXPECT_TRUE(std::equal(out.begin() + 300, out.end(), before.begin())) << "the noise starts again at its seed";
    EXPECT_EQ(siggen->output("restartId"), 7.0f);
    const auto starts = messagesOf<sysex::Start>(siggen->takeSysexOut());
    ASSERT_EQ(starts.size(), 2u);
    EXPECT_EQ(starts[1].first, 300u);
    EXPECT_EQ(starts[1].second.restartId, 7u);
}

}
