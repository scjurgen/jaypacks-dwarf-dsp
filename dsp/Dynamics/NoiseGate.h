#pragma once

#include <algorithm>
#include <cmath>
#include <cstddef>

namespace jp
{

/**
 * @brief Noise gate: mutes a signal that stays below a threshold. One channel, no lookahead, no latency.
 *
 * The detector is the peak of the single sample, so the threshold means the level a sample must exceed. The gate opens
 * at |x| > threshold. While it is open every sample with |x| above the close level, c_hysteresisDb below the
 * threshold, restarts the hold of c_holdMs; when the hold has run out the gate closes. The hysteresis keeps a note
 * that decays through the threshold from chattering, the hold bridges the period of a low note (100 ms is three
 * periods of 30 Hz) and short dips. A closed gate only opens again above the threshold.
 *
 * The gain rises linearly to 1 within c_attackMs and falls evenly in dB, by c_releaseSpanDb in the release time.
 * Both ramps start at the current gain, so a gate that reopens during its release does not jump. Below c_floorDb the
 * gain is exactly 0: a closed gate gives digital silence, and 1.5 release times after closing are needed to get there.
 *
 * Threshold and release act at once: the first is only compared, the second only sets the slope. Real-time safe.
 */
class NoiseGate
{
  public:
    static constexpr float c_attackMs{1.0f};
    static constexpr float c_holdMs{100.0f};
    static constexpr float c_hysteresisDb{6.0f};
    static constexpr float c_releaseSpanDb{60.0f};
    static constexpr float c_floorDb{-90.0f};

    NoiseGate() noexcept
    {
        setSampleRate(m_sampleRate);
        setThresholdDb(-70.0f);
    }

    void setSampleRate(const float sampleRate) noexcept
    {
        m_sampleRate = sampleRate;
        m_holdSamples = std::max<size_t>(1, static_cast<size_t>(std::lround(c_holdMs * 0.001f * sampleRate)));
        m_attackStep = 1.0f / std::max(c_attackMs * 0.001f * sampleRate, 1.0f);
        updateRelease();
    }

    void setThresholdDb(const float db) noexcept
    {
        m_openLevel = toGain(db);
        m_closeLevel = toGain(db - c_hysteresisDb);
    }

    /// Time the gain takes to fall by c_releaseSpanDb.
    void setReleaseMs(const float milliseconds) noexcept
    {
        m_releaseMs = milliseconds;
        updateRelease();
    }

    /// Closed, gain 0.
    void reset() noexcept
    {
        m_holdLeft = 0;
        m_gain = 0.0f;
    }

    /// The gain for this sample of the signal that is gated.
    [[nodiscard]] float process(const float x) noexcept
    {
        const float magnitude = std::fabs(x);
        if (magnitude > m_openLevel || (m_holdLeft > 0 && magnitude > m_closeLevel))
        {
            m_holdLeft = m_holdSamples;
        }
        else if (m_holdLeft > 0)
        {
            --m_holdLeft;
        }

        if (m_holdLeft > 0)
        {
            m_gain = std::min(m_gain + m_attackStep, 1.0f);
        }
        else if (m_gain > 0.0f)
        {
            m_gain *= m_releaseFactor;
            if (m_gain < c_floor)
            {
                m_gain = 0.0f;
            }
        }
        return m_gain;
    }

    /// Whether the signal is let through: true from the opening to the end of the hold.
    [[nodiscard]] bool isOpen() const noexcept
    {
        return m_holdLeft > 0;
    }

    [[nodiscard]] float getGain() const noexcept
    {
        return m_gain;
    }

  private:
    /// 10^(c_floorDb / 20).
    static constexpr float c_floor{3.1622776e-5f};

    [[nodiscard]] static float toGain(const float db) noexcept
    {
        return std::pow(10.0f, db / 20.0f);
    }

    void updateRelease() noexcept
    {
        const float samples = std::max(m_releaseMs * 0.001f * m_sampleRate, 1.0f);
        m_releaseFactor = toGain(-c_releaseSpanDb / samples);
    }

    float m_sampleRate{48000.0f};
    float m_releaseMs{500.0f};
    float m_openLevel{0.0f};
    float m_closeLevel{0.0f};
    float m_attackStep{0.0f};
    float m_releaseFactor{0.0f};
    float m_gain{0.0f};
    size_t m_holdSamples{1};
    size_t m_holdLeft{0};
};

}
