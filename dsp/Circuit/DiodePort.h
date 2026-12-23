#pragma once

#include <algorithm>
#include <cmath>

#include "dsp/Numbers/FastExp.h"

namespace jp
{

/// One diode in Shockley's equation, i = saturationCurrent (e^(v / emissionVolts) - 1).
struct Diode
{
    double saturationCurrent{}; ///< Is in ampere.
    double emissionVolts{};     ///< n Vt, emission coefficient times thermal voltage (25.85 mV at 300 K).
};

/// The exp and log1p of the math library.
struct LibmMath
{
    [[nodiscard]] static double exp(const double x) noexcept
    {
        return std::exp(x);
    }
    [[nodiscard]] static double log1p(const double x) noexcept
    {
        return std::log1p(x);
    }
};

/// fastExp() and fastLog(). log1p gives the bound of a root, so it must not fall below it: the margin covers the error.
struct PolynomialMath
{
    static constexpr double c_boundMargin{1e-6};

    [[nodiscard]] static double exp(const double x) noexcept
    {
        return fastExp(x);
    }
    [[nodiscard]] static double log1p(const double x) noexcept
    {
        return fastLog(1.0 + x) + c_boundMargin;
    }
};

/// tableExp(), and the bound as PolynomialMath.
struct TableMath
{
    [[nodiscard]] static double exp(const double x) noexcept
    {
        return tableExp(x);
    }
    [[nodiscard]] static double log1p(const double x) noexcept
    {
        return PolynomialMath::log1p(x);
    }
};

/**
 * @brief Two antiparallel diodes, i(v) = forward(v) - backward(-v); equal ones give 2 Is sinh(v / (n Vt)).
 *
 * The law of a port for DiodePort: i(0) = 0, i rises with v, and voltageBound() names a voltage at which the current
 * of one side has reached a given value. Another law with these three properties can take its place. Math names the
 * exp and log1p it computes with; DiodePair takes the math library's.
 * @see https://en.wikipedia.org/wiki/Shockley_diode_equation
 */
template <typename Math>
struct BasicDiodePair
{
    Diode forward{};  ///< conducts for v > 0
    Diode backward{}; ///< conducts for v < 0

    [[nodiscard]] static BasicDiodePair symmetric(const Diode& diode) noexcept
    {
        return {diode, diode};
    }

    /// Current and its slope di/dv at v.
    void evaluate(const double v, double& current, double& conductance) const noexcept
    {
        const double up = Math::exp(v / forward.emissionVolts);
        const bool equal = forward.emissionVolts == backward.emissionVolts;
        const double down = equal ? 1.0 / up : Math::exp(-v / backward.emissionVolts);
        current = forward.saturationCurrent * (up - 1.0) - backward.saturationCurrent * (down - 1.0);
        conductance = forward.saturationCurrent / forward.emissionVolts * up +
                      backward.saturationCurrent / backward.emissionVolts * down;
    }

    /// |v| on the side of sign (+1 or -1) at which the current is at least amps >= 0.
    [[nodiscard]] double voltageBound(const double sign, const double amps) const noexcept
    {
        const Diode& diode = sign > 0.0 ? forward : backward;
        return diode.emissionVolts * Math::log1p(amps / diode.saturationCurrent);
    }
};

using DiodePair = BasicDiodePair<LibmMath>;

/**
 * @brief A BasicDiodePair with its quotients worked out once: 1 / (n Vt), Is / (n Vt) and 1 / Is.
 *
 * The same law, with three divisions fewer in each Newton step (two remain: 1 / e^x for equal diodes and the step
 * itself) and one fewer in the bound of each sample. Its results differ from BasicDiodePair's in the last digits.
 * Build it when the diodes are set, not per sample. Real-time safe.
 */
template <typename Math>
class PreparedDiodePair
{
  public:
    explicit PreparedDiodePair(const BasicDiodePair<Math>& pair) noexcept
        : m_forward{prepare(pair.forward)}
        , m_backward{prepare(pair.backward)}
        , m_equal{pair.forward.emissionVolts == pair.backward.emissionVolts}
    {
    }

    /// Current and its slope di/dv at v.
    void evaluate(const double v, double& current, double& conductance) const noexcept
    {
        const double up = Math::exp(v * m_forward.perVolt);
        const double down = m_equal ? 1.0 / up : Math::exp(-v * m_backward.perVolt);
        current = m_forward.saturationCurrent * (up - 1.0) - m_backward.saturationCurrent * (down - 1.0);
        conductance = m_forward.siemens * up + m_backward.siemens * down;
    }

    /// |v| on the side of sign (+1 or -1) at which the current is at least amps >= 0.
    [[nodiscard]] double voltageBound(const double sign, const double amps) const noexcept
    {
        const Side& side = sign > 0.0 ? m_forward : m_backward;
        return side.emissionVolts * Math::log1p(amps * side.perAmp);
    }

  private:
    struct Side
    {
        double saturationCurrent{};
        double emissionVolts{};
        double perVolt{}; ///< 1 / (n Vt)
        double siemens{}; ///< Is / (n Vt)
        double perAmp{};  ///< 1 / Is
    };

    [[nodiscard]] static Side prepare(const Diode& diode) noexcept
    {
        return {diode.saturationCurrent, diode.emissionVolts, 1.0 / diode.emissionVolts,
                diode.saturationCurrent / diode.emissionVolts, 1.0 / diode.saturationCurrent};
    }

    Side m_forward;
    Side m_backward;
    bool m_equal;
};

/// Newton's start and end as the pedal uses them: from the last solution, until a step below 1 uV.
struct NewtonDefaults
{
    static constexpr double c_lastStepVolts{1e-6};
    static constexpr bool c_extrapolate{false};
};

/// Fewer steps: starts on the line through the last two solutions and stops after a step below 100 uV, which leaves
/// an error of about step^2 / (2 n Vt), 0.1 uV.
struct NewtonFewerSteps
{
    static constexpr double c_lastStepVolts{1e-4};
    static constexpr bool c_extrapolate{true};
};

/**
 * @brief Solves a nonlinear part against the linear network around it: the v with v + R i(v) = p, p the open circuit
 * voltage and R the resistance of the network at its port.
 *
 * Newton's method inside a bracket. The root lies between 0 and the smaller of |p| and the voltage at which the part
 * alone would carry |p| / R; a step that leaves the bracket goes to that bound once and bisects after it, so the solve
 * ends for every rising law, also an asymmetric one. Policy says where it starts and when it stops; with DiodePort it
 * starts from the last solution and stops after the first step below c_lastStepVolts: Newton's error then is about
 * step^2 / (2 n Vt), 1e-11 V. A sine of 4 V through 1 kohm at 96 kHz takes about 3 to 4 steps per sample on average
 * and 8 at most (tests); c_maxIterations bounds the worst case. The returned current is (p - v) / R, the one that fits
 * the network. Real-time safe.
 */
template <typename Policy>
class BasicDiodePort
{
  public:
    static constexpr int c_maxIterations{60};
    static constexpr double c_lastStepVolts{Policy::c_lastStepVolts};

    /// The current the part draws; ohm > 0.
    template <typename Law>
    [[nodiscard]] double solve(const Law& law, const double openVolts, const double ohm) noexcept
    {
        m_iterations = 0;
        if (openVolts == 0.0)
        {
            m_volts = 0.0;
            m_previous = 0.0;
            return 0.0;
        }
        const double sign = openVolts > 0.0 ? 1.0 : -1.0;
        const double target = std::abs(openVolts);
        double low = 0.0;
        double high = std::min(target, law.voltageBound(sign, target / ohm));
        bool highTried = false;
        const double start = Policy::c_extrapolate ? 2.0 * m_volts - m_previous : m_volts;
        double u = std::clamp(sign * start, low, high);
        while (m_iterations < c_maxIterations)
        {
            ++m_iterations;
            double current = 0.0;
            double conductance = 0.0;
            law.evaluate(sign * u, current, conductance);
            const double error = u + ohm * sign * current - target;
            if (error > 0.0)
            {
                high = u;
                highTried = true;
            }
            else
            {
                low = u;
            }
            const double step = error / (1.0 + ohm * conductance);
            double next = u - step;
            if (std::abs(step) <= c_lastStepVolts)
            {
                u = next;
                break;
            }
            if (next >= high)
            {
                next = highTried ? 0.5 * (low + high) : high;
            }
            else if (next <= low)
            {
                next = 0.5 * (low + high);
            }
            u = next;
        }
        m_previous = m_volts;
        m_volts = sign * u;
        return (openVolts - m_volts) / ohm;
    }

    /// The voltage across the part after the last solve().
    [[nodiscard]] double volts() const noexcept
    {
        return m_volts;
    }

    /// Steps the last solve() took.
    [[nodiscard]] int iterations() const noexcept
    {
        return m_iterations;
    }

    void reset() noexcept
    {
        m_volts = 0.0;
        m_previous = 0.0;
        m_iterations = 0;
    }

  private:
    double m_volts{0.0};
    double m_previous{0.0};
    int m_iterations{0};
};

using DiodePort = BasicDiodePort<NewtonDefaults>;

}
