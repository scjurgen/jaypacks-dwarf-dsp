// Dissanova as a plugin: the bindings, and the pedal driven the way the LV2 adapter and the host drive it (blocks, the
// host's worker run between them), with scripts written for the test. The carrier and the chain have their own tests in
// tests/unit/Generators/; the plugin through its binary is in tests/host/Dissanova_test.cpp.
//
// Times: the pedal counts samples from 1; the clock starts one lead L after the first block (tick 0 at 1 + L), a step
// is `stepTicks` ticks apart and everything a step asks for happens a lead later (at 1 + 2 L for step 0). The lead is
// two blocks of the largest block the pedal has seen; the rig fixes it with setExpectedBlock (L = 480 by default) so
// that a test can run in blocks of any size. A rig sample s is the state after s samples were processed, so a command
// due at pedal time t has been applied once s >= t.

#include <algorithm>
#include <array>
#include <chrono>
#include <cmath>
#include <cstdint>
#include <filesystem>
#include <fstream>
#include <functional>
#include <gtest/gtest.h>
#include <iostream>
#include <memory>
#include <string>
#include <unistd.h>
#include <vector>

#include "lv2/PedalServices.h"
#include "plugins/dissanova/DissanovaPedal.h"
#include "scripting/BindingCheck.h"

namespace jp::test
{

namespace fs = std::filesystem;

namespace
{

constexpr float c_rate{48000.0f};
constexpr double c_pi{3.14159265358979323846};

/// 240 BPM at 1/16: 125 samples a tick, 24 ticks (3000 samples) a step.
constexpr double c_tempo{240.0};
constexpr uint64_t c_step{3000};

struct WorkerStub
{
    WorkerStub()
    {
        schedule.handle = this;
        schedule.schedule_work = [](LV2_Worker_Schedule_Handle handle, uint32_t, const void*)
        {
            ++static_cast<WorkerStub*>(handle)->jobs;
            return LV2_WORKER_SUCCESS;
        };
    }

    LV2_Worker_Schedule schedule{};
    int jobs{0};
};

double cents(const double hz, const double reference)
{
    return 1200.0 * std::log2(hz / reference);
}

/// A pedal with the plugin's scripts folder and a user folder of its own, and the time: run() does what the host does,
/// the pedal's work() (the worker thread) after every block. What is observed is the engine's state, and the output.
class Rig
{
  public:
    explicit Rig(const std::string& name, const uint32_t leadBlock = 240)
        : m_folder(fs::current_path() / "dissanova-test" / (name + "-" + std::to_string(::getpid())))
        , m_pedal(std::make_unique<DissanovaPedal>())
        , m_input(1 << 16, 0.0f)
        , m_output(1 << 16, 0.0f)
    {
        fs::remove_all(m_folder);
        fs::create_directories(m_folder / "user");
        m_pedal->setScriptDirectories(std::string(JP_SOURCE_DIR) + "/plugins/dissanova/scripts",
                                      (m_folder / "user").string());
        m_scheduler.setSchedule(&m_worker.schedule);
        m_pedal->setWorkScheduler(m_scheduler);
        m_pedal->setSampleRate(c_rate);
        m_pedal->setExpectedBlock(leadBlock);
        m_pedal->setTempo(static_cast<float>(c_tempo));
        m_pedal->setX(56.0f); // the defaults of the ports X and Y
        m_pedal->setY(0.0f);
        m_lead = m_pedal->leadFrames();
    }

    ~Rig()
    {
        m_pedal.reset();
        fs::remove_all(m_folder);
    }

    Rig(const Rig&) = delete;
    Rig& operator=(const Rig&) = delete;

    void activate()
    {
        m_pedal->reset();
    }

    DissanovaPedal& pedal()
    {
        return *m_pedal;
    }

    [[nodiscard]] const DissanovaEngine& engine() const
    {
        return m_pedal->engine();
    }

    [[nodiscard]] uint64_t lead() const
    {
        return m_lead;
    }

    /// The pedal time at which the command of the step at tick `tick` takes effect (see the top of the file).
    [[nodiscard]] uint64_t dueOfTick(const uint64_t tick, const double samplesPerTick = 125.0) const
    {
        return 1 + 2 * m_lead + static_cast<uint64_t>(static_cast<double>(tick) * samplesPerTick);
    }

    void writeUser(const int slot, const std::string& text)
    {
        const fs::path path = m_folder / "user" / ("user-" + std::to_string(slot) + ".lua");
        {
            std::ofstream out(path, std::ios::binary | std::ios::trunc);
            out << text;
        }
        fs::last_write_time(path, fs::file_time_type::clock::now() + std::chrono::seconds(++m_edits));
    }

    /// The script of a user slot, selected and loaded (activation).
    void useUser(const int slot, const std::string& text)
    {
        writeUser(slot, text);
        m_pedal->setScript(static_cast<float>(8 + slot));
    }

    /// What the plugin hears: the input sample with the given index (from 0), silence if none is set.
    void setSignal(std::function<float(uint64_t)> signal)
    {
        m_signal = std::move(signal);
    }

    /// The worker thread comes by after every `blocks`-th block only (a worker that is not scheduled in time).
    void setWorkerEvery(const uint32_t blocks)
    {
        m_workerEvery = blocks;
    }

    /// Keeps the input and the output of run() (from now on) for input() and output().
    void record()
    {
        m_recording = true;
    }

    [[nodiscard]] const std::vector<float>& output() const
    {
        return m_recorded;
    }

    [[nodiscard]] const std::vector<float>& input() const
    {
        return m_recordedInput;
    }

    /// Runs up to the sample `until` in blocks of `block`.
    void run(const uint64_t until, const uint32_t block = 128)
    {
        while (m_sample < until)
        {
            const auto n = static_cast<uint32_t>(std::min<uint64_t>(block, until - m_sample));
            std::fill(m_input.begin(), m_input.begin() + n, 0.0f);
            if (m_signal)
            {
                for (uint32_t k = 0; k < n; ++k)
                {
                    m_input[k] = m_signal(m_sample + k);
                }
            }
            if (m_recording)
            {
                m_recordedInput.insert(m_recordedInput.end(), m_input.begin(), m_input.begin() + n);
            }
            m_pedal->process(m_input.data(), m_output.data(), n);
            if (m_recording)
            {
                m_recorded.insert(m_recorded.end(), m_output.begin(), m_output.begin() + n);
            }
            if (++m_blocks % m_workerEvery == 0)
            {
                WorkResponder responder(nullptr, nullptr);
                m_pedal->work(nullptr, 0, responder);
            }
            m_sample += n;
        }
    }

    /// Runs one sample at a time to `until` and returns what `value` says after each of them (index s - 1 is after s
    /// samples).
    std::vector<float> trace(const uint64_t until, const std::function<float(const DissanovaEngine&)>& value)
    {
        std::vector<float> values;
        while (m_sample < until)
        {
            run(m_sample + 1, 1);
            values.push_back(value(engine()));
        }
        return values;
    }

    [[nodiscard]] uint64_t sample() const
    {
        return m_sample;
    }

  private:
    fs::path m_folder;
    std::unique_ptr<DissanovaPedal> m_pedal;
    WorkerStub m_worker;
    WorkScheduler m_scheduler;
    std::vector<float> m_input;
    std::vector<float> m_output;
    std::vector<float> m_recorded;
    std::vector<float> m_recordedInput;
    std::function<float(uint64_t)> m_signal;
    bool m_recording{false};
    uint64_t m_sample{0};
    uint64_t m_lead{480};
    uint32_t m_workerEvery{1};
    uint32_t m_blocks{0};
    int m_edits{0};
};

float pathFrequency(const DissanovaEngine& engine)
{
    return engine.carrierFrequencyNow();
}

/// The samples (counted as in Rig::trace: s after s samples) at which the value changes, from a trace.
std::vector<size_t> changes(const std::vector<float>& trace)
{
    std::vector<size_t> at;
    for (size_t i = 1; i < trace.size(); ++i)
    {
        if (trace[i] != trace[i - 1])
        {
            at.push_back(i + 1);
        }
    }
    return at;
}

/// A script that sets 200 Hz * (step + 1) at every step, at once.
const char* const c_stepFrequencies = "function OnStep(step)\n    SetFrequency(200 * (step + 1), { glide = 0 })\nend\n";

}

TEST(DissanovaScript, TheBindingTableIsValid)
{
    EXPECT_EQ(script::checkBindings(dissanova::bindings()), "");
    EXPECT_STREQ(dissanova::c_commands[dissanova::c_timerCommandBase].name, "SetTimer");
    EXPECT_STREQ(dissanova::c_commands[dissanova::c_timerCommandBase + 1].name, "StopTimer");
    EXPECT_STREQ(dissanova::c_hooks[dissanova::c_stepHook].name, "OnStep");
    EXPECT_STREQ(dissanova::c_hooks[dissanova::c_controlHook].name, "OnControl");
}

TEST(DissanovaPedal, AScriptThatSetsNothingIsASineAt440Hz)
{
    Rig rig("nothing");
    rig.useUser(1, "-- nothing\n");
    rig.activate();
    rig.run(9600);
    EXPECT_NEAR(static_cast<double>(rig.engine().carrierFrequency()), 440.0, 0.01);
    EXPECT_EQ(rig.engine().carrierShape(), 0.0f);
    EXPECT_EQ(rig.engine().carrierOffset(), 0.0f);
    EXPECT_EQ(rig.engine().carrierFamily(), CarrierFamily::Odd);
    EXPECT_TRUE(rig.engine().ring().preIsOpen());
    EXPECT_TRUE(rig.engine().ring().postIsOpen());
    EXPECT_EQ(rig.pedal().getScriptStatus(), 1.0f);
}

TEST(DissanovaPedal, ANewScriptStartsFromTheDefaultsWhateverTheLastOneSet)
{
    Rig rig("defaults");
    rig.useUser(1, "function OnStart()\n    SetFrequency(1500, { glide = 0 })\n    SetFamily(Family.Pulse)\n"
                   "    SetShape(80, { glide = 0 })\n    SetDCOffset(1, { glide = 0 })\n"
                   "    SetPreLowpass(500, { ripple = 3, glide = 0 })\nend\n");
    rig.activate();
    rig.run(9600);
    EXPECT_NEAR(static_cast<double>(rig.engine().carrierFrequency()), 1500.0, 0.1);
    EXPECT_EQ(rig.engine().carrierFamily(), CarrierFamily::Pulse);
    EXPECT_NEAR(static_cast<double>(rig.engine().carrierShape()), 0.8, 1e-5);
    EXPECT_NEAR(static_cast<double>(rig.engine().carrierOffset()), 1.0, 1e-6);
    EXPECT_FALSE(rig.engine().ring().preIsOpen());
    rig.useUser(2, "-- nothing\n");
    rig.run(rig.sample() + 9600);
    EXPECT_NEAR(static_cast<double>(rig.engine().carrierFrequency()), 440.0, 0.01);
    EXPECT_EQ(rig.engine().carrierFamily(), CarrierFamily::Odd);
    EXPECT_EQ(rig.engine().carrierShape(), 0.0f);
    EXPECT_EQ(rig.engine().carrierOffset(), 0.0f);
    EXPECT_TRUE(rig.engine().ring().preIsOpen());
}

TEST(DissanovaPedal, ASetInOnStartActsFromTheFirstProcessedBlockAfterTheLoad)
{
    Rig rig("onstart");
    rig.useUser(1, "function OnStart()\n    SetFamily(Family.Full)\n    SetShape(100, { glide = 0 })\nend\n");
    rig.activate();
    rig.run(128, 128);
    EXPECT_EQ(rig.engine().carrierFamily(), CarrierFamily::Full);
    EXPECT_EQ(rig.engine().carrierShape(), 1.0f) << "applied at the first block boundary, no lead";
}

TEST(DissanovaPedal, ValuesOutsideTheirRangeAreClampedAndSaidInTheLog)
{
    Rig rig("clamp");
    rig.useUser(1, "function OnStart()\n    SetDCOffset(7, { glide = 0 })\n    SetShape(-20, { glide = 0 })\n    "
                   "SetFrequency(0.001, { glide = 0 })\nend\n");
    rig.activate();
    rig.run(1280);
    EXPECT_EQ(rig.engine().carrierOffset(), 1.0f);
    EXPECT_EQ(rig.engine().carrierShape(), 0.0f);
    EXPECT_NEAR(static_cast<double>(rig.engine().carrierFrequencyNow()), 0.1, 1e-4);
    const std::string& log = rig.pedal().host().lastLog();
    EXPECT_NE(log.find("SetDCOffset: 'offset' = 7 is outside 0..1, clamped to 1"), std::string::npos) << log;
    EXPECT_NE(log.find("SetShape: 'percent' = -20 is outside 0..100, clamped to 0"), std::string::npos) << log;
    EXPECT_NE(log.find("SetFrequency: 'hz' = 0.001 is outside 0.1..12000, clamped to 0.1"), std::string::npos) << log;
}

TEST(DissanovaPedal, AShapeGlideIsLinear)
{
    Rig rig("shape-glide");
    rig.useUser(1, "function OnStart()\n    SetShape(100, { ms = 100, glide = 1 })\nend\n");
    rig.activate();
    const auto shape = rig.trace(9600, [](const DissanovaEngine& e) { return e.carrierShape(); });
    size_t start = 0;
    while (start < shape.size() && shape[start] == 0.0f)
    {
        ++start;
    }
    ASSERT_LT(start + 4800, shape.size());
    for (const size_t offset : {size_t{1200}, size_t{2400}, size_t{3600}, size_t{4800}})
    {
        EXPECT_NEAR(static_cast<double>(shape[start + offset - 1]), static_cast<double>(offset) / 4800.0, 2e-4)
            << offset;
    }
    EXPECT_EQ(shape.back(), 1.0f);
}

TEST(DissanovaPedal, ACommandDuringAGlideContinuesFromWhereTheFrequencyIs)
{
    Rig rig("glide-continues");
    // step 0 glides to 1600 Hz over a second, step 1 (3000 samples later, a few cents into it) glides to 100 Hz
    rig.useUser(1, "function OnStep(step)\n    if step == 0 then SetFrequency(1600, { ms = 1000, glide = 1 })\n"
                   "    elseif step == 1 then SetFrequency(100, { ms = 1000, glide = 1 }) end\nend\n");
    rig.activate();
    const uint64_t second = rig.dueOfTick(24);
    rig.run(second - 1);
    const double before = static_cast<double>(rig.engine().carrierFrequencyNow());
    EXPECT_GT(before, 441.0) << "the first glide is under way";
    EXPECT_LT(before, 1599.0);
    rig.run(second);
    const double after = static_cast<double>(rig.engine().carrierFrequencyNow());
    std::cout << "[ glide    ] frequency before the second command " << before << " Hz, after it " << after << " Hz\n";
    EXPECT_NEAR(cents(after, before), 0.0, 1.5) << "no jump: the new glide starts from the present frequency";
    rig.run(second + 48000 + 100);
    EXPECT_NEAR(cents(static_cast<double>(rig.engine().carrierFrequencyNow()), 100.0), 0.0, 0.5);
}

TEST(DissanovaPedal, AStepCommandActsOnTheSampleOfTheStepAndStepsKeepTheirDistance)
{
    Rig rig("step-timing");
    rig.useUser(1, c_stepFrequencies);
    rig.activate();
    const auto trace = rig.trace(rig.dueOfTick(0) + 3 * c_step + 200, pathFrequency);
    const auto at = changes(trace);
    ASSERT_GE(at.size(), 4u);
    EXPECT_EQ(at[0], rig.dueOfTick(0)) << "step 0 acts on the sample of the step, one lead after the first block";
    EXPECT_EQ(at[1] - at[0], c_step);
    EXPECT_EQ(at[2] - at[1], c_step);
    EXPECT_EQ(at[3] - at[2], c_step);
}

TEST(DissanovaPedal, TheClockSettingsActOnAScriptWithSteps)
{
    // the step length and the tempo change where the steps fall: 1/8 at 240 BPM is 6000 samples, 1/16 at 120 BPM too
    for (const auto& [tempo, step] : {std::pair{240.0f, 6.0f}, std::pair{120.0f, 7.0f}})
    {
        Rig rig("clock-" + std::to_string(static_cast<int>(tempo)) + "-" + std::to_string(static_cast<int>(step)));
        rig.pedal().setTempo(tempo);
        rig.pedal().setStep(step);
        rig.useUser(1, c_stepFrequencies);
        rig.activate();
        const auto at = changes(rig.trace(40000, pathFrequency));
        ASSERT_GE(at.size(), 3u) << tempo << " " << step;
        EXPECT_EQ(at[1] - at[0], 6000u) << tempo << " " << step;
        EXPECT_EQ(at[2] - at[1], 6000u);
    }
}

TEST(DissanovaPedal, ACommandThatComesAfterItsSampleIsCountedLateAndStillApplied)
{
    Rig rig("late", 0);    // the lead of the first block: 256 frames
    rig.setWorkerEvery(8); // the worker answers up to eight blocks after the event, four times the lead
    rig.useUser(1, c_stepFrequencies);
    rig.activate();
    rig.run(10 * c_step, 128);
    EXPECT_GT(rig.pedal().getLate(), 0.0f);
    EXPECT_GT(rig.engine().carrierFrequencyNow(), 200.0f) << "and it is applied anyway";
}

TEST(DissanovaPedal, NothingIsLateWhateverTheBlockSizeWhenTheWorkerAnswersAfterEveryBlock)
{
    for (const uint32_t block : {16u, 64u, 128u, 513u, 1024u})
    {
        Rig rig("lead-late-" + std::to_string(block), 0);
        rig.useUser(1, c_stepFrequencies);
        rig.activate();
        rig.run(20 * c_step, block);
        EXPECT_EQ(rig.pedal().getLate(), 0.0f) << "block " << block;
        EXPECT_GT(rig.engine().carrierFrequencyNow(), 200.0f) << "block " << block;
    }
}

TEST(DissanovaPedal, ABrokenFileKeepsThePreviousScriptAndSaysSo)
{
    Rig rig("broken");
    rig.useUser(1, "function OnStart()\n    SetFrequency(880, { glide = 0 })\nend\n");
    rig.activate();
    rig.run(9600);
    EXPECT_NEAR(static_cast<double>(rig.engine().carrierFrequencyNow()), 880.0, 0.1);
    rig.writeUser(1, "function OnStart(\n"); // a syntax error, saved while the script runs
    rig.run(rig.sample() + 3 * 48000);
    EXPECT_EQ(rig.pedal().getScriptStatus(), 3.0f) << "compile error";
    EXPECT_NEAR(static_cast<double>(rig.engine().carrierFrequencyNow()), 880.0, 0.1)
        << "the previous script keeps sounding";
}

TEST(DissanovaPedal, AControlMoveIsToldToTheScriptAndGetXReadsIt)
{
    Rig rig("control");
    rig.useUser(
        1, "function OnStart()\n    SetFrequency(100 + GetX(), { glide = 0 })\nend\n"
           "function OnControl(x, y)\n    SetFrequency(100 + x, { glide = 0 })\n    SetShape(y, { glide = 0 })\nend\n");
    rig.activate();
    rig.run(9600);
    EXPECT_NEAR(static_cast<double>(rig.engine().carrierFrequencyNow()), 156.0, 0.01) << "GetX() at the load: 56";
    rig.pedal().setX(80.0f);
    rig.pedal().setY(25.0f);
    rig.run(rig.sample() + 1280);
    EXPECT_NEAR(static_cast<double>(rig.engine().carrierFrequencyNow()), 180.0, 0.01);
    EXPECT_NEAR(static_cast<double>(rig.engine().carrierShape()), 0.25, 1e-6);
}

TEST(DissanovaPedal, GetStepRateFollowsTheTempoAndTheStep)
{
    Rig rig("steprate");
    rig.useUser(1, "function OnStart()\n    SetFrequency(GetStepRate(), { glide = 0 })\nend\n"
                   "function OnStep(step)\n    SetFrequency(GetStepRate(), { glide = 0 })\nend\n");
    rig.activate();
    rig.run(9600);
    EXPECT_NEAR(static_cast<double>(rig.engine().carrierFrequencyNow()), 16.0, 1e-5) << "240 bpm at 1/16";
    rig.pedal().setTempo(210.0f);
    rig.run(rig.sample() + 9600);
    EXPECT_NEAR(static_cast<double>(rig.engine().carrierFrequencyNow()), 14.0, 1e-5) << "210 bpm";
    rig.pedal().setStep(5.0f); // 1/4
    rig.run(rig.sample() + 48000);
    EXPECT_NEAR(static_cast<double>(rig.engine().carrierFrequencyNow()), 3.5, 1e-5) << "210 bpm at 1/4";
}

TEST(DissanovaPedal, ResetPhaseFromOnNewPitchGivesEveryNoteTheSamePhase)
{
    Rig rig("reset-phase");
    // 437.3 Hz: a carrier that is exactly zero at a sample only when it was reset (440 Hz is 11 / 1200 of a cycle per
    // sample and has exact zeros every 600 samples)
    rig.useUser(1, "function OnStart()\n    SetFrequency(437.3, { glide = 0 })\nend\n"
                   "function OnNewPitch(note, hz, pitch, periodicity, level)\n    ResetPhase()\nend\n");
    rig.setSignal(
        [](const uint64_t n)
        {
            // two notes of 220 Hz, a pause between them
            const bool sounding = (n >= 4800 && n < 24000) || (n >= 38400 && n < 57600);
            return sounding ? static_cast<float>(0.5 * std::sin(2.0 * c_pi * 220.0 * static_cast<double>(n) / 48000.0))
                            : 0.0f;
        });
    rig.activate();
    rig.record();
    rig.run(62000);
    // at a reset the carrier is at phase 0 (sine 0), so the product is 0 and the output is the dry part of Mix 100 %
    // only (-4e-8 of the input): an output below 1e-6 while the input sounds is a reset; the next sample is the carrier
    // at one sample of phase
    const auto& out = rig.output();
    const auto& in = rig.input();
    std::vector<size_t> resets;
    for (size_t n = 1; n + 1 < out.size(); ++n)
    {
        if (std::abs(in[n]) > 0.2f && std::abs(out[n]) < 1e-6f && std::abs(out[n - 1]) > 1e-4f)
        {
            resets.push_back(n);
        }
    }
    ASSERT_EQ(resets.size(), 2u) << "one reset for each of the two notes";
    EXPECT_GT(resets[0], 4800u);
    EXPECT_GT(resets[1], 38400u);
    // the sample after a reset: the carrier at one sample of phase times the input of that sample
    const double phase = 437.3 / 48000.0;
    const double carrier = std::sqrt(2.0) * static_cast<double>(c_carrierRms) * std::sin(2.0 * c_pi * phase);
    for (const size_t n : resets)
    {
        EXPECT_NEAR(static_cast<double>(out[n + 1]), carrier * static_cast<double>(in[n + 1]), 2e-4) << n;
    }
}

TEST(DissanovaPedal, TheCarrierFollowsThePlayedPitchWithinACent)
{
    Rig rig("follow");
    rig.useUser(
        1, "function OnNewPitch(note, hz, pitch, periodicity, level)\n    SetFrequency(2 * hz, { glide = 0 })\nend\n");
    rig.setSignal(
        [](const uint64_t n)
        { return static_cast<float>(0.5 * std::sin(2.0 * c_pi * 220.0 * static_cast<double>(n) / 48000.0)); });
    rig.activate();
    rig.run(48000);
    const double hz = static_cast<double>(rig.engine().carrierFrequencyNow());
    std::cout << "[ follow   ] a 220 Hz sine gives a carrier of " << hz << " Hz (" << cents(hz, 440.0) << " cent)\n";
    EXPECT_NEAR(cents(hz, 440.0), 0.0, 1.0);
}

TEST(DissanovaPedal, WithSyncTransportTheClockStopsAndRunsWithTheTransport)
{
    Rig rig("transport");
    rig.pedal().setSync(1.0f);
    rig.pedal().setHostTempo(240.0f);
    rig.pedal().setTransport(0.0f);
    rig.useUser(1, c_stepFrequencies);
    rig.activate();
    rig.run(5 * c_step);
    EXPECT_EQ(rig.engine().carrierFrequencyNow(), 440.0f) << "the transport has not rolled: no step";
    EXPECT_FALSE(rig.pedal().clock().running());
    rig.pedal().setTransport(1.0f);
    rig.run(rig.sample() + 5 * c_step);
    EXPECT_TRUE(rig.pedal().clock().running());
    EXPECT_GT(rig.engine().carrierFrequencyNow(), 200.0f) << "steps while the transport rolls";
    rig.pedal().setTransport(0.0f);
    rig.run(rig.sample() + 128);
    const float held = rig.engine().carrierFrequencyNow();
    rig.run(rig.sample() + 5 * c_step);
    EXPECT_EQ(rig.engine().carrierFrequencyNow(), held) << "and none after it stops";
}

TEST(DissanovaPedal, AMoveOfXAndYIsToldAtMostOncePerBlockAndOnlyOnAChange)
{
    Rig rig("control-count");
    rig.useUser(1, "local count = 0\nfunction OnControl(x, y)\n    count = count + 1\n    SetFrequency(100 + count, { "
                   "glide = 0 })\nend\n");
    rig.activate();
    rig.run(4800);
    EXPECT_NEAR(static_cast<double>(rig.engine().carrierFrequencyNow()), 440.0, 0.01) << "no move, no call";
    rig.pedal().setX(10.0f);
    rig.pedal().setY(20.0f);
    rig.run(rig.sample() + 1280);
    EXPECT_NEAR(static_cast<double>(rig.engine().carrierFrequencyNow()), 101.0, 0.01)
        << "two moves in one block: one call";
    rig.run(rig.sample() + 1280);
    EXPECT_NEAR(static_cast<double>(rig.engine().carrierFrequencyNow()), 101.0, 0.01) << "and none without a change";
}


namespace
{

/// A rig with a factory script of the Script port selected, X and Y set, a 220 Hz note that starts at 0.1 s as input.
class FactoryRig : public Rig
{
  public:
    FactoryRig(const std::string& name, const float script, const float x, const float y)
        : Rig(name)
    {
        pedal().setScript(script);
        pedal().setX(x);
        pedal().setY(y);
        setSignal(
            [](const uint64_t n)
            {
                return n < 4800
                           ? 0.0f
                           : static_cast<float>(0.5 * std::sin(2.0 * c_pi * 220.0 * static_cast<double>(n) / 48000.0));
            });
        activate();
    }
};

constexpr float c_classic{0.0f};
constexpr float c_hop{1.0f};
constexpr float c_interval{2.0f};
constexpr float c_follow{3.0f};
constexpr float c_breath{4.0f};
constexpr float c_texture{5.0f};
constexpr float c_siren{6.0f};
constexpr float c_dive{7.0f};
constexpr float c_gate{8.0f};

double pitchHz(const double note)
{
    return 440.0 * std::pow(2.0, (note - 69.0) / 12.0);
}

/// True if hz is within `tolerance` cents of a frequency of the list.
bool isOneOf(const double hz, const std::vector<double>& list, const double tolerance)
{
    for (const double candidate : list)
    {
        if (std::abs(cents(hz, candidate)) <= tolerance)
        {
            return true;
        }
    }
    return false;
}

}

TEST(DissanovaFactory, EveryScriptLoadsAndTheSevenOthersChangeTheSoundOfTheDefaults)
{
    for (float script = 0.0f; script < 9.0f; script += 1.0f)
    {
        FactoryRig rig("every-" + std::to_string(static_cast<int>(script)), script, 56.0f, 50.0f);
        bool changed = false;
        for (int block = 0; block < 600; ++block)
        {
            rig.run(rig.sample() + 128);
            changed = changed ||
                      std::abs(cents(static_cast<double>(rig.engine().carrierFrequencyNow()), 440.0)) > 1.0 ||
                      rig.engine().carrierFamily() != CarrierFamily::Odd || rig.engine().carrierShape() != 0.0f ||
                      rig.engine().carrierOffset() != 0.0f;
        }
        EXPECT_EQ(rig.pedal().getScriptStatus(), 1.0f) << "script " << script;
        EXPECT_TRUE(changed) << "script " << script << " did not change the carrier within 1.6 s of steps and a note";
    }
}

TEST(DissanovaFactory, IntervalRunsAtTheRatioTimesThePlayedPitchWithinACent)
{
    const std::array<double, 8> ratios{0.5, 1.0, 1.5, 2.0, 2.5, 3.0, 4.0, 5.0};
    for (size_t zone = 0; zone < ratios.size(); ++zone)
    {
        const float x = (static_cast<float>(zone) + 0.5f) * 12.5f; // the middle of the zone
        FactoryRig rig("interval-" + std::to_string(zone), c_interval, x, 0.0f);
        rig.run(48000);
        const double hz = static_cast<double>(rig.engine().carrierFrequencyNow());
        std::cout << "[ interval ] X " << x << ": ratio " << ratios[zone] << ", carrier " << hz << " Hz ("
                  << cents(hz, 220.0 * ratios[zone]) << " cent)\n";
        EXPECT_NEAR(cents(hz, 220.0 * ratios[zone]), 0.0, 1.0) << ratios[zone];
    }
}

TEST(DissanovaFactory, PentatonicFollowVisitsOnlyThePentatonicDegreesAboveThePlayedNote)
{
    FactoryRig rig("follow-degrees", c_follow, 1.0f, 0.0f); // X 1: the glide ends well before the next step
    const std::vector<int> degrees{0, 3, 5, 7, 10, 12};
    std::vector<double> allowed;
    for (const int degree : degrees)
    {
        allowed.push_back(pitchHz(57.0 + degree)); // the played 220 Hz is A3, note 57
    }
    std::vector<bool> seen(degrees.size(), false);
    // from the step after the note was heard (the first 200 ms) on, sampled at the end of each step
    for (uint64_t k = 4; k < 40; ++k)
    {
        rig.run(rig.dueOfTick(24 * (k + 1)) - 1);
        const double hz = static_cast<double>(rig.engine().carrierFrequencyNow());
        EXPECT_TRUE(isOneOf(hz, allowed, 1.0)) << "step " << k << ": " << hz << " Hz";
        for (size_t i = 0; i < degrees.size(); ++i)
        {
            seen[i] = seen[i] || std::abs(cents(hz, allowed[i])) <= 1.0;
        }
    }
    for (size_t i = 0; i < degrees.size(); ++i)
    {
        EXPECT_TRUE(seen[i]) << "degree " << degrees[i] << " was never visited";
    }
}

TEST(DissanovaFactory, PentatonicHopLandsOnTheNotesOfThePentatonicScaleOverThreeOctaves)
{
    FactoryRig rig("hop-notes", c_hop, 1.0f, 0.0f);
    std::vector<double> allowed;
    for (const int octave : {0, 1, 2})
    {
        for (const int degree : {0, 3, 5, 7, 10})
        {
            allowed.push_back(pitchHz(45.0 + 12 * octave + degree));
        }
    }
    std::vector<double> visited;
    for (uint64_t k = 0; k < 60; ++k)
    {
        rig.run(rig.dueOfTick(24 * (k + 1)) - 1);
        const double hz = static_cast<double>(rig.engine().carrierFrequencyNow());
        EXPECT_TRUE(isOneOf(hz, allowed, 1.0)) << "step " << k << ": " << hz << " Hz";
        visited.push_back(hz);
    }
    std::sort(visited.begin(), visited.end());
    visited.erase(std::unique(visited.begin(), visited.end(),
                              [](const double a, const double b) { return std::abs(cents(a, b)) < 1.0; }),
                  visited.end());
    EXPECT_GE(visited.size(), 8u) << "a random walk over 15 notes visits many of them in 60 steps";
}

TEST(DissanovaFactory, TextureMovesToTheNextFamilyOnEveryStep)
{
    FactoryRig rig("texture", c_texture, 20.0f, 30.0f);
    const std::array<CarrierFamily, 4> order{CarrierFamily::Odd, CarrierFamily::Full, CarrierFamily::Pulse,
                                             CarrierFamily::Noise};
    for (uint64_t k = 0; k < 12; ++k)
    {
        rig.run(rig.dueOfTick(24 * k) + 100);
        EXPECT_EQ(rig.engine().carrierFamily(), order[k % 4]) << "step " << k;
    }
    EXPECT_NEAR(static_cast<double>(rig.engine().carrierShape()), 0.3, 1e-5) << "Y is the shape";
}

TEST(DissanovaFactory, SirenSwingsBetweenTheLowNoteAndTheHighOneByTheRangeOfY)
{
    for (const auto& [y, octaves] : {std::pair{0.0f, 0.5}, std::pair{100.0f, 5.0}})
    {
        FactoryRig rig("siren-" + std::to_string(static_cast<int>(y)), c_siren, 100.0f, y);
        for (uint64_t k = 0; k < 6; ++k)
        {
            // a glide of the whole step ends as the next step begins: the target of step k is reached at its end
            rig.run(rig.dueOfTick(24 * (k + 1)) - 1);
            const double expected = 110.0 * (k % 2 == 0 ? 1.0 : std::pow(2.0, octaves));
            const double hz = static_cast<double>(rig.engine().carrierFrequencyNow());
            EXPECT_NEAR(cents(hz, expected), 0.0, 3.0) << "Y " << y << " step " << k << ": " << hz << " Hz";
        }
    }
}

TEST(DissanovaFactory, DiveStartsAboveThePlayedPitchByYAndReachesItInTheTimeOfX)
{
    // Y 50 is an octave and a half above (3 octaves * 50 %; not 440 Hz, which the carrier has before any note), X 40 is
    // 50 ms * 40^0.4 = 218.9 ms
    FactoryRig rig("dive", c_dive, 40.0f, 50.0f);
    const double diveSamples = 50.0 * std::pow(40.0, 0.4) * 48.0;
    const auto trace = rig.trace(30000, pathFrequency);
    size_t top = 0;
    for (size_t i = 0; i < trace.size(); ++i)
    {
        if (trace[i] > trace[top])
        {
            top = i;
        }
    }
    const double start = static_cast<double>(trace[top]);
    const double expectedStart = 220.0 * std::pow(2.0, 1.5);
    std::cout << "[ dive     ] starts at " << start << " Hz for a played 220 Hz (" << cents(start, expectedStart)
              << " cent from an octave and a half)\n";
    EXPECT_NEAR(cents(start, expectedStart), 0.0, 1.0);
    // halfway through the dive the carrier is three quarters of an octave above the pitch (linear in semitones), at its
    // end on it
    const auto halfway = static_cast<size_t>(static_cast<double>(top) + diveSamples / 2.0);
    const auto end = static_cast<size_t>(static_cast<double>(top) + diveSamples);
    EXPECT_NEAR(cents(static_cast<double>(trace[halfway]), 220.0 * std::pow(2.0, 0.75)), 0.0, 3.0);
    EXPECT_NEAR(cents(static_cast<double>(trace[end + 2]), 220.0), 0.0, 1.5);
    EXPECT_NEAR(cents(static_cast<double>(trace.back()), 220.0), 0.0, 1.5) << "and it stays";
}

TEST(DissanovaFactory, NoiseBreathStartsAsNoiseAndSettlesIntoTheTone)
{
    // Y 60: the note starts at 60 % noise; X 40: it settles in 50 ms * 60^0.4 = 258 ms
    FactoryRig rig("breath", c_breath, 40.0f, 60.0f);
    EXPECT_EQ(rig.engine().carrierFamily(), CarrierFamily::Odd) << "before the script is loaded";
    const auto shape = rig.trace(30000, [](const DissanovaEngine& e) { return e.carrierShape(); });
    EXPECT_EQ(rig.engine().carrierFamily(), CarrierFamily::Noise);
    size_t top = 0;
    for (size_t i = 0; i < shape.size(); ++i)
    {
        if (shape[i] > shape[top])
        {
            top = i;
        }
    }
    EXPECT_NEAR(static_cast<double>(shape[top]), 0.6, 0.002) << "starts at the amount of Y";
    const double settle = 50.0 * std::pow(60.0, 0.4) * 48.0;
    EXPECT_NEAR(static_cast<double>(shape[static_cast<size_t>(static_cast<double>(top) + settle / 2.0)]), 0.3, 0.01)
        << "linear";
    EXPECT_EQ(shape[static_cast<size_t>(static_cast<double>(top) + settle) + 4], 0.0f) << "settled into the tone";
    EXPECT_EQ(shape.back(), 0.0f);
}

TEST(DissanovaFactory, TheOtherFamiliesAndTheGateScriptStartFromTheirOwnFamily)
{
    FactoryRig rig("gate-state", c_gate, 55.0f, 30.0f);
    rig.run(9600);
    EXPECT_EQ(rig.engine().carrierFamily(), CarrierFamily::Pulse);
    EXPECT_EQ(rig.engine().carrierOffset(), 1.0f);
    EXPECT_NEAR(static_cast<double>(rig.engine().carrierFrequencyNow()), 8.0, 0.01)
        << "X 55: 2 steps at 16 steps per second";
    EXPECT_NEAR(static_cast<double>(rig.engine().carrierShape()), 0.3, 1e-5);
    FactoryRig classic("classic-state", c_classic, 56.0f, 0.0f);
    classic.run(9600);
    EXPECT_EQ(classic.engine().carrierFamily(), CarrierFamily::Odd);
}

}
