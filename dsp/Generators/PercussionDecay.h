#pragma once

#include <algorithm>
#include <cmath>
#include <cstddef>

namespace jp
{

/**
 * @brief Gain of the percussion of a drawbar organ: at once at 1, then exp(-(t / T)^1.75).
 *
 * The instrument fades the tone with a tube whose grid drifts into cut-off while a capacitor discharges. The gain
 * therefore leaves its start slowly and falls faster and faster in dB, unlike an exponential decay. The exponent is a
 * fit to recordings of a slow and a fast decay (0.1 and 0.9 dB rms; an exponential misses them by 0.6 and 1.3 dB).
 *
 * It runs at control rate: the caller ramps between the values. A new time continues from the current gain.
 * Real-time safe.
 * @see https://archive.org/details/HSM4952016 (Hammond service manual, "The Hammond Organ with Percussion")
 * @see https://en.wikipedia.org/wiki/Stretched_exponential_function
 */
class PercussionDecay
{
  public:
    static constexpr float c_slowSeconds{0.31f};
    static constexpr float c_fastSeconds{0.10f};

    explicit PercussionDecay(const float sampleRate) noexcept
        : m_sampleRate{sampleRate}
    {
        setTime(c_fastSeconds);
    }

    /// Seconds until the gain has fallen to 1/e; it is 60 dB down after 3 times as long.
    void setTime(const float seconds) noexcept
    {
        constexpr float c_shortest{0.001f};
        m_step = 1.0f / (std::max(seconds, c_shortest) * m_sampleRate);
    }

    void trigger() noexcept
    {
        m_position = 0.0f;
        m_gain = 1.0f;
    }

    void reset() noexcept
    {
        m_position = 0.0f;
        m_gain = 0.0f;
    }

    /// Moves on by a number of samples and returns the gain there; exactly 0 once it is below -100 dB.
    float advance(const size_t samples) noexcept
    {
        constexpr float c_inaudible{1e-5f};
        if (!isActive())
        {
            return 0.0f;
        }
        m_position += m_step * static_cast<float>(samples);
        m_gain = std::exp(-m_position * std::sqrt(m_position * std::sqrt(m_position)));
        if (m_gain < c_inaudible)
        {
            m_gain = 0.0f;
        }
        return m_gain;
    }

    [[nodiscard]] float gain() const noexcept
    {
        return m_gain;
    }

    [[nodiscard]] bool isActive() const noexcept
    {
        return m_gain > 0.0f;
    }

  private:
    float m_sampleRate;
    float m_step{0.0f};
    float m_position{0.0f};
    float m_gain{0.0f};
};

}
