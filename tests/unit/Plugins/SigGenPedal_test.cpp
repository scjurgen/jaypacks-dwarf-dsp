// Unit tests of the siggen test plugin's pedal: every waveform, restart, on/off, the sweep mode,
// the RMS report and the SysEx status out and restart command in. Measurements use the analysis blocks.

#include <algorithm>
#include <array>
#include <cmath>
#include <cstring>
#include <gtest/gtest.h>
#include <vector>

#include "tests/unit/TestHelpers.h"
#include "dsp/Analysis/SignalStats.h"
#include "dsp/Analysis/ToneFit.h"
#include "dsp/Analysis/ZeroCrossingFrequency.h"
#include "lv2/JpSysex.h"
#include "lv2/PedalServices.h"
#include "plugins/probe/ProbePedal.h"
#include "plugins/siggen/SigGenPedal.h"

namespace jp::test
{

namespace
{
constexpr float c_fs{48000.0f};

float waveformValue(const SigGenPedal::Waveform waveform)
{
    return static_cast<float>(waveform);
}

SigGenPedal make(const SigGenPedal::Waveform waveform, const float frequency, const float levelDb)
{
    SigGenPedal pedal;
    pedal.setSampleRate(c_fs);
    pedal.setWaveform(waveformValue(waveform));
    pedal.setFrequency(frequency);
    pedal.setLevel(levelDb);
    pedal.reset();
    return pedal;
}

std::vector<float> run(SigGenPedal& pedal, const size_t length, const size_t blockSize = 128)
{
    std::vector<float> out(length);
    for (size_t pos = 0; pos < length; pos += blockSize)
    {
        pedal.process(out.data() + pos, std::min(blockSize, length - pos));
    }
    return out;
}
}

TEST(SigGenPedal, SineHasItsLevelFrequencyAndStartsAtZero)
{
    auto pedal = make(SigGenPedal::Waveform::Sine, 997.0f, -6.0f);
    const auto out = run(pedal, 48000);
    EXPECT_EQ(out[0], 0.0f);
    EXPECT_GT(out[1], 0.0f);
    ToneFit fit(997.0, c_fs);
    fit.add(out.data(), out.size());
    EXPECT_NEAR(fit.result().amplitude, std::pow(10.0, -6.0 / 20.0), 1e-6);
    EXPECT_LT(fit.result().residualRms, 1e-7);
    ZeroCrossingFrequency counter(c_fs, 0.01f);
    counter.add(out.data(), out.size());
    EXPECT_NEAR(counter.frequency(), 997.0, 1e-3);
}

TEST(SigGenPedal, SquareSawAndImpulsesFollowThePhase)
{
    // 1 kHz at 48 kHz: 48 samples per period; the sign changes where the accumulated phase
    // crosses 0.5, which rounding may move by one sample, so the samples at the edges are left out
    auto square = make(SigGenPedal::Waveform::Square, 1000.0f, 0.0f);
    const auto sq = run(square, 96);
    for (size_t i = 0; i < 96; ++i)
    {
        const size_t inPeriod = i % 48;
        if (inPeriod < 23)
        {
            EXPECT_EQ(sq[i], 1.0f) << i;
        }
        else if (inPeriod > 25 && inPeriod < 47)
        {
            EXPECT_EQ(sq[i], -1.0f) << i;
        }
    }

    auto saw = make(SigGenPedal::Waveform::Saw, 1000.0f, 0.0f);
    const auto sw = run(saw, 96);
    EXPECT_FLOAT_EQ(sw[0], -1.0f);
    EXPECT_NEAR(sw[24], 0.0f, 1e-6f);
    EXPECT_NEAR(sw[47], 2.0f * 47.0f / 48.0f - 1.0f, 1e-6f);

    auto impulses = make(SigGenPedal::Waveform::Impulses, 1000.0f, -20.0f);
    const auto im = run(impulses, 4800);
    size_t count = 0;
    for (size_t i = 0; i < im.size(); ++i)
    {
        if (im[i] != 0.0f)
        {
            EXPECT_EQ(i % 48, 0u) << i;
            EXPECT_FLOAT_EQ(im[i], 0.1f);
            ++count;
        }
    }
    EXPECT_EQ(count, 100u);
}

TEST(SigGenPedal, StepJumpsAfterOnePeriod)
{
    auto pedal = make(SigGenPedal::Waveform::Step, 100.0f, -6.0f);
    const auto out = run(pedal, 1000);
    EXPECT_EQ(out[479], 0.0f);
    EXPECT_FLOAT_EQ(out[480], static_cast<float>(std::pow(10.0, -6.0 / 20.0)));
    EXPECT_EQ(out[999], out[480]);
}

TEST(SigGenPedal, WhiteNoiseIsUniformAndRepeatsAfterARestart)
{
    auto pedal = make(SigGenPedal::Waveform::WhiteNoise, 1000.0f, 0.0f);
    const auto first = run(pedal, 48000 * 4);
    SignalStats stats;
    stats.add(first.data(), first.size());
    EXPECT_NEAR(stats.rms(), 1.0 / std::sqrt(3.0), 2e-3);
    EXPECT_NEAR(stats.dc(), 0.0, 3e-3);
    EXPECT_LE(stats.peak(), 1.0);
    pedal.setRestart(1.0f);
    EXPECT_EQ(run(pedal, 48000 * 4), first);
    EXPECT_EQ(pedal.getRestartId(), 1.0f);
}

TEST(SigGenPedal, RestartOnlyOnANewValueAndAtPhaseZero)
{
    auto pedal = make(SigGenPedal::Waveform::Sine, 440.0f, 0.0f);
    const auto first = run(pedal, 1000);
    pedal.setRestart(0.0f); // the value it has: no restart
    const auto continued = run(pedal, 1000);
    EXPECT_NE(continued[0], 0.0f);
    pedal.setRestart(7.0f);
    EXPECT_EQ(run(pedal, 1000), first);
    pedal.setRestart(7.0f);
    EXPECT_NE(run(pedal, 1000), first);
    EXPECT_EQ(pedal.getRestartId(), 7.0f);
}

TEST(SigGenPedal, LogSweepMovesFromStartToEndAndRepeats)
{
    auto pedal = make(SigGenPedal::Waveform::LogSweep, 100.0f, 0.0f);
    pedal.setSweepEnd(10000.0f);
    pedal.setSweepTime(2.0f);
    pedal.reset();
    const auto out = run(pedal, 48000 * 4);
    EXPECT_EQ(out[0], 0.0f);
    // frequency over a 10 ms window at time t: 100 * 100^(t / 2 s) (from 0.5 s on, where the
    // window holds at least three periods)
    for (const double t : {0.5, 1.0, 1.5, 1.9})
    {
        ZeroCrossingFrequency counter(c_fs, 0.01f);
        const auto start = static_cast<size_t>(t * c_fs);
        counter.add(out.data() + start, 480);
        const double expected = 100.0 * std::pow(100.0, (t + 0.005) / 2.0);
        EXPECT_NEAR(counter.frequency() / expected, 1.0, 0.02) << t;
    }
    // the second pass equals the first
    const std::vector<float> firstPass(out.begin(), out.begin() + 96000);
    const std::vector<float> secondPass(out.begin() + 96000, out.end());
    EXPECT_EQ(secondPass, firstPass);
}

TEST(SigGenPedal, OffIsSilentAndOnRestarts)
{
    auto fresh = make(SigGenPedal::Waveform::Sine, 440.0f, 0.0f);
    auto switched = make(SigGenPedal::Waveform::Sine, 440.0f, 0.0f);
    const auto start = run(fresh, 1000);
    std::ignore = run(switched, 777);
    switched.setOn(0.0f);
    const auto silent = run(switched, 1000);
    EXPECT_TRUE(std::all_of(silent.begin(), silent.end(), [](const float x) { return x == 0.0f; }));
    switched.setOn(1.0f);
    EXPECT_EQ(run(switched, 1000), start) << "on starts the sine again at phase 0";
    switched.setOn(1.0f); // already on: no restart
    EXPECT_NE(run(switched, 1000), start);
}

TEST(SigGenPedal, OnRestartsEveryWaveform)
{
    for (const auto waveform : {SigGenPedal::Waveform::Sine, SigGenPedal::Waveform::Square, SigGenPedal::Waveform::Saw,
                                SigGenPedal::Waveform::WhiteNoise, SigGenPedal::Waveform::Impulses,
                                SigGenPedal::Waveform::LogSweep, SigGenPedal::Waveform::Step})
    {
        auto fresh = make(waveform, 333.0f, -3.0f);
        auto switched = make(waveform, 333.0f, -3.0f);
        const auto start = run(fresh, 4800);
        std::ignore = run(switched, 1234);
        switched.setOn(0.0f);
        std::ignore = run(switched, 100);
        switched.setOn(1.0f);
        EXPECT_EQ(run(switched, 4800), start) << static_cast<int>(waveform);
    }
}

TEST(SigGenPedal, OneShotSweepPlaysOnceThenSilenceUntilARestart)
{
    auto continuous = make(SigGenPedal::Waveform::LogSweep, 100.0f, 0.0f);
    continuous.setSweepEnd(10000.0f);
    continuous.setSweepTime(0.5f);
    auto oneShot = make(SigGenPedal::Waveform::LogSweep, 100.0f, 0.0f);
    oneShot.setSweepEnd(10000.0f);
    oneShot.setSweepTime(0.5f);
    oneShot.setSweepMode(static_cast<float>(SigGenPedal::SweepMode::OneShot));
    const auto repeated = run(continuous, 48000);
    const auto once = run(oneShot, 48000);
    const std::vector<float> firstPass(repeated.begin(), repeated.begin() + 24000);
    EXPECT_EQ(std::vector<float>(once.begin(), once.begin() + 24000), firstPass) << "the sweep itself is unchanged";
    EXPECT_TRUE(std::all_of(once.begin() + 24000, once.end(), [](const float x) { return x == 0.0f; }));
    EXPECT_NE(std::vector<float>(repeated.begin() + 24000, repeated.end()),
              std::vector<float>(once.begin() + 24000, once.end()))
        << "continuous starts again";
    oneShot.setRestart(1.0f);
    EXPECT_EQ(run(oneShot, 24000), firstPass) << "a restart plays it once more";
    oneShot.setOn(0.0f);
    oneShot.setOn(1.0f);
    EXPECT_EQ(run(oneShot, 24000), firstPass) << "so does switching on";
    const auto after = run(oneShot, 24000);
    EXPECT_TRUE(std::all_of(after.begin(), after.end(), [](const float x) { return x == 0.0f; }));
}

TEST(SigGenPedal, RmsReportsTheLastFullSecond)
{
    auto pedal = make(SigGenPedal::Waveform::Sine, 1000.0f, -20.0f);
    std::ignore = run(pedal, 47999);
    EXPECT_EQ(pedal.getRms(), SigGenPedal::c_floorDb);
    std::ignore = run(pedal, 1);
    EXPECT_NEAR(pedal.getRms(), -20.0 - 10.0 * std::log10(2.0), 1e-4);
    pedal.setWaveform(waveformValue(SigGenPedal::Waveform::Silence));
    std::ignore = run(pedal, 48000);
    EXPECT_EQ(pedal.getRms(), SigGenPedal::c_floorDb);
}

TEST(SigGenPedal, OutputDoesNotDependOnTheBlockSize)
{
    for (const auto waveform : {SigGenPedal::Waveform::Sine, SigGenPedal::Waveform::WhiteNoise,
                                SigGenPedal::Waveform::LogSweep, SigGenPedal::Waveform::Impulses})
    {
        auto a = make(waveform, 777.0f, -3.0f);
        auto b = make(waveform, 777.0f, -3.0f);
        EXPECT_EQ(run(a, 20000, 1), run(b, 20000, 4096)) << static_cast<int>(waveform);
    }
}

namespace
{
constexpr LV2_URID c_sequenceUrid{8};
constexpr LV2_URID c_midiEventUrid{7};

/// What the adapter does around a pedal with a MIDI input and output: one output sequence per block, the audio cut
/// at the frame of every input event, the call offset set before each call.
class MidiRig
{
  public:
    struct Input
    {
        uint32_t frame;
        std::vector<uint8_t> bytes;
    };

    /// One output message with the sample (counted from the first block) at which it was written.
    struct Sent
    {
        uint64_t sample;
        std::vector<uint8_t> bytes;
    };

    explicit MidiRig(SigGenPedal& pedal)
        : m_pedal(pedal)
        , m_storage(c_bytes / sizeof(uint64_t), 0)
    {
        m_pedal.setMidiOutput(m_output);
    }

    /// Runs one block; the audio is appended to audio(), the messages the pedal wrote to sent().
    void block(const uint32_t frames, const std::vector<Input>& inputs = {})
    {
        auto* sequence = reinterpret_cast<LV2_Atom_Sequence*>(m_storage.data());
        sequence->atom.size = c_bytes - sizeof(LV2_Atom);
        m_output.begin(sequence, c_sequenceUrid, c_midiEventUrid, frames);
        std::vector<float> out(frames);
        uint32_t done = 0;
        for (const Input& input : inputs)
        {
            const uint32_t frame = std::max(done, std::min(input.frame, frames));
            processRange(out, done, frame - done);
            done = frame;
            m_output.setCallOffset(frame);
            if (input.bytes[0] == 0xF0 || input.bytes.size() > 3)
            {
                m_pedal.sysex(input.bytes.data(), static_cast<uint32_t>(input.bytes.size()));
            }
            else
            {
                std::array<uint8_t, 3> message{};
                std::memcpy(message.data(), input.bytes.data(), input.bytes.size());
                m_pedal.midi(message.data(), static_cast<uint32_t>(input.bytes.size()));
            }
        }
        processRange(out, done, frames - done);
        m_audio.insert(m_audio.end(), out.begin(), out.end());
        collect();
        m_position += frames;
    }

    /// Runs the audio in blocks of this size (events only from the pedal's own timing).
    void run(const uint64_t frames, const uint32_t blockSize)
    {
        for (uint64_t done = 0; done < frames; done += blockSize)
        {
            block(static_cast<uint32_t>(std::min<uint64_t>(blockSize, frames - done)));
        }
    }

    [[nodiscard]] const std::vector<float>& audio() const
    {
        return m_audio;
    }

    [[nodiscard]] const std::vector<Sent>& sent() const
    {
        return m_sent;
    }

    [[nodiscard]] uint32_t dropped() const
    {
        return m_output.dropped();
    }

    /// The decoded message (a Start, Progress, ...) of an output message, false for anything else.
    template <typename Message>
    static bool decoded(const Sent& item, Message& message)
    {
        sysex::Frame frame;
        return sysex::decode(item.bytes.data(), static_cast<uint32_t>(item.bytes.size()), frame) &&
               sysex::decodeMessage(frame, message);
    }

    /// The messages of one type, in order.
    template <typename Message>
    [[nodiscard]] std::vector<std::pair<uint64_t, Message>> all() const
    {
        std::vector<std::pair<uint64_t, Message>> found;
        for (const Sent& item : m_sent)
        {
            Message message;
            if (decoded(item, message))
            {
                found.emplace_back(item.sample, message);
            }
        }
        return found;
    }

  private:
    static constexpr uint32_t c_bytes{4096};

    void processRange(std::vector<float>& out, const uint32_t offset, const uint32_t count)
    {
        if (count > 0)
        {
            m_output.setCallOffset(offset);
            m_pedal.process(out.data() + offset, count);
        }
    }

    void collect()
    {
        const auto* sequence = reinterpret_cast<const LV2_Atom_Sequence*>(m_storage.data());
        const auto* cursor = reinterpret_cast<const uint8_t*>(m_storage.data()) + sizeof(LV2_Atom_Sequence);
        const uint8_t* end =
            reinterpret_cast<const uint8_t*>(m_storage.data()) + sizeof(LV2_Atom) + sequence->atom.size;
        while (cursor < end)
        {
            const auto* event = reinterpret_cast<const LV2_Atom_Event*>(cursor);
            const uint8_t* body = cursor + sizeof(LV2_Atom_Event);
            m_sent.push_back({m_position + static_cast<uint64_t>(event->time.frames), {body, body + event->body.size}});
            cursor += (sizeof(LV2_Atom_Event) + event->body.size + 7u) & ~size_t{7};
        }
    }

    SigGenPedal& m_pedal;
    MidiOutput m_output;
    std::vector<uint64_t> m_storage;
    std::vector<float> m_audio;
    std::vector<Sent> m_sent;
    uint64_t m_position{0};
};

std::vector<uint8_t> restartCommand(const uint32_t id)
{
    std::array<uint8_t, sysex::c_maxLength> out{};
    const uint32_t length = sysex::encodeMessage(sysex::Restart{id}, out.data(), static_cast<uint32_t>(out.size()));
    return {out.begin(), out.begin() + length};
}
}

TEST(SigGenMidi, StartCarriesTheSettingsAtTheFirstSample)
{
    SigGenPedal pedal;
    pedal.setSampleRate(c_fs);
    pedal.setWaveform(waveformValue(SigGenPedal::Waveform::LogSweep));
    pedal.setFrequency(100.0f);
    pedal.setSweepEnd(2000.0f);
    pedal.setSweepTime(3.0f);
    pedal.setLevel(-12.0f);
    pedal.setSweepMode(1.0f);
    pedal.setRestart(5.0f);
    pedal.reset();
    MidiRig rig(pedal);
    rig.block(128);
    ASSERT_EQ(rig.sent().size(), 1u);
    const auto starts = rig.all<sysex::Start>();
    ASSERT_EQ(starts.size(), 1u);
    EXPECT_EQ(starts[0].first, 0u);
    EXPECT_EQ(starts[0].second.restartId, 5u);
    EXPECT_EQ(starts[0].second.waveform, static_cast<uint8_t>(SigGenPedal::Waveform::LogSweep));
    EXPECT_EQ(starts[0].second.sweepMode, 1);
    EXPECT_EQ(starts[0].second.level, -12.0f);
    EXPECT_EQ(starts[0].second.frequency, 100.0f);
    EXPECT_EQ(starts[0].second.sweepEnd, 2000.0f);
    EXPECT_EQ(starts[0].second.sweepTime, 3.0f);
    EXPECT_EQ(rig.dropped(), 0u);
}

TEST(SigGenMidi, ProgressComesEveryHundredMillisecondsAtTheSampleItNames)
{
    for (const uint32_t blockSize : {1u, 100u, 128u, 4096u})
    {
        auto pedal = make(SigGenPedal::Waveform::Sine, 440.0f, -6.0f);
        MidiRig rig(pedal);
        rig.run(48000, blockSize);
        const auto progress = rig.all<sysex::Progress>();
        ASSERT_EQ(progress.size(), 9u) << blockSize;
        for (size_t k = 0; k < progress.size(); ++k)
        {
            const uint64_t expected = 4800u * (k + 1);
            EXPECT_EQ(progress[k].first, expected) << "the sample it was written at, block " << blockSize;
            EXPECT_EQ(progress[k].second.samples, expected) << blockSize;
            EXPECT_EQ(progress[k].second.frequency, 440.0f) << blockSize;
        }
        EXPECT_EQ(rig.all<sysex::Start>().size(), 1u);
        EXPECT_EQ(rig.sent().size(), 10u) << "nothing else";
    }
}

TEST(SigGenMidi, ProgressReportsTheFrequencyOfTheSweep)
{
    auto pedal = make(SigGenPedal::Waveform::LogSweep, 100.0f, -20.0f);
    pedal.setSweepEnd(1600.0f);
    pedal.setSweepTime(2.0f);
    pedal.reset();
    MidiRig rig(pedal);
    rig.run(48000, 128);
    const auto progress = rig.all<sysex::Progress>();
    ASSERT_EQ(progress.size(), 9u);
    for (const auto& [sample, message] : progress)
    {
        EXPECT_NEAR(message.frequency, 100.0 * std::pow(16.0, static_cast<double>(sample) / 96000.0), 1e-3) << sample;
    }
    EXPECT_GT(progress[8].second.frequency, progress[0].second.frequency);
}

TEST(SigGenMidi, AContinuousSweepKeepsReportingAfterItsEnd)
{
    auto pedal = make(SigGenPedal::Waveform::LogSweep, 100.0f, -20.0f);
    pedal.setSweepEnd(1600.0f);
    pedal.setSweepTime(0.5f);
    pedal.reset();
    MidiRig rig(pedal);
    rig.run(48000, 128);
    EXPECT_EQ(rig.all<sysex::Progress>().size(), 9u);
    EXPECT_TRUE(rig.all<sysex::SweepEnd>().empty());
    for (const auto& [sample, message] : rig.all<sysex::Progress>())
    {
        EXPECT_GE(message.frequency, 100.0f) << sample;
        EXPECT_LE(message.frequency, 1600.0f) << sample;
    }
}

TEST(SigGenMidi, AOneShotSweepReportsItsEndOnceAndThenStopsReporting)
{
    auto pedal = make(SigGenPedal::Waveform::LogSweep, 100.0f, -20.0f);
    pedal.setSweepEnd(1600.0f);
    pedal.setSweepTime(0.5f);
    pedal.setSweepMode(1.0f);
    pedal.reset();
    MidiRig rig(pedal);
    rig.run(48000, 128);
    const auto progress = rig.all<sysex::Progress>();
    ASSERT_EQ(progress.size(), 4u) << "4800 to 19200; the sweep ends at 24000";
    EXPECT_EQ(progress.back().second.samples, 19200u);
    const auto ends = rig.all<sysex::SweepEnd>();
    ASSERT_EQ(ends.size(), 1u);
    EXPECT_EQ(ends[0].first, 24000u);
    EXPECT_EQ(ends[0].second.samples, 24000u);
    EXPECT_EQ(rig.sent().size(), 1u + 4u + 1u);
    EXPECT_TRUE(rig.audio()[23999] != 0.0f || rig.audio()[23998] != 0.0f);
    EXPECT_EQ(rig.audio()[24000], 0.0f) << "the report is at the first silent sample";
}

TEST(SigGenMidi, SwitchingOffSaysOffAndSwitchingOnStartsAgain)
{
    auto pedal = make(SigGenPedal::Waveform::Sine, 440.0f, -6.0f);
    MidiRig rig(pedal);
    rig.run(6144, 128);
    ASSERT_EQ(rig.all<sysex::Progress>().size(), 1u);
    pedal.setOn(0.0f);
    rig.run(20480, 128);
    const auto offs = rig.all<sysex::Off>();
    ASSERT_EQ(offs.size(), 1u);
    EXPECT_EQ(offs[0].first, 6144u) << "at the first sample after the control changed";
    EXPECT_EQ(offs[0].second.samples, 6144u);
    EXPECT_EQ(rig.all<sysex::Progress>().size(), 1u) << "no progress while off";
    const size_t before = rig.sent().size();
    pedal.setOn(1.0f);
    rig.run(5120, 128);
    ASSERT_EQ(rig.all<sysex::Start>().size(), 2u);
    EXPECT_EQ(rig.all<sysex::Start>()[1].first, 26624u);
    const auto progress = rig.all<sysex::Progress>();
    ASSERT_EQ(progress.size(), 2u);
    EXPECT_EQ(progress[1].second.samples, 4800u) << "counted from the new start";
    EXPECT_EQ(rig.sent().size(), before + 2u);
}

TEST(SigGenMidi, ARestartPortValueSendsStartWithTheNewId)
{
    auto pedal = make(SigGenPedal::Waveform::Sine, 440.0f, -6.0f);
    MidiRig rig(pedal);
    rig.run(2048, 128);
    pedal.setRestart(9.0f);
    rig.run(2048, 128);
    const auto starts = rig.all<sysex::Start>();
    ASSERT_EQ(starts.size(), 2u);
    EXPECT_EQ(starts[0].second.restartId, 0u);
    EXPECT_EQ(starts[1].second.restartId, 9u);
    EXPECT_EQ(starts[1].first, 2048u);
}

TEST(SigGenMidi, ARestartCommandRestartsTheGeneratorAtItsFrame)
{
    auto pedal = make(SigGenPedal::Waveform::WhiteNoise, 440.0f, -6.0f);
    MidiRig rig(pedal);
    rig.block(128);
    rig.block(512, {{200, restartCommand(7)}});
    EXPECT_EQ(pedal.getRestartId(), 7.0f);
    auto fresh = make(SigGenPedal::Waveform::WhiteNoise, 440.0f, -6.0f);
    std::vector<float> expected(312);
    fresh.process(expected.data(), expected.size());
    EXPECT_EQ(std::vector<float>(rig.audio().begin() + 128 + 200, rig.audio().end()), expected)
        << "the noise starts from its seed at the command's frame";
    const auto starts = rig.all<sysex::Start>();
    ASSERT_EQ(starts.size(), 2u);
    EXPECT_EQ(starts[1].first, 128u + 200u);
    EXPECT_EQ(starts[1].second.restartId, 7u);
}

TEST(SigGenMidi, ARestartCommandActsLikeANewValueOnThePort)
{
    auto pedal = make(SigGenPedal::Waveform::Sine, 440.0f, -6.0f);
    MidiRig rig(pedal);
    rig.block(256, {{0, restartCommand(0)}});
    EXPECT_EQ(rig.all<sysex::Start>().size(), 1u) << "the id it already has is no restart";
    rig.block(256, {{10, restartCommand(16777215)}});
    EXPECT_EQ(pedal.getRestartId(), 16777215.0f);
    EXPECT_EQ(rig.all<sysex::Start>().size(), 2u);
    rig.block(256, {{10, restartCommand(16777215)}});
    EXPECT_EQ(rig.all<sysex::Start>().size(), 2u);
}

TEST(SigGenMidi, EverythingButTheRestartCommandIsIgnored)
{
    auto pedal = make(SigGenPedal::Waveform::WhiteNoise, 440.0f, -6.0f);
    auto twin = make(SigGenPedal::Waveform::WhiteNoise, 440.0f, -6.0f);
    MidiRig rig(pedal);
    MidiRig reference(twin);
    auto damaged = restartCommand(3);
    damaged[8] = static_cast<uint8_t>((damaged[8] + 1) & 0x7F);
    auto otherVersion = restartCommand(3);
    otherVersion[4] = 2;
    std::vector<uint8_t> probeMessage(20);
    ProbePedal::SysexTest::make(1, 20, probeMessage.data());
    std::array<uint8_t, sysex::c_maxLength> progress{};
    const uint32_t progressLength =
        sysex::encodeMessage(sysex::Progress{3, 1000, 440.0f}, progress.data(), static_cast<uint32_t>(progress.size()));
    const auto whole = restartCommand(3);
    const std::vector<uint8_t> cut(whole.begin(), whole.end() - 1);
    const std::vector<uint8_t> progressMessage(progress.begin(), progress.begin() + progressLength);
    const std::vector<MidiRig::Input> foreign{
        {10, {0x90, 60, 100}},
        {20, {0xB0, 7, 127}},
        {30, {0xFF}},
        {40, {0xF8}},
        {50, damaged},
        {60, otherVersion},
        {70, probeMessage},
        {80, progressMessage},
        {90, {0xF0, 0x7D, 0x01, 0x02, 0xF7}},
        {100, {0xF0, 0xF7}},
        {110, restartCommand(16777216)},
        {120, cut},
    };
    rig.block(256, foreign);
    reference.block(256);
    EXPECT_EQ(rig.audio(), reference.audio());
    EXPECT_EQ(pedal.getRestartId(), 0.0f);
    EXPECT_EQ(rig.sent().size(), reference.sent().size()) << "only the Start of the activation";
}

TEST(SigGenMidi, APedalWithoutAnOutputRunsAsBefore)
{
    auto pedal = make(SigGenPedal::Waveform::LogSweep, 100.0f, -20.0f);
    pedal.setSweepMode(1.0f);
    pedal.setSweepTime(0.1f);
    pedal.setOn(0.0f);
    pedal.setOn(1.0f);
    const auto out = run(pedal, 20000);
    EXPECT_EQ(out[10000], 0.0f);
    const auto restart = restartCommand(4);
    pedal.sysex(restart.data(), static_cast<uint32_t>(restart.size()));
    EXPECT_EQ(pedal.getRestartId(), 4.0f);
}

}
