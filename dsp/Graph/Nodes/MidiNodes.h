#pragma once

#include <algorithm>
#include <array>
#include <cmath>
#include <cstddef>
#include <cstdint>

#include "dsp/Graph/Node.h"

namespace jp::graph
{

/**
 * @brief A controller value 0 to 127 as a position 0 to 1 that keeps the ends and the centre: 0, 64 and 127 give
 * 0, 0.5 and 1.
 */
[[nodiscard]] inline double positionOf7Bit(const int value) noexcept
{
    return value <= 64 ? value / 128.0 : 0.5 + (value - 64) / 126.0;
}

/// The controller value nearest to a position 0 to 1 (outside: the end; NaN: 0); the reverse of positionOf7Bit().
[[nodiscard]] inline int valueOfPosition(const double position) noexcept
{
    if (!(position > 0.0))
    {
        return 0;
    }
    if (position >= 1.0)
    {
        return 127;
    }
    return static_cast<int>(std::lround(position <= 0.5 ? position * 128.0 : 64.0 + (position - 0.5) * 126.0));
}

/**
 * @brief The notes of the MIDI input as control voltages: outputs pitch (1 V per octave, 0 V at zeroNote), gate (0 or
 * gateVolts) and velocity (0, 64 and 127 give 0, 5 and 10 V). The newest held note counts; releasing it goes back
 * to the one before. Parameters: channel (0: every channel), zeroNote, gateVolts. All notes off (CC 123) releases
 * everything.
 */
class NoteCvNode : public Node
{
  public:
    void midi(const uint8_t* message, const uint32_t size) noexcept override
    {
        if (size != 3 || (m_channel != 0 && (message[0] & 0x0F) != m_channel - 1))
        {
            return;
        }
        const int status = message[0] & 0xF0;
        if (status == 0x90 && message[2] > 0)
        {
            release(message[1]);
            hold(message[1], message[2]);
        }
        else if (status == 0x80 || status == 0x90)
        {
            release(message[1]);
        }
        else if (status == 0xB0 && message[1] == 123)
        {
            m_count = 0;
        }
        update();
    }

    void process(const float* const*, float* const* outputs, const size_t numSamples) noexcept override
    {
        std::fill_n(outputs[0], numSamples, m_pitch);
        std::fill_n(outputs[1], numSamples, m_count > 0 ? m_gateVolts : 0.0f);
        std::fill_n(outputs[2], numSamples, m_velocity);
    }

    void setParameter(const size_t index, const float value) noexcept override
    {
        if (index == 0)
        {
            m_channel = std::clamp(static_cast<int>(value), 0, 16);
        }
        else if (index == 1)
        {
            m_zeroNote = static_cast<int>(value);
            update();
        }
        else
        {
            m_gateVolts = value;
        }
    }

    void restart() noexcept override
    {
        m_count = 0;
        m_pitch = 0.0f;
        m_velocity = 0.0f;
    }

  private:
    struct Held
    {
        uint8_t note;
        uint8_t velocity;
    };

    using Node::release;

    void hold(const uint8_t note, const uint8_t velocity) noexcept
    {
        if (m_count == m_held.size())
        {
            std::copy(m_held.begin() + 1, m_held.end(), m_held.begin());
            --m_count;
        }
        m_held[m_count++] = {note, velocity};
    }

    void release(const uint8_t note) noexcept
    {
        const auto end = m_held.begin() + static_cast<std::ptrdiff_t>(m_count);
        const auto kept = std::remove_if(m_held.begin(), end, [note](const Held& h) { return h.note == note; });
        m_count = static_cast<size_t>(kept - m_held.begin());
    }

    /// The pitch and velocity of the newest held note; both stay when nothing is held.
    void update() noexcept
    {
        if (m_count > 0)
        {
            m_pitch = static_cast<float>(m_held[m_count - 1].note - m_zeroNote) / 12.0f;
            m_velocity = static_cast<float>(positionOf7Bit(m_held[m_count - 1].velocity) * 10.0);
        }
    }

    std::array<Held, 16> m_held{};
    size_t m_count{0};
    int m_channel{0};
    int m_zeroNote{60};
    float m_gateVolts{10.0f};
    float m_pitch{0.0f};
    float m_velocity{0.0f};
};

/// The last value of one controller as a control voltage between min (0) and max (127). Parameters: channel (0:
/// every channel), controller, min, max.
class CcCvNode : public Node
{
  public:
    void midi(const uint8_t* message, const uint32_t size) noexcept override
    {
        if (size == 3 && (message[0] & 0xF0) == 0xB0 && message[1] == m_controller &&
            (m_channel == 0 || (message[0] & 0x0F) == m_channel - 1))
        {
            m_value = message[2];
        }
    }

    void process(const float* const*, float* const* outputs, const size_t numSamples) noexcept override
    {
        const double position = positionOf7Bit(m_value);
        const float out =
            position >= 1.0 ? m_max : static_cast<float>(m_min + position * (static_cast<double>(m_max) - m_min));
        std::fill_n(outputs[0], numSamples, out);
    }

    void setParameter(const size_t index, const float value) noexcept override
    {
        if (index == 0)
        {
            m_channel = std::clamp(static_cast<int>(value), 0, 16);
        }
        else if (index == 1)
        {
            m_controller = static_cast<int>(value);
        }
        else
        {
            (index == 2 ? m_min : m_max) = value;
        }
    }

    void restart() noexcept override
    {
        m_value = 0;
    }

  private:
    int m_channel{0};
    int m_controller{1};
    int m_value{0};
    float m_min{0.0f};
    float m_max{10.0f};
};

/**
 * @brief A control voltage as a controller: min gives 0 and max 127 (positionOf7Bit). A message goes out when the
 * value changes, at most one per millisecond. Parameters: channel, controller, min, max.
 */
class CvCcNode : public Node
{
  public:
    explicit CvCcNode(const float sampleRate) noexcept
        : m_holdSamples(static_cast<uint32_t>(sampleRate * 0.001f))
    {
    }

    void process(const float* const* inputs, float* const*, const size_t numSamples) noexcept override
    {
        const double span = static_cast<double>(m_max) - m_min;
        for (size_t i = 0; i < numSamples; ++i)
        {
            if (m_wait > 0)
            {
                --m_wait;
                continue;
            }
            const int value = valueOfPosition(span != 0.0 ? (inputs[0][i] - m_min) / span : 0.0);
            if (value != m_sent && m_sink != nullptr)
            {
                const uint8_t message[3]{static_cast<uint8_t>(0xB0 | (m_channel - 1)),
                                         static_cast<uint8_t>(m_controller), static_cast<uint8_t>(value)};
                m_sink->send(static_cast<uint32_t>(i), message, 3);
                m_sent = value;
                m_wait = m_holdSamples;
            }
        }
    }

    void setParameter(const size_t index, const float value) noexcept override
    {
        if (index == 0)
        {
            m_channel = std::clamp(static_cast<int>(value), 1, 16);
        }
        else if (index == 1)
        {
            m_controller = std::clamp(static_cast<int>(value), 0, 127);
        }
        else
        {
            (index == 2 ? m_min : m_max) = value;
        }
    }

    void setMidiSink(MidiSink* sink) noexcept override
    {
        m_sink = sink;
    }

    void restart() noexcept override
    {
        m_sent = -1;
        m_wait = 0;
    }

  private:
    MidiSink* m_sink{nullptr};
    uint32_t m_holdSamples;
    uint32_t m_wait{0};
    int m_sent{-1};
    int m_channel{1};
    int m_controller{1};
    float m_min{0.0f};
    float m_max{10.0f};
};

/**
 * @brief Pitch and gate voltages as notes: a note on when gate reaches threshold, its note off when gate falls below
 * half of it. The note is zeroNote plus 12 per volt of pitch, rounded and kept in 0 to 127; a pitch that moves while
 * the gate is open changes nothing. Parameters: channel, zeroNote, velocity, threshold. release() and restart() end a
 * sounding note.
 */
class CvNoteNode : public Node
{
  public:
    void process(const float* const* inputs, float* const*, const size_t numSamples) noexcept override
    {
        for (size_t i = 0; i < numSamples; ++i)
        {
            const float gate = inputs[1][i];
            if (m_note < 0 && gate >= m_threshold)
            {
                const double note = m_zeroNote + 12.0 * inputs[0][i];
                m_note = std::isfinite(note) ? static_cast<int>(std::clamp(std::lround(note), 0L, 127L)) : m_zeroNote;
                send(static_cast<uint32_t>(i), 0x90, m_note, m_velocity);
            }
            else if (m_note >= 0 && gate < 0.5f * m_threshold)
            {
                send(static_cast<uint32_t>(i), 0x80, m_note, 64);
                m_note = -1;
            }
        }
    }

    void setParameter(const size_t index, const float value) noexcept override
    {
        switch (index)
        {
            case 0:
                release();
                m_channel = std::clamp(static_cast<int>(value), 1, 16);
                break;
            case 1:
                m_zeroNote = std::clamp(static_cast<int>(value), 0, 127);
                break;
            case 2:
                m_velocity = std::clamp(static_cast<int>(value), 1, 127);
                break;
            default:
                m_threshold = std::max(value, 0.001f);
                break;
        }
    }

    void setMidiSink(MidiSink* sink) noexcept override
    {
        m_sink = sink;
    }

    void release() noexcept override
    {
        if (m_note >= 0)
        {
            send(0, 0x80, m_note, 64);
            m_note = -1;
        }
    }

    void restart() noexcept override
    {
        release();
    }

  private:
    void send(const uint32_t frame, const int status, const int note, const int velocity) noexcept
    {
        if (m_sink != nullptr)
        {
            const uint8_t message[3]{static_cast<uint8_t>(status | (m_channel - 1)), static_cast<uint8_t>(note),
                                     static_cast<uint8_t>(velocity)};
            m_sink->send(frame, message, 3);
        }
    }

    MidiSink* m_sink{nullptr};
    int m_note{-1}; ///< the sounding note, -1: none
    int m_channel{1};
    int m_zeroNote{60};
    int m_velocity{100};
    float m_threshold{1.0f};
};

}
