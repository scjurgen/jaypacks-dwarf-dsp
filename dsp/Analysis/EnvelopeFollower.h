#pragma once

#include <algorithm>
#include <cmath>
#include <cstddef>

namespace jp
{

/**
 * @brief Peak envelope follower with one-pole attack and release ballistics.
 *
 * e[n] = c (e[n-1] - |x[n]|) + |x[n]|, with c the attack factor while |x| rises above the
 * envelope and the release factor otherwise: the envelope moves toward |x| exponentially and
 * never overshoots it. Attack and release are given as the time the distance to |x| needs to
 * shrink by DBRange decibels, c = 10^(-DBRange / 20 / (t fs)): an exponential never arrives, so a
 * time means something only together with the distance it covers. For a step to a constant level
 * the envelope is within DBRange dB of the final value after exactly the attack time, and a
 * release toward silence has fallen by DBRange dB after the release time. The time constant of
 * the exponential is t / (DBRange ln(10) / 20): with DBRange 12 it is t / 1.38, with 60 it is
 * t / 6.9.
 *
 * Because it follows |x| sample by sample, the envelope of a low note ripples at twice the note
 * frequency, by more the shorter the release; see Compressor.h. Times below one sample are
 * clamped to one sample. Real-time safe.
 * @tparam DBRange Decibel span the attack and release times refer to.
 */
template <size_t DBRange>
class PeakEnvelopeFollower
{
  public:
    PeakEnvelopeFollower() noexcept
    {
        setTimesMs(m_attackMs, m_releaseMs);
    }

    void setSampleRate(const float sampleRate) noexcept
    {
        m_sampleRate = sampleRate;
        setTimesMs(m_attackMs, m_releaseMs);
    }

    void setAttackMs(const float milliseconds) noexcept
    {
        setTimesMs(milliseconds, m_releaseMs);
    }

    void setReleaseMs(const float milliseconds) noexcept
    {
        setTimesMs(m_attackMs, milliseconds);
    }

    [[nodiscard]] float process(const float value) noexcept
    {
        const float magnitude = std::abs(value);
        m_envelope = (magnitude > m_envelope ? m_attackFactor : m_releaseFactor) * (m_envelope - magnitude) + magnitude;
        return m_envelope;
    }

    void reset() noexcept
    {
        m_envelope = 0.0f;
    }

    [[nodiscard]] float getEnvelope() const noexcept
    {
        return m_envelope;
    }

    [[nodiscard]] float getAttackFactor() const noexcept
    {
        return m_attackFactor;
    }

    [[nodiscard]] float getReleaseFactor() const noexcept
    {
        return m_releaseFactor;
    }

  private:
    void setTimesMs(const float attackMs, const float releaseMs) noexcept
    {
        m_attackMs = attackMs;
        m_releaseMs = releaseMs;
        m_attackFactor = factor(attackMs);
        m_releaseFactor = factor(releaseMs);
    }

    [[nodiscard]] float factor(const float milliseconds) const noexcept
    {
        const float samples = std::max(milliseconds * m_sampleRate / 1000.0f, 1.0f);
        return std::pow(std::pow(10.0f, -static_cast<float>(DBRange) / 20.0f), 1.0f / samples);
    }

    float m_sampleRate{48000.0f};
    float m_attackMs{10.0f};
    float m_releaseMs{100.0f};
    float m_attackFactor{0.0f};
    float m_releaseFactor{0.0f};
    float m_envelope{0.0f};
};

}
