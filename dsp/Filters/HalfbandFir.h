#pragma once

#include <array>
#include <cmath>
#include <cstddef>

namespace jp
{

/**
 * @brief Coefficients of a linear-phase half-band FIR lowpass of Taps taps (Taps = 4 k - 1), cutoff at a quarter of
 * the rate: the centre tap is 1/2 and every second tap besides it is zero, so only the odd offsets from the centre
 * are stored (odd[k] at offsets +-(2 k + 1)).
 *
 * A half-band filter's amplitude A(w) satisfies A(w) + A(pi - w) = 1: its pass-band ripple and stop-band ripple are
 * the same, and the pass edge and the stop edge lie symmetric around a quarter of the rate. The taps are the ideal
 * half-band impulse response sin(pi m / 2) / (pi m) under a Kaiser window, with the window's beta from the
 * attenuation by Kaiser's formula, beta = 0.1102 (A - 8.7) for A > 50 dB (0.5842 (A - 21)^0.4 + 0.07886 (A - 21)
 * from 21 to 50 dB). The odd taps are scaled so that the DC gain is exactly 1 (and the Nyquist gain exactly 0);
 * the scale keeps the half-band symmetry. The attenuation reached depends on Taps and the transition width:
 * Kaiser's length estimate, Taps - 1 = (A - 7.95) / (14.36 df), df the transition width over the rate; check the
 * response with halfbandAmplitude().
 * @see https://en.wikipedia.org/wiki/Half-band_filter, https://en.wikipedia.org/wiki/Kaiser_window; Kaiser's
 * formulas: A. V. Oppenheim, R. W. Schafer, "Discrete-Time Signal Processing", pp. 475-476 (as implemented in SciPy's
 * kaiser_beta and kaiserord)
 */
template <size_t Taps>
struct HalfbandKernel
{
    static_assert(Taps % 4 == 3, "a half-band filter with nonzero end taps has 4 k - 1 taps");
    /// Index of the centre tap, the delay of the filter in samples.
    static constexpr size_t c_centre{(Taps - 1) / 2};
    /// Number of nonzero tap pairs besides the centre.
    static constexpr size_t c_pairs{(Taps + 1) / 4};
    std::array<double, c_pairs> odd{};
};

namespace halfband_detail
{
/// Modified Bessel function of the first kind, order 0, by its power series (converges for every x; 30 terms are
/// below 1e-16 relative for x up to 20).
[[nodiscard]] inline double besselI0(const double x) noexcept
{
    double sum = 1.0;
    double term = 1.0;
    const double quarter = 0.25 * x * x;
    for (int k = 1; k < 60; ++k)
    {
        term *= quarter / (static_cast<double>(k) * static_cast<double>(k));
        sum += term;
        if (term < 1e-17 * sum)
        {
            break;
        }
    }
    return sum;
}
}

/// Kaiser's beta for a stop-band attenuation in dB.
[[nodiscard]] inline double kaiserBeta(const double attenuationDb) noexcept
{
    if (attenuationDb > 50.0)
    {
        return 0.1102 * (attenuationDb - 8.7);
    }
    if (attenuationDb >= 21.0)
    {
        return 0.5842 * std::pow(attenuationDb - 21.0, 0.4) + 0.07886 * (attenuationDb - 21.0);
    }
    return 0.0;
}

template <size_t Taps>
[[nodiscard]] HalfbandKernel<Taps> designHalfband(const double attenuationDb) noexcept
{
    constexpr double pi{3.14159265358979323846};
    using Kernel = HalfbandKernel<Taps>;
    Kernel kernel{};
    const double beta = kaiserBeta(attenuationDb);
    const double norm = halfband_detail::besselI0(beta);
    const auto half = static_cast<double>(Kernel::c_centre);
    double sum = 0.0;
    for (size_t k = 0; k < Kernel::c_pairs; ++k)
    {
        const auto m = static_cast<double>(2 * k + 1);
        const double ratio = m / half;
        const double window = halfband_detail::besselI0(beta * std::sqrt(1.0 - ratio * ratio)) / norm;
        kernel.odd[k] = std::sin(0.5 * pi * m) / (pi * m) * window;
        sum += kernel.odd[k];
    }
    // DC gain 1/2 + 2 sum must be 1
    for (auto& tap : kernel.odd)
    {
        tap *= 0.25 / sum;
    }
    return kernel;
}

/// Amplitude (zero-phase) response A(w) = 1/2 + 2 sum odd[k] cos((2 k + 1) w) at frequencyHz; the filter adds a
/// delay of c_centre samples. Gain of the decimator; the interpolator has the same.
template <size_t Taps>
[[nodiscard]] double halfbandAmplitude(const HalfbandKernel<Taps>& kernel, const double frequencyHz,
                                       const double sampleRate) noexcept
{
    constexpr double twoPi{6.283185307179586476925286766559};
    const double w = twoPi * frequencyHz / sampleRate;
    double a = 0.5;
    for (size_t k = 0; k < kernel.odd.size(); ++k)
    {
        a += 2.0 * kernel.odd[k] * std::cos(static_cast<double>(2 * k + 1) * w);
    }
    return a;
}

/**
 * @brief Halves the rate: the half-band lowpass, keeping every second output (polyphase: only the nonzero taps are
 * computed, c_pairs + 1 multiplications per output sample).
 *
 * process() takes two input samples in time order and returns one sample at half the rate; the filter's delay is
 * c_centre input samples. What lies above the stop edge folds into the pass band attenuated by the stop band;
 * between the pass edge and a quarter of the rate it folds into the transition band. No allocation; real-time
 * safe.
 */
template <size_t Taps>
class HalfbandDecimator
{
  public:
    using Kernel = HalfbandKernel<Taps>;

    explicit HalfbandDecimator(const Kernel& kernel) noexcept
    {
        for (size_t k = 0; k < Kernel::c_pairs; ++k)
        {
            m_odd[k] = static_cast<float>(kernel.odd[k]);
        }
    }

    [[nodiscard]] float process(const float first, const float second) noexcept
    {
        push(first);
        push(second);
        const float* window = m_buffer.data() + m_pos;
        constexpr size_t c{Kernel::c_centre};
        float y = 0.5f * window[c];
        for (size_t k = 0; k < Kernel::c_pairs; ++k)
        {
            y += m_odd[k] * (window[c - (2 * k + 1)] + window[c + (2 * k + 1)]);
        }
        return y;
    }

    void reset() noexcept
    {
        m_buffer.fill(0.0f);
        m_pos = 0;
    }

  private:
    /// Writes twice, so that the last Taps samples are contiguous from m_pos (oldest first).
    void push(const float x) noexcept
    {
        m_buffer[m_pos] = x;
        m_buffer[m_pos + Taps] = x;
        m_pos = m_pos + 1 == Taps ? 0 : m_pos + 1;
    }

    std::array<float, Kernel::c_pairs> m_odd{};
    std::array<float, 2 * Taps> m_buffer{};
    size_t m_pos{0};
};

/**
 * @brief Doubles the rate: zeros between the samples, then the half-band lowpass with gain 2 (polyphase: the first
 * output of each pair takes c_pairs multiplications, the second is an input sample delayed, as the centre tap 2 x
 * 1/2 is the only nonzero tap of its phase).
 *
 * process() takes one sample at the low rate and gives two at the high rate, in time order; the delay is c_centre
 * samples of the high rate. The images of the input above a quarter of the high rate are attenuated by the stop
 * band from the stop edge on. No allocation; real-time safe.
 */
template <size_t Taps>
class HalfbandInterpolator
{
  public:
    using Kernel = HalfbandKernel<Taps>;

    explicit HalfbandInterpolator(const Kernel& kernel) noexcept
    {
        for (size_t k = 0; k < Kernel::c_pairs; ++k)
        {
            m_odd[k] = 2.0f * static_cast<float>(kernel.odd[k]);
        }
    }

    void process(const float in, float& first, float& second) noexcept
    {
        m_buffer[m_pos] = in;
        m_buffer[m_pos + c_history] = in;
        m_pos = m_pos + 1 == c_history ? 0 : m_pos + 1;
        // window[c_history - 1 - q] is the input q low-rate samples ago
        const float* window = m_buffer.data() + m_pos;
        constexpr size_t c{Kernel::c_centre};
        float y = 0.0f;
        for (size_t k = 0; k < Kernel::c_pairs; ++k)
        {
            const size_t q = (c - (2 * k + 1)) / 2;
            y += m_odd[k] * (window[c_history - 1 - q] + window[c_history - 1 - (c - q)]);
        }
        first = y;
        second = window[c_history - 1 - (c - 1) / 2];
    }

    void reset() noexcept
    {
        m_buffer.fill(0.0f);
        m_pos = 0;
    }

  private:
    /// Low-rate samples the filter reaches back: the centre tap is c_centre high-rate samples deep.
    static constexpr size_t c_history{Kernel::c_centre + 1};

    std::array<float, Kernel::c_pairs> m_odd{};
    std::array<float, 2 * c_history> m_buffer{};
    size_t m_pos{0};
};

}
