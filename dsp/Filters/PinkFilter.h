#pragma once

#include <array>
#include <cstddef>

namespace jp
{

/**
 * @brief Shapes white noise to pink, -3 dB per octave, by summing three one-pole lowpasses (Paul Kellett's
 * "economy" filter).
 *
 * The poles lie about a decade apart, each branch is a one-pole lowpass of the input, and the staircase of their sum
 * approximates the -3 dB per octave slope to about +-0.5 dB over the audio band; a direct term carries the top of the
 * band above the highest pole. The output is scaled by 0.05 (as in AbacDsp), which puts white noise of uniform
 * distribution in [-1, 1] (RMS 0.577) at an RMS of 0.086. The input is assumed white and uncorrelated: any other signal
 * is tilted by -3 dB per octave, not turned into pink noise. State is three floats, no allocation, real-time safe. The
 * seven-pole variant of the source (+-0.05 dB) is not ported.
 * @see https://www.musicdsp.org/en/latest/Filters/76-pink-noise-filter.html
 * @see https://en.wikipedia.org/wiki/Pink_noise
 */
class PinkFilter
{
  public:
    static constexpr float c_scale{0.05f};
    static constexpr std::array<float, 3> c_pole{0.99765f, 0.96300f, 0.57000f};
    static constexpr std::array<float, 3> c_gain{0.0990460f, 0.2965164f, 1.0526913f};
    static constexpr float c_direct{0.1848f};

    /// The power gain of the filter for white noise, the sum of the squares of its impulse response (the input
    /// scale included): h[0] = direct + sum b, h[n] = sum b_i a_i^n, so the sum is (direct + sum b)^2 +
    /// sum_i sum_j b_i b_j a_i a_j / (1 - a_i a_j). White noise of variance v leaves with RMS sqrt(v * powerGain()).
    [[nodiscard]] static double powerGain() noexcept
    {
        double first = static_cast<double>(c_direct);
        for (const float b : c_gain)
        {
            first += static_cast<double>(b);
        }
        double sum = first * first;
        for (size_t i = 0; i < c_pole.size(); ++i)
        {
            for (size_t j = 0; j < c_pole.size(); ++j)
            {
                const double ai = static_cast<double>(c_pole[i]);
                const double aj = static_cast<double>(c_pole[j]);
                sum += static_cast<double>(c_gain[i]) * static_cast<double>(c_gain[j]) * ai * aj / (1.0 - ai * aj);
            }
        }
        return sum * static_cast<double>(c_scale) * static_cast<double>(c_scale);
    }

    [[nodiscard]] float process(const float in) noexcept
    {
        float sum = in * c_direct;
        for (size_t i = 0; i < m_state.size(); ++i)
        {
            m_state[i] = c_pole[i] * m_state[i] + c_gain[i] * in;
            sum += m_state[i];
        }
        return sum * c_scale;
    }

    /// In place allowed (in == out).
    void processBlock(const float* in, float* out, const size_t numSamples) noexcept
    {
        for (size_t i = 0; i < numSamples; ++i)
        {
            out[i] = process(in[i]);
        }
    }

    void reset() noexcept
    {
        m_state.fill(0.0f);
    }

  private:
    std::array<float, 3> m_state{};
};

}
