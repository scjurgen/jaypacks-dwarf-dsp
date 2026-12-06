#pragma once

#include <algorithm>
#include <array>
#include <cmath>
#include <cstddef>
#include <cstdint>

#include "dsp/Numbers/Random.h"
#include "lv2/JpSysex.h"
#include "lv2/PedalServices.h"

namespace jp
{

/**
 * @brief Test signal source: silence, sine, square, saw, white noise, impulses, log sweep and
 * step, at a peak level in dBFS, reproducible sample for sample.
 *
 * Every waveform is a function of a sample count since the last restart, a phase accumulator
 * in double (frequency / fs per sample) and a seeded Random, so the output does not depend on
 * how the host splits the blocks, and a restart (a new value on the restart port, switching On
 * from off to on, or reset()) repeats it exactly: phase 0, sweep at its start, noise from the
 * same seed. Waveforms
 * at phase p in [0, 1):
 *   sine      level sin(2 pi p), starting at 0 and rising
 *   square    +level for p < 0.5, -level after; saw 2 level p - level (neither band limited)
 *   noise     level (2 u - 1), u uniform from Random (2^24 steps)
 *   impulses  level on the first sample of every period, 0 elsewhere
 *   sweep     sine whose frequency moves exponentially from frequency to sweepEnd in sweepTime,
 *             f(k) = f0 (f1 / f0)^(k / N) for sample k of N; then, by the sweep mode, starts
 *             again at phase 0 (continuous) or stays silent until the next restart (one shot)
 *   step      0 for one period of the frequency, then level
 * A frequency change keeps the phase, so tones change without a jump; level and on/off take
 * effect at the next sample without smoothing (a test source must not add its own ramps).
 * Off writes silence while the generator keeps running; On (off to on) restarts it, so a
 * measurement that switches On gets the waveform from its start. rms reports the output RMS of the last
 * complete second in dBFS (floor c_floorDb, which it also shows until the first second ends).
 *
 * Status out (SysEx messages of lv2/JpSysex.h, docs/midi-sysex.md, at the frame where it happens): Start
 * at every restart while on (the restart id and the settings), Progress every 100 ms of samples since the
 * restart while on (the sample count and the current frequency), SweepEnd once when a one shot sweep has
 * ended (Progress stops until the next restart), Off when switched off. A message that does not fit the
 * host's buffer is lost (the MidiOutput counts it). Command in: only the Restart message, with the same
 * effect as the value on the restart port (ids above 16777215 do not fit the port and are ignored); every
 * other MIDI event and every other SysEx is ignored, so a controller on the same input cannot disturb
 * a measurement. Real-time safe: no allocation; one exp per sample only while sweeping.
 */
class SigGenPedal
{
  public:
    enum class Waveform
    {
        Silence,
        Sine,
        Square,
        Saw,
        WhiteNoise,
        Impulses,
        LogSweep,
        Step,
    };
    static constexpr size_t c_waveformCount{8};
    enum class SweepMode
    {
        Continuous,
        OneShot,
    };
    static constexpr uint64_t c_seed{0x7369676e616c3031ULL};
    static constexpr float c_floorDb{-240.0f};
    static constexpr double c_progressSeconds{0.1};
    static constexpr uint32_t c_maxRestartId{16777215};

    void setSampleRate(const float sampleRate) noexcept
    {
        m_sampleRate = static_cast<double>(sampleRate);
        m_rmsLength = static_cast<uint64_t>(std::lround(m_sampleRate));
        m_progressLength = std::max<uint64_t>(1, static_cast<uint64_t>(std::lround(m_sampleRate * c_progressSeconds)));
        updateIncrement();
        updateSweep();
    }

    void reset() noexcept
    {
        restart();
        m_rmsSum = 0.0;
        m_rmsCount = 0;
        m_rmsDb = c_floorDb;
    }

    void setWaveform(const float value) noexcept
    {
        const auto index = static_cast<size_t>(std::clamp(value, 0.0f, static_cast<float>(c_waveformCount - 1)));
        m_waveform = static_cast<Waveform>(index);
    }

    void setFrequency(const float hz) noexcept
    {
        m_frequency = static_cast<double>(hz);
        updateIncrement();
        updateSweep();
    }

    void setLevel(const float db) noexcept
    {
        m_levelDb = db;
        m_level = std::pow(10.0, static_cast<double>(db) / 20.0);
    }

    void setSweepEnd(const float hz) noexcept
    {
        m_sweepEnd = static_cast<double>(hz);
        updateSweep();
    }

    void setSweepTime(const float seconds) noexcept
    {
        m_sweepTime = static_cast<double>(seconds);
        updateSweep();
    }

    /// Switching from off to on restarts the waveform.
    void setOn(const float value) noexcept
    {
        const bool on = value >= 0.5f;
        if (on && !m_on)
        {
            restart();
        }
        if (!on && m_on)
        {
            m_pendingOff = true;
            m_offSamples = m_sinceRestart;
        }
        m_on = on;
    }

    void setSweepMode(const float value) noexcept
    {
        m_sweepMode = value >= 0.5f ? SweepMode::OneShot : SweepMode::Continuous;
    }

    /// Any value different from the last one applied restarts the waveform.
    void setRestart(const float value) noexcept
    {
        if (value != m_restartId)
        {
            m_restartId = value;
            restart();
        }
    }

    void setMidiOutput(MidiOutput& output) noexcept
    {
        m_output = &output;
    }

    /// The input is only for the restart command (sysex()): channel messages are ignored.
    void midi(const uint8_t* /*msg*/, const uint32_t /*size*/) noexcept {}

    /// A Restart message restarts like a new value on the restart port; anything else is ignored.
    void sysex(const uint8_t* msg, const uint32_t size) noexcept
    {
        sysex::Frame frame;
        sysex::Restart restart;
        if (sysex::decode(msg, size, frame) && sysex::decodeMessage(frame, restart) &&
            restart.restartId <= c_maxRestartId)
        {
            setRestart(static_cast<float>(restart.restartId));
        }
    }

    void process(float* out, const size_t n) noexcept
    {
        sendPending();
        for (size_t i = 0; i < n; ++i)
        {
            if (m_on)
            {
                report(static_cast<uint32_t>(i));
            }
            ++m_sinceRestart;
            const double generated = next();
            const double x = m_on ? generated : 0.0;
            out[i] = static_cast<float>(x);
            m_rmsSum += x * x;
            if (++m_rmsCount == m_rmsLength)
            {
                const double meanSquare = m_rmsSum / static_cast<double>(m_rmsLength);
                m_rmsDb = meanSquare > 0.0 ? std::max(static_cast<float>(10.0 * std::log10(meanSquare)), c_floorDb)
                                           : c_floorDb;
                m_rmsSum = 0.0;
                m_rmsCount = 0;
            }
        }
    }

    [[nodiscard]] float getRestartId() const noexcept
    {
        return m_restartId;
    }

    [[nodiscard]] float getRms() const noexcept
    {
        return m_rmsDb;
    }

  private:
    void restart() noexcept
    {
        m_phase = 0.0;
        m_count = 0;
        m_random.seed(c_seed);
        m_sinceRestart = 0;
        m_nextProgress = m_progressLength;
        m_sweepEndSent = false;
        m_pendingStart = true;
    }

    [[nodiscard]] bool oneShotSweepOver() const noexcept
    {
        return m_waveform == Waveform::LogSweep && m_sweepMode == SweepMode::OneShot && m_count >= m_sweepLength;
    }

    /// The frequency of the sample that next() produces next.
    [[nodiscard]] float currentFrequency() const noexcept
    {
        if (m_waveform != Waveform::LogSweep)
        {
            return static_cast<float>(m_frequency);
        }
        const uint64_t k = m_count >= m_sweepLength ? 0 : m_count;
        return static_cast<float>(m_frequency * std::exp(m_sweepLogRatio * static_cast<double>(k)));
    }

    [[nodiscard]] uint32_t restartIdValue() const noexcept
    {
        return static_cast<uint32_t>(std::lround(std::max(m_restartId, 0.0f)));
    }

    template <typename Message>
    void send(const uint32_t frame, const Message& message) noexcept
    {
        if (m_output == nullptr)
        {
            return;
        }
        std::array<uint8_t, sysex::c_maxLength> bytes{};
        const uint32_t length = sysex::encodeMessage(message, bytes.data(), static_cast<uint32_t>(bytes.size()));
        m_output->send(frame, bytes.data(), length);
    }

    /// At the start of a process() call: what the controls (or a Restart message) did since the last one.
    void sendPending() noexcept
    {
        if (m_pendingOff)
        {
            m_pendingOff = false;
            send(0, sysex::Off{restartIdValue(), m_offSamples});
        }
        if (m_pendingStart)
        {
            m_pendingStart = false;
            if (m_on)
            {
                send(0, sysex::Start{restartIdValue(), static_cast<uint8_t>(m_waveform),
                                     static_cast<uint8_t>(m_sweepMode), m_levelDb, static_cast<float>(m_frequency),
                                     static_cast<float>(m_sweepEnd), static_cast<float>(m_sweepTime)});
            }
        }
    }

    /// Before the sample at this frame (while on): the end of a one shot sweep, the 100 ms progress.
    void report(const uint32_t frame) noexcept
    {
        if (oneShotSweepOver())
        {
            if (!m_sweepEndSent)
            {
                m_sweepEndSent = true;
                send(frame, sysex::SweepEnd{restartIdValue(), m_sinceRestart});
            }
        }
        else if (m_sinceRestart >= m_nextProgress)
        {
            m_nextProgress = m_sinceRestart + m_progressLength;
            send(frame, sysex::Progress{restartIdValue(), m_sinceRestart, currentFrequency()});
        }
    }

    void updateIncrement() noexcept
    {
        m_increment = m_frequency / m_sampleRate;
    }

    void updateSweep() noexcept
    {
        m_sweepLength = std::max<uint64_t>(1, static_cast<uint64_t>(std::llround(m_sweepTime * m_sampleRate)));
        m_sweepLogRatio = std::log(m_sweepEnd / m_frequency) / static_cast<double>(m_sweepLength);
    }

    /// Next sample at full level, advancing count and phase.
    double next() noexcept
    {
        constexpr double twoPi{6.283185307179586476925286766559};
        double x = 0.0;
        double increment = m_increment;
        switch (m_waveform)
        {
            case Waveform::Silence:
                break;
            case Waveform::Sine:
                x = std::sin(twoPi * m_phase);
                break;
            case Waveform::Square:
                x = m_phase < 0.5 ? 1.0 : -1.0;
                break;
            case Waveform::Saw:
                x = 2.0 * m_phase - 1.0;
                break;
            case Waveform::WhiteNoise:
                x = 2.0 * static_cast<double>(m_random.uniform()) - 1.0;
                break;
            case Waveform::Impulses:
                x = m_phase < m_increment ? 1.0 : 0.0;
                break;
            case Waveform::LogSweep:
                if (m_count >= m_sweepLength)
                {
                    if (m_sweepMode == SweepMode::OneShot)
                    {
                        break;
                    }
                    m_count = 0;
                    m_phase = 0.0;
                }
                x = std::sin(twoPi * m_phase);
                increment = m_increment * std::exp(m_sweepLogRatio * static_cast<double>(m_count));
                break;
            case Waveform::Step:
                x = static_cast<double>(m_count) * m_increment >= 1.0 ? 1.0 : 0.0;
                break;
        }
        ++m_count;
        m_phase += increment;
        m_phase -= std::floor(m_phase);
        return m_level * x;
    }

    double m_sampleRate{48000.0};
    Waveform m_waveform{Waveform::LogSweep};
    double m_frequency{1000.0};
    double m_level{0.1};
    float m_levelDb{-20.0f};
    double m_sweepEnd{20000.0};
    double m_sweepTime{5.0};
    SweepMode m_sweepMode{SweepMode::Continuous};
    bool m_on{true};
    float m_restartId{0.0f};

    double m_increment{1000.0 / 48000.0};
    uint64_t m_sweepLength{240000};
    double m_sweepLogRatio{0.0};
    double m_phase{0.0};
    uint64_t m_count{0};
    Random m_random{c_seed};

    MidiOutput* m_output{nullptr};
    uint64_t m_progressLength{4800};
    uint64_t m_sinceRestart{0};
    uint64_t m_nextProgress{4800};
    uint64_t m_offSamples{0};
    bool m_pendingStart{true};
    bool m_pendingOff{false};
    bool m_sweepEndSent{false};

    uint64_t m_rmsLength{48000};
    double m_rmsSum{0.0};
    uint64_t m_rmsCount{0};
    float m_rmsDb{c_floorDb};
};

}
