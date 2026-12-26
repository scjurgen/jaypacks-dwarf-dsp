// Jays Organ as a plugin: the bindings, and the pedal driven as the adapter and the host drive it (blocks, the worker
// run between them), with the plugin's scripts and scripts written for the test. The sound itself is tested in
// JaysOrganEngine_test.cpp.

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
#include <vector>

#include "lv2/PedalServices.h"
#include "plugins/jaysorgan/JaysOrganPedal.h"
#include "scripting/BindingCheck.h"

namespace jp::test
{

namespace fs = std::filesystem;

namespace
{
constexpr float c_rate{48000.0f};
constexpr size_t c_factoryScripts{17};
constexpr float c_firstUserScript{17.0f};

const std::string& scriptFolder()
{
    static const std::string folder = std::string(JP_SOURCE_DIR) + "/plugins/jaysorgan/scripts";
    return folder;
}

std::string readFile(const fs::path& path)
{
    std::ifstream in(path);
    return {std::istreambuf_iterator<char>(in), std::istreambuf_iterator<char>()};
}

class Rig
{
  public:
    explicit Rig(const std::string& name)
        : m_folder(fs::current_path() / "jaysorgan-test" / (name + "-" + std::to_string(::getpid())))
        , m_pedal(std::make_unique<JaysOrganPedal>())
    {
        fs::remove_all(m_folder);
        fs::create_directories(m_folder);
        m_pedal->setScriptDirectories(scriptFolder(), m_folder.string());
        m_schedule.handle = this;
        m_schedule.schedule_work = [](LV2_Worker_Schedule_Handle, uint32_t, const void*) { return LV2_WORKER_SUCCESS; };
        m_scheduler.setSchedule(&m_schedule);
        m_pedal->setWorkScheduler(m_scheduler);
        m_pedal->setSampleRate(c_rate);
    }

    ~Rig()
    {
        m_pedal.reset();
        fs::remove_all(m_folder);
    }

    Rig(const Rig&) = delete;
    Rig& operator=(const Rig&) = delete;

    void writeUser(const std::string& text, const int slot = 1)
    {
        const fs::path path = m_folder / ("user-" + std::to_string(slot) + ".lua");
        std::ofstream(path, std::ios::binary | std::ios::trunc) << text;
        fs::last_write_time(path, fs::file_time_type::clock::now() + std::chrono::seconds(++m_edits));
    }

    /// Activates the plugin with a script of the test.
    void useUser(const std::string& text)
    {
        writeUser(text);
        m_pedal->setScript(c_firstUserScript);
        m_pedal->reset();
    }

    void useFactory(const size_t index)
    {
        m_pedal->setScript(static_cast<float>(index));
        m_pedal->reset();
    }

    void knob(const int number, const float value)
    {
        constexpr std::array<void (JaysOrganPedal::*)(float), 5> c_setters{
            &JaysOrganPedal::setUser1, &JaysOrganPedal::setUser2, &JaysOrganPedal::setUser3, &JaysOrganPedal::setUser4,
            &JaysOrganPedal::setUser5};
        ((*m_pedal).*c_setters[static_cast<size_t>(number - 1)])(value);
    }

    void midi(const int status, const int data1, const int data2)
    {
        const std::array<uint8_t, 3> message{static_cast<uint8_t>(status), static_cast<uint8_t>(data1),
                                             static_cast<uint8_t>(data2)};
        m_pedal->midi(message.data(), 3);
    }

    std::vector<float> run(const size_t numSamples, const size_t blockSize = 128)
    {
        std::vector<float> out(numSamples);
        for (size_t pos = 0; pos < numSamples; pos += blockSize)
        {
            m_pedal->process(out.data() + pos, std::min(blockSize, numSamples - pos));
            WorkResponder responder{nullptr, nullptr};
            m_pedal->work(nullptr, 0, responder);
        }
        return out;
    }

    JaysOrganPedal& pedal()
    {
        return *m_pedal;
    }

    [[nodiscard]] JaysOrganEngine::DrawbarSetting drawbar(const OrganArea area, const size_t number) const
    {
        return m_pedal->engine().getDrawbar(area, number - 1);
    }

    [[nodiscard]] float position(const size_t number, const OrganArea area = OrganArea::Upper) const
    {
        return drawbar(area, number).position;
    }

  private:
    fs::path m_folder;
    int m_edits{0};
    LV2_Worker_Schedule m_schedule{};
    WorkScheduler m_scheduler;
    std::unique_ptr<JaysOrganPedal> m_pedal;
};

float peak(const std::vector<float>& x)
{
    float largest = 0.0f;
    for (const float v : x)
    {
        largest = std::max(largest, std::fabs(v));
    }
    return largest;
}

/// A phrase over the three areas with pressure and Y, long enough for clock, timers and a slow percussion.
std::vector<float> playPhrase(Rig& rig)
{
    std::vector<float> all;
    const auto add = [&](const size_t samples)
    {
        const auto part = rig.run(samples);
        all.insert(all.end(), part.begin(), part.end());
    };
    rig.midi(0x90, 30, 100);
    rig.midi(0x90, 50, 100);
    rig.midi(0x90, 67, 100);
    add(24000);
    rig.midi(0xD0, 100, 0);
    rig.midi(0xB0, 74, 90);
    add(24000);
    rig.midi(0x90, 72, 100);
    add(12000);
    for (const int note : {30, 50, 67, 72})
    {
        rig.midi(0x80, note, 0);
    }
    add(4800);
    return all;
}
}

TEST(JaysOrganScript, BindingTableIsConsistent)
{
    EXPECT_EQ(script::checkBindings(jays_organ::bindings()), "");
    EXPECT_STREQ(jays_organ::c_commands[jays_organ::c_timerCommandBase].name, "SetTimer");
    EXPECT_STREQ(jays_organ::c_hooks[jays_organ::c_controlHook].name, "OnControl");
    EXPECT_STREQ(jays_organ::c_hooks[jays_organ::c_noteOnHook].name, "OnNoteOn");
    EXPECT_STREQ(jays_organ::c_hooks[jays_organ::c_noteOffHook].name, "OnNoteOff");
}

TEST(JaysOrganScript, DocumentedDefaultsAreThoseOfTheEngine)
{
    Rig rig("defaults");
    rig.useUser("");
    for (size_t i = 0; i < 8; ++i)
    {
        EXPECT_EQ(static_cast<double>(rig.drawbar(OrganArea::Upper, i + 1).semitones),
                  jays_organ::c_harmonicFields[i].defaultValue);
    }
    EXPECT_EQ(jays_organ::c_percussionFields[1].defaultValue, JaysOrganEngine::c_defaultPercussionHarmonic);
    EXPECT_EQ(jays_organ::c_percussionFields[2].defaultValue, JaysOrganEngine::c_defaultPercussionDb);
    EXPECT_EQ(jays_organ::c_splitArgs[0].defaultValue, JaysOrganEngine::c_defaultPedalSplit);
    EXPECT_EQ(jays_organ::c_splitArgs[1].defaultValue, JaysOrganEngine::c_defaultLowerSplit);
}

TEST(JaysOrganScript, DrawbarCommandsReachTheEngineAndKeepWhatIsLeftOut)
{
    Rig rig("commands");
    rig.useUser("SetDrawbars(Area.Upper, {d2 = 3, d8 = 7.5})\n"
                "SetHarmonics(Area.Lower, {d4 = 14})\n"
                "SetPressure(Area.Pedal, {d1 = -4})\n"
                "SetSlide(Area.Upper, {d8 = 12})\n"
                "SetSplits(40, 70)\n");
    EXPECT_EQ(rig.pedal().getScriptStatus(), 1.0f);
    EXPECT_EQ(rig.position(1), 8.0f);
    EXPECT_EQ(rig.position(2), 3.0f);
    EXPECT_EQ(rig.position(8), 7.5f);
    EXPECT_EQ(rig.drawbar(OrganArea::Lower, 4).semitones, 14);
    EXPECT_EQ(rig.drawbar(OrganArea::Lower, 4).position, 4.0f);
    EXPECT_EQ(rig.drawbar(OrganArea::Pedal, 1).pressure, -4.0f);
    EXPECT_EQ(rig.drawbar(OrganArea::Upper, 8).slide, 12.0f);
    EXPECT_EQ(rig.pedal().engine().areaOf(39), OrganArea::Pedal);
    EXPECT_EQ(rig.pedal().engine().areaOf(69), OrganArea::Lower);
    EXPECT_EQ(rig.pedal().engine().areaOf(70), OrganArea::Upper);
}

TEST(JaysOrganScript, LinkedManualsShareEveryChangeOfTheUpper)
{
    Rig rig("link");
    rig.useUser("SetDrawbars(Area.Upper, {d5 = 6})\n"
                "LinkManuals(true)\n"
                "SetPressure(Area.Upper, {d6 = 5})\n"
                "SetDrawbars(Area.Lower, {d1 = 1})\n"
                "function OnControl(knob, value)\n"
                "  if knob == 1 then SetDrawbars(Area.Upper, {d7 = value / 25}) end\n"
                "  if knob == 2 then LinkManuals(false) SetDrawbars(Area.Upper, {d7 = 0}) end\n"
                "end\n");
    EXPECT_EQ(rig.position(5, OrganArea::Lower), 6.0f);
    EXPECT_EQ(rig.drawbar(OrganArea::Lower, 6).pressure, 5.0f);
    EXPECT_EQ(rig.position(1, OrganArea::Lower), 1.0f);
    rig.knob(1, 100.0f);
    rig.run(1024);
    EXPECT_EQ(rig.position(7, OrganArea::Lower), 4.0f);
    EXPECT_EQ(rig.position(1, OrganArea::Lower), 8.0f);
    EXPECT_NE(rig.position(1, OrganArea::Pedal), 0.0f);
    rig.knob(2, 100.0f);
    rig.run(1024);
    EXPECT_EQ(rig.position(7), 0.0f);
    EXPECT_EQ(rig.position(7, OrganArea::Lower), 4.0f);
}

TEST(JaysOrganScript, PercussionAndClickAreHeard)
{
    const auto play = [](const std::string& name, const std::string& text)
    {
        Rig rig(name);
        rig.useUser("SetDrawbars(Area.Upper, {d1 = 0, d2 = 0, d3 = 0})\n" + text);
        rig.midi(0x90, 72, 100);
        const auto out = rig.run(9600);
        rig.midi(0x90, 76, 100);
        return std::array<float, 2>{peak(out), peak(rig.run(2400))};
    };
    EXPECT_EQ(play("none", "")[0], 0.0f);
    const auto first = play("first", "SetPercussion({on = true, ms = 20}) SetClick({level = 0})");
    EXPECT_GT(first[0], 0.05f);
    EXPECT_EQ(first[1], 0.0f);
    const auto every = play("every", "SetPercussion({on = true, ms = 20, everyKey = true}) SetClick({level = 0})");
    EXPECT_GT(every[1], 0.02f);
    const auto muted = play("muted", "SetDrawbars(Area.Upper, {d8 = 8}) SetClick({level = 0})\n"
                                     "SetPercussion({on = true, ms = 20, level = -40, mutesD8 = true})");
    EXPECT_LT(muted[1], 0.001f);
    const auto plain = play("plain", "SetDrawbars(Area.Upper, {d8 = 1}) SetClick({level = 0})");
    const auto click = play("click", "SetDrawbars(Area.Upper, {d8 = 1}) SetClick({level = 1000})");
    EXPECT_GT(click[0], 1.5f * plain[0]);
}

TEST(JaysOrganScript, HooksGetKnobsNotesAndClock)
{
    Rig rig("hooks");
    rig.useUser("function OnControl(knob, value) SetDrawbars(Area.Lower, {['d' .. knob] = value / 20}) end\n"
                "function OnNoteOn(area, note, keys)\n"
                "  SetDrawbars(Area.Upper, {d1 = area, d2 = note / 20, d3 = keys})\n"
                "end\n"
                "function OnNoteOff(area, note, keys) SetDrawbars(Area.Upper, {d4 = keys, d5 = note / 20}) end\n"
                "function OnTick(tick) if tick == 96 then SetDrawbars(Area.Upper, {d8 = 5}) end end\n"
                "SetTimer(3, {ms = 100})\n"
                "function OnTimer(id) SetDrawbars(Area.Upper, {d7 = id}) end\n");
    rig.pedal().setHostTempo(120.0f);
    rig.knob(4, 80.0f);
    rig.midi(0x90, 40, 100);
    rig.midi(0x90, 44, 100);
    rig.run(1024);
    EXPECT_EQ(rig.position(4, OrganArea::Lower), 4.0f);
    EXPECT_EQ(rig.position(1), 1.0f);
    EXPECT_NEAR(rig.position(2), 2.2f, 1e-5f);
    EXPECT_EQ(rig.position(3), 2.0f);
    rig.midi(0x90, 40, 0);
    rig.run(1024);
    EXPECT_EQ(rig.position(4), 1.0f);
    EXPECT_EQ(rig.position(5), 2.0f);
    EXPECT_EQ(rig.position(7), 0.0f);
    rig.run(4096);
    EXPECT_EQ(rig.position(7), 3.0f);
    EXPECT_EQ(rig.position(8), 0.0f);
    rig.run(19200);
    EXPECT_EQ(rig.position(8), 5.0f);
    EXPECT_EQ(rig.pedal().hookFailures(), 0u);
}

TEST(JaysOrganScript, ANewScriptStartsFromTheDefaultsUnderHeldKeys)
{
    Rig rig("takeover");
    rig.useUser("SetDrawbars(Area.Upper, {d8 = 8}) LinkManuals(true) SetTimer(0, {ms = 5, repeating = true})\n"
                "function OnTimer(id) SetDrawbars(Area.Upper, {d7 = 8}) end\n");
    rig.midi(0x90, 72, 100);
    rig.run(4800);
    EXPECT_EQ(rig.position(7), 8.0f);
    rig.writeUser("SetDrawbars(Area.Upper, {d6 = 2})");
    rig.run(48000);
    EXPECT_EQ(rig.position(8), 0.0f);
    EXPECT_EQ(rig.position(7), 0.0f);
    EXPECT_EQ(rig.position(6), 2.0f);
    EXPECT_EQ(rig.position(6, OrganArea::Lower), 0.0f);
    EXPECT_GT(peak(rig.run(480)), 0.05f);
    // A file that does not load changes nothing.
    rig.writeUser("SetDrawbars(Area.Upper, {d6 = ");
    rig.run(48000);
    EXPECT_EQ(rig.pedal().getScriptStatus(), 3.0f);
    EXPECT_EQ(rig.position(6), 2.0f);
}

TEST(JaysOrganScript, AFailingHookKeepsTheSound)
{
    Rig rig("failing");
    rig.useUser("SetDrawbars(Area.Upper, {d6 = 2})\nfunction OnControl(knob, value) error('x') end\n");
    rig.midi(0x90, 72, 100);
    rig.knob(1, 10.0f);
    rig.run(4800);
    EXPECT_EQ(rig.pedal().hookFailures(), 1u);
    EXPECT_EQ(rig.position(6), 2.0f);
    EXPECT_GT(peak(rig.run(480)), 0.05f);
}

TEST(JaysOrganFactory, EveryScriptPlaysAllAreasWithoutErrors)
{
    for (size_t i = 0; i < c_factoryScripts; ++i)
    {
        const std::string name = c_jaysOrganScriptEntries[i].name;
        ASSERT_EQ(c_jaysOrganScriptEntries[i].origin, script::Origin::Factory);
        for (const int note : {30, 50, 72})
        {
            Rig rig(name);
            rig.useFactory(i);
            rig.midi(0x90, note, 100);
            rig.run(9600);
            EXPECT_GT(peak(rig.run(9600)), 0.01f) << name << " note " << note;
        }
        Rig rig(name);
        rig.useFactory(i);
        for (int knob = 1; knob <= 5; ++knob)
        {
            for (const float value : {0.0f, 100.0f, 33.0f})
            {
                rig.knob(knob, value);
                rig.run(2048);
            }
        }
        EXPECT_LT(peak(playPhrase(rig)), 0.95f) << name;
        EXPECT_EQ(rig.pedal().getScriptStatus(), 1.0f) << name;
        EXPECT_EQ(rig.pedal().hookFailures(), 0u) << name;
        EXPECT_EQ(rig.pedal().getDropped(), 0.0f) << name;
        EXPECT_FALSE(fs::exists(scriptFolder() + "/" + name + ".log"));
    }
}

constexpr std::array<const char*, 5> c_knobNames{"Colour", "Shape", "Percussion", "Click", "Bass"};

TEST(JaysOrganFactory, PercussionClickAndBassMeanTheSameInEveryScript)
{
    for (size_t i = 0; i < c_factoryScripts; ++i)
    {
        const std::string name = c_jaysOrganScriptEntries[i].name;
        if (name == "drawbars")
        {
            continue; // there the knobs are the drawbars
        }
        const auto level = [&](const std::array<float, 3>& lastKnobs, const int note, const size_t samples)
        {
            Rig rig(name);
            for (int knob = 3; knob <= 5; ++knob)
            {
                rig.knob(knob, lastKnobs[static_cast<size_t>(knob - 3)]);
            }
            rig.useFactory(i);
            rig.midi(0x90, note, 100);
            const auto out = rig.run(samples);
            double sum = 0.0;
            for (const float x : out)
            {
                sum += static_cast<double>(x) * static_cast<double>(x);
            }
            return std::sqrt(sum / static_cast<double>(samples));
        };
        EXPECT_EQ(level({0.0f, 0.0f, 0.0f}, 30, 4800), 0.0) << name << ": Bass at 0 silences the pedal";
        // Gospel and Full organ have every pedal drawbar full at 50 already.
        EXPECT_GE(level({0.0f, 0.0f, 100.0f}, 30, 9600), level({0.0f, 0.0f, 50.0f}, 30, 9600)) << name;
        EXPECT_GT(level({0.0f, 0.0f, 50.0f}, 30, 9600), level({0.0f, 0.0f, 25.0f}, 30, 9600)) << name;
        EXPECT_GT(level({100.0f, 0.0f, 50.0f}, 72, 4800), 1.03 * level({0.0f, 0.0f, 50.0f}, 72, 4800)) << name;
        EXPECT_NE(level({0.0f, 100.0f, 50.0f}, 72, 480), level({0.0f, 0.0f, 50.0f}, 72, 480)) << name;
    }
}

TEST(JaysOrganFactory, EveryKnobOfEveryScriptIsHeardAndExplained)
{
    for (size_t i = 0; i < c_factoryScripts; ++i)
    {
        const std::string name = c_jaysOrganScriptEntries[i].name;
        const std::string text = readFile(scriptFolder() + "/" + name + ".lua");
        for (int knob = 1; knob <= 5; ++knob)
        {
            EXPECT_NE(text.find("\n-- " + std::string(c_knobNames[static_cast<size_t>(knob - 1)]) + ": "),
                      std::string::npos)
                << name << " " << knob;
            const auto play = [&](const float value)
            {
                Rig rig(name);
                rig.knob(knob, value);
                rig.useFactory(i);
                return playPhrase(rig);
            };
            const auto low = play(0.0f);
            const auto high = play(100.0f);
            float largest = 0.0f;
            for (size_t n = 0; n < low.size(); ++n)
            {
                largest = std::max(largest, std::fabs(low[n] - high[n]));
            }
            EXPECT_GT(largest, 0.003f) << name << " " << c_knobNames[static_cast<size_t>(knob - 1)];
        }
    }
}

TEST(JaysOrganFactory, AKnobTurnedLaterGivesTheSameDrawbarsAsAtTheStart)
{
    for (size_t i = 0; i < c_factoryScripts; ++i)
    {
        const std::string name = c_jaysOrganScriptEntries[i].name;
        if (name == "slow-drift" || name == "drawbar-steps")
        {
            continue; // they move with the time
        }
        constexpr std::array<float, 5> c_values{80.0f, 20.0f, 65.0f, 90.0f, 35.0f};
        Rig before(name + "-before");
        Rig after(name + "-after");
        after.useFactory(i);
        after.run(1024);
        for (int knob = 1; knob <= 5; ++knob)
        {
            before.knob(knob, c_values[static_cast<size_t>(knob - 1)]);
            after.knob(knob, c_values[static_cast<size_t>(knob - 1)]);
        }
        before.useFactory(i);
        after.run(2048);
        for (const auto area : {OrganArea::Upper, OrganArea::Lower, OrganArea::Pedal})
        {
            for (size_t d = 1; d <= 8; ++d)
            {
                const auto a = before.drawbar(area, d);
                const auto b = after.drawbar(area, d);
                EXPECT_NEAR(a.position, b.position, 1e-5f) << name << " " << d;
                EXPECT_EQ(a.semitones, b.semitones) << name << " " << d;
                EXPECT_NEAR(a.pressure, b.pressure, 1e-5f) << name << " " << d;
                EXPECT_NEAR(a.slide, b.slide, 1e-5f) << name << " " << d;
            }
        }
    }
}

TEST(JaysOrganFactory, EveryExampleLoadsAndRunsClean)
{
    std::vector<fs::path> files;
    for (const auto& file : fs::directory_iterator(scriptFolder() + "/examples"))
    {
        files.push_back(file.path());
    }
    std::sort(files.begin(), files.end());
    ASSERT_GE(files.size(), 7u);
    for (const auto& file : files)
    {
        Rig rig("example-" + file.stem().string());
        rig.useUser(readFile(file));
        rig.knob(1, 90.0f);
        EXPECT_GT(peak(playPhrase(rig)), 0.05f) << file.filename();
        EXPECT_EQ(rig.pedal().getScriptStatus(), 1.0f) << file.filename();
        EXPECT_EQ(rig.pedal().hookFailures(), 0u) << file.filename();
        EXPECT_EQ(rig.pedal().getDropped(), 0.0f) << file.filename();
    }
}

TEST(JaysOrganFactory, RegistrationsAreReadAsNineDigits)
{
    Rig rig("registration");
    rig.useUser("import 'organ'\nOrgan.set(Area.Upper, '12 3456 789')\nOrgan.set(Area.Lower, '88 8000 648')\n");
    for (size_t d = 1; d <= 6; ++d)
    {
        EXPECT_EQ(rig.position(d), static_cast<float>(d));
    }
    // 1 1/3' (8, 31 semitones) wins over 1 3/5' (7); 9 is taken as 8.
    EXPECT_EQ(rig.position(7), 8.0f);
    EXPECT_EQ(rig.drawbar(OrganArea::Upper, 7).semitones, 31);
    EXPECT_EQ(rig.position(8), 8.0f);
    EXPECT_EQ(rig.position(7, OrganArea::Lower), 6.0f);
    EXPECT_EQ(rig.drawbar(OrganArea::Lower, 7).semitones, 28);
}

TEST(JaysOrganFactory, ReggaeIsTheBubbleWithItsKnobsInTheMiddle)
{
    size_t index = 0;
    while (std::string(c_jaysOrganScriptEntries[index].name) != "reggae")
    {
        ++index;
    }
    Rig rig("reggae");
    rig.useFactory(index);
    constexpr std::array<float, 8> c_bubble{8.0f, 0.0f, 0.0f, 0.0f, 0.0f, 0.0f, 0.0f, 8.0f};
    for (size_t d = 1; d <= 8; ++d)
    {
        EXPECT_EQ(rig.position(d), c_bubble[d - 1]) << d;
        EXPECT_EQ(rig.position(d, OrganArea::Lower), c_bubble[d - 1]) << d;
    }
}

TEST(JaysOrganFactory, PressureSwellBringsTheHarmonicsOneAfterAnother)
{
    size_t index = 0;
    while (std::string(c_jaysOrganScriptEntries[index].name) != "pressure-swell")
    {
        ++index;
    }
    Rig rig("swell");
    rig.knob(1, 100.0f);
    rig.knob(2, 100.0f);
    rig.useFactory(index);
    const auto at = [&rig](const size_t number, const float pressure)
    {
        const auto drawbar = rig.drawbar(OrganArea::Upper, number);
        return drawbar.position + drawbar.pressure * pressure;
    };
    EXPECT_GT(at(4, 0.2f), 0.0f);
    EXPECT_LE(at(5, 0.15f), 0.0f);
    EXPECT_GT(at(5, 0.3f), 0.0f);
    EXPECT_LE(at(8, 0.45f), 0.0f);
    for (const size_t number : {2, 4, 5, 6, 7, 8})
    {
        EXPECT_NEAR(at(number, 1.0f), 8.0f, 1e-4f) << number;
    }
}

/// The host's side of the request to set the Script port.
struct ChangeRequestStub
{
    ChangeRequestStub()
    {
        feature.handle = this;
        feature.request_change = [](LV2_ControlInputPort_Change_Request_Handle handle, uint32_t, const float value)
        {
            static_cast<ChangeRequestStub*>(handle)->values.push_back(value);
            return LV2_CONTROL_INPUT_PORT_CHANGE_SUCCESS;
        };
        request.bind(&feature, 5);
    }

    std::vector<float> values;
    LV2_ControlInputPort_Change_Request feature{};
    ControlRequest request;
};

TEST(JaysOrganPedal, AProgramChangeSelectsTheScriptsInTheOrderOfTheMenuAndAsksTheHostToShowIt)
{
    Rig rig("program");
    ChangeRequestStub host;
    rig.pedal().setControlRequest(host.request);
    for (int slot = 1; slot <= 8; ++slot)
    {
        rig.writeUser("SetDrawbars(Area.Upper, {d1 = " + std::to_string(slot) + "})\n", slot);
    }
    rig.useFactory(1);
    std::vector<float> expected;
    for (size_t program = 0; program < c_jaysOrganScriptEntries.size(); ++program)
    {
        rig.midi(0xC3, static_cast<int>(program), 0);
        rig.run(512);
        expected.push_back(static_cast<float>(program));
        if (program >= c_factoryScripts)
        {
            EXPECT_EQ(rig.position(1), static_cast<float>(program - c_factoryScripts + 1));
            continue;
        }
        const std::string name = c_jaysOrganScriptEntries[program].name;
        if (name == "slow-drift" || name == "drawbar-steps")
        {
            continue; // they move with the time
        }
        Rig selected("selected");
        selected.useFactory(program);
        selected.run(512);
        for (size_t d = 1; d <= 8; ++d)
        {
            EXPECT_NEAR(rig.position(d), selected.position(d), 0.05f) << name;
        }
    }
    EXPECT_EQ(host.values, expected);
    rig.midi(0xC0, static_cast<int>(c_jaysOrganScriptEntries.size()), 0);
    rig.midi(0xC0, 127, 0);
    rig.run(512);
    EXPECT_EQ(rig.position(1), 8.0f) << "beyond the list";
    EXPECT_EQ(host.values, expected);
    rig.pedal().setScript(c_firstUserScript);
    rig.run(512);
    EXPECT_EQ(rig.position(1), 1.0f) << "the Script setting wins over the program change before it";
}

TEST(JaysOrganPedal, WithMpeChannelsOutsideTheZoneReachNeitherTheScriptNorTheSelection)
{
    Rig rig("outside");
    rig.useUser("SetDrawbars(Area.Upper, {d1 = 1})\n"
                "function OnNoteOn(area, note, keys) SetDrawbars(Area.Upper, {d1 = 5}) end\n");
    rig.writeUser("SetDrawbars(Area.Upper, {d1 = 8})\n", 2);
    rig.pedal().setMpe(1.0f);
    rig.pedal().setMpeUpper(4.0f);
    rig.midi(0x97, 72, 100);
    rig.midi(0xC7, 18, 0); // User 2
    rig.run(1024);
    EXPECT_EQ(rig.position(1), 1.0f);
    rig.midi(0x93, 72, 100);
    rig.run(1024);
    EXPECT_EQ(rig.position(1), 5.0f);
    rig.midi(0xC3, 18, 0);
    rig.run(1024);
    EXPECT_EQ(rig.position(1), 8.0f);
}

}
