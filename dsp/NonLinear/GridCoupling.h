#pragma once


namespace jp
{

/// Components between a driving source and a tube grid; resistances in ohm, the capacitor in farad.
struct GridCouplingCircuit
{
    double sourceResistance{};    ///< Output resistance of the source plus any series resistor before the grid leak.
    double capacitor{};           ///< Coupling capacitor in series with the source.
    double gridLeak{};            ///< From the grid side of the capacitor to the bias point.
    double gridStopper{};         ///< In series with the grid itself, after the grid leak.
    double gridCurrentResistor{}; ///< The tube's RGI: grid to cathode once the grid passes the cathode.
};

/**
 * @brief Coupling capacitor, grid leak and grid current of a tube input, discretised by backward Euler, with the
 * grid's piecewise-linear response folded into one variable z.
 *
 * x = source - capacitor voltage. Below the threshold (cathode above the bias point) the junction is the divider
 * k1 = Rg / (Rs + Rg + T / C); above it grid current through stopper and RGI clamps it, slope
 * k2 = 1 / (1 + (Rs + T / C)(1 / Rg + 1 / (stopper + RGI))). With z = x - threshold (1 + (Rs + T / C) / Rg) the
 * grid-cathode voltage is k1 z for z <= 0 and k2 z RGI / (RGI + stopper) above, the same function of z for every
 * threshold, so a curve tabulated over z holds the clamp's corner and can be antialiased with it. advance()
 * moves the capacitor: grid current charges it quickly on positive peaks, the grid leak discharges it slowly
 * (bias shift, blocking). The threshold may move between samples (a cathode that follows the signal).
 * @see J. Pakarinen, D. T. Yeh, "A Review of Digital Techniques for Modeling Vacuum-Tube Guitar Amplifiers",
 * Computer Music Journal 33(2), 2009, https://doi.org/10.1162/comj.2009.33.2.85
 */
class GridCoupling
{
  public:
    GridCoupling() = default;

    GridCoupling(const GridCouplingCircuit& circuit, const double sampleRate)
    {
        configure(circuit, sampleRate);
    }

    void configure(const GridCouplingCircuit& circuit, const double sampleRate)
    {
        m_circuit = circuit;
        m_tOverC = 1.0 / (sampleRate * circuit.capacitor);
        const double series = circuit.sourceResistance + m_tOverC;
        const double conduct = 1.0 / (circuit.gridLeak) + 1.0 / (circuit.gridStopper + circuit.gridCurrentResistor);
        m_k1 = circuit.gridLeak / (series + circuit.gridLeak);
        m_k2 = 1.0 / (1.0 + series * conduct);
        m_stopperRatio = circuit.gridCurrentResistor / (circuit.gridCurrentResistor + circuit.gridStopper);
        m_breakFactor = 1.0 + series / circuit.gridLeak;
        m_series = series;
    }

    void reset() noexcept
    {
        m_capacitor = 0.0;
    }

    /// z for a source voltage (relative to its rest value) and the threshold (cathode minus bias point).
    [[nodiscard]] double z(const double source, const double threshold) const noexcept
    {
        return source - m_capacitor - threshold * m_breakFactor;
    }

    /// Grid-cathode voltage as a function of z alone (minus the threshold at rest, 0 at the onset of grid current).
    [[nodiscard]] double gridCathode(const double zValue) const noexcept
    {
        return zValue <= 0.0 ? m_k1 * zValue : m_k2 * m_stopperRatio * zValue;
    }

    /// Moves the capacitor for the sample whose z was computed with the same source and threshold. Without grid
    /// current the threshold drops out: source, capacitor, Rs + T / C and the grid leak in series.
    void advance(const double source, const double threshold, const double zValue) noexcept
    {
        const double current = zValue <= 0.0 ? (source - m_capacitor) / (m_series + m_circuit.gridLeak)
                                             : (source - m_capacitor - threshold - m_k2 * zValue) / m_series;
        m_capacitor += m_tOverC * current;
    }

    /// Capacitor voltage beyond its rest value; grid current makes it positive, and it is subtracted from the source.
    [[nodiscard]] double capacitorVoltage() const noexcept
    {
        return m_capacitor;
    }

    [[nodiscard]] double divider() const noexcept
    {
        return m_k1;
    }

  private:
    GridCouplingCircuit m_circuit{};
    double m_tOverC{0.0};
    double m_series{1.0};
    double m_k1{1.0};
    double m_k2{0.0};
    double m_stopperRatio{1.0};
    double m_breakFactor{1.0};
    double m_capacitor{0.0};
};

}
