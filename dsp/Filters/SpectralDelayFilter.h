#pragma once

#include <algorithm>
#include <cmath>
#include <complex>
#include <cstddef>
#include <vector>

namespace jp
{

/**
 * @brief Spectral delay filter: a cascade of M equal stretched first-order allpasses,
 * H(z) = ((a + D(z)) / (1 + a D(z)))^M with the inner delay D(z) = z^-K1 Afd(z) of K samples.
 *
 * Its group delay M K'(w) (1 - a^2) / (1 + 2 a cos(theta(w)) + a^2), theta the phase of D, has its maxima where
 * theta = pi (a > 0) or theta = 0 (a < 0): the impulse response is a chirp. A fractional stretch K uses K1 =
 * max(floor(K) - 1, 0) whole samples and a first-order Thiran allpass Afd for the remaining delay d in [1, 2);
 * K1 = 0 is solved in closed form. Unity gain at every frequency. The constructor allocates for maxSections and
 * maxStretch; process() does not.
 * @see V. Välimäki, J. S. Abel, J. O. Smith, "Spectral delay filters", JAES 57(7/8), 2009; J. Parker, "Efficient
 * dispersion generation structures for spring reverb emulation", EURASIP JASP 2011, 646134, eq. 2 to 4,
 * https://doi.org/10.1155/2011/646134
 */
class SpectralDelayFilter
{
  public:
    SpectralDelayFilter(const size_t maxSections, const float maxStretch)
        : m_maxSections{std::max<size_t>(maxSections, 1)}
        , m_maxStretch{std::max(maxStretch, 1.f)}
        , m_capacity{static_cast<size_t>(std::floor(m_maxStretch))}
        , m_line(m_maxSections * m_capacity, 0.f)
        , m_fractional(m_maxSections)
        , m_sections{m_maxSections}
    {
        setStretch(1.f);
    }

    void setSections(const size_t sections) noexcept
    {
        m_sections = std::clamp<size_t>(sections, 1, m_maxSections);
    }

    void setCoefficient(const float a) noexcept
    {
        m_a = std::clamp(a, -0.999f, 0.999f);
        m_oneMinusA2 = 1.f - m_a * m_a;
        m_closedForm = 1.f / (1.f + m_a * m_a2);
    }

    /// Inner delay in samples, 1 to maxStretch.
    void setStretch(const float stretch) noexcept
    {
        m_stretch = std::clamp(stretch, 1.f, m_maxStretch);
        m_whole = wholeDelay(static_cast<double>(m_stretch));
        m_a2 = static_cast<float>(thiran(static_cast<double>(m_stretch)));
        m_closedForm = 1.f / (1.f + m_a * m_a2);
    }

    /// Stretch with theta = pi at hz: there a positive coefficient has its group-delay maximum, a fractional
    /// stretch puts it up to 0.3 % lower (the Thiran allpass's own delay falls with frequency).
    [[nodiscard]] static float stretchForTransition(const float hz, const float sampleRate) noexcept
    {
        const double w = 2.0 * c_pi * static_cast<double>(hz) / static_cast<double>(sampleRate);
        double lo = 1.0;
        double hi = std::max(4.0, 2.0 * c_pi / w);
        for (int i = 0; i < 60; ++i)
        {
            const double mid = 0.5 * (lo + hi);
            (innerPhase(w, mid) < c_pi ? lo : hi) = mid;
        }
        return static_cast<float>(0.5 * (lo + hi));
    }

    [[nodiscard]] float process(const float in) noexcept
    {
        float x = in;
        if (m_stretch == 1.f)
        {
            for (size_t s = 0; s < m_sections; ++s)
            {
                x = unitSection(s, x);
            }
        }
        else
        {
            for (size_t s = 0; s < m_sections; ++s)
            {
                x = section(s, x);
            }
        }
        m_write = m_write + 1 == m_capacity ? 0 : m_write + 1;
        return x;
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
        std::fill(m_line.begin(), m_line.end(), 0.f);
        std::fill(m_fractional.begin(), m_fractional.end(), Fractional{});
        m_write = 0;
    }

    [[nodiscard]] size_t sections() const noexcept
    {
        return m_sections;
    }

    [[nodiscard]] float coefficient() const noexcept
    {
        return m_a;
    }

    [[nodiscard]] float stretch() const noexcept
    {
        return m_stretch;
    }

    /// K1 of the inner delay in samples, 0 below a stretch of 2.
    [[nodiscard]] size_t wholeSamples() const noexcept
    {
        return m_whole;
    }

    /// Coefficient of the Thiran allpass Afd.
    [[nodiscard]] float thiranCoefficient() const noexcept
    {
        return m_a2;
    }

    /// Response at w (radians per sample) of the filter as set.
    [[nodiscard]] std::complex<double> response(const double w) const noexcept
    {
        const auto a = static_cast<double>(m_a);
        const std::complex<double> d = std::polar(1.0, -innerPhase(w, static_cast<double>(m_stretch)));
        return std::pow((a + d) / (1.0 + a * d), static_cast<double>(m_sections));
    }

    /// Group delay in samples at w of the filter as set (the theory the running filter is tested against).
    [[nodiscard]] double groupDelay(const double w) const noexcept
    {
        const auto a = static_cast<double>(m_a);
        const double theta = innerPhase(w, static_cast<double>(m_stretch));
        return static_cast<double>(m_sections) * innerGroupDelay(w, static_cast<double>(m_stretch)) * (1.0 - a * a) /
               (1.0 + 2.0 * a * std::cos(theta) + a * a);
    }

  private:
    static constexpr double c_pi{3.14159265358979323846};

    struct Fractional
    {
        float in{0.f};
        float out{0.f};
    };

    [[nodiscard]] static size_t wholeDelay(const double stretch) noexcept
    {
        return stretch < 2.0 ? 0 : static_cast<size_t>(std::floor(stretch)) - 1;
    }

    [[nodiscard]] static double thiran(const double stretch) noexcept
    {
        const double d = stretch - static_cast<double>(wholeDelay(stretch));
        return (1.0 - d) / (1.0 + d);
    }

    /// Phase lag of D(z) = z^-K1 Afd(z) at w.
    [[nodiscard]] static double innerPhase(const double w, const double stretch) noexcept
    {
        const double a2 = thiran(stretch);
        const std::complex<double> z1 = std::polar(1.0, -w);
        return static_cast<double>(wholeDelay(stretch)) * w - std::arg((a2 + z1) / (1.0 + a2 * z1));
    }

    [[nodiscard]] static double innerGroupDelay(const double w, const double stretch) noexcept
    {
        const double a2 = thiran(stretch);
        return static_cast<double>(wholeDelay(stretch)) + (1.0 - a2 * a2) / (1.0 + 2.0 * a2 * std::cos(w) + a2 * a2);
    }

    /// One allpass: u = x - a s, y = a u + s, s = Afd of u delayed by K1; K1 = 0 solves the loop through a2.
    /// K1 > 0 forms y = a x + (1 - a^2) s: s is state only there, so one multiply-add lies between x and y.
    [[nodiscard]] float section(const size_t s, const float x) noexcept
    {
        float* const line = m_line.data() + s * m_capacity;
        Fractional& fd = m_fractional[s];
        const float carry = fd.in - m_a2 * fd.out;
        float u{};
        float v{};
        float inner{};
        float y{};
        if (m_whole == 0)
        {
            u = (x - m_a * carry) * m_closedForm;
            v = u;
            inner = m_a2 * v + carry;
            y = m_a * u + inner;
        }
        else
        {
            v = line[(m_write + m_capacity - m_whole) % m_capacity];
            inner = m_a2 * v + carry;
            const float held = m_oneMinusA2 * inner;
            u = x - m_a * inner;
            y = m_a * x + held;
        }
        line[m_write] = u;
        fd.in = v;
        fd.out = inner;
        return y;
    }

    /// section() at stretch 1 as y = a x + (1 - a^2) s: one multiply-add from x to y. Same state as section().
    [[nodiscard]] float unitSection(const size_t s, const float x) noexcept
    {
        Fractional& fd = m_fractional[s];
        const float state = fd.in;
        const float held = m_oneMinusA2 * state;
        const float u = x - m_a * state;
        m_line[s * m_capacity + m_write] = u;
        fd = {u, state};
        return m_a * x + held;
    }

    size_t m_maxSections;
    float m_maxStretch;
    size_t m_capacity;
    std::vector<float> m_line;
    std::vector<Fractional> m_fractional;
    size_t m_sections;
    size_t m_whole{0};
    size_t m_write{0};
    float m_a{0.f};
    float m_a2{0.f};
    float m_oneMinusA2{1.f};
    float m_closedForm{1.f};
    float m_stretch{1.f};
};

}
