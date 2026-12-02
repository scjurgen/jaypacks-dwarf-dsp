#pragma once

#include <algorithm>
#include <cmath>
#include <complex>
#include <limits>

#include "dsp/Filters/BilinearTransform.h"
#include "dsp/Filters/Biquad.h"
#include "dsp/Filters/RampedBiquad.h"

namespace jp
{

/// Component values of the passive treble/mid/bass network (the Fender and Marshall "TMB" stack).
/// r1 treble pot, r2 bass pot, r3 mid pot, r4 slope resistor (ohm); c1 treble cap, c2 bass
/// cap, c3 mid cap (farad); rSource the resistance of the stage that drives the stack (0: an
/// ideal source) and rLoad the resistance the stack's output is loaded with (infinite: no load).
struct ToneStackComponents
{
    double r1;
    double r2;
    double r3;
    double r4;
    double c1;
    double c2;
    double c3;
    double rSource{0.0};
    double rLoad{std::numeric_limits<double>::infinity()};
};

/// Fender AB763 Twin Reverb, both channels: treble 250k, bass 250k, mid 10k (all log pots),
/// slope 100k, 250 pF, 0.1 uF, 0.047 uF.
/// @see https://robrobinette.com/AB763_Model_Differences.htm
inline constexpr ToneStackComponents c_toneStackTwinReverbAB763{250e3, 250e3, 10e3, 100e3, 250e-12, 100e-9, 47e-9};

/// Fender 5F6-A Bassman: treble 250k (linear), bass 1M (audio), mid 25k (linear), slope 56k,
/// 250 pF, 0.02 uF, 0.02 uF, driven by the cathode follower V2B (1.3k, the value of the TSC and
/// YATSC models) and loaded by the 1M grid leak of the phase inverter.
/// @see https://robrobinette.com/images/Guitar/Bassman/5F6A_Annotated_Fender_Schematic.pdf
/// @see https://github.com/why-trv/yet-another-tonestack-calculator (model Bassman5F6A.js)
inline constexpr ToneStackComponents c_toneStackBassman5F6A{250e3, 1e6, 25e3, 56e3, 250e-12, 20e-9, 20e-9, 1300.0, 1e6};

/// H(s) = (b1 s + b2 s^2 + b3 s^3) / (1 + a1 s + a2 s^2 + a3 s^3) of the tone stack (with the
/// source and load of its ToneStackComponents).
struct ToneStackAnalog
{
    double b1;
    double b2;
    double b3;
    double a1;
    double a2;
    double a3;
};

/**
 * Closed-form coefficients of the TMB stack after Yeh and Smith. t, m and l are the pot
 * fractions in [0, 1]: t the part of the treble pot between wiper and bass pot, m the part of
 * the mid pot between wiper and ground (the other 1 - m lies between wiper and bass pot), l
 * the bass pot used as a variable resistor between treble pot and mid pot. The tests check
 * the formulas against a nodal analysis of that circuit.
 * @see D. T. Yeh, J. O. Smith, "Discretization of the '59 Fender Bassman Tone Stack", DAFx-06,
 *      https://ccrma.stanford.edu/~dtyeh/tonestack/
 */
[[nodiscard]] inline ToneStackAnalog toneStackAnalogYeh(const ToneStackComponents& k, const double t, const double m,
                                                        const double l) noexcept
{
    const double r1 = k.r1;
    const double r2 = k.r2;
    const double r3 = k.r3;
    const double r4 = k.r4;
    const double c1 = k.c1;
    const double c2 = k.c2;
    const double c3 = k.c3;
    ToneStackAnalog h{};
    h.b1 = t * c1 * r1 + m * c3 * r3 + l * (c1 * r2 + c2 * r2) + (c1 * r3 + c2 * r3);
    h.b2 = t * (c1 * c2 * r1 * r4 + c1 * c3 * r1 * r4) - m * m * (c1 * c3 * r3 * r3 + c2 * c3 * r3 * r3) +
           m * (c1 * c3 * r1 * r3 + c1 * c3 * r3 * r3 + c2 * c3 * r3 * r3) +
           l * (c1 * c2 * r1 * r2 + c1 * c2 * r2 * r4 + c1 * c3 * r2 * r4) +
           l * m * (c1 * c3 * r2 * r3 + c2 * c3 * r2 * r3) +
           (c1 * c2 * r1 * r3 + c1 * c2 * r3 * r4 + c1 * c3 * r3 * r4);
    const double c123 = c1 * c2 * c3;
    h.b3 = l * m * c123 * (r1 * r2 * r3 + r2 * r3 * r4) - m * m * c123 * (r1 * r3 * r3 + r3 * r3 * r4) +
           m * c123 * (r1 * r3 * r3 + r3 * r3 * r4) + t * c123 * r1 * r3 * r4 - t * m * c123 * r1 * r3 * r4 +
           t * l * c123 * r1 * r2 * r4;
    h.a1 = (c1 * r1 + c1 * r3 + c2 * r3 + c2 * r4 + c3 * r4) + m * c3 * r3 + l * (c1 * r2 + c2 * r2);
    h.a2 = m * (c1 * c3 * r1 * r3 - c2 * c3 * r3 * r4 + c1 * c3 * r3 * r3 + c2 * c3 * r3 * r3) +
           l * m * (c1 * c3 * r2 * r3 + c2 * c3 * r2 * r3) - m * m * (c1 * c3 * r3 * r3 + c2 * c3 * r3 * r3) +
           l * (c1 * c2 * r2 * r4 + c1 * c2 * r1 * r2 + c1 * c3 * r2 * r4 + c2 * c3 * r2 * r4) +
           (c1 * c2 * r1 * r4 + c1 * c3 * r1 * r4 + c1 * c2 * r3 * r4 + c1 * c2 * r1 * r3 + c1 * c3 * r3 * r4 +
            c2 * c3 * r3 * r4);
    h.a3 = l * m * c123 * (r1 * r2 * r3 + r2 * r3 * r4) - m * m * c123 * (r1 * r3 * r3 + r3 * r3 * r4) +
           m * c123 * (r3 * r3 * r4 + r1 * r3 * r3 - r1 * r3 * r4) + l * c123 * r1 * r2 * r4 + c123 * r1 * r3 * r4;
    return h;
}

/**
 * The same stack with the source resistance k.rSource in front and the load k.rLoad at the
 * output. The coefficients are derived symbolically by documentation/JaysBman/derive_tonestack.py
 * (sympy; the node equations are in its header) and printed as C++: do not edit the expressions
 * by hand, run the script again. They are polynomials in the resistances without a division by
 * a pot part, so a pot at its end stop is exact; with no source and no load they equal
 * toneStackAnalogYeh() (unit test). The tests check them against a nodal analysis of the
 * loaded circuit and against the response of the YATSC Bassman model.
 */
[[nodiscard]] inline ToneStackAnalog toneStackAnalogLoaded(const ToneStackComponents& k, const double t, const double m,
                                                           const double l) noexcept
{
    const double rIn = k.rSource;
    const double gLoad = std::isinf(k.rLoad) ? 0.0 : 1.0 / k.rLoad;
    const double r4 = k.r4;
    const double c1 = k.c1;
    const double c2 = k.c2;
    const double c3 = k.c3;
    const double rA = (1.0 - t) * k.r1;
    const double rO = t * k.r1;
    const double rB = l * k.r2;
    const double rMg = m * k.r3;
    const double rMd = (1.0 - m) * k.r3;
    ToneStackAnalog h{};
    const double t0 = gLoad * rB;
    const double t1 = gLoad * rMd;
    const double t2 = gLoad * rMg;
    const double t3 = gLoad * rO;
    const double t4 = 1.0 / (t0 + t1 + t2 + t3 + 1);
    const double t5 = c1 * rB;
    const double t6 = c1 * rMd;
    const double t7 = c1 * rMg;
    const double t8 = c1 * rO;
    const double t9 = c2 * rB;
    const double t10 = c2 * rMd;
    const double t11 = c2 * rMg;
    const double t12 = c3 * rMg;
    const double t13 = t10 + t11 + t12 + t5 + t6 + t7 + t8 + t9;
    const double t14 = c2 * r4;
    const double t15 = c2 * rA;
    const double t16 = c2 * rO;
    const double t17 = c3 * r4;
    const double t18 = c3 * t7;
    const double t19 = rA * t18;
    const double t20 = rO * t18 + t10 * t12 + t12 * t5 + t12 * t6 + t12 * t9 + t14 * t5 + t14 * t6 + t14 * t7 +
                       t14 * t8 + t15 * t5 + t15 * t6 + t15 * t7 + t16 * t5 + t16 * t6 + t16 * t7 + t17 * t5 +
                       t17 * t6 + t17 * t7 + t17 * t8 + t19;
    const double t21 = rB * rMg;
    const double t22 = r4 * rO;
    const double t23 = rMd * rMg;
    const double t24 = rA * rMg;
    const double t25 = r4 * t21 + r4 * t23 + rB * t22 + rB * t24 + rMd * t22 + rMd * t24 + rO * t21 + rO * t23;
    const double t26 = c1 * c2 * c3 * t4;
    const double t27 = c1 * rA;
    const double t28 = c1 * rIn;
    const double t29 = c2 * rIn;
    const double t30 = c3 * rIn;
    const double t31 = t0 * t27;
    const double t32 = t1 * t27;
    const double t33 = t2 * t27;
    const double t34 = t27 * t3;
    const double t35 = t0 * t28;
    const double t36 = t0 * t29;
    const double t37 = t0 * t30;
    const double t38 = t0 * t14;
    const double t39 = t0 * t17;
    const double t40 = t1 * t28;
    const double t41 = t1 * t29;
    const double t42 = t1 * t30;
    const double t43 = t2 * t28;
    const double t44 = t2 * t29;
    const double t45 = t2 * t30;
    const double t46 = t28 * t3;
    const double t47 = t1 * t14;
    const double t48 = t1 * t17;
    const double t49 = c3 * t2;
    const double t50 = t15 * t8;
    const double t51 = c3 * rO;
    const double t52 = t11 * t51;
    const double t53 = rA * rB;
    const double t54 = rA * rMd;
    const double t55 = rB * rIn;
    const double t56 = rIn * rMd;
    const double t57 = rIn * t0;
    const double t58 = rA * rO;
    const double t59 = t0 * t24;
    const double t60 = rA * t22;
    const double t61 = rIn * t1;
    const double t62 = t1 * t24;
    const double t63 = rMg * t57;
    const double t64 = rMg * t61;
    h.b1 = t13 * t4;
    h.b2 = t20 * t4;
    h.b3 = t25 * t26;
    h.a1 = t4 * (rO * t49 + t0 * t12 + t0 * t16 + t1 * t12 + t1 * t16 + t13 + t14 * t2 + t14 * t3 + t14 + t16 * t2 +
                 t17 * t2 + t17 * t3 + t17 + t27 + t28 + t29 * t3 + t29 + t3 * t30 + t30 + t31 + t32 + t33 + t34 + t35 +
                 t36 + t37 + t38 + t39 + t40 + t41 + t42 + t43 + t44 + t45 + t46 + t47 + t48);
    h.a2 =
        t4 * (rA * t49 * t8 + t0 * t19 + t0 * t50 + t0 * t52 + t1 * t19 + t1 * t50 + t1 * t52 + t10 * t17 + t10 * t30 +
              t11 * t37 + t11 * t39 + t11 * t42 + t11 * t48 + t14 * t27 + t14 * t28 + t14 * t31 + t14 * t32 +
              t14 * t33 + t14 * t34 + t14 * t35 + t14 * t40 + t14 * t43 + t14 * t46 + t17 * t27 + t17 * t28 +
              t17 * t31 + t17 * t32 + t17 * t33 + t17 * t34 + t17 * t35 + t17 * t40 + t17 * t43 + t17 * t46 + t17 * t9 +
              t2 * t50 + t20 + t27 * t29 + t27 * t30 + t29 * t31 + t29 * t32 + t29 * t33 + t29 * t34 + t29 * t8 +
              t30 * t31 + t30 * t32 + t30 * t33 + t30 * t34 + t30 * t5 + t30 * t6 + t30 * t8 + t30 * t9 + t36 * t51 +
              t36 * t8 + t37 * t7 + t38 * t51 + t41 * t51 + t41 * t8 + t42 * t7 + t44 * t8 + t45 * t8 + t47 * t51);
    h.a3 = t26 * (r4 * t53 + r4 * t54 + r4 * t55 + r4 * t56 + r4 * t59 + r4 * t62 + r4 * t63 + r4 * t64 + rIn * t53 +
                  rIn * t54 + rO * t55 + rO * t56 + rO * t59 + rO * t62 + rO * t63 + rO * t64 + t0 * t60 + t1 * t60 +
                  t22 * t57 + t22 * t61 + t24 * t57 + t24 * t61 + t25 + t57 * t58 + t58 * t61);
    return h;
}

/// Closed form of the tone stack: Yeh and Smith's for an ideal source and no load, the derived
/// one otherwise.
[[nodiscard]] inline ToneStackAnalog toneStackAnalog(const ToneStackComponents& k, const double t, const double m,
                                                     const double l) noexcept
{
    if (k.rSource == 0.0 && std::isinf(k.rLoad))
    {
        return toneStackAnalogYeh(k, t, m, l);
    }
    return toneStackAnalogLoaded(k, t, m, l);
}

/// H(j 2 pi f) of the analog stack, for analysis and tests.
[[nodiscard]] inline std::complex<double> toneStackAnalogResponse(const ToneStackAnalog& h, const double frequencyHz)
{
    constexpr double twoPi{6.283185307179586476925286766559};
    const std::complex<double> s{0.0, twoPi * frequencyHz};
    return s * (h.b1 + s * (h.b2 + s * h.b3)) / (1.0 + s * (h.a1 + s * (h.a2 + s * h.a3)));
}

/// Audio (log) pot taper: the resistance fraction at a travel position in [0, 1], modelled as
/// (81^p - 1) / 80, which gives 10 % at mid travel (an approximation of the usual "A" taper,
/// whose catalogue curves put mid travel at 10 to 15 %).
[[nodiscard]] inline double audioTaper(const double position) noexcept
{
    const double p = std::clamp(position, 0.0, 1.0);
    return (std::pow(81.0, p) - 1.0) / 80.0;
}

/**
 * @brief Fender TMB tone stack as a first-order section followed by a biquad.
 *
 * The third-order H(s) of toneStackAnalog() is split before the bilinear transform: an RC
 * network has three real negative poles, the numerator is s (b1 + b2 s + b3 s^2). The pole
 * nearest to DC is found by Newton's method from s = 0 (for a polynomial with only real roots
 * the iteration from outside the roots converges monotonically), divided out from the constant
 * end (stable for the smallest root), and paired with the zero at DC; the remaining quadratic
 * and the numerator quadratic form the biquad, its poles mapped to z one by one and kept inside
 * the unit circle (with bass 0 and mid 10, a3 = 0 and one pole sits at z = -1). Both run in
 * float as transposed Direct Form II, which avoids the third-order direct form that loses
 * precision in float when the poles crowd towards z = 1 at high sample rates.
 *
 * setControls() takes the knob travel in [0, 1] and applies audioTaper() to all three pots, as
 * on the AB763 (all log pots); setPotFractions() takes the fractions directly. The design is
 * done in double and costs a few hundred flops: call it at control rate, not per sample, and
 * let setRampSamples() spread each new design over the samples up to the next one
 * (RampedBiquad); applied at once every 16 samples, a fast treble move made steps 13 times
 * the steady ones (the treble moves only the numerator, and near 10 the audio taper changes
 * the high-frequency gain by 7 % per design). The gain is the circuit's own (about -15 to
 * -25 dB in the middle band); no makeup is applied here. The filter state is kept across
 * redesigns; setSampleRate() and reset() apply the current design at once. Real-time safe.
 */
class FenderToneStack
{
  public:
    void setSampleRate(const float sampleRate) noexcept
    {
        m_sampleRate = static_cast<double>(sampleRate);
        design();
        snapToDesign();
    }

    /// Samples over which a new design is reached (0: at once, the default).
    void setRampSamples(const size_t samples) noexcept
    {
        m_firstOrder.setRampSamples(samples);
        m_secondOrder.setRampSamples(samples);
    }

    void setComponents(const ToneStackComponents& components) noexcept
    {
        m_components = components;
        design();
    }

    void setControls(const double bass, const double mid, const double treble) noexcept
    {
        setPotFractions(audioTaper(bass), audioTaper(mid), audioTaper(treble));
    }

    void setPotFractions(const double bass, const double mid, const double treble) noexcept
    {
        m_bass = std::clamp(bass, 0.0, 1.0);
        m_mid = std::clamp(mid, 0.0, 1.0);
        m_treble = std::clamp(treble, 0.0, 1.0);
        design();
    }

    [[nodiscard]] float process(const float in) noexcept
    {
        return m_secondOrder.process(m_firstOrder.process(in));
    }

    /// Clears the filter state and ends a running ramp.
    void reset() noexcept
    {
        m_firstOrder.reset();
        m_secondOrder.reset();
        snapToDesign();
    }

    [[nodiscard]] const ToneStackAnalog& getAnalog() const noexcept
    {
        return m_analog;
    }

    /// The designed sections (where a ramp ends).
    [[nodiscard]] const BiquadSection& getFirstOrderSection() const noexcept
    {
        return m_firstOrder.getTarget();
    }

    [[nodiscard]] const BiquadSection& getSecondOrderSection() const noexcept
    {
        return m_secondOrder.getTarget();
    }

    /// Digital response of the designed sections (float coefficients, evaluated in double).
    [[nodiscard]] std::complex<double> response(const double frequencyHz) const
    {
        return biquadSectionResponse(getFirstOrderSection(), frequencyHz, m_sampleRate) *
               biquadSectionResponse(getSecondOrderSection(), frequencyHz, m_sampleRate);
    }

  private:
    void snapToDesign() noexcept
    {
        m_firstOrder.snapToTarget();
        m_secondOrder.snapToTarget();
    }

    void design() noexcept
    {
        m_analog = toneStackAnalog(m_components, m_treble, m_mid, m_bass);
        const ToneStackAnalog& h = m_analog;
        // smallest pole of 1 + a1 s + a2 s^2 + a3 s^3
        double p = 0.0;
        for (int i = 0; i < 60; ++i)
        {
            const double value = 1.0 + p * (h.a1 + p * (h.a2 + p * h.a3));
            const double slope = h.a1 + p * (2.0 * h.a2 + p * 3.0 * h.a3);
            const double step = value / slope;
            p -= step;
            if (std::abs(step) <= 1e-13 * std::abs(p))
            {
                break;
            }
        }
        // 1 + a1 s + a2 s^2 + a3 s^3 = (s - p)(d0 + d1 s + d2 s^2), divided from the constant end
        const double d0 = -1.0 / p;
        const double d1 = (d0 - h.a1) / p;
        const double d2 = (d1 - h.a2) / p;
        const double c = 2.0 * m_sampleRate;
        m_firstOrder.setTarget(bilinearSection(AnalogSection{0.0, 1.0, 0.0, -p, 1.0, 0.0}, c));
        // The biquad's denominator from its two poles mapped to z = (c + s) / (c - s), written so
        // that d2 -> 0 (a3 = 0 at bass 0 and mid 10: the stack is second order there) gives the
        // pole z = -1 without dividing by d2; both poles are clamped inside the unit circle so
        // that rounding cannot push one outside.
        const double q = -0.5 * (d1 + std::sqrt(std::max(d1 * d1 - 4.0 * d0 * d2, 0.0)));
        constexpr double maxRadius{0.99999};
        const double z1 = std::clamp((c * d2 + q) / (c * d2 - q), -maxRadius, maxRadius);
        const double z2 = std::clamp((c * q + d0) / (c * q - d0), -maxRadius, maxRadius);
        const double norm = 1.0 / (d0 + d1 * c + d2 * c * c);
        const double c2 = c * c;
        m_secondOrder.setTarget(BiquadSection{static_cast<float>((h.b1 + h.b2 * c + h.b3 * c2) * norm),
                                              static_cast<float>(2.0 * (h.b1 - h.b3 * c2) * norm),
                                              static_cast<float>((h.b1 - h.b2 * c + h.b3 * c2) * norm),
                                              static_cast<float>(-(z1 + z2)), static_cast<float>(z1 * z2)});
    }

    double m_sampleRate{48000.0};
    ToneStackComponents m_components{c_toneStackTwinReverbAB763};
    double m_bass{0.1};
    double m_mid{0.1};
    double m_treble{0.1};
    ToneStackAnalog m_analog{};
    RampedBiquad m_firstOrder;
    RampedBiquad m_secondOrder;
};

}
