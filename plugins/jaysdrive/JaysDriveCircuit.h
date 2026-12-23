#pragma once

#include <algorithm>
#include <array>
#include <cmath>
#include <cstddef>

#include "dsp/Circuit/DiodePort.h"
#include "dsp/Circuit/LinearNetwork.h"

namespace jp
{

/// A germanium diode with volts across it at amps: Shockley with an assumed emission coefficient, room temperature.
[[nodiscard]] inline Diode germaniumDiode(const double volts = 0.35, const double amps = 5e-3) noexcept
{
    constexpr double emission{1.6};
    constexpr double thermalVolts{0.02585};
    const double emissionVolts = emission * thermalVolts;
    return {amps / std::expm1(volts / emissionVolts), emissionVolts};
}

/**
 * @brief The parts of the Jays Drive circuit, ohm and farad, named as in the schematic; the defaults are the stock
 * values.
 *
 * Voltages are against the 4.5 V reference, which for the audio is ground. The three pots are linear. The diodes are
 * 0.35 V at 5 mA each, what is reported for the original's germanium diodes; the emission coefficient 1.6 is assumed.
 * That is within the data sheet of the D9E that clones use (at most 1 V at 30 mA), which gives no forward curve. The
 * op-amps stop 1.5 V short of their supplies (TL07x, typical): the first one runs from 9 V, the second from the
 * charge pump.
 * @see M. Chittum's trace of unit S698 (2009) and Aion FX, "Refractor" project documentation (2026), for topology and
 * values; TI TL07xx data sheet SLOS080W; docs/references.md
 */
struct JaysDriveValues
{
    // input buffer
    double r1{10e3}, c1{100e-9}, r2{1e6};
    // input network and first feed forward path
    double c3{100e-9}, r7{1.5e3}, c16{1e-6}, r19{15e3}, c5{68e-9}, r6{10e3};
    // gain stage, gainPot is one half of the dual pot
    double gainPot{100e3}, r10{2e3}, r11{15e3}, c7{82e-9}, r12{422e3}, c8{390e-12};
    // second feed forward path
    double r5{5.1e3}, c4{68e-9}, r8{1.5e3}, c6{390e-9}, r9{1e3}, r17{27e3}, c12{27e-9}, r18{12e3};
    double c11{2.2e-9}, r15{22e3};
    // clipper
    double c9{1e-6}, r13{1e3}, c10{1e-6}, r16{47e3};
    DiodePair diodes{DiodePair::symmetric(germaniumDiode())};
    // summing amplifier
    double r20{392e3}, c13{820e-12};
    // tone
    double r22{100e3}, r24{100e3}, r21{1.8e3}, r23{4.7e3}, treblePot{10e3}, c14{3.9e-9};
    // output
    double c15{4.7e-6}, r25{560.0}, levelPot{10e3}, c2{4.7e-6}, r3{100e3}, r4{560.0}, r26{68e3}, r28{100e3};
    // op-amp output limits
    double gainLow{-3.0}, gainHigh{3.0}, sumLow{-11.6}, sumHigh{10.2};
};

/// The input buffer: C1 against R1 + R2 is a highpass at 1.6 Hz, the op-amp follows within its limits.
class DriveInputBuffer
{
  public:
    void setValues(const JaysDriveValues& v) noexcept
    {
        m_low = v.gainLow;
        m_high = v.gainHigh;
        m_network.resistor(0, m_network.inputNode(0), 0, v.r1);
        m_network.capacitor(0, 0, 1, v.c1);
        m_network.resistor(1, 1, m_network.c_ground, v.r2);
        m_network.voltageOutput(0, 1);
    }

    void setSampleRate(const double sampleRate) noexcept
    {
        m_network.setSampleRate(sampleRate);
        m_network.update();
    }

    void reset() noexcept
    {
        m_network.reset();
    }

    [[nodiscard]] double process(const double volts) noexcept
    {
        std::array<double, 1> out{};
        m_network.process({volts}, 0.0, out);
        return std::clamp(out[0], m_low, m_high);
    }

  private:
    LinearNetwork<2, 2, 1, 1, 1> m_network;
    double m_low{-3.0};
    double m_high{3.0};
};

/**
 * @brief The passive network behind the buffer: it feeds the gain stage (with the first half of the gain pot) and
 * sends the first feed forward current through R19 into the summing node.
 */
class DriveInputNetwork
{
  public:
    struct Out
    {
        double gainStageVolts{};
        double sumAmps{};
    };

    void setValues(const JaysDriveValues& v) noexcept
    {
        m_pot = v.gainPot;
        const int buffer = m_network.inputNode(0);
        const int ground = m_network.c_ground;
        m_network.capacitor(0, buffer, c_n1, v.c3);
        m_network.resistor(0, c_n1, c_n7, v.r7);
        m_network.capacitor(1, c_n7, ground, v.c16);
        m_network.resistor(1, c_n7, ground, v.r19);
        m_network.capacitor(2, c_n1, c_p5, v.c5);
        m_network.resistor(2, c_n1, c_p5, v.r6);
        m_network.resistor(3, c_p5, ground, 0.5 * v.gainPot);
        m_network.voltageOutput(0, c_p5);
        m_network.currentOutput(1, 1);
    }

    /// Gain pot position, 0 to 1; needs update().
    void setGain(const double position) noexcept
    {
        m_network.setResistance(3, position * m_pot);
    }

    void setSampleRate(const double sampleRate) noexcept
    {
        m_network.setSampleRate(sampleRate);
    }

    void update() noexcept
    {
        m_network.update();
    }

    void reset() noexcept
    {
        m_network.reset();
    }

    [[nodiscard]] Out process(const double bufferVolts) noexcept
    {
        std::array<double, 2> out{};
        m_network.process({bufferVolts}, 0.0, out);
        return {out[0], out[1]};
    }

  private:
    static constexpr int c_n1{0};
    static constexpr int c_n7{1};
    static constexpr int c_p5{2};

    LinearNetwork<3, 4, 3, 1, 2> m_network;
    double m_pot{100e3};
};

/**
 * @brief The non-inverting gain stage: R12 || C8 from the output to the minus input, (R11 || C7) + R10 + the second
 * half of the gain pot from there to ground, the op-amp ideal within its output limits.
 *
 * Linear it is 1 + Zf / Zg with the minus input at the plus input's voltage, capacitors by the trapezoidal rule. When
 * the output would pass a limit it stays there and the minus input leaves the plus input, so the capacitors charge as
 * in the circuit; a biquad with a clamp behind it would not.
 */
class DriveGainStage
{
  public:
    void setValues(const JaysDriveValues& v) noexcept
    {
        m_values = v;
        setGain(0.5);
    }

    /// Gain pot position, 0 to 1.
    void setGain(const double position) noexcept
    {
        m_series = m_values.r10 + std::max((1.0 - position) * m_values.gainPot, 1.0);
        updateCoefficients();
    }

    void setSampleRate(const double sampleRate) noexcept
    {
        m_g7 = 2.0 * m_values.c7 * sampleRate;
        m_g8 = 2.0 * m_values.c8 * sampleRate;
        updateCoefficients();
    }

    void reset() noexcept
    {
        m_h7 = 0.0;
        m_h8 = 0.0;
    }

    [[nodiscard]] double process(const double plus) noexcept
    {
        double minus = plus;
        double current = (minus - m_z7 * m_h7) * m_groundConductance;
        double out = minus + (current + m_h8) * m_z8;
        if (out > m_values.gainHigh || out < m_values.gainLow)
        {
            out = std::clamp(out, m_values.gainLow, m_values.gainHigh);
            const double coupling = m_z8 * m_groundConductance;
            minus = (out - m_z8 * m_h8 + coupling * m_z7 * m_h7) / (1.0 + coupling);
            current = (minus - m_z7 * m_h7) * m_groundConductance;
        }
        const double v7 = m_z7 * (current + m_h7);
        m_h7 = 2.0 * m_g7 * v7 - m_h7;
        m_h8 = 2.0 * m_g8 * (out - minus) - m_h8;
        return out;
    }

  private:
    void updateCoefficients() noexcept
    {
        m_z7 = 1.0 / (1.0 / m_values.r11 + m_g7);
        m_z8 = 1.0 / (1.0 / m_values.r12 + m_g8);
        m_groundConductance = 1.0 / (m_z7 + m_series);
    }

    JaysDriveValues m_values{};
    double m_series{52e3};
    double m_g7{0.0};
    double m_g8{0.0};
    double m_z7{0.0};
    double m_z8{0.0};
    double m_groundConductance{0.0};
    double m_h7{0.0};
    double m_h8{0.0};
};

/// The math library's exp in Newton's method until a step below 1 uV: what the pedal's solve is measured against
/// (tests and documentation/JaysDrive). A solve names the port, and the law made from the pair of JaysDriveValues.
struct DriveReferenceSolve
{
    using Port = DiodePort;
    using Law = DiodePair;

    [[nodiscard]] static Law law(const DiodePair& pair) noexcept
    {
        return pair;
    }
};

/**
 * @brief How the pedal solves its clipping diodes: Newton's method with exp from a table, fewer steps and the pair's
 * quotients worked out once.
 *
 * On the Dwarf it costs less than half of DriveReferenceSolve. On guitar recordings the pedal's output stays 128 dB
 * under the signal from the reference's; the table makes the pair a weak rectifier below 0.1 mV (98 dB under a signal
 * at -80 dBFS). Numbers and the other ways tried: documentation/JaysDrive.
 */
struct DriveDiodeSolve
{
    using Port = BasicDiodePort<NewtonFewerSteps>;
    using Law = PreparedDiodePair<TableMath>;

    [[nodiscard]] static Law law(const DiodePair& pair) noexcept
    {
        return Law{BasicDiodePair<TableMath>{pair.forward, pair.backward}};
    }
};

/**
 * @brief The second feed forward path and the clipper as one network, with the diode pair at its port: C11 and R15
 * tie the two together. Gives the currents through R17, R18 and R16 into the summing node.
 *
 * Solve names how the diodes are solved: DriveDiodeSolve in the pedal; tests and documentation/JaysDrive put others
 * in its place.
 */
template <typename Solve>
class BasicDriveClipper
{
  public:
    void setValues(const JaysDriveValues& v) noexcept
    {
        m_pot = v.gainPot;
        m_law = Solve::law(v.diodes);
        const int buffer = m_network.inputNode(0);
        const int gainStage = m_network.inputNode(1);
        const int ground = m_network.c_ground;
        m_network.resistor(c_r5, buffer, c_n2, v.r5);
        m_network.capacitor(0, buffer, c_n2, v.c4);
        m_network.resistor(c_r8, c_n2, ground, v.r8);
        m_network.capacitor(1, c_n2, c_x1, v.c6);
        m_network.resistor(c_r9, c_x1, ground, v.r9);
        m_network.resistor(c_potTop, c_n2, c_n3, 0.5 * v.gainPot);
        m_network.resistor(c_potBottom, c_n3, ground, 0.5 * v.gainPot);
        m_network.resistor(c_r17, c_n3, ground, v.r17);
        m_network.capacitor(2, c_n3, c_x2, v.c12);
        m_network.resistor(c_r18, c_x2, ground, v.r18);
        m_network.capacitor(3, gainStage, c_x4, v.c9);
        m_network.resistor(c_r13, c_x4, c_diodeNode, v.r13);
        m_network.capacitor(4, c_diodeNode, c_n4, v.c10);
        m_network.resistor(c_r16, c_n4, ground, v.r16);
        m_network.capacitor(5, c_n3, c_x3, v.c11);
        m_network.resistor(c_r15, c_x3, c_n4, v.r15);
        m_network.port(c_diodeNode, ground);
        m_network.currentOutput(0, c_r17);
        m_network.currentOutput(1, c_r18);
        m_network.currentOutput(2, c_r16);
    }

    /// Gain pot position, 0 to 1; needs update().
    void setGain(const double position) noexcept
    {
        m_network.setResistance(c_potTop, position * m_pot);
        m_network.setResistance(c_potBottom, (1.0 - position) * m_pot);
    }

    void setSampleRate(const double sampleRate) noexcept
    {
        m_network.setSampleRate(sampleRate);
    }

    void update() noexcept
    {
        m_network.update();
    }

    void reset() noexcept
    {
        m_network.reset();
        m_port.reset();
    }

    /// The current into the summing node.
    [[nodiscard]] double process(const double bufferVolts, const double gainStageVolts) noexcept
    {
        const std::array<double, 2> in{bufferVolts, gainStageVolts};
        const double diodeAmps = m_port.solve(m_law, m_network.openCircuitVolts(in), m_network.portResistance());
        std::array<double, 3> out{};
        m_network.process(in, diodeAmps, out);
        return out[0] + out[1] + out[2];
    }

  private:
    static constexpr int c_n2{0};
    static constexpr int c_x1{1};
    static constexpr int c_n3{2};
    static constexpr int c_x2{3};
    static constexpr int c_x3{4};
    static constexpr int c_x4{5};
    static constexpr int c_diodeNode{6};
    static constexpr int c_n4{7};
    static constexpr size_t c_r5{0}, c_r8{1}, c_r9{2}, c_potTop{3}, c_potBottom{4}, c_r17{5}, c_r18{6}, c_r13{7},
        c_r16{8}, c_r15{9};

    LinearNetwork<8, 10, 6, 2, 3> m_network;
    typename Solve::Port m_port;
    typename Solve::Law m_law{Solve::law(JaysDriveValues{}.diodes)};
    double m_pot{100e3};
};

using DriveClipper = BasicDriveClipper<DriveDiodeSolve>;

/**
 * @brief The inverting summing amplifier: R20 || C13 around an ideal op-amp within its output limits.
 *
 * At a limit the output stays there; the summing node is still taken as ground, which the real circuit leaves while
 * the op-amp saturates.
 */
class DriveSummingStage
{
  public:
    void setValues(const JaysDriveValues& v) noexcept
    {
        m_values = v;
    }

    void setSampleRate(const double sampleRate) noexcept
    {
        m_g = 2.0 * m_values.c13 * sampleRate;
        m_z = 1.0 / (1.0 / m_values.r20 + m_g);
    }

    void reset() noexcept
    {
        m_h = 0.0;
    }

    /// Output volts for the current into the summing node.
    [[nodiscard]] double process(const double amps) noexcept
    {
        const double out = std::clamp(-m_z * (amps + m_h), m_values.sumLow, m_values.sumHigh);
        m_h = -2.0 * m_g * out - m_h;
        return out;
    }

  private:
    JaysDriveValues m_values{};
    double m_g{0.0};
    double m_z{0.0};
    double m_h{0.0};
};

/**
 * @brief The tone stage: an inverting amplifier with C14 from the wiper side of the treble pot to its minus input, a
 * first order treble shelf with unity gain at DC.
 *
 * At a limit the output stays there, with the minus input still taken as ground.
 */
class DriveToneStage
{
  public:
    void setValues(const JaysDriveValues& v) noexcept
    {
        m_values = v;
        setTreble(0.5);
    }

    /// Treble pot position, 0 to 1.
    void setTreble(const double position) noexcept
    {
        m_g21 = 1.0 / (m_values.r21 + (1.0 - position) * m_values.treblePot);
        m_g23 = 1.0 / (m_values.r23 + position * m_values.treblePot);
    }

    void setSampleRate(const double sampleRate) noexcept
    {
        m_g = 2.0 * m_values.c14 * sampleRate;
    }

    void reset() noexcept
    {
        m_h = 0.0;
    }

    [[nodiscard]] double process(const double in) noexcept
    {
        const double ratio = m_values.r24 / m_values.r22;
        const double load = 1.0 + m_values.r24 * m_g23;
        double wiper = (in * (m_g21 - ratio * m_g23) + m_h * load) / (m_g21 + m_g23 + m_g * load);
        double out = -ratio * in - m_values.r24 * (m_g * wiper - m_h);
        if (out > m_values.sumHigh || out < m_values.sumLow)
        {
            out = std::clamp(out, m_values.sumLow, m_values.sumHigh);
            wiper = (in * m_g21 + out * m_g23 + m_h) / (m_g21 + m_g23 + m_g);
        }
        m_h = 2.0 * m_g * wiper - m_h;
        return out;
    }

  private:
    JaysDriveValues m_values{};
    double m_g21{0.0};
    double m_g23{0.0};
    double m_g{0.0};
    double m_h{0.0};
};

/**
 * @brief The output: C15, R25 and the output pot behind the tone stage, and the buffered input that C2 and R26 bleed
 * into the pot's wiper.
 */
class DriveOutputNetwork
{
  public:
    void setValues(const JaysDriveValues& v) noexcept
    {
        m_pot = v.levelPot;
        const int tone = m_network.inputNode(0);
        const int buffer = m_network.inputNode(1);
        const int ground = m_network.c_ground;
        m_network.capacitor(0, tone, c_o1, v.c15);
        m_network.resistor(0, c_o1, c_o2, v.r25);
        m_network.resistor(1, c_o2, c_out, 0.5 * v.levelPot);
        m_network.resistor(2, c_out, ground, 0.5 * v.levelPot);
        m_network.capacitor(1, buffer, c_b1, v.c2);
        m_network.resistor(3, c_b1, ground, v.r3);
        m_network.resistor(4, c_b1, c_b2, v.r4);
        m_network.resistor(5, c_b2, c_out, v.r26);
        m_network.resistor(6, c_out, ground, v.r28);
        m_network.voltageOutput(0, c_out);
    }

    /// Output pot position, 0 to 1; needs update().
    void setLevel(const double position) noexcept
    {
        m_network.setResistance(1, (1.0 - position) * m_pot);
        m_network.setResistance(2, position * m_pot);
    }

    void setSampleRate(const double sampleRate) noexcept
    {
        m_network.setSampleRate(sampleRate);
    }

    void update() noexcept
    {
        m_network.update();
    }

    void reset() noexcept
    {
        m_network.reset();
    }

    [[nodiscard]] double process(const double toneVolts, const double bufferVolts) noexcept
    {
        std::array<double, 1> out{};
        m_network.process({toneVolts, bufferVolts}, 0.0, out);
        return out[0];
    }

  private:
    static constexpr int c_o1{0};
    static constexpr int c_o2{1};
    static constexpr int c_out{2};
    static constexpr int c_b1{3};
    static constexpr int c_b2{4};

    LinearNetwork<5, 7, 2, 2, 1> m_network;
    double m_pot{10e3};
};

}
