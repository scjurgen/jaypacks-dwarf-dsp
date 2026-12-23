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
        m_invStep = 1.0 / m_step;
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
        double slope{};
        return value(x, slope);
    }

    /// The curve at x; slope is the interpolant's derivative there (0 where the curve holds its end values).
    [[nodiscard]] double value(const double x, double& slope) const noexcept
    {
        const double pos = (x - m_lo) * m_invStep;
        if (pos <= 0.0)
        {
            slope = 0.0;
            return m_value.front();
        }
        if (pos >= static_cast<double>(m_points - 1))
        {
            slope = 0.0;
            return m_value.back();
        }
        const auto i = static_cast<size_t>(pos);
        const double frac = pos - static_cast<double>(i);
        const double rise = m_value[i + 1] - m_value[i];
        slope = rise * m_invStep;
        return m_value[i] + frac * rise;
    }

    [[nodiscard]] double antiderivative(const double x) const noexcept
    {
        double curve{};
        return antiderivative(x, curve);
    }

    /// F(x); curve is the interpolant's value at x, the derivative of F.
    [[nodiscard]] double antiderivative(const double x, double& curve) const noexcept
    {
        const double pos = (x - m_lo) * m_invStep;
        if (pos <= 0.0)
        {
            curve = m_value.front();
            return (x - m_lo) * m_value.front();
        }
        const auto last = static_cast<double>(m_points - 1);
        if (pos >= last)
        {
            curve = m_value.back();
            return m_integral.back() + (x - hi()) * m_value.back();
        }
        const auto i = static_cast<size_t>(pos);
        const double d = (pos - static_cast<double>(i)) * m_step;
        const double slope = (m_value[i + 1] - m_value[i]) * m_invStep;
        curve = m_value[i] + slope * d;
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

    /// What an iterative solve needs of average(x0, x1) as a function of x1.
    struct Mean
    {
        double value;    ///< average(x0, x1)
        double integral; ///< antiderivative(x1), integral0 of the next step
        double slope;    ///< d value / d x1
    };

    /// average(x0, x1) with its derivative, for a caller that keeps integral0 = antiderivative(x0).
    [[nodiscard]] Mean average(const double x0, const double integral0, const double x1) const noexcept
    {
        const double dx = x1 - x0;
        double atX1{};
        const double integral1 = antiderivative(x1, atX1);
        if (std::abs(dx) < 0.1 * m_step)
        {
            double slope{};
            const double mid = value(0.5 * (x0 + x1), slope);
            return {mid, integral1, 0.5 * slope};
        }
        const double inverse = 1.0 / dx;
        const double mean = (integral1 - integral0) * inverse;
        return {mean, integral1, (atX1 - mean) * inverse};
    }

  private:
    double m_lo{0.0};
    double m_step{1.0};
    double m_invStep{1.0}; ///< 1 / m_step: a lookup multiplies instead of dividing.
    size_t m_points{0};
    std::vector<double> m_value;
    std::vector<double> m_integral;
};

}
