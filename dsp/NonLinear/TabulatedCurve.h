#pragma once

#include <algorithm>
#include <cmath>
#include <cstddef>
#include <optional>
#include <vector>

namespace jp
{

/**
 * @brief Uniformly sampled transfer curve with linear interpolation and its exact antiderivative, for first-order
 * antiderivative antialiasing (ADAA).
 *
 * average(x0, x1) is the mean of the interpolated curve over [x0, x1], (F(x1) - F(x0)) / (x1 - x0): applied to
 * consecutive input samples it is first-order ADAA, which suppresses the aliases of the curve's harmonics at the
 * cost of half a sample of delay and a two-tap average's droop. F is integrated exactly from the interpolant, so
 * the average is exact for it; below a tenth of a table step the midpoint value replaces the quotient. Outside
 * the range the curve holds its end values and F continues linearly. Double precision: the quotient cancels.
 * build() allocates; the lookups do not.
 * @see J. Parker, V. Zavalishin, E. Le Bivic, "Reducing the aliasing of nonlinear waveshaping using
 * continuous-time convolution", DAFx-16, 2016,
 * https://www.dafx.de/paper-archive/2016/dafxpapers/20-DAFx-16_paper_41-PN.pdf
 */
class TabulatedCurve
{
  public:
    /// Samples f on [lo, hi]; with a knot inside, the grid is shifted by less than a step so the knot is a point
    /// (a corner of f there is then reproduced exactly instead of being cut by the interpolation). f is called once
    /// per point, in ascending order.
    template <typename F>
    void build(F&& f, const double lo, const double hi, const size_t points, const std::optional<double> knot = {})
    {
        m_points = std::max<size_t>(points, 2);
        m_step = (hi - lo) / static_cast<double>(m_points - 1);
        m_lo = knot ? *knot - std::ceil((*knot - lo) / m_step) * m_step : lo;
        m_value.resize(m_points);
        m_integral.resize(m_points);
        for (size_t i = 0; i < m_points; ++i)
        {
            m_value[i] = f(m_lo + m_step * static_cast<double>(i));
        }
        m_integral[0] = 0.0;
        for (size_t i = 1; i < m_points; ++i)
        {
            m_integral[i] = m_integral[i - 1] + 0.5 * m_step * (m_value[i - 1] + m_value[i]);
        }
    }

    [[nodiscard]] double lo() const noexcept
    {
        return m_lo;
    }

    [[nodiscard]] double hi() const noexcept
    {
        return m_lo + m_step * static_cast<double>(m_points - 1);
    }

    [[nodiscard]] double value(const double x) const noexcept
    {
        const double pos = (x - m_lo) / m_step;
        if (pos <= 0.0)
        {
            return m_value.front();
        }
        if (pos >= static_cast<double>(m_points - 1))
        {
            return m_value.back();
        }
        const auto i = static_cast<size_t>(pos);
        const double frac = pos - static_cast<double>(i);
        return m_value[i] + frac * (m_value[i + 1] - m_value[i]);
    }

    [[nodiscard]] double antiderivative(const double x) const noexcept
    {
        const double pos = (x - m_lo) / m_step;
        if (pos <= 0.0)
        {
            return (x - m_lo) * m_value.front();
        }
        const auto last = static_cast<double>(m_points - 1);
        if (pos >= last)
        {
            return m_integral.back() + (x - hi()) * m_value.back();
        }
        const auto i = static_cast<size_t>(pos);
        const double d = (pos - static_cast<double>(i)) * m_step;
        const double slope = (m_value[i + 1] - m_value[i]) / m_step;
        return m_integral[i] + d * (m_value[i] + 0.5 * slope * d);
    }

    [[nodiscard]] double average(const double x0, const double x1) const noexcept
    {
        const double dx = x1 - x0;
        if (std::abs(dx) < 0.1 * m_step)
        {
            return value(0.5 * (x0 + x1));
        }
        return (antiderivative(x1) - antiderivative(x0)) / dx;
    }

  private:
    double m_lo{0.0};
    double m_step{1.0};
    size_t m_points{0};
    std::vector<double> m_value;
    std::vector<double> m_integral;
};

}
