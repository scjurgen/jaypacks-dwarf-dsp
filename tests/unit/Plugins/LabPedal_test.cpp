// Lab: the pedal driven the way the LV2 adapter drives it (blocks cut at the input events, the host's worker run
// between blocks), with every factory script and example.

#include <algorithm>
#include <array>
#include <chrono>
#include <cmath>
#include <cstdint>
#include <filesystem>
#include <fstream>
#include <functional>
#include <gtest/gtest.h>
#include <iterator>
#include <memory>
#include <string>
#include <unistd.h>
#include <vector>

#include "lv2/PedalServices.h"
#include "lv2/atom/util.h"
#include "plugins/lab/LabPedal.h"

namespace jp::test
{

namespace fs = std::filesystem;

namespace
{

constexpr float c_rate{48000.0f};
constexpr uint32_t c_sequenceType{1};
constexpr uint32_t c_midiType{2};
constexpr uint64_t c_latency{576}; // 12 ms at 48 kHz

constexpr int c_thru{0};
constexpr int c_voltages{1};
constexpr int c_tones{2};
constexpr int c_midiToCv{3};
constexpr int c_cvToMidi{4};
constexpr int c_envelope{5};
constexpr int c_user1{6};

struct Message
{
    uint64_t sample;
    std::array<uint8_t, 3> bytes;
    uint8_t size;

    bool operator==(const Message& other) const
    {
        return sample == other.sample && bytes == other.bytes && size == other.size;
    }
};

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

/// What an input carries at a sample.
using Signal = std::function<float(uint64_t)>;

class Rig
{
  public:
    static constexpr size_t c_outputs{LabPedal::c_audioOutputs + LabPedal::c_cvOutputs};
    static constexpr size_t c_inputs{LabPedal::c_audioInputs + LabPedal::c_cvInputs};

    explicit Rig(const std::string& name, const int script = c_thru, const std::string& user = "")
        : m_folder(fs::current_path() / "lab-test" / (name + "-" + std::to_string(::getpid())))
        , m_pedal(std::make_unique<LabPedal>())
    {
        fs::remove_all(m_folder);
        fs::create_directories(m_folder / "user");
        if (!user.empty())
        {
            writeUser(1, user);
        }
        m_pedal->setScriptDirectories(std::string(JP_SOURCE_DIR) + "/plugins/lab/scripts",
                                      (m_folder / "user").string());
        m_scheduler.setSchedule(&m_worker.schedule);
        m_pedal->setWorkScheduler(m_scheduler);
        m_pedal->setMidiOutput(m_out);
        m_pedal->setSampleRate(c_rate);
        m_pedal->setScript(static_cast<float>(script));
        m_pedal->reset();
        m_buffer.resize(1 << 16);
        for (Signal& signal : m_signals)
        {
            signal = [](uint64_t) { return 0.0f; };
        }
    }

    ~Rig()
    {
        m_pedal.reset();
        fs::remove_all(m_folder);
    }

    Rig(const Rig&) = delete;
    Rig& operator=(const Rig&) = delete;

    LabPedal& pedal()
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

    [[nodiscard]] std::string log(const std::string& name = "user-1") const
    {
        std::ifstream in(m_folder / "user" / (name + ".log"));
        return {std::istreambuf_iterator<char>(in), std::istreambuf_iterator<char>()};
    }

    /// 0 in1, 1 in2, 2 cvin1, 3 cvin2.
    void input(const size_t index, Signal signal)
    {
        m_signals[index] = std::move(signal);
    }

    void constant(const size_t index, const float value)
    {
        input(index, [value](uint64_t) { return value; });
    }

    void midi(const uint64_t sample, const uint8_t status, const uint8_t data1 = 0, const uint8_t data2 = 0,
              const uint8_t size = 3)
    {
        m_input.push_back({sample, {status, data1, data2}, size});
        std::stable_sort(m_input.begin(), m_input.end(),
                         [](const Message& a, const Message& b) { return a.sample < b.sample; });
    }

    /// Runs up to the sample `until` in blocks of `block`.
    void run(const uint64_t until, const uint32_t block = 128)
    {
        while (m_sample < until)
        {
            const auto n = static_cast<uint32_t>(std::min<uint64_t>(block, until - m_sample));
            auto* sequence = reinterpret_cast<LV2_Atom_Sequence*>(m_buffer.data());
            sequence->atom.size = static_cast<uint32_t>(m_buffer.size() - sizeof(LV2_Atom));
            m_out.begin(sequence, c_sequenceType, c_midiType, n);
            std::array<std::vector<float>, c_inputs> in;
            std::array<std::vector<float>, c_outputs> out;
            for (size_t c = 0; c < c_inputs; ++c)
            {
                in[c].resize(n);
                for (uint32_t i = 0; i < n; ++i)
                {
                    in[c][i] = m_signals[c](m_sample + i);
                }
            }
            for (auto& channel : out)
            {
                channel.assign(n, -999.0f);
            }
            const auto process = [&](const uint32_t from, const uint32_t to)
            {
                std::array<const float*, c_inputs> ins{};
                std::array<float*, c_outputs> outs{};
                for (size_t c = 0; c < c_inputs; ++c)
                {
                    ins[c] = in[c].data() + from;
                }
                for (size_t c = 0; c < c_outputs; ++c)
                {
                    outs[c] = out[c].data() + from;
                }
                m_out.setCallOffset(from);
                m_pedal->process(ins.data(), outs.data(), to - from);
            };
            uint32_t done = 0;
            while (m_next < m_input.size() && m_input[m_next].sample < m_sample + n)
            {
                const Message& message = m_input[m_next++];
                const auto frame = static_cast<uint32_t>(message.sample - m_sample);
                if (frame > done)
                {
                    process(done, frame);
                    done = frame;
                }
                m_out.setCallOffset(frame);
                m_pedal->midi(message.bytes.data(), message.size);
            }
            if (n > done)
            {
                process(done, n);
            }
            for (size_t c = 0; c < c_outputs; ++c)
            {
                m_recorded[c].insert(m_recorded[c].end(), out[c].begin(), out[c].end());
            }
            LV2_ATOM_SEQUENCE_FOREACH(sequence, event)
            {
                Message message{
                    m_sample + static_cast<uint64_t>(event->time.frames), {}, static_cast<uint8_t>(event->body.size)};
                std::copy_n(static_cast<const uint8_t*>(LV2_ATOM_BODY_CONST(&event->body)), event->body.size,
                            message.bytes.begin());
                m_sent.push_back(message);
            }
            WorkResponder responder(nullptr, nullptr);
            m_pedal->work(nullptr, 0, responder);
            m_sample += n;
        }
    }

    /// 0 out1, 1 out2, 2 cv1 ... 5 cv4.
    [[nodiscard]] const std::vector<float>& out(const size_t index) const
    {
        return m_recorded[index];
    }

    [[nodiscard]] float cv(const int number, const uint64_t sample) const
    {
        return m_recorded[static_cast<size_t>(number) + 1][sample];
    }

    [[nodiscard]] const std::vector<Message>& sent() const
    {
        return m_sent;
    }

    [[nodiscard]] float status() const
    {
        return m_pedal->getScriptStatus();
    }

  private:
    fs::path m_folder;
    std::unique_ptr<LabPedal> m_pedal;
    WorkerStub m_worker;
    WorkScheduler m_scheduler;
    MidiOutput m_out;
    std::vector<uint64_t> m_buffer;
    std::array<Signal, c_inputs> m_signals;
    std::array<std::vector<float>, c_outputs> m_recorded;
    std::vector<Message> m_input;
    std::vector<Message> m_sent;
    size_t m_next{0};
    uint64_t m_sample{0};
    int m_edits{0};
};

float sine(const uint64_t sample)
{
    return 0.5f * std::sin(static_cast<float>(sample) * 0.0576f);
}

float peak(const std::vector<float>& signal, const size_t from, const size_t to)
{
    float largest = 0.0f;
    for (size_t i = from; i < to; ++i)
    {
        largest = std::max(largest, std::abs(signal[i]));
    }
    return largest;
}

std::string example(const std::string& name)
{
    std::ifstream in(std::string(JP_SOURCE_DIR) + "/plugins/lab/scripts/examples/" + name + ".lua");
    return {std::istreambuf_iterator<char>(in), std::istreambuf_iterator<char>()};
}

}

TEST(LabPedal, ThruPassesTheInputsAndTheKnobs)
{
    Rig rig("thru");
    ASSERT_EQ(rig.status(), 1.0f);
    rig.input(0, sine);
    rig.input(1, [](const uint64_t n) { return -sine(n); });
    rig.constant(2, 3.0f);
    rig.constant(3, -2.0f);
    rig.pedal().setX(20.0f);
    rig.pedal().setY(90.0f);
    rig.run(48000);
    for (const size_t n : {0u, 1u, 33u, 4800u, 47999u})
    {
        EXPECT_EQ(rig.out(0)[n], sine(n));
        EXPECT_EQ(rig.out(1)[n], -sine(n));
        EXPECT_EQ(rig.cv(1, n), 3.0f);
        EXPECT_EQ(rig.cv(2, n), -2.0f);
        EXPECT_FLOAT_EQ(rig.cv(3, n), 2.0f);
        EXPECT_FLOAT_EQ(rig.cv(4, n), 9.0f);
    }
    EXPECT_NEAR(rig.pedal().getRead1(), 0.5f / std::sqrt(2.0f), 0.002f);
    EXPECT_NEAR(rig.pedal().getRead2(), 0.5f / std::sqrt(2.0f), 0.002f);
    EXPECT_FLOAT_EQ(rig.pedal().getRead3(), 3.0f);
    EXPECT_FLOAT_EQ(rig.pedal().getRead4(), -2.0f);
    EXPECT_EQ(rig.pedal().getRead5(), 0.0f);
}

TEST(LabPedal, ThruSendsMidiOnAfterTheLatency)
{
    Rig rig("thru-midi");
    rig.midi(1000, 0x93, 60, 100);
    rig.midi(2000, 0xB0, 7, 33);
    rig.run(8000);
    const std::vector<Message> expected{{1000 + c_latency, {0x93, 60, 100}, 3}, {2000 + c_latency, {0xB0, 7, 33}, 3}};
    EXPECT_EQ(rig.sent(), expected);
}

TEST(LabPedal, VoltagesGivesKnobsARampAndASine)
{
    Rig rig("voltages", c_voltages);
    ASSERT_EQ(rig.status(), 1.0f) << rig.log("voltages");
    rig.pedal().setX(40.0f);
    rig.pedal().setY(100.0f);
    rig.run(240000);
    EXPECT_FLOAT_EQ(rig.cv(1, 1000), 4.0f);
    EXPECT_FLOAT_EQ(rig.cv(2, 1000), 10.0f);
    EXPECT_NEAR(rig.cv(3, 96000), 5.0f, 0.001f) << "2 s into the ramp of 4 s";
    EXPECT_NEAR(rig.cv(3, 216000), 1.25f, 0.001f) << "the ramp starts again after 4 s";
    EXPECT_NEAR(rig.cv(4, 24000), 10.0f, 0.001f) << "0.5 Hz: the top after 0.5 s";
    EXPECT_NEAR(rig.cv(4, 72000), 0.0f, 0.001f);
    EXPECT_NE(rig.pedal().getRead3(), 0.0f);
}

TEST(LabPedal, RestartStartsTheRampAgain)
{
    Rig rig("restart", c_voltages);
    rig.run(96000);
    rig.pedal().setRestart(7.0f);
    rig.run(192000);
    EXPECT_NEAR(rig.cv(3, 96000), 0.0f, 0.001f);
    EXPECT_NEAR(rig.cv(3, 144000), 2.5f, 0.001f);
    EXPECT_EQ(rig.pedal().getRestartId(), 7.0f);
}

TEST(LabPedal, ActivationStartsTheGraphAgain)
{
    Rig rig("activate", c_voltages);
    rig.run(96000);
    ASSERT_NEAR(rig.cv(3, 95999), 5.0f, 0.001f);
    rig.pedal().reset();
    rig.run(144000);
    EXPECT_NEAR(rig.cv(3, 96000), 0.0f, 0.001f) << "the ramp starts at 0 V";
    EXPECT_NEAR(rig.cv(3, 143999), 2.5f, 0.001f);
}

TEST(LabPedal, ActivationAlsoStartsAGraphThatStaysBecauseItsFileBroke)
{
    Rig rig(
        "activate-broken", c_user1,
        "Timeline('ramp')\nPoint('ramp', 0, 0)\nPoint('ramp', 4000, 10)\nConnect('ramp', 'cv1')\nRead(1, 'ramp')\n");
    rig.run(96000);
    ASSERT_NEAR(rig.cv(1, 95999), 5.0f, 0.001f);
    rig.writeUser(1, "not Lua");
    rig.pedal().reset();
    rig.run(144000);
    ASSERT_EQ(rig.status(), 3.0f);
    EXPECT_NEAR(rig.cv(1, 96000), 0.0f, 0.001f);
    EXPECT_NEAR(rig.cv(1, 143999), 2.5f, 0.001f);
}

TEST(LabPedal, TonesFollowsXAndY)
{
    Rig rig("tones", c_tones);
    ASSERT_EQ(rig.status(), 1.0f) << rig.log("tones");
    rig.pedal().setX(50.0f);
    rig.pedal().setY(100.0f);
    rig.run(96000);
    size_t risings = 0;
    for (size_t n = 48001; n < 96000; ++n)
    {
        risings += rig.out(0)[n - 1] < 0.0f && rig.out(0)[n] >= 0.0f ? 1u : 0u;
    }
    EXPECT_NEAR(static_cast<double>(risings), 500.0, 2.0) << "half way from 50 Hz to 5 kHz in ratios";
    EXPECT_NEAR(peak(rig.out(0), 48000, 96000), 1.0f, 0.01f) << "0 dB";
    EXPECT_NEAR(peak(rig.out(1), 48000, 96000), 1.0f, 0.01f);
    EXPECT_FLOAT_EQ(rig.cv(1, 90000), 5.0f);
}

TEST(LabPedal, MidiToCvActsAtTheSampleOfTheMessage)
{
    Rig rig("midi-to-cv", c_midiToCv);
    ASSERT_EQ(rig.status(), 1.0f) << rig.log("midi-to-cv");
    rig.midi(1001, 0x90, 72, 127);
    rig.midi(2003, 0xB0, 1, 127);
    rig.midi(3005, 0x80, 72, 0);
    rig.run(8000);
    EXPECT_EQ(rig.cv(2, 1000), 0.0f);
    EXPECT_FLOAT_EQ(rig.cv(1, 1001), 1.0f) << "an octave above middle C";
    EXPECT_FLOAT_EQ(rig.cv(2, 1001), 10.0f);
    EXPECT_FLOAT_EQ(rig.cv(3, 1001), 10.0f);
    EXPECT_EQ(rig.cv(4, 2002), 0.0f);
    EXPECT_FLOAT_EQ(rig.cv(4, 2003), 10.0f);
    EXPECT_EQ(rig.cv(2, 3005), 0.0f);
    EXPECT_TRUE(rig.sent().empty()) << "no hook passes anything on";
}

TEST(LabPedal, CvToMidiSendsTheControllerAndTheNotes)
{
    Rig rig("cv-to-midi", c_cvToMidi);
    ASSERT_EQ(rig.status(), 1.0f) << rig.log("cv-to-midi");
    rig.input(2, [](const uint64_t n) { return n < 4000 ? 0.0f : 5.0f; });
    rig.input(3, [](const uint64_t n) { return n >= 9001 && n < 20001 ? 10.0f : 0.0f; });
    rig.run(24000);
    const auto found = [&rig](const Message& message)
    { return std::find(rig.sent().begin(), rig.sent().end(), message) != rig.sent().end(); };
    EXPECT_TRUE(found({4000, {0xB0, 1, 64}, 3}));
    EXPECT_TRUE(found({9001, {0x91, 120, 100}, 3})) << "5 V is five octaves above middle C";
    EXPECT_TRUE(found({20001, {0x81, 120, 0}, 3}) || found({20001, {0x81, 120, 64}, 3}));
}

TEST(LabPedal, EnvelopeGivesTheLevelAndAGate)
{
    Rig rig("envelope", c_envelope);
    ASSERT_EQ(rig.status(), 1.0f) << rig.log("envelope");
    rig.pedal().setY(50.0f);
    rig.input(0, [](const uint64_t n) { return n < 24000 ? 2.0f * sine(n) : 0.0f; });
    rig.run(144000);
    EXPECT_NEAR(rig.cv(1, 23999), 10.0f, 0.5f) << "full scale gives Y / 5 volts";
    EXPECT_FLOAT_EQ(rig.cv(2, 23999), 10.0f);
    EXPECT_LT(rig.cv(1, 143999), 0.1f);
    EXPECT_EQ(rig.cv(2, 143999), 0.0f);
    EXPECT_EQ(rig.out(0)[100], 2.0f * sine(100));
}

TEST(LabPedal, TheOutputDoesNotDependOnTheBlockSize)
{
    for (const int script : {c_thru, c_voltages, c_tones, c_midiToCv, c_cvToMidi, c_envelope})
    {
        std::vector<std::vector<float>> reference;
        std::vector<Message> referenceMidi;
        for (const uint32_t block : {128u, 1u, 7u, 33u, 256u})
        {
            Rig rig("blocks-" + std::to_string(script) + "-" + std::to_string(block), script);
            rig.input(0, sine);
            rig.input(2, [](const uint64_t n) { return static_cast<float>(n % 9600) / 960.0f; });
            rig.input(3, [](const uint64_t n) { return (n / 3000) % 2 == 1 ? 10.0f : 0.0f; });
            rig.midi(100, 0x90, 64, 90);
            rig.midi(5001, 0x80, 64, 0);
            rig.run(24000, block);
            std::vector<std::vector<float>> outputs;
            for (size_t c = 0; c < Rig::c_outputs; ++c)
            {
                outputs.push_back(rig.out(c));
            }
            if (reference.empty())
            {
                reference = outputs;
                referenceMidi = rig.sent();
                continue;
            }
            EXPECT_EQ(outputs, reference) << "script " << script << ", block " << block;
            EXPECT_EQ(rig.sent(), referenceMidi) << "script " << script << ", block " << block;
        }
    }
}

TEST(LabPedal, EveryExampleLoadsAndActs)
{
    for (const std::string name : {"01-knob-to-voltage", "02-ramp-and-hold", "03-tremolo", "04-duck-voltage",
                                   "05-controller-to-voltage", "06-gate-to-notes", "07-steps-from-the-clock"})
    {
        const std::string text = example(name);
        ASSERT_FALSE(text.empty()) << name;
        Rig rig("example-" + name, c_user1, text);
        ASSERT_EQ(rig.status(), 1.0f) << name << rig.log();
        rig.input(0, sine);
        rig.midi(1000, 0xB0, 11, 127);
        rig.run(192000);
        EXPECT_EQ(rig.status(), 1.0f) << name << rig.log();
        float largest = 0.0f;
        for (size_t c = 0; c < Rig::c_outputs; ++c)
        {
            largest = std::max(largest, peak(rig.out(c), 0, rig.out(c).size()));
        }
        EXPECT_TRUE(largest > 0.0f || !rig.sent().empty()) << name;
    }
}

TEST(LabPedal, TheStepExampleStepsWithTheClock)
{
    Rig rig("steps", c_user1, example("07-steps-from-the-clock"));
    rig.pedal().setTempo(120.0f);
    rig.run(120000);
    // a quarter note at 120 bpm: 24000 samples
    EXPECT_FLOAT_EQ(rig.cv(1, 12000), 0.0f);
    EXPECT_FLOAT_EQ(rig.cv(1, 36000), 3.0f);
    EXPECT_FLOAT_EQ(rig.cv(1, 60000), 7.0f);
    EXPECT_FLOAT_EQ(rig.cv(1, 84000), 10.0f);
    EXPECT_FLOAT_EQ(rig.cv(1, 108000), 0.0f);
}

TEST(LabPedal, AGraphWithAMistakeLeavesThePreviousScriptRunning)
{
    Rig rig("mistake", c_user1, "Connect('in1', 'out2')\n");
    rig.input(0, sine);
    rig.run(4800);
    ASSERT_EQ(rig.status(), 1.0f);
    rig.writeUser(1, "Add('a')\nConnect('a', 'a.a')\nConnect('in1', 'out1')\n");
    rig.run(96000);
    EXPECT_EQ(rig.status(), 3.0f);
    EXPECT_NE(rig.log().find("cycle"), std::string::npos) << rig.log();
    EXPECT_EQ(rig.out(1)[95000], sine(95000)) << "the old graph runs on";
    EXPECT_EQ(rig.out(0)[95000], 0.0f);
    rig.writeUser(1, "Connect('in1', 'out1')\n");
    rig.run(192000);
    EXPECT_EQ(rig.status(), 1.0f) << rig.log();
    EXPECT_EQ(rig.out(0)[191000], sine(191000));
    EXPECT_EQ(rig.out(1)[191000], 0.0f);
}

TEST(LabPedal, ManyReloadsRetireTheOldGraphs)
{
    Rig rig("reloads", c_user1, "Constant('c', { value = 1 })\nConnect('c', 'cv1')\n");
    for (int i = 2; i < 30; ++i)
    {
        rig.writeUser(1, "Constant('c', { value = " + std::to_string(i % 9 + 1) + " })\nConnect('c', 'cv1')\n");
        rig.run(static_cast<uint64_t>(i) * 48000, 256);
        ASSERT_EQ(rig.status(), 1.0f) << rig.log();
        EXPECT_FLOAT_EQ(rig.cv(1, static_cast<uint64_t>(i) * 48000 - 1), static_cast<float>(i % 9 + 1));
    }
}

TEST(LabPedal, SetWorksAtLoadAndFromAHook)
{
    Rig rig("set", c_user1, R"(Constant("c", { value = 1 })
Set("c", "value", 2)
Connect("c", "cv1")
function OnCC(channel, controller, value)
    Set("c", "value", value / 10)
end
)");
    ASSERT_EQ(rig.status(), 1.0f) << rig.log();
    rig.midi(4800, 0xB0, 1, 50);
    rig.run(9600);
    EXPECT_FLOAT_EQ(rig.cv(1, 4000), 2.0f);
    EXPECT_FLOAT_EQ(rig.cv(1, 9599), 5.0f);
}

TEST(LabPedal, ACallThatCannotWorkIsIgnoredAndLogged)
{
    Rig rig("bad-calls", c_user1, R"(Constant("c", { value = 3 })
Connect("c", "cv1")
function OnCC(channel, controller, value)
    Set("c", "nothing", 1)
    Set("missing", "value", 1)
    Connect("c", "cv2")
end
)");
    ASSERT_EQ(rig.status(), 1.0f) << rig.log();
    rig.midi(480, 0xB0, 1, 50);
    rig.run(48000);
    EXPECT_NE(rig.log().find("no parameter c.nothing"), std::string::npos) << rig.log();
    EXPECT_NE(rig.log().find("no parameter missing.value"), std::string::npos) << rig.log();
    EXPECT_NE(rig.log().find("only while the script loads"), std::string::npos) << rig.log();
    EXPECT_FLOAT_EQ(rig.cv(1, 47999), 3.0f);
    EXPECT_EQ(rig.cv(2, 47999), 0.0f);
}

TEST(LabPedal, ARejectedScriptLeavesTheHooksOfTheRunningOneWorking)
{
    const std::string running = R"(Constant("c", { value = 1 })
Connect("c", "cv1")
function OnCC(channel, controller, value)
    Set("c", "value", value / 10)
end
)";
    for (const std::string broken : {"this is not Lua", "Constant('d')\nerror('no')\n"})
    {
        Rig rig("rejected", c_user1, running);
        rig.run(4800);
        rig.writeUser(1, broken);
        rig.run(96000);
        ASSERT_NE(rig.status(), 1.0f);
        rig.midi(96000, 0xB0, 1, 70);
        rig.run(105600);
        EXPECT_FLOAT_EQ(rig.cv(1, 105599), 7.0f) << broken << rig.log();
    }
}

TEST(LabPedal, HooksSendMidiAndReadTheKnobs)
{
    Rig rig("hooks", c_user1, R"(function OnNoteOn(channel, note, velocity)
    Note(channel, note + 12, math.floor(GetX()), { lengthMs = 10 })
end
function OnStart()
    SetTimer(1, { ms = 100 })
end
function OnTimer(id)
    CC(1, 20, math.floor(GetY()))
end
)");
    ASSERT_EQ(rig.status(), 1.0f) << rig.log();
    rig.pedal().setX(80.0f);
    rig.pedal().setY(30.0f);
    rig.midi(9600, 0x90, 60, 100);
    rig.run(24000);
    const auto found = [&rig](const uint8_t status, const uint8_t data1, const uint8_t data2)
    {
        return std::any_of(rig.sent().begin(), rig.sent().end(), [&](const Message& m)
                           { return m.bytes[0] == status && m.bytes[1] == data1 && m.bytes[2] == data2; });
    };
    EXPECT_TRUE(found(0x90, 72, 80));
    EXPECT_TRUE(found(0x80, 72, 64));
    EXPECT_TRUE(found(0xB0, 20, 30));
}

}
