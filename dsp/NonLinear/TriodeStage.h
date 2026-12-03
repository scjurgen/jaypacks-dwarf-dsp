#pragma once

#include <algorithm>
#include <cstddef>

#include "dsp/NonLinear/GridCoupling.h"
#include "dsp/NonLinear/KorenTube.h"
#include "dsp/NonLinear/TabulatedCurve.h"

namespace jp
{

/// Component values of a common-cathode triode stage and of its input coupling (ohm, farad, volt).
struct TriodeStageCircuit
{
    Koren::CommonCathode stage{};
    double cathodeCapacitor{};
    GridCouplingCircuit input{}; ///< gridCurrentResistor 0 takes the tube's RGI.
    double inputRange{400.0};    ///< Source swing covered by the tables, +- volts around rest.
};

/**
 * @brief Common-cathode triode stage with grid-current bias shift and a cathode that follows the plate current:
 * source volts in, plate swing in volts out (inverting).
 *
 * The plate swing on the AC load line is tabulated from Koren's model over the coupling's variable z
 * (GridCoupling), so the asymmetric curve (soft towards cutoff, the grid-current stop beyond the cathode) is one
 * lookup, optionally antialiased (first-order ADAA, half a sample of delay). Two states make it dynamic: the
 * coupling capacitor (charged by grid current, discharged through the grid leak) and the cathode voltage
 * (Rk and Ck, driven by the tabulated plate current; the load line is kept at the rest cathode). Construction and
 * setSampleRate() build the tables (a few ms, allocates); process() is real-time safe. Values and checks:
 * AbacDsp documentation/NonLinear/TubeStages/README.md.
 */
class TriodeStage
{
  public:
    static constexpr size_t c_tablePoints{4097};

    explicit TriodeStage(const TriodeStageCircuit& circuit, const float sampleRate = 48000.f)
        : m_circuit{circuit}
        , m_operatingPoint{Koren::operatingPoint(circuit.stage)}
    {
        if (m_circuit.input.gridCurrentResistor <= 0.0)
        {
            m_circuit.input.gridCurrentResistor = m_circuit.stage.tube.rgi;
        }
        setSampleRate(sampleRate);
    }

    /// Rebuilds the tables for the backward-Euler coupling at this rate; not real-time safe.
    void setSampleRate(const float sampleRate)
    {
        m_sampleRate = static_cast<double>(sampleRate);
        m_coupling.configure(m_circuit.input, m_sampleRate);
        const double t = 1.0 / m_sampleRate;
        m_cathodeGain = t / m_circuit.cathodeCapacitor;
        m_cathodeDecay = 1.0 + t / (m_circuit.stage.cathodeResistor * m_circuit.cathodeCapacitor);
        const double zRest = restZ(0.0);
        const auto& op = m_operatingPoint;
        const auto& stage = m_circuit.stage;
        const GridCoupling& coupling = m_coupling;
        m_plate.build([&](const double z)
                      { return Koren::loadLinePlate(stage, op, coupling.gridCathode(z)) - op.plate; },
                      zRest - m_circuit.inputRange, zRest + m_circuit.inputRange, c_tablePoints, 0.0);
        m_current.build(
            [&](const double z)
            {
                return op.current +
                       (op.plate - Koren::loadLinePlate(stage, op, coupling.gridCathode(z))) / stage.acLoad;
            },
            zRest - m_circuit.inputRange, zRest + m_circuit.inputRange, c_tablePoints, 0.0);
        m_restOutput = m_plate.value(zRest);
        m_restCurrent = m_current.value(zRest);
        reset();
    }

    void reset() noexcept
    {
        m_coupling.reset();
        m_cathodeShift = 0.0;
        m_zPrevious = restZ(0.0);
    }

    void setAntialiasing(const bool on) noexcept
    {
        m_antialiasing = on;
    }

    [[nodiscard]] float process(const float source) noexcept
    {
        const double s = static_cast<double>(source);
        const double cathode = m_operatingPoint.cathode + m_cathodeShift;
        const double z = m_coupling.z(s, cathode);
        const double out = (m_antialiasing ? m_plate.average(m_zPrevious, z) : m_plate.value(z)) - m_restOutput;
        m_zPrevious = z;
        m_coupling.advance(s, cathode, z);
        m_cathodeShift = (m_cathodeShift + m_cathodeGain * (m_current.value(z) - m_restCurrent)) / m_cathodeDecay;
        return static_cast<float>(out);
    }

    void processBlock(const float* source, float* target, const size_t numSamples) noexcept
    {
        std::transform(source, source + numSamples, target, [this](const float in) { return process(in); });
    }

    /// Plate swing for a source voltage with both states at rest and no antialiasing.
    [[nodiscard]] double staticOutput(const double source) const noexcept
    {
        return m_plate.value(restZ(source)) - m_restOutput;
    }

    /// Slope of staticOutput() at rest: the stage gain including the coupling divider.
    [[nodiscard]] double smallSignalGain() const noexcept
    {
        constexpr double h{1e-3};
        return (staticOutput(h) - staticOutput(-h)) / (2.0 * h);
    }

    [[nodiscard]] const Koren::OperatingPoint& operatingPoint() const noexcept
    {
        return m_operatingPoint;
    }

    [[nodiscard]] double capacitorVoltage() const noexcept
    {
        return m_coupling.capacitorVoltage();
    }

    /// Cathode voltage beyond its rest value.
    [[nodiscard]] double cathodeShift() const noexcept
    {
        return m_cathodeShift;
    }

  private:
    [[nodiscard]] double restZ(const double source) const noexcept
    {
        GridCoupling rest{m_coupling};
        rest.reset();
        return rest.z(source, m_operatingPoint.cathode);
    }

    TriodeStageCircuit m_circuit;
    Koren::OperatingPoint m_operatingPoint;
    double m_sampleRate{48000.0};
    GridCoupling m_coupling;
    TabulatedCurve m_plate;
    TabulatedCurve m_current;
    double m_restOutput{0.0};  ///< Interpolated table values at rest (the grid is shifted to the knot); subtracting
    double m_restCurrent{0.0}; ///< them keeps a silent input exactly silent.
    double m_cathodeGain{0.0};
    double m_cathodeDecay{1.0};
    double m_cathodeShift{0.0}; ///< Cathode beyond its rest voltage, driven by the current beyond its rest value.
    double m_zPrevious{0.0};
    bool m_antialiasing{true};
};

}
