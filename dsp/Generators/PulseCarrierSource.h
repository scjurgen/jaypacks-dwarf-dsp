#pragma once

#include <algorithm>
#include <array>
#include <cmath>
#include <cstddef>
#include <vector>

#include "dsp/Generators/CarrierSample.h"

namespace jp
{

/**
 * @brief A carrier source whose duty cycle sweeps continuously from 50 % through 20 % to 5 %, with soft edges, on a
 * phase that the caller owns.
 *
 * The pulse is a sigmoid comparator on a sine: p = tanh(k' (sin(2 pi phase) - t)). The sine exceeds the threshold t for
 * the share D = 1/2 - asin(t) / pi of the cycle, so t = cos(pi D) gives the duty D. The shape 0 to 1 moves D linearly
 * from 50 % to 20 % (shape 0.5) and on to 5 % (shape 1): a true width sweep, where mixing the tables of a square and
 * a narrow pulse would be a staircase between the anchors and a crossfade of two different waveforms. The edge gain
 * k' = k / sqrt(1 - t^2) makes the slope at the crossing, 2 pi k per cycle, independent of the threshold, so the edges
 * keep their speed as the pulse narrows. The width of an edge between the points where the pulse is at -0.5 and +0.5 (a
 * quarter and three quarters of its swing) is 2 atanh(0.5) / (2 pi k) = 0.175 / k cycles. k is tied to the phase
 * increment: an edge lasts at least c_edgeSamples samples (the highest harmonic of a faster edge would fold back) and
 * at most 0.175 / c_maxEdgeGain of a cycle (where an edge is as fast as a 5 % pulse can stay flat on top: the top of
 * that pulse reaches 3 in the argument of the tanh), so a pulse at stutter rates keeps its edges, and one at audio
 * rates softens towards a bump: aliasing of narrow pulses at audio rates is measured, not prevented.
 *
 * The contract of a source: zero mean and an RMS of c_rms (c_carrierRms, 0.57) at every shape and pitch. The mean and
 * the RMS of the soft pulse are not the closed forms of an ideal rectangle (the mean of tanh over a cycle differs from
 * -2 asin(t) / pi by up to a few 1e-3 at 5 %, and a pulse that cannot saturate has a fraction of the RMS), so both
 * are tabulated by quadrature over the shape (129 points, the knee at 50 % on a grid point) and the edge gain (64
 * points, logarithmic; the mean as its distance from 2 D - 1) when the source is built (allocation and about a million
 * tanh calls: do it when the plugin is created, never in the audio callback) and interpolated bilinearly when the shape
 * or the pitch changes. The second output is the pulse itself, which lies in [-1, 1] with plateaus at +-1: the gate of
 * a unit offset. Real-time safe after construction; the sine is std::sin per sample.
 */
class PulseCarrierSource
{
  public:
    static constexpr float c_rms{c_carrierRms};
    static constexpr float c_dutyAtShapeZero{0.5f};
    static constexpr float c_dutyAtShapeHalf{0.2f};
    static constexpr float c_dutyAtShapeOne{0.05f};
    static constexpr double c_edgeWidthConstant{
        0.175}; ///< the width of an edge from -0.5 to +0.5 is this over k, in cycles
    static constexpr double c_edgeSamples{2.0};
    static constexpr double c_maxEdgeGain{40.0};
    static constexpr double c_minEdgeGain{0.35};

    using Output = CarrierSample;

    PulseCarrierSource()
        : m_mean(c_shapePoints * c_gainPoints)
        , m_power(c_shapePoints * c_gainPoints)
    {
        buildTables();
        setShape(0.0f);
        setIncrement(0.0);
    }

    /// The duty cycle at a shape in [0, 1]: 50 % at 0, 20 % at 0.5, 5 % at 1, linear in between.
    [[nodiscard]] static float dutyForShape(const float shape) noexcept
    {
        const float s = std::clamp(shape, 0.0f, 1.0f);
        return s <= 0.5f ? c_dutyAtShapeZero + (c_dutyAtShapeHalf - c_dutyAtShapeZero) * (s * 2.0f)
                         : c_dutyAtShapeHalf + (c_dutyAtShapeOne - c_dutyAtShapeHalf) * ((s - 0.5f) * 2.0f);
    }

    /// The edge gain k for a phase increment per sample.
    [[nodiscard]] static double edgeGainForIncrement(const double phaseIncrement) noexcept
    {
        const double edgeCycles = std::max(c_edgeSamples * phaseIncrement, c_edgeWidthConstant / c_maxEdgeGain);
        return std::clamp(c_edgeWidthConstant / edgeCycles, c_minEdgeGain, c_maxEdgeGain);
    }

    /// The phase increment per sample (frequency over sample rate): sets the speed of the edges.
    void setIncrement(const double phaseIncrement) noexcept
    {
        const double gain = edgeGainForIncrement(phaseIncrement);
        if (gain != m_edgeGain)
        {
            m_edgeGain = gain;
            update();
        }
    }

    /// The shape, 0 to 1 (clamped).
    void setShape(const float shape) noexcept
    {
        const float clamped = std::isnan(shape) ? 0.0f : std::clamp(shape, 0.0f, 1.0f);
        if (clamped != m_shape)
        {
            m_shape = clamped;
            update();
        }
    }

    [[nodiscard]] float shape() const noexcept
    {
        return m_shape;
    }

    /// The duty cycle now (the share of the cycle above the middle of the edges).
    [[nodiscard]] float duty() const noexcept
    {
        return dutyForShape(m_shape);
    }

    /// The sample at a phase in [0, 1).
    [[nodiscard]] Output process(const double phase) const noexcept
    {
        const float pulse = std::tanh(m_gain * (std::sin(static_cast<float>(2.0 * c_pi * phase)) - m_threshold));
        return {m_scale * (pulse - m_offset), pulse};
    }

  private:
    static constexpr double c_pi{3.14159265358979323846};
    static constexpr size_t c_shapePoints{129};
    static constexpr size_t c_gainPoints{64};
    static constexpr size_t c_quadrature{96}; ///< points per quarter cycle

    /// k' and t of the shape for the edge gain k.
    static void comparator(const double duty, const double edgeGain, double& threshold, double& gain) noexcept
    {
        threshold = std::cos(c_pi * duty);
        gain = edgeGain / std::sqrt(std::max(1.0 - threshold * threshold, 1e-12));
    }

    [[nodiscard]] static double gainAt(const size_t index) noexcept
    {
        return c_minEdgeGain * std::pow(c_maxEdgeGain / c_minEdgeGain,
                                        static_cast<double>(index) / static_cast<double>(c_gainPoints - 1));
    }

    /// Mean and mean square of the pulse over one cycle by the trapezoid rule on a quarter cycle of the positive
    /// lobe and a quarter of the negative lobe (the sine is symmetric about 1/4 and 3/4); the integrand is periodic
    /// and analytic, so the rule converges exponentially once an edge spans a few points.
    void buildTables()
    {
        std::array<float, c_quadrature> sine{};
        for (size_t j = 0; j < c_quadrature; ++j)
        {
            const double phase = (static_cast<double>(j) + 0.5) / static_cast<double>(4 * c_quadrature);
            sine[j] = static_cast<float>(std::sin(2.0 * c_pi * phase));
        }
        for (size_t s = 0; s < c_shapePoints; ++s)
        {
            const double duty = dutyForShape(static_cast<float>(s) / static_cast<float>(c_shapePoints - 1));
            for (size_t g = 0; g < c_gainPoints; ++g)
            {
                double threshold = 0.0;
                double gain = 0.0;
                comparator(duty, gainAt(g), threshold, gain);
                const auto t = static_cast<float>(threshold);
                const auto k = static_cast<float>(gain);
                double sum = 0.0;
                double sumOfSquares = 0.0;
                for (size_t j = 0; j < c_quadrature; ++j)
                {
                    const float up = std::tanh(k * (sine[j] - t));
                    const float down = std::tanh(k * (-sine[j] - t));
                    sum += static_cast<double>(up) + static_cast<double>(down);
                    sumOfSquares += static_cast<double>(up) * static_cast<double>(up) +
                                    static_cast<double>(down) * static_cast<double>(down);
                }
                const double count = static_cast<double>(2 * c_quadrature);
                // the mean is kept as its distance from the ideal rectangle, 2 D - 1: small and smooth, so it
                // interpolates well
                m_mean[s * c_gainPoints + g] = static_cast<float>(sum / count - (2.0 * duty - 1.0));
                m_power[s * c_gainPoints + g] = static_cast<float>(sumOfSquares / count);
            }
        }
    }

    /// Catmull-Rom interpolation along the edge gain and linear along the shape, of a table at the present shape and
    /// edge gain.
    [[nodiscard]] float lookup(const std::vector<float>& table) const noexcept
    {
        const double sPosition = static_cast<double>(m_shape) * static_cast<double>(c_shapePoints - 1);
        const auto s0 = std::min(static_cast<size_t>(sPosition), c_shapePoints - 2);
        const double sFraction = sPosition - static_cast<double>(s0);
        const double gPosition = std::log(m_edgeGain / c_minEdgeGain) / std::log(c_maxEdgeGain / c_minEdgeGain) *
                                 static_cast<double>(c_gainPoints - 1);
        const auto g1 = std::min(static_cast<size_t>(std::max(gPosition, 0.0)), c_gainPoints - 2);
        const double t = std::clamp(gPosition - static_cast<double>(g1), 0.0, 1.0);
        const size_t g0 = g1 == 0 ? 0 : g1 - 1;
        const size_t g3 = std::min(g1 + 2, c_gainPoints - 1);
        const auto row = [&](const size_t s)
        {
            const double p0 = table[s * c_gainPoints + g0];
            const double p1 = table[s * c_gainPoints + g1];
            const double p2 = table[s * c_gainPoints + g1 + 1];
            const double p3 = table[s * c_gainPoints + g3];
            return p1 + 0.5 * t *
                            ((p2 - p0) + t * ((2.0 * p0 - 5.0 * p1 + 4.0 * p2 - p3) + t * (3.0 * (p1 - p2) + p3 - p0)));
        };
        return static_cast<float>(row(s0) * (1.0 - sFraction) + row(s0 + 1) * sFraction);
    }

    void update() noexcept
    {
        double threshold = 0.0;
        double gain = 0.0;
        comparator(static_cast<double>(duty()), m_edgeGain, threshold, gain);
        m_threshold = static_cast<float>(threshold);
        m_gain = static_cast<float>(gain);
        m_offset = static_cast<float>(2.0 * static_cast<double>(duty()) - 1.0 + static_cast<double>(lookup(m_mean)));
        const double variance = static_cast<double>(lookup(m_power)) - static_cast<double>(m_offset) * m_offset;
        m_scale = variance > 1e-12 ? static_cast<float>(static_cast<double>(c_rms) / std::sqrt(variance)) : 0.0f;
    }

    std::vector<float> m_mean;
    std::vector<float> m_power;
    float m_shape{-1.0f};
    double m_edgeGain{c_maxEdgeGain};
    float m_threshold{0.0f};
    float m_gain{1.0f};
    float m_offset{0.0f};
    float m_scale{0.0f};
};

}
