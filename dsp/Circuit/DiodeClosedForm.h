#pragma once

#include <array>
#include <cmath>

#include "dsp/Circuit/DiodePort.h"
#include "dsp/Numbers/WrightOmega.h"

namespace jp
{

/**
 * @brief The v with v + R i(v) = p for two antiparallel diodes without iteration, through the Wright omega function.
 *
 * With Is and n Vt of the diode that conducts at the sign of p, and z = ln(R Is / (n Vt)):
 * v = p - n Vt sign(p) (omega(z + |p| / (n Vt)) - omega(z - |p| / (n Vt))), Werner et al. eq. (39). It is exact for one
 * diode; with two, the blocking one is approximated, which costs accuracy as R Is / (n Vt) grows. For the germanium
 * pair of Jays Drive (1.06 uA, 41 mV) the error stays below 0.005 % of v at 1 kohm, and is 0.85 % at 10 kohm, 10 % at
 * 30 kohm: for a low port resistance only. The formula takes the blocking diode to be like the conducting one: with
 * unequal diodes the error can reach R times the larger Is (1 mV for 1 uA at 1 kohm, germanium against an LED), and
 * the slope has a small kink at p = 0.
 *
 * The same solve(), volts() and reset() as DiodePort, so one can take the other's place. Real-time safe.
 * @see K. J. Werner, V. Nangia, A. Bernardini, J. O. Smith III, A. Sarti, An improved and generalized diode clipper
 *      model for wave digital filters, AES 139th Convention, 2015
 */
class DiodeClosedForm
{
  public:
    /// The current the pair draws; ohm > 0.
    template <typename Law>
    [[nodiscard]] double solve(const Law& law, const double openVolts, const double ohm) noexcept
    {
        const bool positive = openVolts >= 0.0;
        const Diode& diode = positive ? law.forward : law.backward;
        Side& side = m_sides[positive ? 0 : 1];
        if (side.ohm != ohm || side.saturationCurrent != diode.saturationCurrent ||
            side.emissionVolts != diode.emissionVolts)
        {
            side = {ohm,       diode.saturationCurrent,   diode.emissionVolts,
                    1.0 / ohm, 1.0 / diode.emissionVolts, fastLog(ohm * diode.saturationCurrent / diode.emissionVolts)};
        }
        const double x = std::abs(openVolts) * side.perVolt;
        const double drop = side.emissionVolts * (wrightOmega(side.z + x) - wrightOmega(side.z - x));
        m_volts = positive ? openVolts - drop : openVolts + drop;
        return (openVolts - m_volts) * side.siemens;
    }

    /// The voltage across the pair after the last solve().
    [[nodiscard]] double volts() const noexcept
    {
        return m_volts;
    }

    void reset() noexcept
    {
        m_volts = 0.0;
    }

  private:
    /// What only changes with the circuit, one for each sign of p.
    struct Side
    {
        double ohm{0.0};
        double saturationCurrent{0.0};
        double emissionVolts{0.0};
        double siemens{0.0};
        double perVolt{0.0};
        double z{0.0};
    };

    std::array<Side, 2> m_sides{};
    double m_volts{0.0};
};

}
