#pragma once

#include <cstdint>
#include <cstring>
#include <optional>

#include "lv2/ControlInputPortChangeRequest.h"
#include "lv2/atom/atom.h"
#include "lv2/urid/urid.h"
#include "lv2/worker/worker.h"

namespace jp
{

/**
 * @brief What a time:Position event of the host says about its transport (LV2 time extension).
 *
 * A value the event does not carry is empty. speed is 0 while the transport is stopped, bar counts from 0, barBeat is
 * the position within the bar in beats, frame the transport's position in samples.
 */
struct TransportPosition
{
    std::optional<float> speed;
    std::optional<int64_t> frame;
    std::optional<int64_t> bar;
    std::optional<double> barBeat;
    std::optional<float> beatsPerBar;
    std::optional<float> beatsPerMinute;
};

/**
 * @brief The MIDI output port of a plugin, as the pedal sees it: a sink for messages of 1 to 3 bytes and for
 * complete system exclusive messages (F0 ... F7, any length) that the adapter turns into atom events of the port's
 * sequence.
 *
 * The adapter empties the sequence at the start of every run() (an output sequence that is not written each cycle
 * would repeat old events), and tells the sink where the current process() or midi() call starts in the block. A
 * frame passed to send() counts from there, so a pedal answering an input event in midi() uses frame 0 and keeps the
 * event's position, and a pedal that decides inside process() may place a message at any later sample of the call or
 * of the block. Events are stored in the order of their frames: a frame before the last one written is raised to it
 * and a frame past the end of the block is lowered to the last sample, so the sequence is always valid. A message
 * that does not fit into the host's buffer, is empty, is longer than 3 bytes without being a complete system
 * exclusive message (first byte F0, last byte F7), or has no connected port is dropped and counted in dropped(),
 * never blocking. A system exclusive message is one event (LV2 MIDI: one complete message per event); splitting it
 * for a slow transport is the host's job. Real-time safe; audio thread only.
 */
class MidiOutput
{
  public:
    /// Empties the sequence (null if the port is not connected) and sets the block length. The size the host stored
    /// in the atom before run() is the capacity of the buffer.
    void begin(LV2_Atom_Sequence* sequence, const LV2_URID sequenceType, const LV2_URID midiEventType,
               const uint32_t blockFrames) noexcept
    {
        m_sequence = sequence;
        m_midiEventType = midiEventType;
        m_blockFrames = blockFrames;
        m_callOffset = 0;
        m_lastFrame = 0;
        m_capacity = 0;
        if (sequence != nullptr)
        {
            m_capacity = sequence->atom.size;
            sequence->atom.type = sequenceType;
            sequence->atom.size = sizeof(LV2_Atom_Sequence_Body);
            sequence->body.unit = 0;
            sequence->body.pad = 0;
        }
    }

    /// Frame of the block at which the call that is about to start begins.
    void setCallOffset(const uint32_t offset) noexcept
    {
        m_callOffset = offset;
    }

    /// Writes a message at frame samples after the start of the current call. Returns false if it was dropped.
    bool send(const uint32_t frame, const uint8_t* message, const uint32_t size) noexcept
    {
        constexpr uint32_t c_eventHeader{static_cast<uint32_t>(sizeof(LV2_Atom_Event))};
        const bool sysex = size > 3 && message[0] == 0xF0 && message[size - 1] == 0xF7;
        // size is checked against the capacity first, so the sums below cannot wrap
        const uint32_t padded = size > m_capacity ? 0u : (c_eventHeader + size + 7u) & ~7u;
        if (m_sequence == nullptr || size == 0 || (size > 3 && !sysex) || m_blockFrames == 0 || size > m_capacity ||
            m_capacity < m_sequence->atom.size + padded)
        {
            ++m_dropped;
            return false;
        }
        uint32_t position = m_callOffset + frame;
        position = position >= m_blockFrames ? m_blockFrames - 1 : position;
        position = position < m_lastFrame ? m_lastFrame : position;
        m_lastFrame = position;
        auto* base = reinterpret_cast<uint8_t*>(m_sequence) + sizeof(LV2_Atom) + m_sequence->atom.size;
        auto* event = reinterpret_cast<LV2_Atom_Event*>(base);
        event->time.frames = position;
        event->body.type = m_midiEventType;
        event->body.size = size;
        std::memcpy(base + c_eventHeader, message, size);
        m_sequence->atom.size += padded;
        return true;
    }

    /// Messages dropped since the sink was created.
    [[nodiscard]] uint32_t dropped() const noexcept
    {
        return m_dropped;
    }

  private:
    LV2_Atom_Sequence* m_sequence{nullptr};
    LV2_URID m_midiEventType{0};
    uint32_t m_blockFrames{0};
    uint32_t m_callOffset{0};
    uint32_t m_lastFrame{0};
    uint32_t m_capacity{0};
    uint32_t m_dropped{0};
};

/**
 * @brief Asks the host to set one control input of the plugin itself, so that its user interface shows what the plugin
 * has done on its own (lv2/ControlInputPortChangeRequest.h; mod-host has the feature, most hosts do not).
 *
 * The adapter binds it to the port of the setter that the pedal names. request() returns false if the host has no such
 * feature or refused; the port then keeps its old value and the pedal its own state. To be called from run() only
 * (process() or midi()). Real-time safe as far as the host's function is.
 */
class ControlRequest
{
  public:
    void bind(const LV2_ControlInputPort_Change_Request* feature, const uint32_t port) noexcept
    {
        m_feature = feature;
        m_port = port;
    }

    bool request(const float value) noexcept
    {
        return m_feature != nullptr && m_feature->request_change != nullptr &&
               m_feature->request_change(m_feature->handle, m_port, value) == LV2_CONTROL_INPUT_PORT_CHANGE_SUCCESS;
    }

  private:
    const LV2_ControlInputPort_Change_Request* m_feature{nullptr};
    uint32_t m_port{0};
};

/**
 * @brief Start of a job for the host's worker thread (LV2 worker extension), called from the audio thread.
 *
 * The host copies the job, runs the pedal's work() on its worker thread and hands the answer to workResponse() at
 * the start of a later run() (never in the one that scheduled it). Both rings of the host are small: jobs of a few
 * kB and more are refused, and a worker that finishes many jobs within one period loses the answers beyond a few
 * dozen (measured on the Dwarf, docs/device.md), so a job is a wake-up or a small message, and bulk data travels
 * through queues of the pedal. schedule() returns false if the host refused the job; it does not block.
 */
class WorkScheduler
{
  public:
    void setSchedule(const LV2_Worker_Schedule* schedule) noexcept
    {
        m_schedule = schedule;
    }

    bool schedule(const void* data, const uint32_t size) noexcept
    {
        return m_schedule != nullptr && m_schedule->schedule_work(m_schedule->handle, size, data) == LV2_WORKER_SUCCESS;
    }

  private:
    const LV2_Worker_Schedule* m_schedule{nullptr};
};

/**
 * @brief The answer channel of one work() call: respond() hands a message to the host, which delivers it to the
 * pedal's workResponse() on the audio thread. Returns false if the host's response ring is full (the answer is
 * lost). Valid only inside the work() call it was passed to.
 */
class WorkResponder
{
  public:
    WorkResponder(const LV2_Worker_Respond_Function function, const LV2_Worker_Respond_Handle handle) noexcept
        : m_function(function)
        , m_handle(handle)
    {
    }

    bool respond(const void* data, const uint32_t size) noexcept
    {
        return m_function != nullptr && m_function(m_handle, size, data) == LV2_WORKER_SUCCESS;
    }

  private:
    LV2_Worker_Respond_Function m_function;
    LV2_Worker_Respond_Handle m_handle;
};

}
