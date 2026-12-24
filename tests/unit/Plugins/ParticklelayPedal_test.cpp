// Particklelay as a plugin: the pedal driven the way the LV2 adapter and the host drive it (blocks, the host's worker
// run after every block), with the plugin's own script and scripts written for the test. The engine (guard, fades, pan,
// lifecycle) has its own tests in tests/unit/Delays/ParticleDelay_test.cpp.
//
// A request goes out at the start of a block, the worker answers after that block, and the answer is applied at the
// start of the next one, so a particle starts a block after its tap has finished; the tests run in blocks of 128.

#include <gtest/gtest.h>

#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstdint>
#include <filesystem>
#include <fstream>
#include <functional>
#include <memory>
#include <string>
#include <unistd.h>
#include <vector>

#include "dsp/Numbers/Approximation.h"
#include "lv2/PedalServices.h"
#include "plugins/particklelay/ParticklelayPedal.h"
#include "tests/unit/TestHelpers.h"

namespace jp::test
{

namespace fs = std::filesystem;

namespace
{

constexpr float c_rate{48000.0f};
constexpr uint32_t c_block{128};
/// The gains of the engine at the centre by its polynomials (0.70710678 exactly).
const float c_centre = Approximation::remezCosP4<Approximation::DomainMinusOneToOne>(0.5f);
const float c_centreRight = Approximation::remezSinP3<Approximation::DomainMinusOneToOne>(0.5f);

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

/// A pedal with the plugin's scripts folder and a user folder of its own; run() does what the host does, the pedal's
/// work() (the worker thread) after every block.
class Rig
{
  public:
    explicit Rig(const std::string& name)
        : m_folder(fs::current_path() / "particklelay-test" / (name + "-" + std::to_string(::getpid())))
        , m_pedal(std::make_unique<ParticklelayPedal>())
    {
        fs::remove_all(m_folder);
        fs::create_directories(m_folder / "user");
        m_pedal->setScriptDirectories(std::string(JP_SOURCE_DIR) + "/plugins/particklelay/scripts",
                                      (m_folder / "user").string());
        m_scheduler.setSchedule(&m_worker.schedule);
        m_pedal->setWorkScheduler(m_scheduler);
        m_pedal->setSampleRate(c_rate);
        m_pedal->setDry(0.0f);
        m_pedal->setWet(100.0f);
    }

    ~Rig()
    {
        m_pedal.reset();
        fs::remove_all(m_folder);
    }

    Rig(const Rig&) = delete;
    Rig& operator=(const Rig&) = delete;

    ParticklelayPedal& pedal()
    {
        return *m_pedal;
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

    /// The script of a user slot, selected (and loaded when the pedal is active).
    void useUser(const int slot, const std::string& text)
    {
        writeUser(slot, text);
        m_pedal->setScript(static_cast<float>(7 + slot));
    }

    void activate()
    {
        m_pedal->reset();
    }

    void setSignal(std::function<float(uint64_t)> signal)
    {
        m_signal = std::move(signal);
    }

    void record()
    {
        m_recording = true;
    }

    [[nodiscard]] const std::vector<float>& left() const
    {
        return m_left;
    }

    [[nodiscard]] const std::vector<float>& right() const
    {
        return m_right;
    }

    /// Runs up to the sample `until` in blocks of c_block.
    void run(const uint64_t until)
    {
        std::vector<float> in(c_block);
        std::vector<float> left(c_block);
        std::vector<float> right(c_block);
        while (m_sample < until)
        {
            const auto n = static_cast<uint32_t>(std::min<uint64_t>(c_block, until - m_sample));
            for (uint32_t k = 0; k < n; ++k)
            {
                in[k] = m_signal ? m_signal(m_sample + k) : 0.0f;
            }
            const float* inputs[1] = {in.data()};
            float* outputs[2] = {left.data(), right.data()};
            m_pedal->process(inputs, outputs, n);
            if (m_recording)
            {
                m_left.insert(m_left.end(), left.begin(), left.begin() + n);
                m_right.insert(m_right.end(), right.begin(), right.begin() + n);
            }
            WorkResponder responder(nullptr, nullptr);
            m_pedal->work(nullptr, 0, responder);
            m_sample += n;
        }
    }

    /// Runs for a time in seconds from now.
    void runSeconds(const double seconds)
    {
        run(m_sample + static_cast<uint64_t>(seconds * static_cast<double>(c_rate)));
    }

    [[nodiscard]] uint64_t sample() const
    {
        return m_sample;
    }

  private:
    fs::path m_folder;
    std::unique_ptr<ParticklelayPedal> m_pedal;
    WorkerStub m_worker;
    WorkScheduler m_scheduler;
    std::function<float(uint64_t)> m_signal;
    std::vector<float> m_left;
    std::vector<float> m_right;
    bool m_recording{false};
    uint64_t m_sample{0};
    int m_edits{0};
};

/// One particle on every tap with a fixed arrangement: distance in seconds, a life that outlasts the tests.
std::string fixedParticles(const std::string& fields = "distance = 0.1, life = 30, fadeIn = 0.01, fadeOut = 0.01")
{
    return "function assignNextTap(tap) SetTap(tap, {" + fields + "}) end\n";
}

float peak(const std::vector<float>& x, const size_t from, const size_t to)
{
    float result = 0.0f;
    for (size_t i = from; i < std::min(to, x.size()); ++i)
    {
        result = std::max(result, std::abs(x[i]));
    }
    return result;
}

double rms(const std::vector<float>& x, const size_t from, const size_t to)
{
    double sum = 0.0;
    for (size_t i = from; i < to; ++i)
    {
        sum += static_cast<double>(x[i]) * static_cast<double>(x[i]);
    }
    return std::sqrt(sum / static_cast<double>(to - from));
}
}

TEST(ParticklelayPedal, TheDefaultScriptPutsAParticleOnEveryTap)
{
    Rig rig("default");
    rig.pedal().setTaps(16.0f);
    rig.activate();
    rig.runSeconds(1.0);
    EXPECT_EQ(rig.pedal().engine().playingCount(), 16u);
    EXPECT_FLOAT_EQ(rig.pedal().getScriptStatus(), 1.0f) << "ok";
    EXPECT_EQ(rig.pedal().ignoredCommands(), 0u);
}

TEST(ParticklelayPedal, AParticleArrivesAtItsDistanceAndIsLouderThanNothing)
{
    Rig rig("arrival");
    rig.useUser(1, fixedParticles());
    rig.pedal().setTaps(1.0f);
    rig.activate();
    rig.setSignal([](const uint64_t n) { return n == 20000 ? 1.0f : 0.0f; });
    rig.record();
    rig.runSeconds(1.0);
    const auto& left = rig.left();
    size_t arrival = 0;
    float best = 0.0f;
    for (size_t n = 0; n < left.size(); ++n)
    {
        if (std::abs(left[n]) > best)
        {
            best = std::abs(left[n]);
            arrival = n;
        }
    }
    EXPECT_EQ(arrival, 20000u + 4800u);
    EXPECT_NEAR(best, c_centre, 1.0e-4f);
    EXPECT_NEAR(std::abs(rig.right()[arrival]), c_centreRight, 1.0e-4f);
}

TEST(ParticklelayPedal, DryAndWetAreIndependentLevels)
{
    for (const auto& [dry, wet] : {std::pair<float, float>{100.0f, 0.0f}, {0.0f, 0.0f}, {50.0f, 0.0f}})
    {
        Rig rig("drywet");
        rig.useUser(1, fixedParticles());
        rig.pedal().setTaps(1.0f);
        rig.pedal().setDry(dry);
        rig.pedal().setWet(wet);
        rig.activate();
        rig.setSignal([](const uint64_t n)
                      { return 0.5f * static_cast<float>(std::sin(0.05 * static_cast<double>(n))); });
        rig.record();
        rig.runSeconds(0.5);
        for (size_t n = 8000; n < 24000; ++n)
        {
            const float input = 0.5f * static_cast<float>(std::sin(0.05 * static_cast<double>(n)));
            ASSERT_NEAR(rig.left()[n], dry / 100.0f * input, 1.0e-6f) << "dry " << dry << " sample " << n;
            ASSERT_NEAR(rig.right()[n], dry / 100.0f * input, 1.0e-6f);
        }
    }
}

TEST(ParticklelayPedal, TheWetIsDividedByTheSquareRootOfTheTaps)
{
    std::vector<double> levels;
    for (const float taps : {1.0f, 4.0f, 16.0f})
    {
        Rig rig("scaling");
        rig.useUser(1, fixedParticles());
        rig.pedal().setTaps(taps);
        rig.activate();
        rig.setSignal([](const uint64_t) { return 1.0f; });
        rig.record();
        rig.runSeconds(1.0);
        levels.push_back(static_cast<double>(rig.left()[40000]));
    }
    // identical particles add in amplitude: taps * c / sqrt(taps)
    EXPECT_NEAR(levels[0], static_cast<double>(c_centre), 1.0e-4);
    EXPECT_NEAR(levels[1] / levels[0], 2.0, 1.0e-3);
    EXPECT_NEAR(levels[2] / levels[0], 4.0, 1.0e-3);
}

TEST(ParticklelayPedal, AScriptWithoutTheHookIsNeverAskedAndKeepsWhatItSaidAtTheStart)
{
    Rig rig("nohook");
    rig.useUser(1, "for tap = 0, 3 do SetTap(tap, {distance = 0.1, life = 30}) end\n");
    rig.pedal().setTaps(8.0f);
    rig.activate();
    rig.runSeconds(1.0);
    EXPECT_EQ(rig.pedal().engine().playingCount(), 4u);
    for (size_t tap = 4; tap < 8; ++tap)
    {
        EXPECT_EQ(rig.pedal().engine().state(tap), ParticleDelay::State::Pending) << tap;
    }
    EXPECT_EQ(rig.pedal().host().droppedEvents(), 0u);
}

TEST(ParticklelayPedal, AnAnswerForATapThatDoesNotWaitOrIsAboveTapsIsIgnoredAndCounted)
{
    Rig rig("ignored");
    rig.useUser(1, "function OnStart()\n"
                   "  SetTap(0, {life = 30})\n"
                   "  SetTap(0, {life = 30, distance = 5})\n"
                   "  SetTap(5, {life = 30})\n"
                   "end\n");
    rig.pedal().setTaps(2.0f);
    rig.activate();
    rig.runSeconds(0.2);
    EXPECT_EQ(rig.pedal().ignoredCommands(), 2u);
    EXPECT_EQ(rig.pedal().engine().state(0), ParticleDelay::State::Playing);
    EXPECT_NEAR(rig.pedal().engine().distance(0), 0.5 * static_cast<double>(c_rate), 1.0)
        << "the first answer is the one that counts";
}

TEST(ParticklelayPedal, TheHookGetsTheLastParticlesPlaceAndTheCycle)
{
    Rig rig("cycle");
    rig.useUser(1, "function assignNextTap(tap, cycle, time, distance, rate, pan, x, y)\n"
                   "  SetTap(tap, {distance = distance + 0.1, life = 0.25, rate = 1, pan = -0.5, panEnd = 0.5})\n"
                   "end\n");
    rig.pedal().setTaps(1.0f);
    rig.activate();
    rig.runSeconds(2.0);
    const uint32_t cycles = rig.pedal().cycle(0);
    EXPECT_GE(cycles, 5u);
    ASSERT_EQ(rig.pedal().engine().state(0), ParticleDelay::State::Playing);
    EXPECT_NEAR(rig.pedal().engine().distance(0) / static_cast<double>(c_rate), 0.1 * cycles, 0.01)
        << "each particle starts 0.1 s further out than the one before";
}

TEST(ParticklelayPedal, ANewScriptReplacesTheParticlesThatStillPlayAtOnce)
{
    Rig rig("takeoverlong");
    rig.useUser(1,
                "function assignNextTap(tap) SetTap(tap, {distance = 0.1, life = 30, fadeIn = 0.001, pan = -1}) end\n");
    rig.pedal().setTaps(4.0f);
    rig.activate();
    rig.setSignal([](const uint64_t n) { return 0.3f * static_cast<float>(std::sin(0.03 * static_cast<double>(n))); });
    rig.runSeconds(1.0);
    EXPECT_EQ(rig.pedal().engine().playingCount(), 4u);
    rig.useUser(2,
                "function assignNextTap(tap) SetTap(tap, {distance = 0.2, life = 30, fadeIn = 0.001, pan = 1}) end\n");
    rig.record();
    rig.runSeconds(0.1);
    EXPECT_EQ(rig.pedal().engine().playingCount(), 4u);
    for (size_t tap = 0; tap < 4; ++tap)
    {
        EXPECT_NEAR(rig.pedal().engine().distance(tap), 0.2 * static_cast<double>(c_rate), 100.0) << tap;
    }
    // the second 50 ms hold only the new particles: nothing on the left but what the cosine polynomial leaves at the
    // hard right pan (6e-4 of the particle, 3.6e-4 here), where an old particle would give about 0.1
    EXPECT_LT(peak(rig.left(), 2400, rig.left().size()), 2.0e-3f);
    EXPECT_GT(peak(rig.right(), 2400, rig.right().size()), 0.1f);
}

TEST(ParticklelayPedal, AnAnswerThatArrivesDuringTheFadeOfTheOldParticleIsKept)
{
    Rig rig("takeoverstart");
    rig.useUser(1, "function assignNextTap(tap) SetTap(tap, {distance = 0.1, life = 30}) end\n");
    rig.pedal().setTaps(4.0f);
    rig.activate();
    rig.runSeconds(0.5);
    // a script that places its particles in OnStart and has no hook: its answers meet the old particles
    rig.useUser(2, "function OnStart() for tap = 0, 3 do SetTap(tap, {distance = 0.3, life = 30}) end end\n");
    rig.runSeconds(0.3);
    EXPECT_EQ(rig.pedal().ignoredCommands(), 0u);
    EXPECT_EQ(rig.pedal().engine().playingCount(), 4u);
    for (size_t tap = 0; tap < 4; ++tap)
    {
        EXPECT_NEAR(rig.pedal().engine().distance(tap), 0.3 * static_cast<double>(c_rate), 100.0) << tap;
    }
}

TEST(ParticklelayPedal, AnAnswerKeptForATapThatWasLoweredIsNotUsedWhenTheTapComesBack)
{
    Rig rig("lowered");
    rig.useUser(1, "function assignNextTap(tap) SetTap(tap, {distance = 0.1, life = 30}) end\n");
    rig.pedal().setTaps(4.0f);
    rig.activate();
    rig.runSeconds(0.5);
    rig.useUser(2, "function OnStart() SetTap(3, {distance = 0.3, life = 30}) end\n"
                   "function assignNextTap(tap) SetTap(tap, {distance = 0.2, life = 30}) end\n");
    for (int guard = 0; guard < 100 && !rig.pedal().engine().restarting(3); ++guard)
    {
        rig.run(rig.sample() + c_block);
    }
    ASSERT_TRUE(rig.pedal().engine().restarting(3)) << "the take-over did not come";
    rig.pedal().setTaps(2.0f);
    rig.runSeconds(0.5);
    rig.pedal().setTaps(4.0f);
    rig.runSeconds(0.5);
    ASSERT_EQ(rig.pedal().engine().state(3), ParticleDelay::State::Playing);
    EXPECT_NEAR(rig.pedal().engine().distance(3), 0.2 * static_cast<double>(c_rate), 100.0);
}

TEST(ParticklelayPedal, AScriptThatTakesOverAsksEveryWaitingTapAgainAndCountsFromZero)
{
    Rig rig("takeover");
    rig.useUser(1, "function assignNextTap(tap) end\n");
    rig.pedal().setTaps(6.0f);
    rig.activate();
    rig.runSeconds(0.3);
    EXPECT_EQ(rig.pedal().engine().playingCount(), 0u);
    rig.useUser(2, fixedParticles());
    rig.runSeconds(0.3);
    EXPECT_EQ(rig.pedal().engine().playingCount(), 6u);
    for (size_t tap = 0; tap < 6; ++tap)
    {
        EXPECT_EQ(rig.pedal().cycle(tap), 1u) << tap;
    }
}

TEST(ParticklelayPedal, ATapThatWasNotAnsweredIsAskedAgainAfterHalfASecond)
{
    Rig rig("retry");
    rig.useUser(1, "local seen = {}\n"
                   "function assignNextTap(tap)\n"
                   "  if seen[tap] then SetTap(tap, {life = 30}) else seen[tap] = true end\n"
                   "end\n");
    rig.pedal().setTaps(1.0f);
    rig.activate();
    rig.runSeconds(0.4);
    EXPECT_EQ(rig.pedal().engine().state(0), ParticleDelay::State::Pending);
    rig.runSeconds(0.3);
    EXPECT_EQ(rig.pedal().engine().state(0), ParticleDelay::State::Playing);
}

TEST(ParticklelayPedal, ATapThatTheScriptFailedOnIsAskedAgainToo)
{
    Rig rig("failing");
    rig.useUser(1, "local calls = 0\n"
                   "function assignNextTap(tap)\n"
                   "  calls = calls + 1\n"
                   "  if calls == 1 then error('once') end\n"
                   "  SetTap(tap, {life = 30})\n"
                   "end\n");
    rig.pedal().setTaps(1.0f);
    rig.activate();
    rig.runSeconds(0.3);
    EXPECT_EQ(rig.pedal().engine().state(0), ParticleDelay::State::Pending);
    rig.runSeconds(0.5);
    EXPECT_EQ(rig.pedal().engine().state(0), ParticleDelay::State::Playing);
}

TEST(ParticklelayPedal, LoweringTapsFadesTheOnesAboveOutAndRaisingStartsThem)
{
    Rig rig("taps");
    rig.useUser(1, fixedParticles());
    rig.pedal().setTaps(16.0f);
    rig.activate();
    rig.runSeconds(0.5);
    EXPECT_EQ(rig.pedal().engine().playingCount(), 16u);
    rig.pedal().setTaps(4.0f);
    rig.runSeconds(0.1);
    EXPECT_EQ(rig.pedal().engine().playingCount(), 4u);
    for (size_t tap = 4; tap < 16; ++tap)
    {
        EXPECT_EQ(rig.pedal().engine().state(tap), ParticleDelay::State::Inactive) << tap;
    }
    EXPECT_EQ(rig.pedal().ignoredCommands(), 0u);
    rig.pedal().setTaps(10.0f);
    rig.runSeconds(0.1);
    EXPECT_EQ(rig.pedal().engine().playingCount(), 10u);
}

TEST(ParticklelayPedal, ResetEmptiesTheLineAndAsksAgain)
{
    Rig rig("reset");
    rig.useUser(1, fixedParticles());
    rig.pedal().setTaps(4.0f);
    rig.activate();
    rig.setSignal([](const uint64_t) { return 0.5f; });
    rig.runSeconds(0.5);
    EXPECT_EQ(rig.pedal().cycle(0), 1u);
    rig.setSignal({});
    rig.activate();
    EXPECT_EQ(rig.pedal().engine().playingCount(), 0u);
    EXPECT_EQ(rig.pedal().cycle(0), 0u);
    rig.record();
    rig.runSeconds(0.5);
    EXPECT_EQ(peak(rig.left(), 0, rig.left().size()), 0.0f) << "nothing of the old line";
    EXPECT_EQ(rig.pedal().engine().playingCount(), 4u);
}

TEST(ParticklelayPedal, TheFiltersActOnTheWetOnly)
{
    const auto levelOf = [](const double hz, const float lowpass, const float highpass, const float dry)
    {
        Rig rig("filters");
        rig.useUser(1, fixedParticles("distance = 0.05, life = 30, fadeIn = 0.01, fadeOut = 0.01, pan = -1"));
        rig.pedal().setTaps(1.0f);
        rig.pedal().setLowpass(lowpass);
        rig.pedal().setHighpass(highpass);
        rig.pedal().setDry(dry);
        rig.activate();
        rig.setSignal(
            [hz](const uint64_t n)
            { return 0.5f * static_cast<float>(std::sin(2.0 * c_pi * hz * static_cast<double>(n) / 48000.0)); });
        rig.record();
        rig.runSeconds(1.0);
        return rms(rig.left(), 30000, 46000);
    };
    const double open = levelOf(1000.0, 20000.0f, 20.0f, 0.0f);
    EXPECT_GT(open, 0.3);
    EXPECT_LT(levelOf(10000.0, 500.0f, 20.0f, 0.0f) / levelOf(10000.0, 20000.0f, 20.0f, 0.0f), 0.01)
        << "a lowpass at 500 Hz takes a 10 kHz tone down by 24 dB at 12 dB per octave or more";
    EXPECT_GT(levelOf(100.0, 500.0f, 20.0f, 0.0f) / levelOf(100.0, 20000.0f, 20.0f, 0.0f), 0.97);
    EXPECT_LT(levelOf(100.0, 20000.0f, 2000.0f, 0.0f) / levelOf(100.0, 20000.0f, 20.0f, 0.0f), 0.01);
    EXPECT_GT(levelOf(10000.0, 20000.0f, 2000.0f, 0.0f) / levelOf(10000.0, 20000.0f, 20.0f, 0.0f), 0.97);
    // the dry path does not go through them: at Wet 100 the particle is filtered away, the dry sine stays
    EXPECT_GT(levelOf(100.0, 20000.0f, 2000.0f, 100.0f), 0.3);
}

TEST(ParticklelayPedal, TheSilenceGateHoldsForTheLengthOfTheLine)
{
    const ParticklelayPedal pedal;
    EXPECT_NEAR(pedal.silenceTail(), 16.1f, 1.0e-6f);
}

TEST(ParticklelayPedal, TheLineIsSixteenSeconds)
{
    const ParticklelayPedal pedal;
    EXPECT_EQ(pedal.engine().maxDelay(), 16u * 48000u);
}

TEST(ParticklelayPedal, XAndYReachTheScript)
{
    Rig rig("knobs");
    rig.useUser(1, "function assignNextTap(tap, cycle, time, distance, rate, pan, x, y)\n"
                   "  SetTap(tap, {distance = 0.01 + x / 1000 + GetY() / 100000, life = 30, level = GetTaps() / 64})\n"
                   "end\n");
    rig.pedal().setTaps(3.0f);
    rig.pedal().setX(40.0f);
    rig.pedal().setY(20.0f);
    rig.activate();
    rig.runSeconds(0.3);
    EXPECT_NEAR(rig.pedal().engine().distance(0) / static_cast<double>(c_rate), 0.01 + 0.04 + 0.0002, 1.0e-4);
}

TEST(ParticklelayPedal, WithoutAScriptTheOutputIsTheDryInput)
{
    Rig rig("missing");
    rig.pedal().setScript(10.0f); // user-3 does not exist
    rig.pedal().setTaps(4.0f);
    rig.pedal().setDry(100.0f);
    rig.pedal().setWet(100.0f);
    rig.activate();
    rig.setSignal([](const uint64_t n) { return 0.3f * static_cast<float>(std::sin(0.01 * static_cast<double>(n))); });
    rig.record();
    rig.runSeconds(1.0);
    EXPECT_FLOAT_EQ(rig.pedal().getScriptStatus(), 2.0f) << "file missing";
    double worst = 0.0;
    size_t where = 0;
    for (size_t n = 0; n < rig.left().size(); ++n)
    {
        const double input = 0.3 * std::sin(0.01 * static_cast<double>(n));
        const double diff = std::abs(static_cast<double>(rig.left()[n]) - input);
        if (diff > worst)
        {
            worst = diff;
            where = n;
        }
    }
    EXPECT_LT(worst, 1.0e-6) << "sample " << where;
}


namespace
{
/// The text of a file of the plugin's scripts folder.
std::string scriptText(const std::string& relative)
{
    std::ifstream in(std::string(JP_SOURCE_DIR) + "/plugins/particklelay/scripts/" + relative);
    return {std::istreambuf_iterator<char>(in), std::istreambuf_iterator<char>()};
}

/// Runs a script (a factory entry by index, or the text of an example in user-1) for `seconds` with noise in, and
/// checks that it loaded, did not fail, asked for nothing invalid and that particles played.
void expectRunsClean(Rig& rig, const std::string& name, const double seconds)
{
    rig.setSignal([](const uint64_t n) { return 0.3f * static_cast<float>(std::sin(0.03 * static_cast<double>(n))); });
    rig.record();
    rig.activate();
    rig.runSeconds(seconds);
    EXPECT_FLOAT_EQ(rig.pedal().getScriptStatus(), 1.0f) << name;
    EXPECT_EQ(rig.pedal().host().hookFailures(), 0u) << name;
    EXPECT_EQ(rig.pedal().ignoredCommands(), 0u) << name;
    EXPECT_GT(rig.pedal().cycle(0), 0u) << name << ": the first tap has had no particle";
    double energy = 0.0;
    for (const float v : rig.left())
    {
        EXPECT_TRUE(std::isfinite(v)) << name;
        energy += static_cast<double>(v) * static_cast<double>(v);
    }
    EXPECT_GT(energy, 0.0) << name << " is silent";
}
}

TEST(ParticklelayPedalFactory, EveryFactoryScriptRunsCleanAtTheCornersOfXAndY)
{
    size_t checked = 0;
    for (size_t index = 0; index < c_particklelayScriptEntries.size(); ++index)
    {
        if (c_particklelayScriptEntries[index].origin != script::Origin::Factory)
        {
            continue;
        }
        for (const float x : {0.0f, 50.0f, 100.0f})
        {
            for (const float y : {0.0f, 100.0f})
            {
                const std::string name = std::string(c_particklelayScriptEntries[index].name) + " x " +
                                         std::to_string(static_cast<int>(x)) + " y " +
                                         std::to_string(static_cast<int>(y));
                Rig rig("factory");
                rig.pedal().setTaps(16.0f);
                rig.pedal().setX(x);
                rig.pedal().setY(y);
                rig.pedal().setScript(static_cast<float>(index));
                expectRunsClean(rig, name, 12.0);
            }
        }
        ++checked;
    }
    EXPECT_EQ(checked, 8u);
}

TEST(ParticklelayPedalFactory, EveryExampleLoadsAndRunsClean)
{
    const std::string folder = std::string(JP_SOURCE_DIR) + "/plugins/particklelay/scripts/examples";
    std::vector<fs::path> files;
    for (const auto& file : fs::directory_iterator(folder))
    {
        if (file.path().extension() == ".lua")
        {
            files.push_back(file.path());
        }
    }
    std::sort(files.begin(), files.end());
    ASSERT_EQ(files.size(), 7u);
    for (const fs::path& file : files)
    {
        Rig rig("example");
        rig.pedal().setTaps(8.0f);
        rig.useUser(1, scriptText("examples/" + file.filename().string()));
        expectRunsClean(rig, file.filename().string(), 5.0);
    }
}

TEST(ParticklelayPedalFactory, EveryScriptSaysWhatXAndYDo)
{
    size_t checked = 0;
    for (const ParticklelayScriptEntry& entry : c_particklelayScriptEntries)
    {
        if (entry.origin != script::Origin::Factory)
        {
            continue;
        }
        const std::string text = scriptText(std::string(entry.name) + ".lua");
        ASSERT_FALSE(text.empty()) << entry.name;
        EXPECT_NE(text.find("\n-- X: "), std::string::npos) << entry.name << " has no X line";
        EXPECT_NE(text.find("\n-- Y: "), std::string::npos) << entry.name << " has no Y line";
        ++checked;
    }
    EXPECT_EQ(checked, 8u);
}

TEST(ParticklelayPedalFactory, TheFactoryScriptsAreTheOnesOfTheScriptPort)
{
    EXPECT_STREQ(c_particklelayScriptEntries[0].name, "dense-cloud");
    size_t files = 0;
    for (const auto& file : fs::directory_iterator(std::string(JP_SOURCE_DIR) + "/plugins/particklelay/scripts"))
    {
        files += file.path().extension() == ".lua" ? 1 : 0;
    }
    EXPECT_EQ(files, 8u) << "one file per factory entry";
}


namespace
{
/// The smallest and the largest distance between the playing taps, over a run of a factory script (seen at every
/// block).
std::pair<double, double> rangeOfDistances(const size_t scriptIndex, const float x, const float y, const double seconds)
{
    Rig rig("range");
    rig.pedal().setTaps(16.0f);
    rig.pedal().setX(x);
    rig.pedal().setY(y);
    rig.pedal().setScript(static_cast<float>(scriptIndex));
    rig.activate();
    double smallest = 1.0e9;
    double largest = 0.0;
    for (uint64_t block = 0; block < static_cast<uint64_t>(seconds * static_cast<double>(c_rate)) / c_block; ++block)
    {
        rig.run(rig.sample() + c_block);
        double low = 1.0e9;
        double high = 0.0;
        size_t playing = 0;
        for (size_t tap = 0; tap < 16; ++tap)
        {
            if (rig.pedal().engine().state(tap) == ParticleDelay::State::Playing)
            {
                const double d = rig.pedal().engine().distance(tap) / static_cast<double>(c_rate);
                low = std::min(low, d);
                high = std::max(high, d);
                ++playing;
            }
        }
        if (playing == 16)
        {
            smallest = std::min(smallest, high - low);
            largest = std::max(largest, high - low);
        }
    }
    return {smallest, largest};
}
}

TEST(ParticklelayPedalFactory, SpreadStartsTightAndOpensToTheWidestAndConvergeDoesTheOpposite)
{
    const size_t spread = 5;
    const size_t converge = 6;
    ASSERT_STREQ(c_particklelayScriptEntries[spread].name, "spread");
    ASSERT_STREQ(c_particklelayScriptEntries[converge].name, "converge");
    for (const size_t index : {spread, converge})
    {
        // x 100: a round trip of 4 cycles of 0.4 s; y 100: the widest is 3 s
        const auto [narrowest, widest] = rangeOfDistances(index, 100.0f, 100.0f, 8.0);
        EXPECT_LT(narrowest, 0.01) << c_particklelayScriptEntries[index].name;
        // the taps are answered a block apart, so no instant has every tap at the top of the swing
        EXPECT_GT(widest, 2.5) << c_particklelayScriptEntries[index].name;
        EXPECT_LE(widest, 3.0 + 1.0e-6) << c_particklelayScriptEntries[index].name;
    }
    // the first cycle: spread is tight (all on one distance), converge is the widest
    Rig first("first");
    first.pedal().setTaps(16.0f);
    first.pedal().setX(100.0f);
    first.pedal().setY(100.0f);
    first.pedal().setScript(static_cast<float>(spread));
    first.activate();
    first.run(2000);
    EXPECT_NEAR(first.pedal().engine().distance(0), 0.25 * static_cast<double>(c_rate), 100.0);
    EXPECT_NEAR(first.pedal().engine().distance(15), 0.25 * static_cast<double>(c_rate), 100.0);
    Rig other("other");
    other.pedal().setTaps(16.0f);
    other.pedal().setX(100.0f);
    other.pedal().setY(100.0f);
    other.pedal().setScript(static_cast<float>(converge));
    other.activate();
    other.run(2000);
    EXPECT_GT(std::abs(other.pedal().engine().distance(1) - other.pedal().engine().distance(0)),
              0.2 * static_cast<double>(c_rate));
}

TEST(ParticklelayPedalFactory, ThePingPongGridSitsOnMultiplesOfTheBaseTime)
{
    Rig rig("grid");
    rig.pedal().setTaps(16.0f);
    rig.pedal().setX(0.0f);
    rig.pedal().setY(0.0f);
    rig.pedal().setScript(7.0f);
    rig.activate();
    rig.run(4000);
    for (size_t tap = 0; tap < 16; ++tap)
    {
        EXPECT_NEAR(rig.pedal().engine().distance(tap) / static_cast<double>(c_rate),
                    0.06 * static_cast<double>(tap % 8 + 1), 0.002)
            << tap;
    }
}

TEST(ParticklelayPedal, DelayInOffLetsTheParticlesPlayTheLineAndTakesNothingNew)
{
    constexpr uint64_t switched{12000};
    constexpr uint64_t end{96000};
    const auto burst = [](const uint64_t n, const uint64_t from)
    {
        return n >= from && n < from + 2400 ? 0.5f * static_cast<float>(std::sin(0.05 * static_cast<double>(n))) : 0.0f;
    };

    Rig reference("delayin-reference");
    reference.useUser(1, fixedParticles());
    reference.pedal().setTaps(1.0f);
    reference.activate();
    reference.setSignal([&](const uint64_t n) { return burst(n, 9600); });
    reference.record();
    reference.run(end);

    Rig rig("delayin");
    rig.useUser(1, fixedParticles());
    rig.pedal().setTaps(1.0f);
    rig.activate();
    rig.setSignal([&](const uint64_t n) { return burst(n, 9600) + burst(n, 48000); });
    rig.record();
    rig.run(switched);
    rig.pedal().setDelayIn(0.0f);
    rig.run(end);

    EXPECT_EQ(rig.left(), reference.left()) << "the first burst out of the line, nothing of the second";
    EXPECT_EQ(rig.right(), reference.right());
    EXPECT_GT(peak(rig.left(), switched, end), 0.1f) << "what was written before still comes back";
}

TEST(ParticklelayPedal, DelayInOffLeavesTheDrySignal)
{
    Rig rig("delayin-dry");
    rig.useUser(1, fixedParticles());
    rig.pedal().setTaps(1.0f);
    rig.pedal().setDry(100.0f);
    rig.pedal().setWet(0.0f);
    rig.pedal().setDelayIn(0.0f);
    rig.activate();
    const auto signal = [](const uint64_t n)
    { return 0.5f * static_cast<float>(std::sin(0.05 * static_cast<double>(n))); };
    rig.setSignal(signal);
    rig.record();
    rig.run(9600);
    for (uint64_t n = 0; n < 9600; ++n)
    {
        ASSERT_EQ(rig.left()[n], signal(n)) << n;
    }
}

}
