#pragma once

#include <algorithm>
#include <cmath>

namespace jp
{

/// One diode in Shockley's equation, i = saturationCurrent (e^(v / emissionVolts) - 1).
struct Diode
{
    double saturationCurrent{}; ///< Is in ampere.
    double emissionVolts{};     ///< n Vt, emission coefficient times thermal voltage (25.85 mV at 300 K).
};

/**
 * @brief Two antiparallel diodes, i(v) = forward(v) - backward(-v); equal ones give 2 Is sinh(v / (n Vt)).
 *
 * The law of a port for DiodePort: i(0) = 0, i rises with v, and voltageBound() names a voltage at which the current
 * of one side has reached a given value. Another law with these three properties can take its place.
 * @see https://en.wikipedia.org/wiki/Shockley_diode_equation
 */
struct DiodePair
{
    Diode forward{};  ///< conducts for v > 0
    Diode backward{}; ///< conducts for v < 0

    [[nodiscard]] static DiodePair symmetric(const Diode& diode) noexcept
    {
        return {diode, diode};
    }

    /// Current and its slope di/dv at v.
    void evaluate(const double v, double& current, double& conductance) const noexcept
    {
        const double up = std::exp(v / forward.emissionVolts);
        const bool equal = forward.emissionVolts == backward.emissionVolts;
        const double down = equal ? 1.0 / up : std::exp(-v / backward.emissionVolts);
        current = forward.saturationCurrent * (up - 1.0) - backward.saturationCurrent * (down - 1.0);
        conductance = forward.saturationCurrent / forward.emissionVolts * up +
                      backward.saturationCurrent / backward.emissionVolts * down;
    }

    /// |v| on the side of sign (+1 or -1) at which the current is at least amps >= 0.
    [[nodiscard]] double voltageBound(const double sign, const double amps) const noexcept
    {
        const Diode& diode = sign > 0.0 ? forward : backward;
        return diode.emissionVolts * std::log1p(amps / diode.saturationCurrent);
    }
};

/**
 * @brief Solves a nonlinear part against the linear network around it: the v with v + R i(v) = p, p the open circuit
 * voltage and R the resistance of the network at its port.
 *
 * Newton's method inside a bracket. The root lies between 0 and the smaller of |p| and the voltage at which the part
 * alone would carry |p| / R; a step that leaves the bracket goes to that bound once and bisects after it, so the solve
 * ends for every rising law, also an asymmetric one. It starts from the last solution and stops after the first step
 * below c_lastStepVolts: Newton's error then is about step^2 / (2 n Vt), 1e-11 V. A sine of 4 V through 1 kohm at
 * 96 kHz takes about 3 to 4 steps per sample on average and 8 at most (tests); c_maxIterations bounds the worst case.
 * The returned current is (p - v) / R, the one that fits the network. Real-time safe.
 */
class DiodePort
{
  public:
    static constexpr int c_maxIterations{60};
    static constexpr double c_lastStepVolts{1e-6};

    /// The current the part draws; ohm > 0.
    template <typename Law>
    [[nodiscard]] double solve(const Law& law, const double openVolts, const double ohm) noexcept
    {
        m_iterations = 0;
        if (openVolts == 0.0)
        {
            m_volts = 0.0;
            return 0.0;
        }
        const double sign = openVolts > 0.0 ? 1.0 : -1.0;
        const double target = std::abs(openVolts);
        double low = 0.0;
        double high = std::min(target, law.voltageBound(sign, target / ohm));
        bool highTried = false;
        double u = std::clamp(sign * m_volts, low, high);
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
        m_iterations = 0;
    }

  private:
    double m_volts{0.0};
    int m_iterations{0};
};

}
