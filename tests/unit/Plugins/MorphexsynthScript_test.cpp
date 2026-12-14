// Morphexsynth with scripts: the user's script slot, hot reload, hooks, the factory scripts as values, and what the
// audio thread does with what the worker sends.

#include <algorithm>
#include <array>
#include <chrono>
#include <cmath>
#include <filesystem>
#include <fstream>
#include <gtest/gtest.h>
#include <memory>
#include <string>
#include <unistd.h>
#include <utility>
#include <vector>

#include "lv2/PedalServices.h"
#include "plugins/morphexsynth/MorphexsynthPedal.h"

namespace jp::test
{

namespace fs = std::filesystem;

namespace
{

constexpr float c_rate{48000.0f};

struct Stereo
{
    std::vector<float> left;
    std::vector<float> right;
};

/// The host's wake-up job as the pedal sees it: counts them.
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

/// The host that sets a control of the plugin on request: keeps what was asked for.
struct ChangeRequestStub
{
    ChangeRequestStub()
    {
        feature.handle = this;
        feature.request_change =
            [](LV2_ControlInputPort_Change_Request_Handle handle, const uint32_t index, const float value)
        {
            static_cast<ChangeRequestStub*>(handle)->requests.push_back({index, value});
            return LV2_CONTROL_INPUT_PORT_CHANGE_SUCCESS;
        };
    }

    LV2_ControlInputPort_Change_Request feature{};
    std::vector<std::pair<uint32_t, float>> requests;
};

/// A pedal, its scripts folders and the time. work() plays the host's worker thread.
class Rig
{
  public:
    explicit Rig(const std::string& name, const bool activate = true)
        : m_folder(fs::current_path() / "morphex-script-test" / (name + "-" + std::to_string(::getpid())))
        , m_pedal(std::make_unique<MorphexsynthPedal>())
        , m_scheduler()
    {
        fs::remove_all(m_folder);
        fs::create_directories(m_folder / "user");
        m_pedal->setScriptDirectories(std::string(JP_SOURCE_DIR) + "/plugins/morphexsynth/scripts",
                                      (m_folder / "user").string());
        m_scheduler.setSchedule(&m_worker.schedule);
        m_pedal->setWorkScheduler(m_scheduler);
        m_pedal->setSampleRate(c_rate);
        if (activate)
        {
            m_pedal->reset();
        }
    }

    ~Rig()
    {
        m_pedal.reset();
        fs::remove_all(m_folder);
    }

    Rig(const Rig&) = delete;
    Rig& operator=(const Rig&) = delete;

    MorphexsynthPedal& pedal()
    {
        return *m_pedal;
    }

    int wakeUps() const
    {
        return m_worker.jobs;
    }

    /// Writes user-<n>.lua with a modification time of its own.
    void writeUser(const int slot, const std::string& text)
    {
        const fs::path path = m_folder / "user" / ("user-" + std::to_string(slot) + ".lua");
        {
            std::ofstream out(path, std::ios::binary | std::ios::trunc);
            out << text;
        }
        fs::last_write_time(path, fs::file_time_type::clock::now() + std::chrono::seconds(++m_edits));
    }

    [[nodiscard]] std::string readLog(const std::string& name) const
    {
        std::ifstream in(m_folder / "user" / (name + ".log"));
        std::string text((std::istreambuf_iterator<char>(in)), std::istreambuf_iterator<char>());
        return text;
    }

    /// The host's worker thread runs the pedal's work() once.
    void work()
    {
        WorkResponder responder(nullptr, nullptr);
        m_pedal->work(nullptr, 0, responder);
    }

    void midi(const uint8_t status, const uint8_t data1 = 0, const uint8_t data2 = 0)
    {
        const std::array<uint8_t, 3> message{status, data1, data2};
        m_pedal->midi(message.data(), 3);
    }

    void noteOn(const int channel, const int note, const int velocity = 100)
    {
        midi(static_cast<uint8_t>(0x90 | (channel - 1)), static_cast<uint8_t>(note), static_cast<uint8_t>(velocity));
    }

    Stereo render(const size_t numSamples, const size_t blockSize = 128)
    {
        Stereo out;
        out.left.resize(numSamples);
        out.right.resize(numSamples);
        for (size_t pos = 0; pos < numSamples; pos += blockSize)
        {
            const size_t n = std::min(blockSize, numSamples - pos);
            std::array<float*, 2> outputs{out.left.data() + pos, out.right.data() + pos};
            m_pedal->process(nullptr, outputs.data(), n);
        }
        return out;
    }

  private:
    fs::path m_folder;
    std::unique_ptr<MorphexsynthPedal> m_pedal;
    WorkerStub m_worker;
    WorkScheduler m_scheduler;
    int m_edits{0};
};

double rms(const std::vector<float>& x, const size_t from, const size_t to)
{
    double sum = 0.0;
    for (size_t i = from; i < to; ++i)
    {
        sum += static_cast<double>(x[i]) * static_cast<double>(x[i]);
    }
    return std::sqrt(sum / static_cast<double>(to - from));
}

bool identical(const Stereo& a, const Stereo& b)
{
    return a.left == b.left && a.right == b.right;
}

std::string factoryText(const std::string& name)
{
    std::string text;
    EXPECT_TRUE(script::detail::readTextFile(
        std::string(JP_SOURCE_DIR) + "/plugins/morphexsynth/scripts/" + name + ".lua", 100000, text));
    return text;
}

const char* c_quietPatch = "function OnStart()\n"
                           "    SetVolume(-6)\n"
                           "    SetOscillator(0, { waveform = OscWaveform.Saw, level = 0.5 })\n"
                           "    SetAmpEnvelope({ attackMs = 2, decayMs = 100, sustainLevel = 0.8, releaseMs = 50 })\n"
                           "    SetFilter({ cutoff = 100, resonance = 0.1 })\n"
                           "end\n";

/// The frequency of a plain tone from its rising zero crossings, interpolated between the samples.
double zeroCrossingHz(const std::vector<float>& x, const size_t from, const size_t to)
{
    double first = 0.0;
    double last = 0.0;
    int count = 0;
    for (size_t i = from + 1; i < to; ++i)
    {
        if (x[i - 1] < 0.0f && x[i] >= 0.0f)
        {
            last = static_cast<double>(i - 1) + static_cast<double>(x[i - 1] / (x[i - 1] - x[i]));
            first = count == 0 ? last : first;
            ++count;
        }
    }
    return count < 2 ? 0.0 : (count - 1) * static_cast<double>(c_rate) / (last - first);
}

}

/// A source on the pitch bend, over the whole Bend range of 12 semitones: 64 is neutral and 127 is exactly an octave.
TEST(MorphexsynthScript, ASevenBitSourceReachesFullScaleAt127AndItsCentreAt64)
{
    struct Case
    {
        const char* source;
        uint8_t status;
        uint8_t first;
    };
    const std::array<Case, 5> cases{
        {{"Y", 0xB0, 74}, {"Y", 0xB0, 1}, {"Z", 0xD0, 0}, {"Z", 0xB0, 11}, {"Z", 0xA0, 69}}};
    for (const auto& test : cases)
    {
        for (const int value : {64, 127})
        {
            Rig rig("full-scale", false);
            rig.writeUser(1, std::string("function OnStart()\n"
                                         "    SetOscillator(0, { waveform = OscWaveform.Triangle, level = 0.7 })\n"
                                         "    SetAmpEnvelope({ attackMs = 2, sustainLevel = 1 })\n"
                                         "    SetFilter({ cutoff = 120 })\n"
                                         "    SetCtrlSlot(0, { source = CtrlSource.") +
                                 test.source + ", target = CtrlTarget.PitchBend, depth = 1 })\nend\n");
            rig.pedal().setPressure(100.0f);
            rig.pedal().setScript(1);
            rig.pedal().reset();
            ASSERT_EQ(rig.pedal().getScriptStatus(), 1.0f) << rig.readLog("user-1");
            rig.noteOn(1, 69);
            if (test.status == 0xD0)
            {
                rig.midi(test.status, static_cast<uint8_t>(value));
            }
            else
            {
                rig.midi(test.status, test.first, static_cast<uint8_t>(value));
            }
            const Stereo out = rig.render(48000);
            const double expected = value == 64 ? 440.0 : 880.0;
            const double measured = zeroCrossingHz(out.left, 12000, 48000);
            EXPECT_NEAR(1200.0 * std::log2(measured / expected), 0.0, 4.0)
                << test.source << " by status " << static_cast<int>(test.status) << " " << static_cast<int>(test.first)
                << " at " << value << ": " << measured << " Hz";
        }
    }
}

TEST(MorphexsynthScript, AUserScriptThatIsAFactoryScriptSoundsLikeTheFactoryPatchBitForBit)
{
    Rig factory("same-factory");
    factory.pedal().setPatch(3);
    Rig user("same-user", false);
    user.writeUser(1, factoryText("cutting-lead"));
    user.pedal().setScript(1);
    user.pedal().reset();
    factory.pedal().reset();
    EXPECT_EQ(user.pedal().getScriptStatus(), 1.0f);
    for (Rig* rig : {&factory, &user})
    {
        rig->noteOn(1, 60, 100);
        rig->noteOn(2, 67, 90);
    }
    const Stereo a = factory.render(24000);
    const Stereo b = user.render(24000);
    EXPECT_GT(rms(a.left, 2000, 24000), 0.001);
    EXPECT_TRUE(identical(a, b)) << "a script is a script, whichever folder it comes from";
}

TEST(MorphexsynthScript, AScriptSelectedWhileTheSynthRunsTakesOverAtTheNextBlockAfterTheWorkerLoadedIt)
{
    Rig rig("takeover");
    rig.writeUser(2, c_quietPatch);
    rig.noteOn(1, 60);
    const Stereo before = rig.render(4800);
    rig.pedal().setScript(2);
    EXPECT_GT(rig.wakeUps(), 0) << "selecting wakes the worker";
    const Stereo unchanged = rig.render(2400);
    EXPECT_GT(rms(unchanged.left, 0, 2400), 0.005) << "the note goes on until the new script has loaded";
    EXPECT_EQ(rig.pedal().getScriptStatus(), 0.0f) << "nothing loaded yet";
    rig.work();
    EXPECT_EQ(rig.pedal().getScriptStatus(), 1.0f);
    rig.render(2400); // the takeover: the note is released
    EXPECT_GT(rms(before.left, 2400, 4800), 0.005);
    const Stereo tail = rig.render(4 * 48000);
    EXPECT_LT(rms(tail.left, 3 * 48000, 4 * 48000), 1e-5) << "the note was released when the script took over";
    rig.noteOn(1, 60);
    const Stereo played = rig.render(9600);
    EXPECT_GT(rms(played.left, 4800, 9600), 0.01) << "the new sound plays";
    EXPECT_LT(rms(played.left, 4800, 9600), rms(before.left, 2400, 4800)) << "and is quieter than the factory patch";
}

TEST(MorphexsynthScript, ABrokenScriptKeepsTheSoundAndTheStatusAndTheLogSayWhy)
{
    Rig rig("broken");
    rig.writeUser(1, "function OnStart( SetVolume(0) end");
    rig.pedal().setScript(1);
    rig.work();
    EXPECT_EQ(rig.pedal().getScriptStatus(), 3.0f);
    rig.noteOn(1, 60);
    EXPECT_GT(rms(rig.render(9600).left, 4800, 9600), 0.005) << "the factory patch still plays";
    const std::string log = rig.readLog("user-1");
    EXPECT_NE(log.find("state: compile error"), std::string::npos) << log;
    EXPECT_NE(log.find("user-1:1:"), std::string::npos) << log;
    rig.writeUser(1, "function OnStart() error('late') end");
    rig.render(24000);
    rig.work();
    EXPECT_EQ(rig.pedal().getScriptStatus(), 4.0f) << "the next check found the new text";
    rig.writeUser(1, c_quietPatch);
    rig.render(24000);
    rig.work();
    EXPECT_EQ(rig.pedal().getScriptStatus(), 1.0f) << "and the fixed one";
}

TEST(MorphexsynthScript, AMissingFileIsReportedAndTheFactorySoundStays)
{
    Rig rig("missing");
    rig.pedal().setScript(4);
    rig.work();
    EXPECT_EQ(rig.pedal().getScriptStatus(), 2.0f);
    rig.noteOn(1, 60);
    EXPECT_GT(rms(rig.render(9600).left, 4800, 9600), 0.005);
    rig.writeUser(4, c_quietPatch);
    rig.render(24000);
    rig.work();
    EXPECT_EQ(rig.pedal().getScriptStatus(), 1.0f) << "the file appeared";
}

TEST(MorphexsynthScript, AnEditedFileIsReloadedAtTheNextCheckAndTheNotesAreReleased)
{
    Rig rig("reload");
    rig.writeUser(1, c_quietPatch);
    rig.pedal().setScript(1);
    rig.work();
    rig.render(512);
    rig.noteOn(1, 60);
    const Stereo first = rig.render(9600);
    const double quiet = rms(first.left, 4800, 9600);
    EXPECT_GT(quiet, 0.005);
    std::string louder = c_quietPatch;
    louder.replace(louder.find("SetVolume(-6)"), 13, "SetVolume(6)");
    rig.writeUser(1, louder);
    rig.render(24000); // half a second: the check is due
    rig.work();
    rig.render(48000);
    EXPECT_EQ(rig.pedal().activeVoices(), 0u) << "all notes were released by the new script";
    rig.noteOn(1, 60);
    const Stereo second = rig.render(9600);
    EXPECT_GT(rms(second.left, 4800, 9600), quiet * 3.0) << "12 dB louder";
}

TEST(MorphexsynthScript, AHookActsAfterTheWorkerRanAndOnlyHooksTheScriptDefinesWakeTheWorker)
{
    Rig rig("hooks");
    rig.writeUser(1, std::string(c_quietPatch) + "function OnNoteOn(ch, note, vel) SetVolume(-60) end\n");
    rig.pedal().setScript(1);
    rig.work();
    rig.render(512);
    const int baseline = rig.wakeUps();
    rig.midi(0xE1, 0, 64);  // a pitch bend: the script has no OnPitchBend
    rig.midi(0xB1, 74, 30); // a controller: no OnCC
    rig.midi(0xC1, 9);      // a program change: no OnProgramChange
    rig.render(512);
    EXPECT_EQ(rig.wakeUps(), baseline) << "no event for a hook that is not there";
    rig.noteOn(1, 60);
    EXPECT_GT(rig.wakeUps(), baseline);
    const Stereo early = rig.render(2400);
    EXPECT_GT(rms(early.left, 600, 2400), 0.005) << "the hook has not run yet";
    rig.work();
    const Stereo late = rig.render(9600);
    EXPECT_LT(rms(late.left, 4800, 9600), 1e-3) << "the hook made the patch 54 dB quieter";
}

namespace
{
Stereo playScript(const std::string& name, const std::string& text, const size_t length = 12000)
{
    Rig rig(name, false);
    rig.writeUser(1, text);
    rig.pedal().setScript(1);
    rig.pedal().reset();
    rig.noteOn(1, 57, 100);
    return rig.render(length);
}
}

TEST(MorphexsynthScript, AWaveMorphAtZeroChangesNothingAndAtOneSoundsLikeTheThirdWaveformFromTheFirstSample)
{
    const std::string base = "function OnStart()\n"
                             "    SetVolume(-6)\n"
                             "    SetAmpEnvelope({ attackMs = 2, decayMs = 100, sustainLevel = 0.8, releaseMs = 50 })\n"
                             "    SetFilter({ cutoff = 100 })\n"
                             "    SetOscillator(0, { waveform = OscWaveform.%s, level = 0.5, pwm = 0.3 })\n"
                             "%s"
                             "end\n";
    const auto script = [&](const char* wave, const char* extra)
    {
        char text[1024];
        std::snprintf(text, sizeof(text), base.c_str(), wave, extra);
        return std::string(text);
    };
    const Stereo plain = playScript("morph-plain", script("Saw", ""));
    const Stereo zero = playScript(
        "morph-zero",
        script("Saw", "    SetWaveMorph(0, {waveform2 = OscWaveform.White, waveform3 = OscWaveform.Square})\n"));
    EXPECT_TRUE(identical(plain, zero)) << "morph 0 is exactly the oscillator without a morph";
    const Stereo full = playScript("morph-full", script("Saw", "    SetWaveMorph(0, {waveform2 = OscWaveform.White, "
                                                               "waveform3 = OscWaveform.Triangle, morph = 1})\n"));
    const Stereo triangle = playScript("morph-triangle", script("Triangle", ""));
    EXPECT_TRUE(identical(full, triangle))
        << "morph 1 reads the third waveform alone, from the first sample of the note";
    EXPECT_FALSE(identical(full, plain));
}

TEST(MorphexsynthScript, AHookMovesTheMorphWhileANoteSoundsWithoutAClick)
{
    const auto run = [](const char* name, const bool controller)
    {
        Rig rig(name);
        rig.writeUser(1, std::string(c_quietPatch) +
                             "function OnCC(ch, cc, value) SetWaveMorph(0, {waveform2 = OscWaveform.Square, "
                             "waveform3 = OscWaveform.Triangle, morph = value / 127}) end\n");
        rig.pedal().setScript(1);
        rig.work();
        rig.render(512);
        rig.noteOn(1, 45, 100);
        rig.render(9600);
        if (controller)
        {
            rig.midi(0xB0, 1, 127);
        }
        rig.render(128);
        rig.work(); // the host's worker runs the hook
        return rig.render(9600);
    };
    const Stereo moved = run("morph-hook", true);
    const Stereo still = run("morph-still", false);
    double difference = 0.0;
    double largestStep = 0.0;
    double largestStill = 0.0;
    for (size_t i = 1; i < moved.left.size(); ++i)
    {
        difference += std::abs(static_cast<double>(moved.left[i] - still.left[i]));
        largestStep = std::max(largestStep, static_cast<double>(std::abs(moved.left[i] - moved.left[i - 1])));
        largestStill = std::max(largestStill, static_cast<double>(std::abs(still.left[i] - still.left[i - 1])));
        ASSERT_TRUE(std::isfinite(moved.left[i]));
    }
    EXPECT_GT(difference / static_cast<double>(moved.left.size()), 0.001) << "the hook changed the sound";
    EXPECT_LE(largestStep, largestStill * 1.2) << "the move is a ramp, not a jump";
}

TEST(MorphexsynthScript, TheHooksGetTheChannelNumberFromZeroAndAZeroVelocityNoteOnIsANoteOff)
{
    Rig rig("hookargs");
    rig.writeUser(1, std::string(c_quietPatch) + "function OnNoteOn(ch, note, vel) Log('on', ch, note, vel) end\n"
                                                 "function OnNoteOff(ch, note, vel) Log('off', ch, note, vel) end\n"
                                                 "function OnCC(ch, cc, value) Log('cc', ch, cc, value) end\n"
                                                 "function OnProgramChange(ch, p) Log('pc', ch, p) end\n"
                                                 "function OnPitchBend(ch, b) Log('bend', ch, b) end\n");
    rig.pedal().setScript(1);
    rig.work();
    rig.noteOn(3, 64, 99);
    rig.midi(0x92, 64, 0);
    rig.midi(0x82, 64, 33);
    rig.midi(0xB4, 74, 100);
    rig.midi(0xC5, 9);
    rig.midi(0xE6, 0x00, 0x00);
    rig.midi(0xE6, 0x7F, 0x7F);
    rig.render(512);
    rig.work();
    const std::string log = rig.readLog("user-1");
    for (const char* line :
         {"on 2 64 99", "off 2 64 64", "off 2 64 33", "cc 4 74 100", "pc 5 9", "bend 6 -8192", "bend 6 8191"})
    {
        EXPECT_NE(log.find(line), std::string::npos) << line << "\n" << log;
    }
}

TEST(MorphexsynthScript, MidiOutsideTheZoneDoesNotReachTheScript)
{
    Rig rig("zone");
    rig.writeUser(1, std::string(c_quietPatch) + "function OnNoteOn(ch, note, vel) SetVolume(-60) end\n");
    rig.pedal().setScript(1);
    rig.work();
    rig.pedal().setMpeLower(3);
    rig.pedal().setMpeUpper(4);
    rig.render(128);
    const int baseline = rig.wakeUps();
    rig.noteOn(2, 60); // channel 2 is below the member channels 3 and 4
    rig.noteOn(9, 60);
    EXPECT_EQ(rig.wakeUps(), baseline);
    rig.noteOn(3, 60);
    EXPECT_GT(rig.wakeUps(), baseline);
}

TEST(MorphexsynthScript, AScriptCanMoveTheMpeZone)
{
    Rig rig("setzone");
    rig.writeUser(1, std::string(c_quietPatch) + "SetMpeZone(1, 5, 6)\n");
    rig.pedal().setScript(1);
    rig.work();
    rig.render(128);
    rig.noteOn(2, 60);
    EXPECT_LT(rms(rig.render(4800).left, 2400, 4800), 1e-4) << "channel 2 is outside the zone the script set";
    rig.noteOn(5, 60);
    EXPECT_GT(rms(rig.render(4800).left, 2400, 4800), 0.005);
}

TEST(MorphexsynthScript, ThePatchPortWaitsWhileAScriptIsSelectedAndComesBackWithPortZero)
{
    Rig rig("port");
    rig.writeUser(1, c_quietPatch);
    rig.pedal().setScript(1);
    rig.work();
    rig.render(128);
    rig.noteOn(1, 60);
    const double quiet = rms(rig.render(9600).left, 4800, 9600);
    rig.pedal().setPatch(0);
    rig.render(128);
    rig.noteOn(1, 60);
    const double stillQuiet = rms(rig.render(9600).left, 4800, 9600);
    EXPECT_NEAR(stillQuiet, quiet, quiet * 0.01) << "the Patch port does nothing while a script is selected";
    rig.pedal().setScript(0);
    rig.render(128);
    EXPECT_EQ(rig.pedal().getScriptStatus(), 1.0f) << "the factory patch is ok";
    rig.noteOn(1, 60);
    const double factory = rms(rig.render(9600).left, 4800, 9600);
    EXPECT_GT(std::abs(factory - quiet), quiet * 0.05) << "patch 0 plays now";
    EXPECT_EQ(rig.pedal().getPatchIndex(), 0u);
}

TEST(MorphexsynthScript, AReloadUnderTwelveHeldNotesReleasesThemAndStaysFinite)
{
    Rig rig("held");
    rig.writeUser(1, factoryText("airy-pad"));
    rig.pedal().setScript(1);
    rig.work();
    rig.render(128);
    for (int i = 0; i < 12; ++i)
    {
        rig.noteOn(1 + i % 3, 40 + 3 * i);
    }
    rig.render(9600);
    EXPECT_EQ(rig.pedal().activeVoices(), 12u);
    rig.writeUser(1, factoryText("kick-punch"));
    rig.render(24000);
    rig.work();
    const Stereo after = rig.render(5 * 48000);
    EXPECT_TRUE(std::all_of(after.left.begin(), after.left.end(),
                            [](const float v) { return std::isfinite(v) && std::abs(v) < 4.0f; }));
    EXPECT_EQ(rig.pedal().activeVoices(), 0u);
}

TEST(MorphexsynthScript, ASetupThatSetsLessThanEverythingStartsFromABlankPatch)
{
    Rig rig("blank");
    rig.writeUser(1, "function OnStart() SetVolume(0) end\n");
    rig.pedal().setScript(1);
    rig.work();
    rig.render(128);
    rig.noteOn(1, 60);
    EXPECT_LT(rms(rig.render(9600).left, 2400, 9600), 1e-6) << "no oscillator has a level: nothing sounds";
}

TEST(MorphexsynthScript, TheFactoryPatchesAreEvaluatedOnceAndAFailingOneKeepsTheSound)
{
    Rig rig("badfactory", false);
    rig.pedal().setScriptDirectories("/nonexistent/folder", "/nonexistent/user");
    rig.pedal().setSampleRate(c_rate);
    rig.pedal().reset();
    EXPECT_EQ(rig.pedal().getScriptStatus(), 2.0f) << "the file of the selected patch is missing";
    rig.noteOn(1, 60);
    EXPECT_LT(rms(rig.render(9600).left, 2400, 9600), 1e-6) << "and nothing has loaded: silence";
}

TEST(MorphexsynthScript, EveryExampleLoadsSoundsAndSurvivesItsHooks)
{
    const fs::path folder = std::string(JP_SOURCE_DIR) + "/plugins/morphexsynth/scripts/examples";
    std::vector<fs::path> files;
    for (const auto& file : fs::directory_iterator(folder))
    {
        if (file.path().extension() == ".lua")
        {
            files.push_back(file.path());
        }
    }
    std::sort(files.begin(), files.end());
    ASSERT_GE(files.size(), 7u);
    for (const fs::path& file : files)
    {
        std::ifstream in(file);
        ASSERT_TRUE(in.good()) << file;
        const std::string text((std::istreambuf_iterator<char>(in)), std::istreambuf_iterator<char>());
        Rig rig("example-" + file.stem().string(), false);
        rig.writeUser(1, text);
        rig.pedal().setScript(1);
        rig.pedal().reset();
        EXPECT_EQ(rig.pedal().getScriptStatus(), 1.0f) << file.filename();
        rig.noteOn(1, 60, 100);
        rig.render(4800);
        rig.midi(0xB0, 1, 100); // the mod wheel, pressure and a program change reach the hooks that want them
        rig.midi(0xD0, 90);
        rig.midi(0xC0, 9);
        rig.work();
        const Stereo played = rig.render(9600);
        rig.work();
        EXPECT_EQ(rig.pedal().getScriptStatus(), 1.0f) << file.filename();
        EXPECT_GT(rms(played.left, 2400, 9600), 0.001) << file.filename() << " is silent";
        for (const float sample : played.left)
        {
            ASSERT_TRUE(std::isfinite(sample)) << file.filename();
        }
    }
}

/// Velocity and note number on the pan position: at 127 the left side is silent, at 64 the note is in the middle.
TEST(MorphexsynthScript, TheVelocityAndNoteSourcesReachFullScaleAt127AndTheirCentreAt64)
{
    for (const std::string source : {"Velocity", "Note"})
    {
        for (const int value : {64, 127})
        {
            Rig rig("pan-scale", false);
            rig.writeUser(1, "function OnStart()\n"
                             "    SetOscillator(0, { waveform = OscWaveform.Triangle, level = 0.7 })\n"
                             "    SetAmpEnvelope({ attackMs = 2, sustainLevel = 1 })\n"
                             "    SetFilter({ cutoff = 135 })\n"
                             "    SetCtrlSlot(0, { source = CtrlSource." +
                                 source +
                                 ", target = CtrlTarget.Pan,\n"
                                 "                     valueType = CtrlValueType.BiPolar, depth = 1 })\n"
                                 "end\n");
            rig.pedal().setScript(1);
            rig.pedal().reset();
            ASSERT_EQ(rig.pedal().getScriptStatus(), 1.0f) << rig.readLog("user-1");
            rig.noteOn(1, source == "Note" ? value : 69, source == "Note" ? 100 : value);
            const Stereo out = rig.render(48000);
            const double ratio = rms(out.left, 12000, 48000) / rms(out.right, 12000, 48000);
            EXPECT_NEAR(ratio, value == 64 ? 1.0 : 0.0, 1e-3) << source << " " << value;
        }
    }
}

/// A slot from velocity or note is routed at the note start, so nothing the start resets may undo it: every target
/// that does something (all but None and LfoLevel) changes the sound, and the pitch bend is heard from the first note.
TEST(MorphexsynthScript, EveryTargetOfVelocityAndNoteSurvivesTheNoteStart)
{
    const auto play = [](const std::string& slot)
    {
        Rig rig("targets", false);
        rig.writeUser(1, "function OnStart()\n"
                         "    SetOscillator(0, { waveform = OscWaveform.Saw, level = 0.4 })\n"
                         "    SetOscillator(1, { waveform = OscWaveform.Square, level = 0.3 })\n"
                         "    SetOscillator(2, { waveform = OscWaveform.Triangle, level = 0.3 })\n"
                         "    SetAmpEnvelope({ attackMs = 20, decayMs = 200, sustainLevel = 0.5, releaseMs = 200 })\n"
                         "    SetFilter({ cutoff = 80, resonance = 0.3 })\n"
                         "    SetDistortion(3)\n" +
                             slot + "end\n");
        rig.pedal().setScript(1);
        rig.pedal().reset();
        EXPECT_EQ(rig.pedal().getScriptStatus(), 1.0f) << rig.readLog("user-1");
        rig.noteOn(1, 72, 100);
        Stereo out = rig.render(24000);
        rig.midi(0x80, 72, 64);
        const Stereo release = rig.render(24000);
        out.left.insert(out.left.end(), release.left.begin(), release.left.end());
        out.right.insert(out.right.end(), release.right.begin(), release.right.end());
        return out;
    };
    const Stereo plain = play("");
    for (const std::string source : {"Velocity", "Note"})
    {
        for (const std::string target : {"PitchBend", "PitchBendSecondary", "FilterCutoff", "FilterResonance", "Pan",
                                         "OscFreq2", "OscFreq3", "OscLevel1", "OscLevel2", "OscLevel3", "SustainVol",
                                         "AttackTime", "DecayTime", "ReleaseTime", "Distortion"})
        {
            const Stereo routed = play("    SetCtrlSlot(0, { source = CtrlSource." + source + ", target = CtrlTarget." +
                                       target + ", depth = 0.5 })\n");
            EXPECT_FALSE(identical(plain, routed)) << source << " on " << target;
        }
    }

    Rig rig("velocity-bend", false);
    rig.writeUser(1, "function OnStart()\n"
                     "    SetOscillator(0, { waveform = OscWaveform.Triangle, level = 0.7 })\n"
                     "    SetAmpEnvelope({ attackMs = 2, sustainLevel = 1 })\n"
                     "    SetFilter({ cutoff = 120 })\n"
                     "    SetCtrlSlot(0, { source = CtrlSource.Velocity, target = CtrlTarget.PitchBend, depth = 1 })\n"
                     "end\n");
    rig.pedal().setScript(1);
    rig.pedal().reset();
    rig.noteOn(1, 69, 127);
    const Stereo out = rig.render(48000);
    EXPECT_NEAR(1200.0 * std::log2(zeroCrossingHz(out.left, 12000, 48000) / 880.0), 0.0, 4.0) << "an octave up";
}


/// Program change 0 to 7 selects user-1 to user-8 and asks the host to set the Script port to that number.
TEST(MorphexsynthScript, AProgramChangeSelectsTheUserSlotAndAsksTheHostToShowIt)
{
    Rig rig("program-change");
    ChangeRequestStub host;
    ControlRequest request;
    request.bind(&host.feature, 17);
    rig.pedal().setControlRequest(request);
    for (int slot = 1; slot <= 8; ++slot)
    {
        rig.writeUser(slot, "function OnStart() Log('loaded') SetOscillator(0, { level = 0.5 }) end");
    }
    for (int program = 0; program < 8; ++program)
    {
        rig.midi(0xC0, static_cast<uint8_t>(program));
        rig.work();
        rig.render(512);
        EXPECT_EQ(rig.pedal().getScriptStatus(), 1.0f) << program;
        EXPECT_NE(rig.readLog("user-" + std::to_string(program + 1)).find("loaded"), std::string::npos) << program;
        ASSERT_EQ(host.requests.size(), static_cast<size_t>(program + 1));
        EXPECT_EQ(host.requests.back().first, 17u);
        EXPECT_EQ(host.requests.back().second, static_cast<float>(program + 1));
    }
}

TEST(MorphexsynthScript, TheSelectedSlotAndOtherProgramsLeaveTheNotesAlone)
{
    Rig rig("program-same");
    ChangeRequestStub host;
    ControlRequest request;
    request.bind(&host.feature, 17);
    rig.pedal().setControlRequest(request);
    rig.writeUser(2, c_quietPatch);
    rig.writeUser(3, c_quietPatch);
    rig.midi(0xC0, 1);
    rig.work();
    rig.render(512);
    rig.noteOn(1, 60);
    rig.render(4800);
    rig.midi(0xC0, 1);           // the slot that plays already
    rig.pedal().setScript(2.0f); // what the adapter does when the host has set the port
    rig.midi(0xC0, 8);           // not a slot
    rig.midi(0xC0, 127);         // neither
    rig.work();
    EXPECT_GT(rms(rig.render(9600).left, 4800, 9600), 0.005) << "the note goes on";
    EXPECT_EQ(host.requests.size(), 2u) << "asked again for the selected slot, not for 8 and 127";
    rig.midi(0xC0, 2);
    rig.work();
    rig.render(4 * 48000);
    EXPECT_EQ(rig.pedal().activeVoices(), 0u) << "another slot releases the notes";
}

TEST(MorphexsynthScript, AProgramChangeFromOutsideTheZoneSelectsNothing)
{
    Rig rig("program-zone");
    rig.writeUser(1, c_quietPatch);
    rig.pedal().setMpeUpper(4);
    const int baseline = rig.wakeUps();
    rig.midi(0xC7, 0); // channel 8
    rig.work();
    EXPECT_EQ(rig.pedal().getScriptStatus(), 1.0f) << "the factory patch, as before";
    EXPECT_EQ(rig.wakeUps(), baseline);
    rig.midi(0xC3, 0); // channel 4
    EXPECT_GT(rig.wakeUps(), baseline);
}

TEST(MorphexsynthScript, TheScriptGetsProgramChangesFromEightOnOnly)
{
    Rig rig("program-hook");
    rig.writeUser(1, std::string(c_quietPatch) + "function OnProgramChange(ch, p) Log('pc', ch, p) end\n");
    rig.pedal().setScript(1);
    rig.work();
    rig.midi(0xC0, 0); // the slot itself
    rig.midi(0xC0, 8);
    rig.render(512);
    rig.work();
    const std::string log = rig.readLog("user-1");
    EXPECT_NE(log.find("pc 0 8"), std::string::npos) << log;
    EXPECT_EQ(log.find("pc 0 0"), std::string::npos) << log;
}

/// Chorus and Phaser are off until turned up: the sound at activation is the one with both at 0.
TEST(MorphexsynthScript, ChorusAndPhaserAreOffByDefault)
{
    auto play = [](const float percent)
    {
        Rig rig("effects-default", false);
        if (percent >= 0.0f)
        {
            rig.pedal().setChorus(percent);
            rig.pedal().setPhaser(percent);
        }
        rig.pedal().reset();
        rig.noteOn(1, 60);
        return rig.render(9600).left;
    };
    const std::vector<float> untouched = play(-1.0f);
    EXPECT_EQ(untouched, play(0.0f));
    EXPECT_NE(untouched, play(100.0f));
}

}
