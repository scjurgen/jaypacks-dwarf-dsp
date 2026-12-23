#pragma once

#include <algorithm>
#include <array>
#include <cmath>
#include <cstddef>
#include <vector>

#include "dsp/NonLinear/GridCoupling.h"
#include "dsp/NonLinear/KorenTube.h"
#include "dsp/NonLinear/TabulatedCurve.h"

namespace jp
{

/// Component values of a long-tailed-pair phase inverter, a push-pull pentode pair and the global feedback.
struct PushPullPowerStageCircuit
{
    Koren::LongTailedPair inverter{};
    Koren::PushPullOutput output{};
    double gridCapacitor{};     ///< Coupling from each inverter plate to its power grids (farad).
    double gridLeak{};          ///< Bias feed resistor of each side (ohm).
    double gridStopper{};       ///< Per side, in series with the grids (ohm).
    double feedbackResistor{};  ///< From the secondary to the feedback node (ohm).
    double feedbackTail{};      ///< From the feedback node to ground (ohm).
    double inverterRange{40.0}; ///< Grid difference covered by the inverter tables, +- volts.
    double driveRange{500.0};   ///< Power-grid drive covered by the output tables, +- volts around rest.
};

/**
 * @brief Tube power amp: long-tailed-pair inverter, two coupled power grids with grid-current bias shift, a
 * push-pull pentode pair on an ideal transformer and global negative feedback, solved without a loop delay.
 *
 * Input: volts at the inverter's driven grid; output: secondary volts. The inverter is tabulated statically
 * (plate swings on the load lines with the grid leaks, grid current of the driven grid included). Each side drives its
 * grids through a GridCoupling whose source resistance is that plate's output resistance, so loud peaks charge the
 * coupling capacitors through the grid current and bias the pair colder for the time of the grid leak (crossover
 * gap, sputter). The pair is separable: each half as if alone on a quarter of the plate-to-plate load (exact
 * wherever one half is cut off; the error in the overlap is measured in the README). The feedback e = in - beta out
 * with beta = tail / (resistor + tail) is solved per sample by safeguarded Newton steps on the monotone curve, ADAA
 * included, because a unit delay in this loop would lift the top octave by several dB. One evaluation of the loop per
 * step: the slope comes from the same table lookups, the antiderivative at the previous sample is kept, and a
 * converged step is not evaluated again. Tables at construction and setSampleRate() (allocates); process() is
 * real-time safe. Values and checks: AbacDsp documentation/NonLinear/TubeStages.
 */
class PushPullPowerStage
{
  public:
    static constexpr size_t c_inverterPoints{1025};
    static constexpr size_t c_halfPoints{4097};

    explicit PushPullPowerStage(const PushPullPowerStageCircuit& circuit, const float sampleRate = 48000.f)
        : m_circuit{circuit}
        , m_pair{Koren::operatingPoint(circuit.inverter)}
        , m_beta{circuit.feedbackTail / (circuit.feedbackResistor + circuit.feedbackTail)}
        , m_secondary{Koren::secondaryPerAmpere(circuit.output)}
    {
        const auto& inv = m_circuit.inverter;
        const double vk = m_pair.cathode;
        m_sourceA =
            1.0 / (1.0 / Koren::plateResistance(inv.tube, m_pair.plateA - vk, m_pair.gridCathode) + 1.0 / inv.plateA);
        m_sourceB =
            1.0 / (1.0 / Koren::plateResistance(inv.tube, m_pair.plateB - vk, m_pair.gridCathode) + 1.0 / inv.plateB);
        // The plates swing on their AC load lines (grid leak in parallel); the tables hold the equivalent open-circuit
        // source, swing (Rs + Rg) / Rg, so the coupling's divider gives the loaded swing back at the grids.
        const double loadA = 1.0 / (1.0 / inv.plateA + 1.0 / m_circuit.gridLeak);
        const double loadB = 1.0 / (1.0 / inv.plateB + 1.0 / m_circuit.gridLeak);
        const double openA = (m_sourceA + m_circuit.gridLeak) / m_circuit.gridLeak;
        const double openB = (m_sourceB + m_circuit.gridLeak) / m_circuit.gridLeak;
        // one solve gives both plates: table A is built from it, plate B's values wait for table B
        std::vector<double> swingB;
        swingB.reserve(c_inverterPoints);
        m_swingA.build(
            [&](const double d)
            {
                const Koren::PairSwing swing = Koren::longTailedPairSwing(inv, m_pair, d, loadA, loadB);
                swingB.push_back(openB * swing.b);
                return openA * swing.a;
            },
            -m_circuit.inverterRange, m_circuit.inverterRange, c_inverterPoints);
        size_t point{0};
        m_swingB.build([&](const double) { return swingB[point++]; }, -m_circuit.inverterRange, m_circuit.inverterRange,
                       c_inverterPoints);
        m_restSwingA = m_swingA.value(0.0);
        m_restSwingB = m_swingB.value(0.0);
        setSampleRate(sampleRate);
    }

    /// Rebuilds the output tables for the backward-Euler couplings at this rate; not real-time safe.
    void setSampleRate(const float sampleRate)
    {
        const auto rate = static_cast<double>(sampleRate);
        const auto& c = m_circuit;
        m_couplingA.configure({m_sourceA, c.gridCapacitor, c.gridLeak, c.gridStopper, c.output.tube.rgi}, rate);
        m_couplingB.configure({m_sourceB, c.gridCapacitor, c.gridLeak, c.gridStopper, c.output.tube.rgi}, rate);
        buildHalf(m_halfA, m_couplingA);
        buildHalf(m_halfB, m_couplingB);
        m_restDifference = m_halfA.value(restZ(m_couplingA)) - m_halfB.value(restZ(m_couplingB));
        m_outMax = m_secondary * std::max(std::abs(m_halfA.value(m_halfA.hi())), std::abs(m_halfB.value(m_halfB.hi())));
        reset();
    }

    void reset() noexcept
    {
        m_couplingA.reset();
        m_couplingB.reset();
        m_zPreviousA = m_couplingA.z(0.0, threshold());
        m_zPreviousB = m_couplingB.z(0.0, threshold());
        keepIntegrals();
        m_difference = 0.0;
    }

    void setAntialiasing(const bool on) noexcept
    {
        m_antialiasing = on;
        keepIntegrals();
    }

    [[nodiscard]] float process(const float input) noexcept
    {
        const auto u = static_cast<double>(input);
        Sides sides{};
        m_difference = solve(u, m_difference, m_couplingA, m_couplingB, m_antialiasing, sides);
        m_couplingA.advance(sides.swingA, threshold(), sides.zA);
        m_couplingB.advance(sides.swingB, threshold(), sides.zB);
        m_zPreviousA = sides.zA;
        m_zPreviousB = sides.zB;
        m_integralA = sides.integralA;
        m_integralB = sides.integralB;
        return static_cast<float>(sides.out);
    }

    void processBlock(const float* source, float* target, const size_t numSamples) noexcept
    {
        std::transform(source, source + numSamples, target, [this](const float in) { return process(in); });
    }

    /// Secondary volts for an input with both couplings at rest, no antialiasing; feedback on or off.
    [[nodiscard]] double staticOutput(const double input, const bool feedback = true) const noexcept
    {
        GridCoupling a{m_couplingA};
        GridCoupling b{m_couplingB};
        a.reset();
        b.reset();
        Sides sides{};
        if (feedback)
        {
            static_cast<void>(solve(input, 0.0, a, b, false, sides));
        }
        else
        {
            static_cast<void>(output(input, a, b, false, sides));
        }
        return sides.out;
    }

    [[nodiscard]] double feedbackFraction() const noexcept
    {
        return m_beta;
    }

    [[nodiscard]] double capacitorVoltageA() const noexcept
    {
        return m_couplingA.capacitorVoltage();
    }

    [[nodiscard]] double capacitorVoltageB() const noexcept
    {
        return m_couplingB.capacitorVoltage();
    }

    [[nodiscard]] const Koren::PairOperatingPoint& inverterOperatingPoint() const noexcept
    {
        return m_pair;
    }

    /// Output resistances of the inverter's plates, the source resistances of the two grid couplings.
    [[nodiscard]] std::array<double, 2> inverterOutputResistance() const noexcept
    {
        return {m_sourceA, m_sourceB};
    }

  private:
    struct Sides
    {
        double swingA{};
        double swingB{};
        double zA{};
        double zB{};
        double integralA{}; ///< antiderivative of the half's curve at z, filled when antialiasing
        double integralB{};
        double out{};
        double slope{}; ///< d out / d inverter grid difference
    };

    /// The antiderivatives at the previous sample's z, the start of the next sample's mean.
    void keepIntegrals() noexcept
    {
        m_integralA = m_halfA.antiderivative(m_zPreviousA);
        m_integralB = m_halfB.antiderivative(m_zPreviousB);
    }

    /// Threshold of the power grids: the cathodes lie -bias above the bias point.
    [[nodiscard]] double threshold() const noexcept
    {
        return -m_circuit.output.bias;
    }

    [[nodiscard]] double restZ(const GridCoupling& coupling) const noexcept
    {
        GridCoupling rest{coupling};
        rest.reset();
        return rest.z(0.0, threshold());
    }

    void buildHalf(TabulatedCurve& half, const GridCoupling& coupling)
    {
        const double zRest = restZ(coupling);
        const auto& o = m_circuit.output;
        half.build([&](const double z) { return Koren::pushPullHalf(o, coupling.gridCathode(z)); },
                   zRest - m_circuit.driveRange, zRest + m_circuit.driveRange, c_halfPoints, 0.0);
    }

    [[nodiscard]] double output(const double difference, const GridCoupling& a, const GridCoupling& b,
                                const bool antialiasing, Sides& sides) const noexcept
    {
        double swingSlopeA{};
        double swingSlopeB{};
        sides.swingA = m_swingA.value(difference, swingSlopeA) - m_restSwingA;
        sides.swingB = m_swingB.value(difference, swingSlopeB) - m_restSwingB;
        // z moves one to one with the swing
        sides.zA = a.z(sides.swingA, threshold());
        sides.zB = b.z(sides.swingB, threshold());
        double ia{};
        double ib{};
        double slopeA{};
        double slopeB{};
        if (antialiasing)
        {
            const TabulatedCurve::Mean meanA = m_halfA.average(m_zPreviousA, m_integralA, sides.zA);
            const TabulatedCurve::Mean meanB = m_halfB.average(m_zPreviousB, m_integralB, sides.zB);
            ia = meanA.value;
            ib = meanB.value;
            slopeA = meanA.slope;
            slopeB = meanB.slope;
            sides.integralA = meanA.integral;
            sides.integralB = meanB.integral;
        }
        else
        {
            ia = m_halfA.value(sides.zA, slopeA);
            ib = m_halfB.value(sides.zB, slopeB);
        }
        sides.out = -m_secondary * (ia - ib - m_restDifference);
        sides.slope = -m_secondary * (slopeA * swingSlopeA - slopeB * swingSlopeB);
        return sides.out;
    }

    /// Inverter grid difference d with d = u - beta out(d); out(d) increases, so the residual does.
    [[nodiscard]] double solve(const double u, const double start, const GridCoupling& a, const GridCoupling& b,
                               const bool antialiasing, Sides& sides) const noexcept
    {
        double lo = u - m_beta * m_outMax - 1e-9;
        double hi = u + m_beta * m_outMax + 1e-9;
        double d = std::clamp(start, lo, hi);
        bool sidesAreAtD{false}; // the loop converged: sides already hold the evaluation at d
        for (int i = 0; i < 30; ++i)
        {
            const double r = d - u + m_beta * output(d, a, b, antialiasing, sides);
            if (std::abs(r) < 1e-10)
            {
                sidesAreAtD = true;
                break;
            }
            (r < 0.0 ? lo : hi) = d;
            const double slope = 1.0 + m_beta * sides.slope;
            double next = slope > 0.0 ? d - r / slope : 0.5 * (lo + hi);
            if (!(next > lo && next < hi))
            {
                next = 0.5 * (lo + hi);
            }
            d = next;
        }
        if (!sidesAreAtD)
        {
            static_cast<void>(output(d, a, b, antialiasing, sides));
        }
        return d;
    }

    PushPullPowerStageCircuit m_circuit;
    Koren::PairOperatingPoint m_pair;
    double m_beta;
    double m_secondary;
    double m_sourceA{1.0};
    double m_sourceB{1.0};
    TabulatedCurve m_swingA;
    TabulatedCurve m_swingB;
    TabulatedCurve m_halfA;
    TabulatedCurve m_halfB;
    GridCoupling m_couplingA;
    GridCoupling m_couplingB;
    double m_outMax{1.0};
    double m_restDifference{0.0}; ///< Interpolated I1 - I2 at rest (the grids are shifted to the knot).
    double m_restSwingA{0.0};     ///< Solver residue of the inverter tables at rest; subtracted so that a
    double m_restSwingB{0.0};     ///< silent input stays exactly silent.
    double m_zPreviousA{0.0};
    double m_zPreviousB{0.0};
    double m_integralA{0.0};
    double m_integralB{0.0};
    double m_difference{0.0};
    bool m_antialiasing{true};
};

}
