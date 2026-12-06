#pragma once

#include <algorithm>
#include <array>
#include <atomic>
#include <cmath>
#include <cstddef>
#include <cstdint>

#include "lv2/PedalServices.h"

namespace jp
{

/**
 * @brief Test plugin that only checks the host's paths: audio passes through unchanged, echoOut
 * repeats the echoIn value, seconds counts the audio time since reset(), and the MIDI input is
 * counted.
 *
 * With it a test on the device sees whether control output values reach the client, in which
 * message format and at which rate, how long a value set on an input takes to come back, and
 * which MIDI messages arrive: their number, the channels seen (bit n set for channel n + 1, so a
 * controller on MPE member channels 2 to 16 shows as 0xFFFE) and the last message. Messages of
 * a system kind (status 0xF0 and up) count as events but belong to no channel. seconds is the
 * sample count divided by the sample rate, kept as an integer count so it does not drift; as a float
 * it resolves about 60 us after 1000 s.
 *
 * Every MIDI message is passed on to the MIDI output at the frame it came in (midiSent counts them, midiDropped
 * those the host's buffer could not take), so a chain of two probes shows that MIDI leaves a plugin and arrives in
 * the next one. Every note on also becomes a job for the host's worker thread: work() adds one to workerJobs and
 * answers with the note, workResponse() on the audio thread adds one to workerAnswers and keeps the note
 * (workerNote), so the output counters show the way to the worker and back.
 *
 * System exclusive data is checked against a test format (SysexTest below; the Mac side of the device check writes
 * the same): every SysEx event counts (sysexEvents, sysexBytes, sysexLength of the last), a valid test message adds
 * to sysexGood and sets sysexSeq, anything else (a fragment, a wrong byte, a wrong checksum) to sysexBad, and a jump
 * in the sequence numbers adds the messages skipped to sysexGaps, so loss, corruption and splitting on the way show
 * apart. Every SysEx event is passed on to the MIDI output unchanged at its frame. A press of sysexBurst sends
 * burstCount test messages of burstLength bytes, burstInterval ms apart (the first at the start of the block that
 * sees the press), numbered on from the last burst; sysexSent counts the SysEx messages the output took.
 * Real-time safe (work() runs on the worker thread and uses only atomics; the burst message is built in a member
 * buffer).
 */
class ProbePedal
{
  public:
    /**
     * @brief The SysEx test message: F0 7C 4A 50 7F s2 s1 s0 p0 ... pn-1 c F7.
     *
     * 7C is the MIDI 1.0 ID for public products without financial gain (MIDI Association, "New MIDI Association
     * SysEx Id Policies as of Oct 15, 2025"; docs/references.md), 4A 50 is "JP", 7F marks the test message. s2 s1 s0
     * is the sequence number in 7-bit groups, most significant first (modulo 2^21). Payload byte i is
     * (sequence + i) mod 128, so a byte lost, doubled or changed anywhere shows. c is the sum of the bytes from 7C to
     * the last payload byte, modulo 128. The shortest message (no payload) has c_minLength bytes.
     */
    struct SysexTest
    {
        static constexpr std::array<uint8_t, 5> c_header{0xF0, 0x7C, 0x4A, 0x50, 0x7F};
        static constexpr uint32_t c_minLength{10};
        static constexpr uint32_t c_maxLength{4096};
        static constexpr uint32_t c_sequenceModulo{1u << 21};

        /// Writes the message of the given length (c_minLength to c_maxLength) into out.
        static void make(const uint32_t sequence, const uint32_t length, uint8_t* out) noexcept
        {
            std::copy(c_header.begin(), c_header.end(), out);
            out[5] = static_cast<uint8_t>((sequence >> 14) & 0x7Fu);
            out[6] = static_cast<uint8_t>((sequence >> 7) & 0x7Fu);
            out[7] = static_cast<uint8_t>(sequence & 0x7Fu);
            for (uint32_t i = 0; i + c_minLength < length; ++i)
            {
                out[8 + i] = static_cast<uint8_t>((sequence + i) & 0x7Fu);
            }
            out[length - 2] = checksum(out, length);
            out[length - 1] = 0xF7;
        }

        /// The sequence number of a valid test message, or -1.
        [[nodiscard]] static int32_t check(const uint8_t* msg, const uint32_t size) noexcept
        {
            if (size < c_minLength || size > c_maxLength || !std::equal(c_header.begin(), c_header.end(), msg) ||
                msg[size - 1] != 0xF7)
            {
                return -1;
            }
            for (uint32_t i = 1; i + 1 < size; ++i)
            {
                if (msg[i] >= 0x80)
                {
                    return -1;
                }
            }
            const uint32_t sequence =
                (static_cast<uint32_t>(msg[5]) << 14) | (static_cast<uint32_t>(msg[6]) << 7) | msg[7];
            for (uint32_t i = 0; i + c_minLength < size; ++i)
            {
                if (msg[8 + i] != static_cast<uint8_t>((sequence + i) & 0x7Fu))
                {
                    return -1;
                }
            }
            return msg[size - 2] == checksum(msg, size) ? static_cast<int32_t>(sequence) : -1;
        }

      private:
        [[nodiscard]] static uint8_t checksum(const uint8_t* msg, const uint32_t length) noexcept
        {
            uint32_t sum = 0;
            for (uint32_t i = 1; i + 2 < length; ++i)
            {
                sum += msg[i];
            }
            return static_cast<uint8_t>(sum & 0x7Fu);
        }
    };

    void setSampleRate(const float sampleRate) noexcept
    {
        m_sampleRate = sampleRate;
    }

    void reset() noexcept
    {
        m_samples = 0;
        m_midiEvents = 0;
        m_midiChannels = 0;
        m_midiBytes = {};
        m_midiSent = 0;
        m_workerJobs = 0;
        m_workerAnswers = 0;
        m_workerNote = 0;
        m_sysexEvents = 0;
        m_sysexBytes = 0;
        m_sysexLength = 0;
        m_sysexGood = 0;
        m_sysexBad = 0;
        m_sysexGaps = 0;
        m_sysexSeq = 0;
        m_hasSeq = false;
        m_sysexSent = 0;
        m_burstLeft = 0;
        m_burstWait = 0;
        m_burstNextSeq = 0;
    }

    void setMidiOutput(MidiOutput& output) noexcept
    {
        m_output = &output;
    }

    void setWorkScheduler(WorkScheduler& scheduler) noexcept
    {
        m_scheduler = &scheduler;
    }

    /// msg points at 3 readable bytes, those beyond size are 0 (lv2/Lv2Adapter.h).
    void midi(const uint8_t* msg, const uint32_t size) noexcept
    {
        ++m_midiEvents;
        if (msg[0] >= 0x80 && msg[0] < 0xF0)
        {
            m_midiChannels |= static_cast<uint32_t>(1u << (msg[0] & 0x0Fu));
        }
        m_midiBytes = {msg[0], msg[1], msg[2]};
        if (m_output->send(0, msg, size))
        {
            ++m_midiSent;
        }
        if ((msg[0] & 0xF0u) == 0x90u && msg[2] > 0)
        {
            const std::array<uint8_t, 3> job{msg[0], msg[1], msg[2]};
            m_scheduler->schedule(job.data(), static_cast<uint32_t>(job.size()));
        }
    }

    /// Every SysEx event, as the host delivered it (lv2/Lv2Adapter.h): counted, checked, passed on.
    void sysex(const uint8_t* msg, const uint32_t size) noexcept
    {
        ++m_sysexEvents;
        m_sysexBytes += size;
        m_sysexLength = size;
        const int32_t sequence = SysexTest::check(msg, size);
        if (sequence < 0)
        {
            ++m_sysexBad;
        }
        else
        {
            const auto seq = static_cast<uint32_t>(sequence);
            if (m_hasSeq)
            {
                m_sysexGaps += (seq - m_sysexSeq - 1u) & (SysexTest::c_sequenceModulo - 1u);
            }
            m_sysexSeq = seq;
            m_hasSeq = true;
            ++m_sysexGood;
        }
        if (m_output->send(0, msg, size))
        {
            ++m_sysexSent;
        }
    }

    /// Worker thread: counts the job and answers with the note and the count so far.
    void work(const void* data, const uint32_t size, WorkResponder& responder) noexcept
    {
        std::array<uint8_t, 4> answer{};
        if (size >= 2)
        {
            answer[0] = static_cast<const uint8_t*>(data)[1];
        }
        answer[1] = static_cast<uint8_t>(m_workerJobs.fetch_add(1, std::memory_order_relaxed) + 1);
        responder.respond(answer.data(), static_cast<uint32_t>(answer.size()));
    }

    /// Audio thread, at the start of a later run().
    void workResponse(const void* data, const uint32_t size) noexcept
    {
        if (size >= 1)
        {
            m_workerNote = static_cast<const uint8_t*>(data)[0];
        }
        ++m_workerAnswers;
    }

    void setEchoIn(const float value) noexcept
    {
        m_echo = value;
    }

    void setBurstCount(const float value) noexcept
    {
        m_burstCount = static_cast<uint32_t>(std::lround(value));
    }

    void setBurstLength(const float value) noexcept
    {
        m_burstLength =
            std::clamp(static_cast<uint32_t>(std::lround(value)), SysexTest::c_minLength, SysexTest::c_maxLength);
    }

    void setBurstInterval(const float milliseconds) noexcept
    {
        m_burstIntervalMs = milliseconds;
    }

    /// A press (rising edge) starts a burst; one still running is replaced.
    void setSysexBurst(const float value) noexcept
    {
        const bool pressed = value >= 0.5f;
        if (pressed && !m_burstPressed)
        {
            m_burstLeft = m_burstCount;
            m_burstWait = 0;
            m_burstMessageLength = m_burstLength;
            m_burstStep = std::max<uint64_t>(
                1, static_cast<uint64_t>(std::llround(m_burstIntervalMs * 0.001 * static_cast<double>(m_sampleRate))));
        }
        m_burstPressed = pressed;
    }

    void process(const float* in, float* out, const size_t n) noexcept
    {
        if (in != out)
        {
            std::copy(in, in + n, out);
        }
        sendBurst(n);
        m_samples += n;
    }

    [[nodiscard]] float getEchoOut() const noexcept
    {
        return m_echo;
    }

    [[nodiscard]] float getSeconds() const noexcept
    {
        return static_cast<float>(static_cast<double>(m_samples) / static_cast<double>(m_sampleRate));
    }

    [[nodiscard]] float getMidiEvents() const noexcept
    {
        return static_cast<float>(m_midiEvents);
    }

    [[nodiscard]] float getMidiChannels() const noexcept
    {
        return static_cast<float>(m_midiChannels);
    }

    [[nodiscard]] float getMidiStatus() const noexcept
    {
        return static_cast<float>(m_midiBytes[0]);
    }

    [[nodiscard]] float getMidiData1() const noexcept
    {
        return static_cast<float>(m_midiBytes[1]);
    }

    [[nodiscard]] float getMidiData2() const noexcept
    {
        return static_cast<float>(m_midiBytes[2]);
    }

    [[nodiscard]] float getMidiSent() const noexcept
    {
        return static_cast<float>(m_midiSent);
    }

    [[nodiscard]] float getMidiDropped() const noexcept
    {
        return static_cast<float>(m_output->dropped());
    }

    [[nodiscard]] float getWorkerJobs() const noexcept
    {
        return static_cast<float>(m_workerJobs.load(std::memory_order_relaxed));
    }

    [[nodiscard]] float getWorkerAnswers() const noexcept
    {
        return static_cast<float>(m_workerAnswers);
    }

    [[nodiscard]] float getWorkerNote() const noexcept
    {
        return static_cast<float>(m_workerNote);
    }

    [[nodiscard]] float getSysexEvents() const noexcept
    {
        return static_cast<float>(m_sysexEvents);
    }

    [[nodiscard]] float getSysexBytes() const noexcept
    {
        return static_cast<float>(m_sysexBytes);
    }

    [[nodiscard]] float getSysexLength() const noexcept
    {
        return static_cast<float>(m_sysexLength);
    }

    [[nodiscard]] float getSysexGood() const noexcept
    {
        return static_cast<float>(m_sysexGood);
    }

    [[nodiscard]] float getSysexBad() const noexcept
    {
        return static_cast<float>(m_sysexBad);
    }

    [[nodiscard]] float getSysexGaps() const noexcept
    {
        return static_cast<float>(m_sysexGaps);
    }

    [[nodiscard]] float getSysexSeq() const noexcept
    {
        return static_cast<float>(m_sysexSeq);
    }

    [[nodiscard]] float getSysexSent() const noexcept
    {
        return static_cast<float>(m_sysexSent);
    }

  private:
    /// Sends the burst messages that fall into the next n samples, at their frames.
    void sendBurst(const size_t n) noexcept
    {
        uint64_t frame = m_burstWait;
        while (m_burstLeft > 0 && frame < n)
        {
            SysexTest::make(m_burstNextSeq, m_burstMessageLength, m_burstBuffer.data());
            if (m_output->send(static_cast<uint32_t>(frame), m_burstBuffer.data(), m_burstMessageLength))
            {
                ++m_sysexSent;
            }
            m_burstNextSeq = (m_burstNextSeq + 1u) & (SysexTest::c_sequenceModulo - 1u);
            --m_burstLeft;
            frame += m_burstStep;
        }
        m_burstWait = m_burstLeft > 0 ? frame - n : 0;
    }

    float m_sampleRate{48000.0f};
    float m_echo{0.0f};
    uint64_t m_samples{0};
    uint32_t m_midiEvents{0};
    uint32_t m_midiChannels{0};
    std::array<uint8_t, 3> m_midiBytes{};
    MidiOutput* m_output{nullptr};
    WorkScheduler* m_scheduler{nullptr};
    uint32_t m_midiSent{0};
    std::atomic<uint32_t> m_workerJobs{0};
    uint32_t m_workerAnswers{0};
    uint32_t m_workerNote{0};
    uint32_t m_sysexEvents{0};
    uint32_t m_sysexBytes{0};
    uint32_t m_sysexLength{0};
    uint32_t m_sysexGood{0};
    uint32_t m_sysexBad{0};
    uint32_t m_sysexGaps{0};
    uint32_t m_sysexSeq{0};
    bool m_hasSeq{false};
    uint32_t m_sysexSent{0};
    uint32_t m_burstCount{10};
    uint32_t m_burstLength{64};
    float m_burstIntervalMs{10.0f};
    bool m_burstPressed{false};
    uint32_t m_burstLeft{0};
    uint32_t m_burstMessageLength{64};
    uint64_t m_burstStep{480};
    uint64_t m_burstWait{0};
    uint32_t m_burstNextSeq{0};
    std::array<uint8_t, SysexTest::c_maxLength> m_burstBuffer{};
};

}
