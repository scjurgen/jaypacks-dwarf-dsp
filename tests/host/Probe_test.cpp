// Tests of the probe test plugin through its built LV2 binary (<build>/lv2/jaypacks-probe.lv2):
// audio passes unchanged, the control outputs report the echo and the audio time, the MIDI and SysEx counters,
// the MIDI and SysEx pass-through, the worker round trip and the SysEx burst.

#include <gtest/gtest.h>
#include <memory>
#include <vector>

#include "Lv2Host.h"
#include "dsp/Numbers/Random.h"
#include "plugins/probe/ProbePedal.h"

namespace jp::host
{

class Probe : public ::testing::Test
{
  protected:
    static void SetUpTestSuite()
    {
        s_bundle = std::make_unique<BundleInfo>(readBundle(fs::path(JP_LV2_DIR) / "jaypacks-probe.lv2"));
        s_library = std::make_unique<Library>(*s_bundle);
    }

    static void TearDownTestSuite()
    {
        s_library.reset();
        s_bundle.reset();
    }

    static std::unique_ptr<Instance> instance(const double sampleRate = 48000.0)
    {
        return std::make_unique<Instance>(s_library->descriptor(), *s_bundle, sampleRate);
    }

    static std::unique_ptr<BundleInfo> s_bundle;
    static std::unique_ptr<Library> s_library;
};

std::unique_ptr<BundleInfo> Probe::s_bundle;
std::unique_ptr<Library> Probe::s_library;

TEST_F(Probe, AudioPassesUnchanged)
{
    Random random(5u);
    std::vector<float> input(10000);
    for (auto& x : input)
    {
        x = 2.0f * random.uniform() - 1.0f;
    }
    EXPECT_EQ(instance()->process(input, 128), input);
    EXPECT_EQ(instance()->process(input, 128, true), input);
}

TEST_F(Probe, EchoFollowsTheInputAfterOneBlock)
{
    auto probe = instance();
    EXPECT_EQ(probe->output("echoOut"), 0.0f) << "written by activate()";
    probe->setControl("echoIn", 123.456f);
    EXPECT_EQ(probe->output("echoOut"), 0.0f);
    std::ignore = probe->process(std::vector<float>(64, 0.0f), 64);
    EXPECT_EQ(probe->output("echoOut"), 123.456f);
    probe->setControl("echoIn", 5000.0f);
    std::ignore = probe->process(std::vector<float>(64, 0.0f), 64);
    EXPECT_EQ(probe->output("echoOut"), 1000.0f) << "clamped to the port range by the adapter";
}

TEST_F(Probe, SecondsCountTheAudioTime)
{
    for (const double rate : {44100.0, 48000.0, 96000.0})
    {
        auto probe = instance(rate);
        EXPECT_EQ(probe->output("seconds"), 0.0f);
        std::ignore = probe->process(std::vector<float>(static_cast<size_t>(rate * 2.5), 0.0f), 128);
        EXPECT_FLOAT_EQ(probe->output("seconds"), 2.5f) << rate;
        probe->reactivate();
        std::ignore = probe->process(std::vector<float>(static_cast<size_t>(rate / 2), 0.0f), 128);
        EXPECT_FLOAT_EQ(probe->output("seconds"), 0.5f) << "activate() restarts the count";
    }
}

TEST_F(Probe, MidiEventsAreCountedWithChannelsAndTheLastMessage)
{
    auto probe = instance();
    ASSERT_TRUE(probe->hasMidiInput());
    EXPECT_EQ(probe->output("midiEvents"), 0.0f);
    EXPECT_EQ(probe->output("midiChannels"), 0.0f);
    probe->sendMidi(0, 0x91, 60, 100);    // channel 2
    probe->sendMidi(300, 0xB5, 74, 90);   // channel 6
    probe->sendMidi(300, 0xE0, 0, 64);    // channel 1
    probe->sendMidi(900, 0xD3, 55, 0, 2); // channel 4, two bytes
    std::ignore = probe->process(std::vector<float>(1024, 0.0f), 128);
    EXPECT_EQ(probe->output("midiEvents"), 4.0f);
    EXPECT_EQ(probe->output("midiChannels"), static_cast<float>((1u << 1) | (1u << 5) | (1u << 0) | (1u << 3)));
    EXPECT_EQ(probe->output("midiStatus"), 0xD3);
    EXPECT_EQ(probe->output("midiData1"), 55.0f);
    EXPECT_EQ(probe->output("midiData2"), 0.0f);
}

TEST_F(Probe, AllSixteenChannelsShowUpAsOneMask)
{
    auto probe = instance();
    for (uint8_t channel = 0; channel < 16; ++channel)
    {
        probe->sendMidi(static_cast<uint64_t>(channel) * 10, static_cast<uint8_t>(0x90 | channel), 60, 100);
    }
    std::ignore = probe->process(std::vector<float>(512, 0.0f), 64);
    EXPECT_EQ(probe->output("midiEvents"), 16.0f);
    EXPECT_EQ(probe->output("midiChannels"), 65535.0f);
}

TEST_F(Probe, SystemMessagesCountButBelongToNoChannel)
{
    auto probe = instance();
    probe->sendMidi(5, 0xF8, 0, 0, 1); // timing clock
    std::ignore = probe->process(std::vector<float>(64, 0.0f), 64);
    EXPECT_EQ(probe->output("midiEvents"), 1.0f);
    EXPECT_EQ(probe->output("midiChannels"), 0.0f);
    EXPECT_EQ(probe->output("midiStatus"), 0xF8);
}

TEST_F(Probe, ActivateClearsTheMidiCounters)
{
    auto probe = instance();
    probe->sendMidi(0, 0x92, 60, 100);
    std::ignore = probe->process(std::vector<float>(64, 0.0f), 64);
    ASSERT_EQ(probe->output("midiEvents"), 1.0f);
    probe->reactivate();
    EXPECT_EQ(probe->output("midiEvents"), 0.0f);
    EXPECT_EQ(probe->output("midiChannels"), 0.0f);
    EXPECT_EQ(probe->output("midiStatus"), 0.0f);
}

TEST_F(Probe, MidiDoesNotChangeTheAudio)
{
    Random random(9u);
    std::vector<float> input(2000);
    for (auto& x : input)
    {
        x = 2.0f * random.uniform() - 1.0f;
    }
    auto probe = instance();
    probe->sendMidi(0, 0x90, 60, 100);
    probe->sendMidi(777, 0x80, 60, 0);
    EXPECT_EQ(probe->process(input, 128), input);
}

std::vector<MidiMessage> sendAll(Instance& probe, const std::vector<MidiMessage>& messages)
{
    for (const MidiMessage& message : messages)
    {
        probe.sendMidi(message.sample, message.status, message.data1, message.data2, message.size);
    }
    return messages;
}

bool sameMessages(const std::vector<MidiMessage>& a, const std::vector<MidiMessage>& b)
{
    if (a.size() != b.size())
    {
        return false;
    }
    for (size_t i = 0; i < a.size(); ++i)
    {
        if (a[i].sample != b[i].sample || a[i].status != b[i].status || a[i].data1 != b[i].data1 ||
            a[i].data2 != b[i].data2 || a[i].size != b[i].size)
        {
            return false;
        }
    }
    return true;
}

TEST_F(Probe, EveryMidiMessageLeavesAtTheSampleItCameIn)
{
    const std::vector<MidiMessage> messages{{0, 0x90, 60, 100, 3},  {5, 0xB1, 74, 64, 3}, {5, 0xD2, 40, 0, 2},
                                            {127, 0x80, 60, 0, 3},  {128, 0xF8, 0, 0, 1}, {1000, 0xE3, 1, 2, 3},
                                            {1999, 0x93, 61, 99, 3}};
    for (const size_t block : {1u, 7u, 64u, 128u, 513u, 2000u})
    {
        auto probe = instance();
        ASSERT_TRUE(probe->hasMidiOutput());
        sendAll(*probe, messages);
        std::vector<MidiMessage> out;
        std::ignore = probe->process(std::vector<float>(2000, 0.0f), block);
        out = probe->takeMidiOut();
        EXPECT_TRUE(sameMessages(out, messages)) << "block " << block << ": " << out.size() << " messages";
        EXPECT_EQ(probe->output("midiSent"), static_cast<float>(messages.size()));
        EXPECT_EQ(probe->output("midiDropped"), 0.0f);
    }
}

TEST_F(Probe, ASilentBlockWritesAnEmptySequence)
{
    auto probe = instance();
    probe->sendMidi(10, 0x90, 60, 100);
    std::ignore = probe->process(std::vector<float>(64, 0.0f), 64);
    EXPECT_EQ(probe->takeMidiOut().size(), 1u);
    std::ignore = probe->process(std::vector<float>(64, 0.0f), 64);
    EXPECT_TRUE(probe->takeMidiOut().empty()) << "events of an earlier block do not stay in the sequence";
}

TEST_F(Probe, ANoteOnTravelsToTheWorkerAndTheAnswerComesBackAtTheNextBlock)
{
    auto probe = instance();
    ASSERT_TRUE(probe->hasWorker());
    probe->sendMidi(0, 0x90, 60, 100);
    probe->sendMidi(10, 0x80, 60, 0); // a note off is no job
    probe->sendMidi(20, 0x91, 64, 0); // a note on with velocity 0 is a note off
    probe->sendMidi(30, 0x92, 67, 90);
    std::ignore = probe->process(std::vector<float>(64, 0.0f), 64);
    EXPECT_EQ(probe->jobsScheduled(), 2u);
    EXPECT_EQ(probe->output("workerJobs"), 0.0f) << "the jobs are worked after the run() that scheduled them";
    EXPECT_EQ(probe->output("workerAnswers"), 0.0f);
    std::ignore = probe->process(std::vector<float>(64, 0.0f), 64);
    EXPECT_EQ(probe->output("workerJobs"), 2.0f);
    EXPECT_EQ(probe->output("workerAnswers"), 2.0f) << "the answers arrive at the start of the next run()";
    EXPECT_EQ(probe->output("workerNote"), 67.0f);
}

TEST_F(Probe, TheWorkerRunsOnAThreadOfItsOwnWithTheSameResult)
{
    auto probe = instance();
    probe->startWorkerThread();
    for (uint64_t i = 0; i < 20; ++i)
    {
        probe->sendMidi(i * 10, 0x90, static_cast<uint8_t>(40 + i), 100);
    }
    std::ignore = probe->process(std::vector<float>(256, 0.0f), 128);
    probe->waitForWorker();
    std::ignore = probe->process(std::vector<float>(128, 0.0f), 128);
    EXPECT_EQ(probe->output("workerJobs"), 20.0f);
    EXPECT_EQ(probe->output("workerAnswers"), 20.0f);
    EXPECT_EQ(probe->output("workerNote"), 59.0f);
}

TEST_F(Probe, ARefusedJobDoesNotStopTheMidi)
{
    auto probe = instance();
    probe->refuseJobs(true);
    probe->sendMidi(3, 0x90, 60, 100);
    std::ignore = probe->process(std::vector<float>(64, 0.0f), 64);
    std::ignore = probe->process(std::vector<float>(64, 0.0f), 64);
    EXPECT_EQ(probe->output("workerJobs"), 0.0f);
    EXPECT_EQ(probe->output("workerAnswers"), 0.0f);
    EXPECT_EQ(probe->output("midiSent"), 1.0f);
}

TEST_F(Probe, ActivateClearsTheWorkerAndMidiOutputCounters)
{
    auto probe = instance();
    probe->sendMidi(0, 0x90, 60, 100);
    std::ignore = probe->process(std::vector<float>(128, 0.0f), 64);
    ASSERT_EQ(probe->output("workerAnswers"), 1.0f);
    probe->reactivate();
    EXPECT_EQ(probe->output("workerJobs"), 0.0f);
    EXPECT_EQ(probe->output("workerAnswers"), 0.0f);
    EXPECT_EQ(probe->output("workerNote"), 0.0f);
    EXPECT_EQ(probe->output("midiSent"), 0.0f);
}

namespace
{
using SysexTest = ProbePedal::SysexTest;

std::vector<uint8_t> testMessage(const uint32_t sequence, const uint32_t length)
{
    std::vector<uint8_t> message(length);
    SysexTest::make(sequence, length, message.data());
    return message;
}

void pressBurst(Instance& probe, const float count, const float length, const float intervalMs)
{
    probe.setControl("burstCount", count);
    probe.setControl("burstLength", length);
    probe.setControl("burstInterval", intervalMs);
    probe.setControl("sysexBurst", 1.0f);
}
}

TEST_F(Probe, SysexTestMessagesAreCountedAndChecked)
{
    auto probe = instance();
    probe->sendSysex(0, testMessage(5, 10));
    probe->sendSysex(100, testMessage(6, 64));
    probe->sendSysex(100, testMessage(7, 4096));
    std::ignore = probe->process(std::vector<float>(256, 0.0f), 128);
    EXPECT_EQ(probe->output("sysexEvents"), 3.0f);
    EXPECT_EQ(probe->output("sysexBytes"), 10.0f + 64.0f + 4096.0f);
    EXPECT_EQ(probe->output("sysexLength"), 4096.0f);
    EXPECT_EQ(probe->output("sysexGood"), 3.0f);
    EXPECT_EQ(probe->output("sysexBad"), 0.0f);
    EXPECT_EQ(probe->output("sysexGaps"), 0.0f);
    EXPECT_EQ(probe->output("sysexSeq"), 7.0f);
    EXPECT_EQ(probe->output("midiEvents"), 0.0f) << "SysEx is not counted as a MIDI message";
}

TEST_F(Probe, FragmentsAndDamagedMessagesCountAsBad)
{
    auto probe = instance();
    const auto good = testMessage(9, 40);
    auto damaged = good;
    damaged[20] = static_cast<uint8_t>((damaged[20] + 1) & 0x7F);
    probe->sendSysex(0, {good.begin(), good.begin() + 20});    // a start without F7
    probe->sendSysex(1, {good.begin() + 20, good.end()});      // the rest
    probe->sendSysex(2, damaged);                              // a changed payload byte
    probe->sendSysex(3, {0xF0, 0x7D, 0xF7});                   // too short for a test message
    probe->sendSysex(4, {0xF0, 0x7D, 0x01, 0x02, 0x03, 0xF7}); // another format
    probe->sendSysex(5, good);
    std::ignore = probe->process(std::vector<float>(64, 0.0f), 64);
    EXPECT_EQ(probe->output("sysexEvents"), 6.0f);
    EXPECT_EQ(probe->output("sysexBad"), 5.0f);
    EXPECT_EQ(probe->output("sysexGood"), 1.0f);
    EXPECT_EQ(probe->output("sysexSeq"), 9.0f);
}

TEST_F(Probe, MissingSequenceNumbersCountAsGapsAcrossTheWrap)
{
    auto probe = instance();
    const uint32_t last = SysexTest::c_sequenceModulo - 1u;
    uint64_t sample = 0;
    for (const uint32_t sequence : {1u, 2u, 5u, 6u, last - 1u, last, 0u, 1u})
    {
        probe->sendSysex(sample++, testMessage(sequence, 16));
    }
    std::ignore = probe->process(std::vector<float>(64, 0.0f), 64);
    EXPECT_EQ(probe->output("sysexGood"), 8.0f);
    // 2 -> 5 misses 2, 6 -> last - 1 misses last - 8, the wrap from last to 0 misses none
    EXPECT_EQ(probe->output("sysexGaps"), static_cast<float>(2u + last - 8u));
}

TEST_F(Probe, EverySysexLeavesAtTheSampleItCameInWhateverTheBlockSize)
{
    const std::vector<SysexMessage> messages{{0, testMessage(1, 12)},
                                             {127, testMessage(2, 300)},
                                             {128, {0xF0, 0x7D, 1, 2, 0xF7}},
                                             {1999, testMessage(3, 4096)}};
    for (const size_t block : {1u, 7u, 128u, 513u, 2000u})
    {
        auto probe = instance();
        for (const auto& message : messages)
        {
            probe->sendSysex(message.sample, message.bytes);
        }
        probe->sendSysex(500, {0xF0, 0x7D, 0xF7});
        std::ignore = probe->process(std::vector<float>(2000, 0.0f), block);
        EXPECT_EQ(probe->takeSysexOut(), messages) << "block " << block;
        const auto shortOnes = probe->takeMidiOut();
        ASSERT_EQ(shortOnes.size(), 1u) << "a 3-byte F0 7D F7 is passed on as a short message";
        EXPECT_EQ(shortOnes[0].sample, 500u);
        EXPECT_EQ(shortOnes[0].status, 0xF0);
        EXPECT_EQ(probe->output("sysexSent"), 5.0f);
        EXPECT_EQ(probe->output("midiDropped"), 0.0f);
    }
}

TEST_F(Probe, ABurstSendsNumberedTestMessagesAtTheirIntervalWhateverTheBlockSize)
{
    for (const size_t block : {1u, 7u, 64u, 2000u})
    {
        auto probe = instance();
        pressBurst(*probe, 5, 100, 1.0f); // 48 samples apart at 48 kHz
        std::ignore = probe->process(std::vector<float>(2000, 0.0f), block);
        const auto out = probe->takeSysexOut();
        ASSERT_EQ(out.size(), 5u) << "block " << block;
        for (uint32_t k = 0; k < 5; ++k)
        {
            EXPECT_EQ(out[k].sample, 48u * k) << "block " << block;
            EXPECT_EQ(out[k].bytes, testMessage(k, 100)) << "block " << block;
        }
        EXPECT_EQ(probe->output("sysexSent"), 5.0f);
    }
}

TEST_F(Probe, ABurstSpansBlocksAndTheNextOneNumbersOn)
{
    auto probe = instance();
    pressBurst(*probe, 3, 10, 100.0f); // 4800 samples apart
    std::ignore = probe->process(std::vector<float>(12000, 0.0f), 128);
    auto out = probe->takeSysexOut();
    ASSERT_EQ(out.size(), 3u);
    EXPECT_EQ(out[1].sample, 4800u);
    EXPECT_EQ(out[2].sample, 9600u);
    probe->setControl("sysexBurst", 0.0f);
    std::ignore = probe->process(std::vector<float>(128, 0.0f), 128);
    EXPECT_TRUE(probe->takeSysexOut().empty()) << "holding the trigger does not repeat the burst";
    probe->setControl("burstCount", 2);
    probe->setControl("sysexBurst", 1.0f);
    std::ignore = probe->process(std::vector<float>(128, 0.0f), 128);
    out = probe->takeSysexOut();
    ASSERT_EQ(out.size(), 1u);
    EXPECT_EQ(out[0].sample, 0u) << "at the start of the block that saw the press";
    EXPECT_EQ(SysexTest::check(out[0].bytes.data(), static_cast<uint32_t>(out[0].bytes.size())), 3);
}

TEST_F(Probe, ABurstArrivesWholeInASecondProbe)
{
    auto first = instance();
    auto second = instance();
    pressBurst(*first, 20, 1000, 2.0f);
    std::ignore = first->process(std::vector<float>(4800, 0.0f), 128);
    for (const auto& message : first->takeSysexOut())
    {
        second->sendSysex(message.sample, message.bytes);
    }
    std::ignore = second->process(std::vector<float>(4800, 0.0f), 128);
    EXPECT_EQ(second->output("sysexGood"), 20.0f);
    EXPECT_EQ(second->output("sysexBad"), 0.0f);
    EXPECT_EQ(second->output("sysexGaps"), 0.0f);
    EXPECT_EQ(second->output("sysexSeq"), 19.0f);
    EXPECT_EQ(second->output("sysexBytes"), 20000.0f);
}

TEST_F(Probe, ActivateClearsTheSysexCounters)
{
    auto probe = instance();
    probe->sendSysex(0, testMessage(4, 20));
    probe->sendSysex(1, {0xF0, 0x7D, 1, 0xF7});
    std::ignore = probe->process(std::vector<float>(64, 0.0f), 64);
    ASSERT_EQ(probe->output("sysexEvents"), 2.0f);
    probe->reactivate();
    for (const char* symbol :
         {"sysexEvents", "sysexBytes", "sysexLength", "sysexGood", "sysexBad", "sysexGaps", "sysexSeq", "sysexSent"})
    {
        EXPECT_EQ(probe->output(symbol), 0.0f) << symbol;
    }
}

}
