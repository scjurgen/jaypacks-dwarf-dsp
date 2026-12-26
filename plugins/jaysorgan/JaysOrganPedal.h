#pragma once

#include <algorithm>
#include <array>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <string>

#include "lv2/PedalServices.h"
#include "plugins/jaysorgan/JaysOrganEngine.h"
#include "plugins/jaysorgan/JaysOrganScript.h"
#include "scripting/ScriptDirectory.h"
#include "scripting/ScriptHost.h"
#include "scripting/TempoClock.h"
#include "scripting/Timers.h"

namespace jp
{

/// The entries of the Script port: the plugin's own scripts, then user-1 to user-8 of the user's folder.
struct JaysOrganScriptEntry
{
    script::Origin origin;
    const char* name;
};

inline constexpr std::array<JaysOrganScriptEntry, 25> c_jaysOrganScriptEntries{{
    {script::Origin::Factory, "drawbars"},      {script::Origin::Factory, "jazz"},
    {script::Origin::Factory, "gospel"},        {script::Origin::Factory, "rock"},
    {script::Origin::Factory, "ballad"},        {script::Origin::Factory, "reggae"},
    {script::Origin::Factory, "full-organ"},    {script::Origin::Factory, "morph-ab"},
    {script::Origin::Factory, "morph-square"},  {script::Origin::Factory, "slow-drift"},
    {script::Origin::Factory, "swell-in"},      {script::Origin::Factory, "drawbar-steps"},
    {script::Origin::Factory, "odd-intervals"}, {script::Origin::Factory, "pressure-swell"},
    {script::Origin::Factory, "y-colour"},      {script::Origin::Factory, "four-corners"},
    {script::Origin::Factory, "bell-touch"},    {script::Origin::User, "user-1"},
    {script::Origin::User, "user-2"},           {script::Origin::User, "user-3"},
    {script::Origin::User, "user-4"},           {script::Origin::User, "user-5"},
    {script::Origin::User, "user-6"},           {script::Origin::User, "user-7"},
    {script::Origin::User, "user-8"},
}};

/**
 * @brief The Jays Organ plugin: a tonewheel organ (JaysOrganEngine) whose sound a Lua script decides. MIDI in, one
 * audio output.
 *
 * The face has the volume and five knobs: Colour, Shape, Percussion, Click and Bass (user1 to user5). What they do is
 * up to the script, which says so in its header comment and reads them with GetUser1() to GetUser5() or is told by
 * OnControl(knob, value); the factory scripts keep to the names, but for Drawbars.
 *
 * The script runs in the host's worker thread, a block or two behind the audio. Notes, pressure, Y and bend never pass
 * through it; it only sets where drawbars and the rest go, and the engine glides there. Commands act at the first block
 * boundary after they arrive. The clock (OnTick) and the timers run from the activation on, at the tempo of the board.
 *
 * Program change selects a script in the order of the Script port: 0 is the first, the user scripts follow the factory
 * scripts. The last of port and program change wins, and the script that is selected already goes on. The host is asked
 * to set the Script port (ControlRequest, lv2/PedalServices.h); on a host without that feature only the sound changes.
 * Programs beyond the list do nothing.
 *
 * A new script (selected, or reloaded from its file) starts from the defaults of the engine and replaces the old sound
 * in one step, under held keys too; the drawbars glide. A file that does not load changes nothing. A hook that fails
 * ends only its own call.
 */
class JaysOrganPedal
{
  public:
    static constexpr float c_defaultKnob{50.0f};

    explicit JaysOrganPedal(const uint64_t seedValue = Random::c_defaultSeed)
        : m_engine(seedValue)
    {
        m_knobs.fill(c_defaultKnob);
        m_sentKnobs = m_knobs;
        for (size_t i = 0; i < m_knobs.size(); ++i)
        {
            setKnob(i, c_defaultKnob);
        }
    }

    // --- lifecycle ---

    void setSampleRate(const float sampleRate)
    {
        m_engine.setSampleRate(sampleRate);
        m_clock.configure(static_cast<double>(sampleRate), jays_organ::c_ticksPerQuarter);
        script::HostConfig config;
        config.factoryDir = m_factoryDirectory;
        config.userDir = m_userDirectory;
        config.sampleRate = static_cast<double>(sampleRate);
        config.timerCommandBase = jays_organ::c_timerCommandBase;
        m_script.configure(config);
    }

    /// Not real-time safe: loads the selected script, so that the first block has its sound.
    void reset()
    {
        m_isReady = true;
        m_timers.clear();
        m_clock.stop();
        m_clock.start(m_now);
        m_sentKnobs = m_knobs;
        m_seenGeneration = 0;
        selectScript();
        m_script.work();
        drain();
        m_engine.reset();
    }

    // --- controls ---

    void setVol(const float decibels) noexcept
    {
        m_engine.setVolume(decibels);
    }

    void setUser1(const float percent) noexcept
    {
        setKnob(0, percent);
    }

    void setUser2(const float percent) noexcept
    {
        setKnob(1, percent);
    }

    void setUser3(const float percent) noexcept
    {
        setKnob(2, percent);
    }

    void setUser4(const float percent) noexcept
    {
        setKnob(3, percent);
    }

    void setUser5(const float percent) noexcept
    {
        setKnob(4, percent);
    }

    /// An index of c_jaysOrganScriptEntries.
    void setScript(const float value) noexcept
    {
        const auto last = static_cast<long>(c_jaysOrganScriptEntries.size() - 1);
        changeScript(static_cast<size_t>(std::clamp(std::lround(value), 0L, last)));
    }

    /// The control that a program change moves, and the way to tell the host (lv2/PedalServices.h).
    static constexpr void (JaysOrganPedal::*c_requestedControl)(float) noexcept {&JaysOrganPedal::setScript};

    void setControlRequest(ControlRequest& request) noexcept
    {
        m_scriptRequest = &request;
    }

    /// Every key follows the pressure, Y and (as setMpeBend() says) the pitch bend of its own MIDI channel.
    void setMpe(const float value) noexcept
    {
        m_engine.setMpe(value >= 0.5f);
    }

    /// The channels of the MPE zone, 1 to 16: the master moves all keys, lower to upper play one finger each.
    void setMpeMaster(const float channel) noexcept
    {
        m_mpeMaster = static_cast<int>(std::lround(channel));
        m_engine.setMpeZone(m_mpeMaster, m_mpeLower, m_mpeUpper);
    }

    void setMpeLower(const float channel) noexcept
    {
        m_mpeLower = static_cast<int>(std::lround(channel));
        m_engine.setMpeZone(m_mpeMaster, m_mpeLower, m_mpeUpper);
    }

    void setMpeUpper(const float channel) noexcept
    {
        m_mpeUpper = static_cast<int>(std::lround(channel));
        m_engine.setMpeZone(m_mpeMaster, m_mpeLower, m_mpeUpper);
    }

    /// What pitch bend does (OrganSlide): 0 glides, for an MPE finger nothing, 1 steps in semitones, 2 the same with
    /// new percussion.
    void setMpeBend(const float mode) noexcept
    {
        m_engine.setSlideMode(static_cast<OrganSlide>(std::clamp(static_cast<int>(std::lround(mode)), 0, 2)));
    }

    /// Semitones of a full pitch bend to each side, 0 to 24.
    void setBendRange(const float semitones) noexcept
    {
        m_engine.setBendRange(static_cast<int>(std::lround(semitones)));
    }

    /// The board's tempo, from the port with the designation time:beatsPerMinute.
    void setHostTempo(const float beatsPerMinute) noexcept
    {
        m_clock.setTempo(static_cast<double>(beatsPerMinute));
    }

    // --- control outputs ---

    /// script::ScriptState: 0 idle, 1 ok, 2 file missing, 3 compile error, 4 runtime error, 5 over the budget, 6 out of
    /// memory.
    [[nodiscard]] float getScriptStatus() const noexcept
    {
        return static_cast<float>(m_script.state());
    }

    /// Events and commands lost because a queue was full.
    [[nodiscard]] float getDropped() const noexcept
    {
        return static_cast<float>(m_script.droppedEvents() + m_script.droppedCommands());
    }

    // --- services of the adapter ---

    /// The folder of the bundle (with or without the trailing slash). Before setSampleRate().
    void setBundlePath(const char* folder)
    {
        std::string base = folder != nullptr ? folder : "";
        while (base.size() > 1 && base.back() == '/')
        {
            base.pop_back();
        }
        setScriptDirectories(base + "/scripts", script::userScriptDirectory("jaysorgan"));
    }

    /// The folders of the plugin's and of the user's scripts. Before setSampleRate().
    void setScriptDirectories(const std::string& factory, const std::string& user)
    {
        m_factoryDirectory = factory;
        m_userDirectory = user;
    }

    void setWorkScheduler(WorkScheduler& scheduler) noexcept
    {
        m_script.setWorkScheduler(scheduler);
    }

    /// The host's worker thread: loads and reloads the script and runs its hooks.
    void work(const void* /*data*/, const uint32_t /*size*/, WorkResponder& /*responder*/) noexcept
    {
        m_script.work();
    }

    void workResponse(const void* /*data*/, const uint32_t /*size*/) noexcept {}

    // --- audio thread ---

    void midi(const uint8_t* msg, const uint32_t size) noexcept
    {
        if (size < 2 || !m_engine.accepts(msg[0] & 0x0F))
        {
            return;
        }
        if ((msg[0] & 0xF0) == 0xC0)
        {
            selectByProgramChange(msg[1]);
            return;
        }
        m_engine.midi(msg, size);
        const int status = size >= 3 ? msg[0] & 0xF0 : 0;
        const bool isPlayed = size >= 3 && (msg[1] & 0x7F) <= JaysOrganEngine::c_highestNote;
        const bool isOn = isPlayed && status == 0x90 && msg[2] > 0;
        const bool isOff = isPlayed && (status == 0x80 || (status == 0x90 && msg[2] == 0));
        if ((isOn && m_script.wantsHook(jays_organ::c_noteOnHook)) ||
            (isOff && m_script.wantsHook(jays_organ::c_noteOffHook)))
        {
            JaysOrganEvent event;
            event.kind = isOn ? JaysOrganEvent::Kind::NoteOn : JaysOrganEvent::Kind::NoteOff;
            event.number = msg[1] & 0x7F;
            const OrganArea area = m_engine.areaOf(event.number);
            event.area = static_cast<int>(area);
            event.keys = m_engine.keysDown(area);
            m_script.pushEvent(event, m_now);
        }
    }

    void process(float* out, const size_t numSamples) noexcept
    {
        const auto frames = static_cast<uint32_t>(numSamples);
        m_script.advance(frames);
        drain();
        publishKnobs();
        m_now += frames;
        script::announce(m_clock, m_timers, m_now,
                         [this](const script::CoreEvent& event)
                         {
                             if (m_script.wantsCoreHook(event.kind))
                             {
                                 m_script.pushCoreEvent(event);
                             }
                         });
        m_engine.process(out, numSamples);
    }

    // --- for tests and tools ---

    [[nodiscard]] const JaysOrganEngine& engine() const noexcept
    {
        return m_engine;
    }

    [[nodiscard]] uint32_t hookFailures() const noexcept
    {
        return m_script.hookFailures();
    }

  private:
    void setKnob(const size_t index, const float percent) noexcept
    {
        m_knobs[index] = std::clamp(percent, 0.0f, 100.0f);
        m_script.setValue(index, static_cast<double>(m_knobs[index]));
    }

    void selectByProgramChange(const size_t program) noexcept
    {
        if (program >= c_jaysOrganScriptEntries.size())
        {
            return;
        }
        changeScript(program);
        if (m_scriptRequest != nullptr)
        {
            // also when it was selected already: the host's setting may show another one
            m_scriptRequest->request(static_cast<float>(program));
        }
    }

    void changeScript(const size_t index) noexcept
    {
        if (index != m_scriptIndex)
        {
            m_scriptIndex = index;
            if (m_isReady)
            {
                selectScript();
            }
        }
    }

    void selectScript() noexcept
    {
        const JaysOrganScriptEntry& entry = c_jaysOrganScriptEntries[m_scriptIndex];
        m_script.select(entry.origin, entry.name);
    }

    void publishKnobs() noexcept
    {
        for (size_t i = 0; i < m_knobs.size(); ++i)
        {
            if (m_knobs[i] == m_sentKnobs[i])
            {
                continue;
            }
            m_sentKnobs[i] = m_knobs[i];
            if (m_script.wantsHook(jays_organ::c_controlHook))
            {
                JaysOrganEvent event;
                event.kind = JaysOrganEvent::Kind::Control;
                event.number = static_cast<int>(i) + 1;
                event.value = m_knobs[i];
                m_script.pushEvent(event, m_now);
            }
        }
    }

    void drain() noexcept
    {
        const uint32_t ready = m_script.readyGeneration();
        if (ready != m_seenGeneration)
        {
            m_seenGeneration = ready;
            m_timers.clear();
            m_isLinked = false;
            m_engine.setDefaults();
        }
        JaysOrganCommand command;
        uint32_t generation = 0;
        while (m_script.popCommand(command, generation))
        {
            apply(command);
        }
        script::TimerRequest request;
        while (m_script.popTimerRequest(request))
        {
            m_timers.apply(request, m_clock, m_now);
        }
    }

    void apply(const JaysOrganCommand& command) noexcept
    {
        const auto& value = command.value;
        const auto& isGiven = command.isGiven;
        switch (command.kind)
        {
            case JaysOrganCommand::Kind::Percussion:
                applyPercussion(command);
                break;
            case JaysOrganCommand::Kind::Click:
                if (isGiven[0])
                {
                    m_engine.setClickLevel(value[0] * 0.01f * JaysOrganEngine::c_defaultClick);
                }
                if (isGiven[1])
                {
                    m_engine.setClickLength(value[1] * 0.001f);
                }
                if (isGiven[2])
                {
                    m_engine.setClickBrightness(value[2]);
                }
                break;
            case JaysOrganCommand::Kind::Splits:
                m_engine.setSplits(static_cast<int>(value[0]), static_cast<int>(value[1]));
                break;
            case JaysOrganCommand::Kind::Link:
                m_isLinked = value[0] != 0.0f;
                if (m_isLinked)
                {
                    copyUpperToLower();
                }
                break;
            default:
                applyDrawbars(command);
                break;
        }
    }

    void applyPercussion(const JaysOrganCommand& command) noexcept
    {
        const auto& value = command.value;
        const auto& isGiven = command.isGiven;
        if (isGiven[0])
        {
            m_engine.setPercussionOn(value[0] != 0.0f);
        }
        if (isGiven[1])
        {
            m_engine.setPercussionHarmonic(static_cast<int>(value[1]));
        }
        if (isGiven[2])
        {
            m_engine.setPercussionLevel(value[2]);
        }
        if (isGiven[3])
        {
            m_engine.setPercussionTime(value[3] * 0.001f);
        }
        if (isGiven[4])
        {
            m_engine.setPercussionOnEveryKey(value[4] != 0.0f);
        }
        if (isGiven[5])
        {
            m_engine.setPercussionMutesLast(value[5] != 0.0f);
        }
    }

    void applyDrawbars(const JaysOrganCommand& command) noexcept
    {
        for (size_t i = 0; i < JaysOrganEngine::c_drawbars; ++i)
        {
            if (!command.isGiven[i])
            {
                continue;
            }
            JaysOrganEngine::DrawbarSetting setting = m_engine.getDrawbar(command.area, i);
            switch (command.kind)
            {
                case JaysOrganCommand::Kind::Harmonics:
                    setting.semitones = static_cast<int>(command.value[i]);
                    break;
                case JaysOrganCommand::Kind::Pressure:
                    setting.pressure = command.value[i];
                    break;
                case JaysOrganCommand::Kind::Slide:
                    setting.slide = command.value[i];
                    break;
                default:
                    setting.position = command.value[i];
                    break;
            }
            setDrawbar(command.area, i, setting);
        }
        if (m_isLinked && command.area == OrganArea::Upper)
        {
            copyUpperToLower();
        }
    }

    void setDrawbar(const OrganArea area, const size_t index, const JaysOrganEngine::DrawbarSetting& setting) noexcept
    {
        m_engine.setDrawbar(area, index, setting.semitones, setting.position);
        m_engine.setDrawbarExpression(area, index, setting.pressure, setting.slide);
    }

    void copyUpperToLower() noexcept
    {
        for (size_t i = 0; i < JaysOrganEngine::c_drawbars; ++i)
        {
            setDrawbar(OrganArea::Lower, i, m_engine.getDrawbar(OrganArea::Upper, i));
        }
    }

    JaysOrganEngine m_engine;
    ControlRequest* m_scriptRequest{nullptr};
    int m_mpeMaster{1};
    int m_mpeLower{2};
    int m_mpeUpper{16};
    std::array<float, jays_organ::c_knobs> m_knobs{};
    std::array<float, jays_organ::c_knobs> m_sentKnobs{};
    size_t m_scriptIndex{0};
    bool m_isReady{false};
    bool m_isLinked{false};
    uint32_t m_seenGeneration{0};
    uint64_t m_now{1};
    std::string m_factoryDirectory;
    std::string m_userDirectory;
    script::TempoClock m_clock;
    script::TimerBank m_timers;
    JaysOrganBinder m_binder;
    script::ScriptHost<JaysOrganEvent, JaysOrganCommand, 256, 512> m_script{m_binder};
};

}
