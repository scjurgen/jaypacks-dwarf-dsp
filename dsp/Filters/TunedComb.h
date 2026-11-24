#pragma once

#include <algorithm>
#include <array>
#include <cmath>
#include <complex>
#include <cstddef>

namespace jp
{

/**
 * @brief Feedback comb tuned to a pitch with a T60 at that pitch: v[n] = x[n] ± g L(A(v[n - M])), y[n] = s v[n].
 *
 * M whole samples and a first-order allpass A make the loop delay without loss; the one-pole lowpass L damps the
 * harmonics (Karplus-Strong) and its phase delay is part of the tuning. L's pole follows the pitch so that L loses
 * c_fundamentalLoss there (pole capped at c_maxDampingPole); g gives the T60 (capped at c_maxLoopGain); s lies halfway
 * in dB between peak and white-noise power normalisation. Negative mode flips the sign and halves the loop: the
 * same pitch with odd harmonics only (a stopped pipe), half the longest decay. A decay of 0 passes the input.
 * Linear, no limiter; frequency steps are heard while it rings. Measured at 48 kHz: the fundamental lies within
 * 0.1 cent of the pitch from C1 to C8 in both modes, the T60 within 0.74 % of the set one, the longest T60 at C8 is
 * 1.10 s (negative 0.55 s). Derivation and plots: AbacDsp documentation/Filters/TunedComb/README.md.
 * @see https://ccrma.stanford.edu/~jos/pasp/Feedback_Comb_Filters.html
 * @see https://ccrma.stanford.edu/~jos/pasp/First_Order_Allpass_Interpolation.html
 * @see https://ccrma.stanford.edu/~jos/pasp/Karplus_Strong_Algorithm.html
 */
template <size_t Capacity = 4096>
class TunedComb
{
    static_assert((Capacity & (Capacity - 1)) == 0, "Capacity must be a power of two");

  public:
    static constexpr float c_fundamentalLoss{0.999f};
    static constexpr float c_maxDampingPole{0.5f};
    static constexpr float c_maxLoopGain{0.9995f};
    static constexpr size_t c_minLoopSamples{4};

    explicit TunedComb(const float sampleRate = 48000.f) noexcept
        : m_sampleRate{sampleRate}
    {
        update();
    }

    void setSampleRate(const float sampleRate) noexcept
    {
        m_sampleRate = sampleRate;
        update();
    }

    /// Sounding fundamental in Hz, clamped so the loop stays within c_minLoopSamples .. Capacity - 3 samples.
    void setFrequency(const float hz) noexcept
    {
        m_frequency = hz;
        update();
    }

    /// T60 of the fundamental in seconds; 0 (or less) switches the feedback off.
    void setDecay(const float seconds) noexcept
    {
        m_decay = seconds;
        updateGain();
    }

    /// Negative feedback over half the loop: odd harmonics of the same fundamental only.
    void setNegative(const bool negative) noexcept
    {
        m_negative = negative;
        update();
    }

    [[nodiscard]] bool negative() const noexcept
    {
        return m_negative;
    }

    /// The fundamental in use, after clamping.
    [[nodiscard]] float frequency() const noexcept
    {
        return m_clampedFrequency;
    }

    /// Magnitude of the loop gain g; the feedback is -g in negative mode.
    [[nodiscard]] float loopGain() const noexcept
    {
        return m_gain;
    }

    [[nodiscard]] float outputGain() const noexcept
    {
        return m_outputGain;
    }

    [[nodiscard]] float dampingPole() const noexcept
    {
        return m_pole;
    }

    /// The longest T60 at the fundamental in use, reached at c_maxLoopGain.
    [[nodiscard]] float longestDecay() const noexcept
    {
        return -3.f * loopPeriods() / (m_clampedFrequency * std::log10(c_maxLoopGain * m_lowpassMagnitude));
    }

    [[nodiscard]] float process(const float x) noexcept
    {
        const float newer{m_buffer[(m_write - m_whole) & c_mask]};
        const float older{m_buffer[(m_write - m_whole - 1) & c_mask]};
        m_allpass = m_eta * (newer - m_allpass) + older;
        m_lowpass = (1.f - m_pole) * m_allpass + m_pole * m_lowpass;
        const float v{x + m_feedback * m_lowpass};
        m_buffer[m_write] = v;
        m_write = (m_write + 1) & c_mask;
        return m_outputGain * v;
    }

    void reset() noexcept
    {
        m_buffer.fill(0.f);
        m_allpass = 0.f;
        m_lowpass = 0.f;
        m_write = 0;
    }

    /// Small-signal response as set, H = s / (1 ∓ g L(z) A(z) z^-M) at z = e^(j 2 pi hz / fs), for analysis.
    [[nodiscard]] std::complex<double> response(const double hz) const noexcept
    {
        const double w{2.0 * c_pi * hz / static_cast<double>(m_sampleRate)};
        const std::complex<double> zInv{std::polar(1.0, -w)};
        const auto eta{static_cast<double>(m_eta)};
        const auto p{static_cast<double>(m_pole)};
        const std::complex<double> allpass{(eta + zInv) / (1.0 + eta * zInv)};
        const std::complex<double> lowpass{(1.0 - p) / (1.0 - p * zInv)};
        const std::complex<double> delay{std::polar(1.0, -w * static_cast<double>(m_whole))};
        return static_cast<double>(m_outputGain) / (1.0 - static_cast<double>(m_feedback) * lowpass * allpass * delay);
    }

  private:
    static constexpr size_t c_mask{Capacity - 1};
    static constexpr double c_pi{3.14159265358979323846};

    /// Periods of the fundamental in one round trip of the loop.
    [[nodiscard]] float loopPeriods() const noexcept
    {
        return m_negative ? 0.5f : 1.f;
    }

    [[nodiscard]] static double lowpassPhaseDelay(const double p, const double w) noexcept
    {
        return std::atan2(p * std::sin(w), 1.0 - p * std::cos(w)) / w;
    }

    [[nodiscard]] static double allpassPhaseDelay(const double eta, const double w) noexcept
    {
        const std::complex<double> zInv{std::polar(1.0, -w)};
        return -std::arg((eta + zInv) / (1.0 + eta * zInv)) / w;
    }

    /// Pole p of (1 - p) / (1 - p z^-1) with magnitude c_fundamentalLoss = c at w, capped at c_maxDampingPole:
    /// the smaller root of (1 - c²) p² - 2 (1 - c² cos w) p + (1 - c²) = 0.
    [[nodiscard]] static double dampingPoleFor(const double w) noexcept
    {
        const double c2{static_cast<double>(c_fundamentalLoss) * static_cast<double>(c_fundamentalLoss)};
        const double a{1.0 - c2};
        const double b{1.0 - c2 * std::cos(w)};
        const double root{(b - std::sqrt(std::max(b * b - a * a, 0.0))) / a};
        return std::clamp(root, 0.0, static_cast<double>(c_maxDampingPole));
    }

    /// Loop delay M + A + L = loopPeriods() fs / f at f: the allpass fraction from two corrections of the guess.
    void update() noexcept
    {
        const auto fs{static_cast<double>(m_sampleRate)};
        const auto periods{static_cast<double>(loopPeriods())};
        const double lowest{periods * fs / static_cast<double>(Capacity - 3)};
        const double highest{periods * fs / static_cast<double>(c_minLoopSamples)};
        const double f{std::clamp(static_cast<double>(m_frequency), lowest, highest)};
        m_clampedFrequency = static_cast<float>(f);
        const double w{2.0 * c_pi * f / fs};
        const double p{dampingPoleFor(w)};
        const double target{periods * fs / f - lowpassPhaseDelay(p, w)};
        const size_t whole{std::max<size_t>(static_cast<size_t>(std::floor(target - 0.5)), 1)};
        double delta{target - static_cast<double>(whole)};
        for (int pass = 0; pass < 2; ++pass)
        {
            const double eta{(1.0 - delta) / (1.0 + delta)};
            delta += target - static_cast<double>(whole) - allpassPhaseDelay(eta, w);
        }
        m_whole = whole;
        m_eta = static_cast<float>((1.0 - delta) / (1.0 + delta));
        m_pole = static_cast<float>(p);
        m_lowpassMagnitude = static_cast<float>((1.0 - p) / std::abs(1.0 - p * std::polar(1.0, -w)));
        updateGain();
    }

    /// One round trip loses 60 dB times its share of T60: g |L(f)| = 10^(-3 loopPeriods() / (f T60)).
    void updateGain() noexcept
    {
        if (!(m_decay > 0.f))
        {
            m_gain = 0.f;
            m_feedback = 0.f;
            m_outputGain = 1.f;
            return;
        }
        const float perRoundTrip{std::pow(10.f, -3.f * loopPeriods() / (m_clampedFrequency * m_decay))};
        m_gain = std::min(perRoundTrip / m_lowpassMagnitude, c_maxLoopGain);
        m_feedback = m_negative ? -m_gain : m_gain;
        m_outputGain = std::sqrt((1.f - m_gain) * std::sqrt(1.f - m_gain * m_gain));
    }

    std::array<float, Capacity> m_buffer{};
    size_t m_write{0};
    size_t m_whole{1};
    float m_eta{0.f};
    float m_allpass{0.f};
    float m_lowpass{0.f};
    float m_pole{0.f};
    float m_sampleRate{48000.f};
    float m_frequency{440.f};
    float m_clampedFrequency{440.f};
    float m_decay{0.f};
    float m_lowpassMagnitude{1.f};
    float m_gain{0.f};
    float m_feedback{0.f};
    float m_outputGain{1.f};
    bool m_negative{false};
};

}
