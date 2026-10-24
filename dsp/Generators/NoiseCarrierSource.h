#pragma once

#include <algorithm>
#include <cmath>
#include <cstdint>

#include "dsp/Filters/PinkFilter.h"
#include "dsp/Generators/CarrierSample.h"
#include "dsp/Numbers/Random.h"

namespace jp
{

/**
 * @brief A carrier source that morphs from a sine tone through pink noise to white noise, on a phase that the caller
 * owns.
 *
 * The shape 0 to 1 moves along three anchors: 0 the sine, 0.5 pink noise (-3 dB per octave, jp::PinkFilter), 1 white
 * noise. Between two anchors the components are mixed with the weights cos and sin of a quarter turn: the three
 * components are independent (the pink and the white noise come from two seeded streams of jp::Random, so they are
 * not the same noise filtered), and independent signals add in power, so the mix has the same RMS at every shape,
 * c_rms (c_carrierRms, 0.57), not a dip in the middle as a linear mix of independent signals would have. The
 * components are scaled to that RMS: the sine to an amplitude of c_rms sqrt(2), the white noise (uniform in [-1, 1],
 * RMS 1 / sqrt(3)) by c_rms sqrt(3), the pink noise by c_rms over the RMS that PinkFilter::powerGain() gives. Zero mean
 * holds in the statistical sense: the sine and the filtered noise have none, a finite stretch of noise has a mean of
 * about c_rms / sqrt(samples). A component with weight 0 is not computed, so the noise anchors cost one random number
 * and the sine none; at shape 100 % the output does not depend on the phase, the frequency of the carrier is dead
 * there. The noise is the same sequence after every reset() (the streams restart from the seed), on every platform.
 *
 * The second output is the equal-RMS output over the peak of the mix: c_rms sqrt(2) for the sine, c_rms sqrt(3) for the
 * white noise, three standard deviations (3 c_rms) for the pink noise, clamped to [-1, 1]; at shape 0 it is the sine at
 * a peak of 1. Real-time safe: no allocation.
 * @see https://en.wikipedia.org/wiki/Pink_noise
 */
class NoiseCarrierSource
{
  public:
    static constexpr float c_rms{c_carrierRms};

    using Output = CarrierSample;

    explicit NoiseCarrierSource(const uint64_t seedValue = Random::c_defaultSeed) noexcept
        : m_seed(seedValue)
    {
        const double pinkRms = std::sqrt(PinkFilter::powerGain() / 3.0);
        m_pinkScale = static_cast<float>(static_cast<double>(c_rms) / pinkRms);
        reset();
        setShape(0.0f);
    }

    /// The noise starts again from its seed and the pink filter is cleared.
    void reset() noexcept
    {
        m_pinkRandom.seed(m_seed);
        m_whiteRandom.seed(m_seed + 1u);
        m_pink.reset();
    }

    /// The shape, 0 to 1 (clamped).
    void setShape(const float shape) noexcept
    {
        const float clamped = std::isnan(shape) ? 0.0f : std::clamp(shape, 0.0f, 1.0f);
        if (clamped == m_shape)
        {
            return;
        }
        m_shape = clamped;
        const float scaled = clamped * 2.0f;
        const float u = scaled >= 1.0f ? scaled - 1.0f : scaled;
        m_secondSegment = scaled >= 1.0f;
        if (u <= 0.0f)
        {
            m_first = 1.0f;
            m_second = 0.0f;
        }
        else if (u >= 1.0f)
        {
            m_first = 0.0f;
            m_second = 1.0f;
        }
        else
        {
            constexpr float halfPi{1.57079632679f};
            m_first = std::cos(u * halfPi);
            m_second = std::sin(u * halfPi);
        }
        const float peakFirst = m_secondSegment ? c_pinkPeak : c_sinePeak;
        const float peakSecond = m_secondSegment ? c_whitePeak : c_pinkPeak;
        m_inversePeak = 1.0f / (m_first * peakFirst + m_second * peakSecond);
    }

    [[nodiscard]] float shape() const noexcept
    {
        return m_shape;
    }

    /// The next sample; the phase only matters while the sine has weight.
    [[nodiscard]] Output process(const double phase) noexcept
    {
        float value = 0.0f;
        if (!m_secondSegment)
        {
            if (m_first > 0.0f)
            {
                value += m_first * c_sineAmplitude * std::sin(static_cast<float>(2.0 * c_pi * phase));
            }
            if (m_second > 0.0f)
            {
                value += m_second * pink();
            }
        }
        else
        {
            if (m_first > 0.0f)
            {
                value += m_first * pink();
            }
            if (m_second > 0.0f)
            {
                value += m_second * white();
            }
        }
        return {value, std::clamp(value * m_inversePeak, -1.0f, 1.0f)};
    }

  private:
    static constexpr double c_pi{3.14159265358979323846};
    static constexpr float c_sineAmplitude{c_rms * 1.41421356f};
    static constexpr float c_whiteScale{c_rms * 1.7320508f};
    static constexpr float c_sinePeak{c_sineAmplitude};
    static constexpr float c_pinkPeak{3.0f * c_rms};
    static constexpr float c_whitePeak{c_whiteScale};

    [[nodiscard]] float pink() noexcept
    {
        return m_pinkScale * m_pink.process(2.0f * m_pinkRandom.uniform() - 1.0f);
    }

    [[nodiscard]] float white() noexcept
    {
        return c_whiteScale * (2.0f * m_whiteRandom.uniform() - 1.0f);
    }

    uint64_t m_seed;
    Random m_pinkRandom;
    Random m_whiteRandom;
    PinkFilter m_pink;
    float m_pinkScale{1.0f};
    float m_shape{-1.0f};
    bool m_secondSegment{false};
    float m_first{1.0f};
    float m_second{0.0f};
    float m_inversePeak{1.0f};
};

}
