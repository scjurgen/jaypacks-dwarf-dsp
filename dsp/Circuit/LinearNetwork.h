#pragma once

#include <algorithm>
#include <array>
#include <cstddef>

namespace jp
{

/**
 * @brief A linear network of resistors and capacitors between ground, driven nodes and unknown nodes, turned into a
 * discrete state space model by nodal analysis and the trapezoidal rule, with one optional port for a nonlinear part.
 *
 * Nodes: c_ground, inputNode(k) (a voltage source to ground, given with every sample) and the unknown nodes 0 to
 * Nodes - 1. A virtual ground of an ideal op-amp is c_ground, and the current into it is read with currentOutput().
 * Every element has a fixed index; an element that is never defined does nothing. Every unknown node needs a path
 * over elements to ground or to an input, else update() returns false.
 *
 * A capacitor is its trapezoidal companion, a conductance g = 2 C fs beside a source h = g v + i of the last step,
 * and h is the state: the response equals the bilinear transform of the analog network (exact at DC, the frequency
 * axis warped towards Nyquist, no prewarping). h depends on C and fs only, so a resistance changed while running
 * (a pot) keeps the capacitors' charge; a changed sample rate needs reset().
 *
 * The port is what a nonlinear part between two nodes sees: openCircuitVolts() gives the voltage p without it and
 * portResistance() the resistance R, so that v = p - R i for the current i it draws. Its current goes into
 * process(). Without a port, or with nothing connected to it, the current is 0.
 *
 * update() solves the nodes (Gaussian elimination, the matrix is symmetric and positive definite) and must follow
 * any change of an element, output or rate. No allocation anywhere, so it is real-time safe; its cost grows with
 * Nodes^3, that of a sample with (Capacitors + Outputs) x (Capacitors + Inputs).
 * @see https://en.wikipedia.org/wiki/Modified_nodal_analysis, https://en.wikipedia.org/wiki/Bilinear_transform,
 * D. T. Yeh, J. S. Abel, J. O. Smith, "Automated Physical Modeling of Nonlinear Audio Circuits for Real-Time Audio
 * Effects, Part I", IEEE TASLP 18(4), 2010
 */
template <size_t Nodes, size_t Resistors, size_t Capacitors, size_t Inputs, size_t Outputs>
class LinearNetwork
{
  public:
    static constexpr int c_ground{-1};
    static constexpr double c_minOhm{1.0};

    [[nodiscard]] static constexpr int inputNode(const size_t index) noexcept
    {
        return -2 - static_cast<int>(index);
    }

    /// Resistance below c_minOhm (a pot at its end) is c_minOhm.
    void resistor(const size_t index, const int a, const int b, const double ohm) noexcept
    {
        m_resistors[index] = {a, b, 0.0};
        setResistance(index, ohm);
    }

    void setResistance(const size_t index, const double ohm) noexcept
    {
        m_resistors[index].value = std::max(ohm, c_minOhm);
    }

    void capacitor(const size_t index, const int a, const int b, const double farad) noexcept
    {
        m_capacitors[index] = {a, b, farad};
    }

    /// The two nodes of the nonlinear part; its current flows from a through it to b.
    void port(const int a, const int b) noexcept
    {
        m_portA = a;
        m_portB = b;
    }

    /// Output index is the voltage of node a against node b.
    void voltageOutput(const size_t index, const int a, const int b = c_ground) noexcept
    {
        m_outputs[index] = {a, b, 0, false};
    }

    /// Output index is the current through a resistor, from its node a to its node b.
    void currentOutput(const size_t index, const size_t resistorIndex) noexcept
    {
        m_outputs[index] = {c_ground, c_ground, resistorIndex, true};
    }

    void setSampleRate(const double sampleRate) noexcept
    {
        m_sampleRate = sampleRate;
    }

    /// Solves the network for the current elements; false (and a silent network) if a node floats.
    bool update() noexcept
    {
        std::array<std::array<double, Nodes>, Nodes> matrix{};
        std::array<Row, Nodes> solution{};
        for (const auto& r : m_resistors)
        {
            stamp(matrix, solution, r.a, r.b, r.value > 0.0 ? 1.0 / r.value : 0.0);
        }
        for (size_t k = 0; k < Capacitors; ++k)
        {
            const auto& c = m_capacitors[k];
            stamp(matrix, solution, c.a, c.b, 2.0 * c.value * m_sampleRate);
            if (c.a >= 0)
            {
                solution[static_cast<size_t>(c.a)][k] += 1.0;
            }
            if (c.b >= 0)
            {
                solution[static_cast<size_t>(c.b)][k] -= 1.0;
            }
        }
        if (m_portA >= 0)
        {
            solution[static_cast<size_t>(m_portA)][c_portColumn] -= 1.0;
        }
        if (m_portB >= 0)
        {
            solution[static_cast<size_t>(m_portB)][c_portColumn] += 1.0;
        }
        if (!solve(matrix, solution))
        {
            m_portRow = {};
            m_stateRows = {};
            m_outputRows = {};
            return false;
        }
        m_portRow = across(solution, m_portA, m_portB);
        for (size_t k = 0; k < Capacitors; ++k)
        {
            const auto& c = m_capacitors[k];
            const double g = 2.0 * c.value * m_sampleRate;
            Row row = across(solution, c.a, c.b);
            for (auto& value : row)
            {
                value *= 2.0 * g;
            }
            row[k] -= 1.0;
            m_stateRows[k] = row;
        }
        for (size_t o = 0; o < Outputs; ++o)
        {
            const auto& out = m_outputs[o];
            if (out.isCurrent)
            {
                const auto& r = m_resistors[out.resistor];
                Row row = across(solution, r.a, r.b);
                for (auto& value : row)
                {
                    value /= r.value > 0.0 ? r.value : 1.0;
                }
                m_outputRows[o] = row;
            }
            else
            {
                m_outputRows[o] = across(solution, out.a, out.b);
            }
        }
        return true;
    }

    /// Discharges every capacitor.
    void reset() noexcept
    {
        m_state.fill(0.0);
    }

    [[nodiscard]] double openCircuitVolts(const std::array<double, Inputs>& input) const noexcept
    {
        return dot(m_portRow, input, 0.0);
    }

    [[nodiscard]] double portResistance() const noexcept
    {
        return -m_portRow[c_portColumn];
    }

    /// One sample: the outputs for these inputs and this port current, then the capacitors move on.
    void process(const std::array<double, Inputs>& input, const double portCurrent,
                 std::array<double, Outputs>& output) noexcept
    {
        for (size_t o = 0; o < Outputs; ++o)
        {
            output[o] = dot(m_outputRows[o], input, portCurrent);
        }
        std::array<double, Capacitors> next{};
        for (size_t k = 0; k < Capacitors; ++k)
        {
            next[k] = dot(m_stateRows[k], input, portCurrent);
        }
        m_state = next;
    }

  private:
    /// A linear function of the states, the inputs and the port current, in this order.
    static constexpr size_t c_columns{Capacitors + Inputs + 1};
    static constexpr size_t c_portColumn{c_columns - 1};
    using Row = std::array<double, c_columns>;

    struct Element
    {
        int a{c_ground};
        int b{c_ground};
        double value{0.0};
    };

    struct Output
    {
        int a{c_ground};
        int b{c_ground};
        size_t resistor{0};
        bool isCurrent{false};
    };

    [[nodiscard]] static size_t inputColumn(const int node) noexcept
    {
        return Capacitors + static_cast<size_t>(-2 - node);
    }

    static void stamp(std::array<std::array<double, Nodes>, Nodes>& matrix, std::array<Row, Nodes>& rhs, const int a,
                      const int b, const double conductance) noexcept
    {
        const auto half = [&](const int node, const int other)
        {
            if (node < 0)
            {
                return;
            }
            const auto i = static_cast<size_t>(node);
            matrix[i][i] += conductance;
            if (other >= 0)
            {
                matrix[i][static_cast<size_t>(other)] -= conductance;
            }
            else if (other != c_ground)
            {
                rhs[i][inputColumn(other)] += conductance;
            }
        };
        half(a, b);
        half(b, a);
    }

    static bool solve(std::array<std::array<double, Nodes>, Nodes>& matrix, std::array<Row, Nodes>& rhs) noexcept
    {
        for (size_t p = 0; p < Nodes; ++p)
        {
            // positive definite for a connected network: the pivot falls to rounding noise only for a floating node
            if (!(matrix[p][p] > 1e-15))
            {
                return false;
            }
            const double inverse = 1.0 / matrix[p][p];
            for (size_t i = 0; i < Nodes; ++i)
            {
                const double factor = matrix[i][p] * inverse;
                if (i == p || factor == 0.0)
                {
                    continue;
                }
                for (size_t j = p; j < Nodes; ++j)
                {
                    matrix[i][j] -= factor * matrix[p][j];
                }
                for (size_t j = 0; j < c_columns; ++j)
                {
                    rhs[i][j] -= factor * rhs[p][j];
                }
            }
        }
        for (size_t i = 0; i < Nodes; ++i)
        {
            const double inverse = 1.0 / matrix[i][i];
            for (auto& value : rhs[i])
            {
                value *= inverse;
            }
        }
        return true;
    }

    /// Voltage of node a against node b as a function of states, inputs and port current.
    [[nodiscard]] static Row across(const std::array<Row, Nodes>& solution, const int a, const int b) noexcept
    {
        Row row{};
        const auto add = [&](const int node, const double sign)
        {
            if (node >= 0)
            {
                for (size_t j = 0; j < c_columns; ++j)
                {
                    row[j] += sign * solution[static_cast<size_t>(node)][j];
                }
            }
            else if (node != c_ground)
            {
                row[inputColumn(node)] += sign;
            }
        };
        add(a, 1.0);
        add(b, -1.0);
        return row;
    }

    [[nodiscard]] double dot(const Row& row, const std::array<double, Inputs>& input,
                             const double portCurrent) const noexcept
    {
        double sum = row[c_portColumn] * portCurrent;
        for (size_t k = 0; k < Capacitors; ++k)
        {
            sum += row[k] * m_state[k];
        }
        for (size_t k = 0; k < Inputs; ++k)
        {
            sum += row[Capacitors + k] * input[k];
        }
        return sum;
    }

    std::array<Element, Resistors> m_resistors{};
    std::array<Element, Capacitors> m_capacitors{};
    std::array<Output, Outputs> m_outputs{};
    std::array<Row, Capacitors> m_stateRows{};
    std::array<Row, Outputs> m_outputRows{};
    std::array<double, Capacitors> m_state{};
    Row m_portRow{};
    double m_sampleRate{48000.0};
    int m_portA{c_ground};
    int m_portB{c_ground};
};

}
