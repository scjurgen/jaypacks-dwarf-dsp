#pragma once

#include <algorithm>
#include <array>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <string>

#include "lv2/PedalServices.h"
#include "plugins/lab/LabScript.h"
#include "scripting/MidiScheduler.h"
#include "scripting/ScriptDirectory.h"
#include "scripting/ScriptHost.h"
#include "scripting/TempoClock.h"
#include "scripting/Timers.h"

namespace jp
{

/// The entries of the Script port: the plugin's own scripts, then user-1 to user-8 of the user's folder.
struct LabScriptEntry
{
    script::Origin origin;
    const char* name;
};

inline constexpr std::array<LabScriptEntry, 14> c_labScriptEntries{{
    {script::Origin::Factory, "thru"},
    {script::Origin::Factory, "voltages"},
    {script::Origin::Factory, "tones"},
    {script::Origin::Factory, "midi-to-cv"},
    {script::Origin::Factory, "cv-to-midi"},
    {script::Origin::Factory, "envelope"},
    {script::Origin::User, "user-1"},
    {script::Origin::User, "user-2"},
    {script::Origin::User, "user-3"},
    {script::Origin::User, "user-4"},
    {script::Origin::User, "user-5"},
    {script::Origin::User, "user-6"},
    {script::Origin::User, "user-7"},
    {script::Origin::User, "user-8"},
}};

/**
 * @brief A test and utility plugin whose signal path is described by a Lua script: two audio inputs and outputs, two
 * control voltage inputs, four control voltage outputs, MIDI in and out, eight measured values.
 *
 * When a script loads, its calls make a graph (dsp/Graph, plugins/lab/LabScript.h), compiled in the host's worker
 * thread; the pedal takes it at the next call of process() and runs it on every sample, in pieces that end at every
 * 32nd sample since activation or the last restart, where wires into parameters act: the output does not depend on
 * the block size. MIDI reaches the graph at its exact sample, and what the graph sends leaves at its exact sample.
 * The script's hooks run in the worker as in MIDI Script: what they send leaves the latency (ms) after the event that
 * caused it, and Set() acts at the next block. A new value on restart starts timelines, oscillators, noise and
 * readings again. A script that does not load (also: a graph with a mistake) leaves the previous one running.
 *
 * X and Y (0 to 100) are read by GetX() and GetY() and are the graph inputs x and y. Voltages are in volts, audio is
 * full scale +-1.
 */
class LabPedal : private graph::MidiSink
{
  public:
    static constexpr size_t c_audioInputs{2};
    static constexpr size_t c_cvInputs{2};
    static constexpr size_t c_audioOutputs{2};
    static constexpr size_t c_cvOutputs{4};

    LabPedal() = default;

    ~LabPedal() override
    {
        delete m_graph;
    }

    LabPedal(const LabPedal&) = delete;
    LabPedal& operator=(const LabPedal&) = delete;

    // --- lifecycle ---

    void setSampleRate(const float sampleRate)
    {
        m_sampleRate = sampleRate;
        m_binder.setSampleRate(sampleRate);
        m_clock.configure(static_cast<double>(sampleRate), midi_script::c_ticksPerQuarter);
        m_clock.setTempo(m_tempo);
        m_midi.setBudget(c_messagesPerWindow, static_cast<uint32_t>(sampleRate * c_windowSeconds));
        script::HostConfig config;
        config.factoryDir = m_factoryDirectory;
        config.userDir = m_userDirectory;
        config.sampleRate = static_cast<double>(sampleRate);
        config.timerCommandBase = lab_script::c_timerCommandBase;
        m_script.configure(config);
        updateLatency();
    }

    /// Loads the selected script at once (not from the audio thread): the first block already runs its graph.
    void reset()
    {
        m_ready = true;
        m_midi.panic(m_now);
        m_timers.clear();
        if (m_clock.running())
        {
            m_clock.stop();
        }
        m_seenFailures = m_script.hookFailures();
        m_graphTime = 0;
        m_seenGeneration = 0;
        select();
        m_script.work();
        takeGraph(m_script.readyGeneration());
        if (m_graph != nullptr)
        {
            m_pieceStart = 0;
            m_graph->graph->restart(); // the graph that stays when the script did not load again
        }
    }

    // --- controls ---

    /// The Script port: 0 to 5 the plugin's scripts, 6 to 13 the user's user-1 to user-8.
    void setScript(const float value)
    {
        m_scriptIndex =
            static_cast<size_t>(std::clamp(std::lround(value), 0L, static_cast<long>(c_labScriptEntries.size() - 1)));
        if (m_ready)
        {
            select();
        }
    }

    void setX(const float value) noexcept
    {
        m_x = std::clamp(value, 0.0f, 100.0f);
        m_script.setValue(0, static_cast<double>(m_x));
    }

    void setY(const float value) noexcept
    {
        m_y = std::clamp(value, 0.0f, 100.0f);
        m_script.setValue(1, static_cast<double>(m_y));
    }

    /// Any new value starts the graph again.
    void setRestart(const float value) noexcept
    {
        if (value != m_restartId)
        {
            m_restartId = value;
            m_restartPending = true;
        }
    }

    void setTempo(const float beatsPerMinute) noexcept
    {
        m_tempo = beatsPerMinute;
        m_clock.setTempo(static_cast<double>(beatsPerMinute));
    }

    void setLatency(const float milliseconds) noexcept
    {
        m_latencyMs = milliseconds;
        updateLatency();
    }

    // --- control outputs ---

    /// script::ScriptState: 0 idle, 1 ok, 2 file missing, 3 compile or graph error, 4 runtime error, 5 over the
    /// budget, 6 out of memory.
    [[nodiscard]] float getScriptStatus() const noexcept
    {
        return static_cast<float>(m_script.state());
    }

    /// The restart value the graph was last started with.
    [[nodiscard]] float getRestartId() const noexcept
    {
        return m_startedId;
    }

    [[nodiscard]] float getRead1() const noexcept
    {
        return read(0);
    }

    [[nodiscard]] float getRead2() const noexcept
    {
        return read(1);
    }

    [[nodiscard]] float getRead3() const noexcept
    {
        return read(2);
    }

    [[nodiscard]] float getRead4() const noexcept
    {
        return read(3);
    }

    [[nodiscard]] float getRead5() const noexcept
    {
        return read(4);
    }

    [[nodiscard]] float getRead6() const noexcept
    {
        return read(5);
    }

    [[nodiscard]] float getRead7() const noexcept
    {
        return read(6);
    }

    [[nodiscard]] float getRead8() const noexcept
    {
        return read(7);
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
        setScriptDirectories(base + "/scripts", script::userScriptDirectory("lab"));
    }

    /// The folders of the plugin's and of the user's scripts. Before setSampleRate().
    void setScriptDirectories(const std::string& factory, const std::string& user)
    {
        m_factoryDirectory = factory;
        m_userDirectory = user;
    }

    void setMidiOutput(MidiOutput& output) noexcept
    {
        m_out = &output;
    }

    void setWorkScheduler(WorkScheduler& scheduler) noexcept
    {
        m_script.setWorkScheduler(scheduler);
    }

    void work(const void* /*data*/, const uint32_t /*size*/, WorkResponder& /*responder*/) noexcept
    {
        m_script.work();
    }

    void workResponse(const void* /*data*/, const uint32_t /*size*/) noexcept {}

    // --- audio thread ---

    /// A message of the input at the sample the pedal is at (the adapter cut the block here).
    void midi(const uint8_t* message, const uint32_t size) noexcept
    {
        if (m_graph != nullptr)
        {
            m_graph->graph->midi(message, size);
        }
        MidiScriptEvent event;
        if (midi_script::eventOf(message, size, event) && m_script.wantsHook(midi_script::hookOf(event.kind)))
        {
            m_script.pushEvent(event, m_now);
        }
    }

    /// in: two audio and two CV buffers; out: two audio and four CV buffers. An output may be an input buffer.
    void process(const float* const* in, float* const* out, const size_t numSamples) noexcept
    {
        const auto frames = static_cast<uint32_t>(numSamples);
        m_script.advance(frames);
        const uint32_t ready = m_script.readyGeneration();
        takeGraph(ready);
        drain(ready);
        runClock();
        const uint64_t limit = m_now + frames + m_latencyFrames;
        script::announce(m_clock, m_timers, limit, [this](const script::CoreEvent& event) { forward(event); });
        restartIfAsked();
        render(in, out, numSamples);
        if (m_out != nullptr)
        {
            m_midi.emit(*m_out, m_now, frames);
        }
        m_now += frames;
    }

  private:
    static constexpr uint32_t c_messagesPerWindow{128};
    static constexpr double c_windowSeconds{0.0027};
    static constexpr size_t c_graphInputs{6};  ///< the four input ports, x and y
    static constexpr size_t c_graphOutputs{6}; ///< the six output ports

    void select() noexcept
    {
        const LabScriptEntry& entry = c_labScriptEntries[m_scriptIndex];
        m_script.select(entry.origin, entry.name);
    }

    void updateLatency() noexcept
    {
        m_latencyFrames = static_cast<uint64_t>(std::lround(static_cast<double>(m_latencyMs) * 0.001 * m_sampleRate));
        m_latencyFrames = std::max<uint64_t>(m_latencyFrames, 1);
    }

    [[nodiscard]] float read(const size_t slot) const noexcept
    {
        return m_graph != nullptr ? m_graph->graph->nodeValue(m_graph->reads[slot]) : 0.0f;
    }

    /// A MIDI message of the graph, frame samples after the start of the piece that runs.
    void send(const uint32_t frame, const uint8_t* message, const uint32_t size) noexcept override
    {
        script::MidiBytes bytes{message[0], size > 1 ? message[1] : uint8_t{0}, size > 2 ? message[2] : uint8_t{0},
                                static_cast<uint8_t>(size)};
        m_midi.schedule(m_now + m_pieceStart + frame, bytes);
    }

    /// Takes every graph whose script has taken over; the newest one runs, the others go back.
    void takeGraph(const uint32_t ready) noexcept
    {
        while (LabGraph* next = m_binder.pending(ready))
        {
            if (m_graph != nullptr)
            {
                m_pieceStart = 0;
                m_graph->graph->release();
                m_binder.retire(m_graph);
            }
            m_graph = next;
            m_graph->graph->setMidiSink(this);
        }
    }

    void restartIfAsked() noexcept
    {
        if (!m_restartPending)
        {
            return;
        }
        m_restartPending = false;
        m_startedId = m_restartId;
        m_graphTime = 0;
        if (m_graph != nullptr)
        {
            m_pieceStart = 0;
            m_graph->graph->restart();
        }
    }

    /// The graph over the block, in pieces that end where the next control tick is due.
    void render(const float* const* in, float* const* out, const size_t numSamples) noexcept
    {
        for (size_t done = 0; done < numSamples;)
        {
            const size_t phase = static_cast<size_t>(m_graphTime % c_labTick);
            const size_t n = std::min(c_labTick - phase, numSamples - done);
            std::fill_n(m_xBuffer.data(), n, m_x);
            std::fill_n(m_yBuffer.data(), n, m_y);
            const std::array<const float*, c_graphInputs> inputs{in[0] + done, in[1] + done,     in[2] + done,
                                                                 in[3] + done, m_xBuffer.data(), m_yBuffer.data()};
            std::array<float*, c_graphOutputs> outputs{};
            for (size_t i = 0; i < c_graphOutputs; ++i)
            {
                outputs[i] = out[i] + done;
            }
            if (m_graph != nullptr)
            {
                m_pieceStart = done;
                m_graph->graph->process(inputs.data(), outputs.data(), n, phase == 0);
            }
            else
            {
                for (float* output : outputs)
                {
                    std::fill_n(output, n, 0.0f);
                }
            }
            m_graphTime += n;
            done += n;
        }
        m_pieceStart = 0;
    }

    void runClock() noexcept
    {
        if (!m_clock.running())
        {
            m_clock.start(m_now + m_latencyFrames);
        }
    }

    void forward(const script::CoreEvent& event) noexcept
    {
        if (m_script.wantsCoreHook(event.kind))
        {
            m_script.pushCoreEvent(event);
        }
    }

    /// What the script has called since the last block, up to the generation whose graph runs. A new script and a
    /// hook that failed end the sounding notes and the timers; the calls of a failed hook are dropped.
    void drain(const uint32_t ready) noexcept
    {
        if (ready != m_seenGeneration)
        {
            m_seenGeneration = ready;
            m_midi.panic(m_now);
            m_timers.clear();
        }
        const uint32_t failures = m_script.hookFailures();
        const bool failed = failures != m_seenFailures;
        if (failed)
        {
            m_seenFailures = failures;
            m_midi.panic(m_now);
            m_timers.clear();
        }

        LabCommand command;
        uint32_t generation = 0;
        uint64_t time = 0;
        while (m_script.peekCommand(command, generation, time) && generation <= ready)
        {
            m_script.discardCommand();
            if (!failed)
            {
                apply(command, time != 0 ? time : m_now);
            }
        }
        script::TimerRequest request;
        while (m_script.popTimerRequest(request))
        {
            if (!failed)
            {
                m_timers.apply(request, m_clock, m_now);
            }
        }
    }

    [[nodiscard]] uint64_t span(const float milliseconds, const float ticks) const noexcept
    {
        return m_clock.msToSamples(static_cast<double>(milliseconds)) +
               m_clock.ticksToSamples(static_cast<double>(ticks));
    }

    void apply(const LabCommand& command, const uint64_t stamp) noexcept
    {
        if (command.kind == LabCommand::Kind::Set)
        {
            if (m_graph != nullptr)
            {
                m_graph->graph->setParameter(command.node, command.parameter, command.value);
            }
            return;
        }
        const MidiScriptCommand& midi = command.midi;
        const uint64_t due = stamp + m_latencyFrames + span(midi.delayMs, midi.delayTicks);
        const script::MidiBytes message{midi.bytes[0], midi.bytes[1], midi.bytes[2], midi.size};
        switch (midi.kind)
        {
            case MidiScriptCommand::Kind::Message:
                m_midi.schedule(due, message);
                break;
            case MidiScriptCommand::Kind::Note:
            {
                uint64_t length = span(midi.lengthMs, midi.lengthTicks);
                length = length == 0 ? m_clock.ticksToSamples(1.0) : length;
                length = std::max<uint64_t>(length, 1);
                if (m_midi.schedule(due, message))
                {
                    m_midi.schedule(
                        due + length,
                        script::MidiBytes{static_cast<uint8_t>(0x80 | (message.status & 0x0F)), message.data1, 64, 3});
                }
                break;
            }
            case MidiScriptCommand::Kind::Panic:
                m_midi.panic(m_now);
                m_timers.clear();
                for (uint8_t channel = 0; channel < 16; ++channel)
                {
                    m_midi.schedule(m_now,
                                    script::MidiBytes{static_cast<uint8_t>(0xB0 | channel), c_allNotesOff, 0, 3});
                }
                break;
        }
    }

    static constexpr uint8_t c_allNotesOff{123};

    float m_sampleRate{48000.0f};
    float m_tempo{120.0f};
    float m_latencyMs{12.0f};
    float m_x{50.0f};
    float m_y{50.0f};
    float m_restartId{0.0f};
    float m_startedId{0.0f};
    bool m_restartPending{false};
    bool m_ready{false};
    size_t m_scriptIndex{0};
    size_t m_pieceStart{0};
    uint64_t m_latencyFrames{576};
    uint64_t m_now{1};
    uint64_t m_graphTime{0};
    uint32_t m_seenGeneration{0};
    uint32_t m_seenFailures{0};
    std::string m_factoryDirectory;
    std::string m_userDirectory;
    std::array<float, c_labTick> m_xBuffer{};
    std::array<float, c_labTick> m_yBuffer{};
    MidiOutput* m_out{nullptr};
    script::TempoClock m_clock;
    script::TimerBank m_timers;
    script::MidiScheduler<512> m_midi;
    LabBinder m_binder;
    LabGraph* m_graph{nullptr};
    script::ScriptHost<MidiScriptEvent, LabCommand, 256, 512> m_script{m_binder};
};

}
