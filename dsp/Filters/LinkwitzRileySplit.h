#pragma once

#include <algorithm>

#include "dsp/Filters/Biquad.h"

namespace jp
{

/**
 * @brief Sample-by-sample Linkwitz-Riley split into a low and a high band, 2nd or 4th order.
 *
 * A Linkwitz-Riley band is a Butterworth filter applied twice. 4th order (24 dB per octave): two biquads with
 * Q = 1/sqrt(2) per band; the bands are in phase everywhere and low + high is a 2nd-order allpass of the input. 2nd
 * order (12 dB per octave): one biquad with Q = 0.5 per band, the square of the 1st-order Butterworth; the bands are
 * 180 degrees apart, so the high band is returned inverted and low + high is a 1st-order allpass. In both, each band
 * is -6 dB at the split frequency and the sum is flat in magnitude, not equal to the input in phase.
 *
 * The frequency is clamped to [minFrequency, maxFrequencyRatio * sampleRate]. A change of frequency takes the
 * coefficients at once and keeps the states, so a jump can click; a caller that sweeps it sets it in small steps.
 * A change of order keeps the states of the first section, which mean something else in the other filter: a caller
 * that switches while playing runs two splits and crossfades. Real-time safe.
 * @see Linkwitz, S. H. (1976), "Active crossover networks for noncoincident drivers", JAES 24(1), 2-8
 * @see https://en.wikipedia.org/wiki/Linkwitz%E2%80%93Riley_filter
 */
class LinkwitzRileySplit
{
  public:
    enum class Order
    {
        Second,
        Fourth
    };

    struct Bands
    {
        float low{0.f};
        float high{0.f};
    };

    static constexpr float c_minFrequency{10.f};
    static constexpr float c_maxFrequencyRatio{0.45f};

    explicit LinkwitzRileySplit(const Order order = Order::Fourth) noexcept
        : m_order(order)
    {
        updateCoefficients();
    }

    void setSampleRate(const float sampleRate) noexcept
    {
        m_sampleRate = sampleRate;
        updateCoefficients();
    }

    void setFrequency(const float hz) noexcept
    {
        m_frequencyHz = hz;
        updateCoefficients();
    }

    [[nodiscard]] Bands step(const float in) noexcept
    {
        float low = m_low1.process(in);
        float high = m_high1.process(in);
        if (m_order == Order::Second)
        {
            return {low, -high};
        }
        low = m_low2.process(low);
        high = m_high2.process(high);
        return {low, high};
    }

    void reset() noexcept
    {
        m_low1.reset();
        m_low2.reset();
        m_high1.reset();
        m_high2.reset();
    }

  private:
    void updateCoefficients() noexcept
    {
        const float f = std::clamp(m_frequencyHz, c_minFrequency, c_maxFrequencyRatio * m_sampleRate);
        const float q = m_order == Order::Second ? 0.5f : 0.70710678f;
        m_low1.computeCoefficients(m_sampleRate, f, q, 0.f);
        m_low2.computeCoefficients(m_sampleRate, f, q, 0.f);
        m_high1.computeCoefficients(m_sampleRate, f, q, 0.f);
        m_high2.computeCoefficients(m_sampleRate, f, q, 0.f);
    }

    Order m_order;
    float m_sampleRate{48000.f};
    float m_frequencyHz{1000.f};
    Biquad<BiquadFilterType::LowPass> m_low1;
    Biquad<BiquadFilterType::LowPass> m_low2;
    Biquad<BiquadFilterType::HighPass> m_high1;
    Biquad<BiquadFilterType::HighPass> m_high2;
};

}
