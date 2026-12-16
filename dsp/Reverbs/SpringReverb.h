#pragma once

#include <algorithm>
#include <array>
#include <cmath>
#include <cstddef>
#include <vector>

#include "dsp/Filters/Biquad.h"
#include "dsp/Filters/SpectralDelayBank.h"
#include "dsp/Filters/SpectralDelayFilter.h"

namespace jp
{

/**
 * @brief Parametric spring reverb: one feedback loop per spring with a spectral delay filter inside (C_lf), the
 * springs coupled by a near-identity rotation, plus an optional weak wide-band series per spring (C_hf).
 *
 * A spring's echoes must stay distinct chirps, so the springs are not mixed densely: a full Hadamard between
 * them blurs the echo train within 0.4 s (AbacDsp documentation/Reverbs/Spring). Each C_lf loop is input plus
 * loop gain times the delay line, a 40 Hz DC blocker scaled to a peak gain of 1 (unscaled, its 2 / (1 + R) at
 * Nyquist would make a long loop unstable), the stretched cascade (output taken here), a one-pole damping, and a delay
 * line of the round trip minus the cascade's DC delay; the output is lowpassed at fC (8th-order Butterworth).
 * With two or more springs and every main cascade at a stretch of 2 or above, the cascades run side by side in a
 * SpectralDelayBank, the same output from overlapping chains.
 * C_hf is the same loop with an unstretched cascade and no lowpass. No modulation, no pre-echo taps. A 1e-18
 * offset at every cascade input keeps the loops out of subnormals. The constructor allocates for its Limits;
 * setTank() and the processing do not.
 * @see J. Parker, EURASIP JASP 2011, 646134, figures 2 and 3, https://doi.org/10.1155/2011/646134; H. Gamper,
 * J. Parker, V. Välimäki, DAFx-11, https://www.dafx.de/paper-archive/2011/Papers/39_e.pdf
 */
class SpringReverb
{
  public:
    static constexpr size_t c_maxSprings{4};

    /// What the constructor allocates for.
    struct Limits
    {
        float maxRoundTripSeconds{0.2f};
        float minTransitionHz{1000.f};
        size_t maxLowSections{200};
        size_t maxHighSections{200};
    };

    /// One spring. Values of the example: a Leem Pro KA-1210 spring, Gamper et al. table 1, manual column.
    struct Spring
    {
        float roundTripSeconds{0.056f};
        float transitionHz{4300.f};
        size_t lowSections{100};
        float lowCoefficient{0.62f};
        /// 0 leaves the wide-band series of this spring out.
        size_t highSections{200};
        float highCoefficient{-0.6f};
    };

    struct Tank
    {
        std::array<Spring, c_maxSprings> springs{};
        size_t springCount{1};
        /// Echo polarity per round trip: -1 inverts every echo (the sign of g_lf in Gamper et al.).
        float polarity{-1.f};
        /// Angle of each Givens rotation between neighbouring springs, 0 = uncoupled.
        float couplingRadians{0.1f};
        /// Level of the wide-band series against the main one.
        float highLevelDb{-30.f};
    };

    struct Decay
    {
        /// T60 of the main series at low frequencies.
        float seconds{1.73f};
        /// T60 of the main series at fC over that of a flat loop gain, whose pass there takes longer: 1 is the
        /// papers' model (no damping, fC rings longest), below 1 a one-pole damping shortens it.
        float transitionRatio{1.f};
        /// T60 of the wide-band series over that of the main one (Gamper et al.: 1.3).
        float highFactor{1.3f};
    };

    SpringReverb(const float sampleRate, const Limits& limits)
        : m_sampleRate{sampleRate}
        , m_limits{limits}
        , m_lowBank{limits.maxLowSections, maxStretchFor(limits, sampleRate)}
        , m_highBank{limits.maxHighSections, 1.f}
    {
        const float maxStretch = maxStretchFor(limits, sampleRate);
        const auto lineCapacity = static_cast<size_t>(std::ceil(m_limits.maxRoundTripSeconds * sampleRate)) + 1;
        m_lines.reserve(c_maxSprings);
        for (size_t i = 0; i < c_maxSprings; ++i)
        {
            m_lines.emplace_back(m_limits, maxStretch, lineCapacity);
        }
        setTank(Tank{});
    }

    /// Clears the state: a new tank is a preset change, not a sweep.
    void setTank(const Tank& tank) noexcept
    {
        m_tank = tank;
        m_tank.springCount = std::clamp<size_t>(m_tank.springCount, 1, c_maxSprings);
        m_tank.polarity = m_tank.polarity < 0.f ? -1.f : 1.f;
        m_highGain = std::pow(10.f, m_tank.highLevelDb / 20.f);
        const float minRoundTrip = 2.f / m_sampleRate;
        for (size_t i = 0; i < m_tank.springCount; ++i)
        {
            Spring& s = m_tank.springs[i];
            s.roundTripSeconds = std::clamp(s.roundTripSeconds, minRoundTrip, m_limits.maxRoundTripSeconds);
            s.transitionHz = std::clamp(s.transitionHz, m_limits.minTransitionHz, 0.45f * m_sampleRate);
            s.lowSections = std::clamp<size_t>(s.lowSections, 1, m_limits.maxLowSections);
            s.highSections = std::min(s.highSections, m_limits.maxHighSections);
            m_lines[i].configure(s, m_sampleRate);
        }
        configureBanks();
        computeCoupling();
        setDecay(m_decay);
        reset();
    }

    /// Takes effect at once, without clearing the state.
    void setDecay(const Decay& decay) noexcept
    {
        m_decay.seconds = std::max(decay.seconds, 0.01f);
        m_decay.transitionRatio = std::clamp(decay.transitionRatio, 0.01f, 1.f);
        m_decay.highFactor = std::max(decay.highFactor, 0.01f);
        for (size_t i = 0; i < m_tank.springCount; ++i)
        {
            m_lines[i].setDecay(m_decay, m_tank.polarity, m_tank.springs[i], m_sampleRate);
        }
    }

    [[nodiscard]] float process(const float in) noexcept
    {
        switch (m_lanes)
        {
            case 2:
                return processSideBySide<2>(in);
            case 4:
                return processSideBySide<4>(in);
            default:
                return processPerSpring(in);
        }
    }

    /// In place allowed (in == out).
    void processBlock(const float* in, float* out, const size_t numSamples) noexcept
    {
        for (size_t i = 0; i < numSamples; ++i)
        {
            out[i] = process(in[i]);
        }
    }

    void reset() noexcept
    {
        for (auto& line : m_lines)
        {
            line.reset();
        }
        m_lowBank.reset();
        m_highBank.reset();
    }

    [[nodiscard]] const Tank& tank() const noexcept
    {
        return m_tank;
    }

    [[nodiscard]] const Decay& decay() const noexcept
    {
        return m_decay;
    }

    /// The coupling matrix in use (orthogonal), row i feeds spring i.
    [[nodiscard]] const std::array<std::array<float, c_maxSprings>, c_maxSprings>& coupling() const noexcept
    {
        return m_coupling;
    }

    /// The main cascade of spring i, for its group delay in theory.
    [[nodiscard]] const SpectralDelayFilter& lowFilter(const size_t spring) const noexcept
    {
        return m_lines[spring].low;
    }

    /// Delay line of the main loop of spring i in samples (round trip minus the cascade's DC delay).
    [[nodiscard]] size_t lowLineSamples(const size_t spring) const noexcept
    {
        return m_lines[spring].lowLength;
    }

    /// Magnitude of the main loop's gain of spring i at hz apart from the allpass cascade: loop gain, damping and
    /// DC blocker, for the decay in theory.
    [[nodiscard]] double lowLoopGain(const size_t spring, const double hz) const noexcept
    {
        const auto& line = m_lines[spring];
        const double w = 2.0 * c_pi * hz / static_cast<double>(m_sampleRate);
        const auto p = static_cast<double>(line.dampingPole);
        const auto r = static_cast<double>(line.dcPole);
        const double damping = (1.0 - p) / std::sqrt(1.0 - 2.0 * p * std::cos(w) + p * p);
        const double blocker =
            0.5 * (1.0 + r) * 2.0 * std::sin(0.5 * w) / std::sqrt(1.0 - 2.0 * r * std::cos(w) + r * r);
        return std::abs(static_cast<double>(line.lowGain)) * damping * blocker;
    }

    /// Gain of the wide-band loop of spring i.
    [[nodiscard]] float highLoopGain(const size_t spring) const noexcept
    {
        return m_lines[spring].highGain;
    }

  private:
    static constexpr double c_pi{3.14159265358979323846};
    /// Constant value addition: L. de Soras, "Denormal numbers in floating point signal processing applications",
    /// 2005, section 3.2.3, https://ldesoras.fr/doc/articles/denormal-en.pdf
    static constexpr float c_antiSubnormal{1e-18f};
    static constexpr float c_flush{1e-15f};
    /// Gamper et al.: H_dc at 40 Hz; the form is J. O. Smith's,
    /// https://ccrma.stanford.edu/~jos/filters/DC_Blocker.html
    static constexpr float c_dcBlockHz{40.f};
    /// Q of the four sections of an 8th-order Butterworth lowpass, 1 / (2 sin((2k - 1) pi / 16)),
    /// https://en.wikipedia.org/wiki/Butterworth_filter
    static constexpr std::array<float, 4> c_butterworthQ{2.5629154f, 0.89997622f, 0.60134489f, 0.50979558f};

    struct Line
    {
        Line(const Limits& limits, const float maxStretch, const size_t lineCapacity)
            : low{limits.maxLowSections, maxStretch}
            , high{std::max<size_t>(limits.maxHighSections, 1), 1.f}
            , lowLine(lineCapacity, 0.f)
            , highLine(lineCapacity, 0.f)
        {
        }

        void configure(const Spring& spring, const float sampleRate) noexcept
        {
            low.setSections(spring.lowSections);
            low.setCoefficient(spring.lowCoefficient);
            low.setStretch(SpectralDelayFilter::stretchForTransition(spring.transitionHz, sampleRate));
            const double roundTrip = static_cast<double>(spring.roundTripSeconds * sampleRate);
            lowLength = lineLength(roundTrip - low.groupDelay(0.0));
            highSections = spring.highSections;
            if (highSections > 0)
            {
                high.setSections(highSections);
                high.setCoefficient(spring.highCoefficient);
                high.setStretch(1.f);
                highLength = lineLength(roundTrip - high.groupDelay(0.0));
            }
            dcPole = std::exp(-2.f * static_cast<float>(c_pi) * c_dcBlockHz / sampleRate);
            dcScale = 0.5f * (1.f + dcPole);
            rate = sampleRate;
            lowpassHz = spring.transitionHz;
            designLowpass();
        }

        void designLowpass() noexcept
        {
            for (size_t k = 0; k < lowpass.size(); ++k)
            {
                lowpass[k].reset();
                lowpass[k].computeCoefficients(rate, lowpassHz, c_butterworthQ[k], 0.f);
            }
        }

        /// Loop gains from the T60: g0 per round trip, and at fC g0^(1 / ratio), which scales its T60 by the ratio
        /// whatever the pass there takes.
        void setDecay(const Decay& decay, const float polarity, const Spring& spring, const float sampleRate) noexcept
        {
            const double td = static_cast<double>(spring.roundTripSeconds);
            const double g0 = std::pow(10.0, -3.0 * td / static_cast<double>(decay.seconds));
            lowGain = polarity * static_cast<float>(g0);
            const double w = 2.0 * c_pi * static_cast<double>(spring.transitionHz / sampleRate);
            const double ratio = std::pow(g0, 1.0 / static_cast<double>(decay.transitionRatio) - 1.0);
            dampingPole = static_cast<float>(onePoleForRatio(ratio, w));
            highGain = polarity * static_cast<float>(std::pow(g0, 1.0 / static_cast<double>(decay.highFactor)));
        }

        [[nodiscard]] float delayed() const noexcept
        {
            return lowLine[lowPos];
        }

        [[nodiscard]] float stepLow(const float in, const float coupled) noexcept
        {
            return lowOutput(low.process(lowInput(in, coupled)));
        }

        /// The main loop up to its cascade: loop gain and DC blocker.
        [[nodiscard]] float lowInput(const float in, const float coupled) noexcept
        {
            const float x = in + lowGain * coupled;
            float dc = dcScale * (x - dcIn) + dcPole * dcOut;
            dc = std::abs(dc) < c_flush ? 0.f : dc;
            dcIn = x;
            dcOut = dc;
            return dc + c_antiSubnormal;
        }

        /// The main loop after its cascade: damping into the delay line, the lowpass to the output.
        [[nodiscard]] float lowOutput(const float y) noexcept
        {
            damped = (1.f - dampingPole) * y + dampingPole * damped;
            lowLine[lowPos] = damped;
            lowPos = lowPos + 1 == lowLength ? 0 : lowPos + 1;
            float v = y;
            for (auto& section : lowpass)
            {
                v = section.process(v);
            }
            return v;
        }

        [[nodiscard]] float stepHigh(const float in) noexcept
        {
            if (highSections == 0)
            {
                return 0.f;
            }
            const float y = high.process(highInput(in));
            highOutput(y);
            return y;
        }

        [[nodiscard]] float highInput(const float in) const noexcept
        {
            return in + highGain * highLine[highPos] + c_antiSubnormal;
        }

        void highOutput(const float y) noexcept
        {
            highLine[highPos] = y;
            highPos = highPos + 1 == highLength ? 0 : highPos + 1;
        }

        void reset() noexcept
        {
            low.reset();
            high.reset();
            std::fill(lowLine.begin(), lowLine.end(), 0.f);
            std::fill(highLine.begin(), highLine.end(), 0.f);
            lowPos = 0;
            highPos = 0;
            dcIn = 0.f;
            dcOut = 0.f;
            damped = 0.f;
            designLowpass();
        }

        [[nodiscard]] size_t lineLength(const double samples) const noexcept
        {
            return std::clamp<size_t>(static_cast<size_t>(std::max(std::lround(samples), 1L)), 1, lowLine.size());
        }

        /// Pole p of (1 - p) / (1 - p z^-1) with magnitude ratio at w; 0 when ratio >= 1 (a lowpass cannot boost).
        [[nodiscard]] static double onePoleForRatio(const double ratio, const double w) noexcept
        {
            if (ratio >= 1.0)
            {
                return 0.0;
            }
            const double r2 = ratio * ratio;
            const double b = (1.0 - r2 * std::cos(w)) / (1.0 - r2);
            return b - std::sqrt(b * b - 1.0);
        }

        SpectralDelayFilter low;
        SpectralDelayFilter high;
        std::vector<float> lowLine;
        std::vector<float> highLine;
        std::array<Biquad<BiquadFilterType::LowPass>, 4> lowpass{};
        size_t lowLength{1};
        size_t highLength{1};
        size_t lowPos{0};
        size_t highPos{0};
        size_t highSections{0};
        float lowGain{0.f};
        float highGain{0.f};
        float dampingPole{0.f};
        float rate{48000.f};
        float lowpassHz{4300.f};
        float dcPole{0.f};
        float dcScale{1.f};
        float dcIn{0.f};
        float dcOut{0.f};
        float damped{0.f};
    };

    using Bank = SpectralDelayBank<c_maxSprings>;

    [[nodiscard]] static float maxStretchFor(const Limits& limits, const float sampleRate) noexcept
    {
        return SpectralDelayFilter::stretchForTransition(limits.minTransitionHz, sampleRate) + 1.f;
    }

    /// The banks have no path below a stretch of 2, and one spring has nothing to run beside it.
    void configureBanks() noexcept
    {
        const size_t n = m_tank.springCount;
        bool stretched{true};
        m_hasHigh = false;
        for (size_t i = 0; i < n; ++i)
        {
            stretched = stretched && m_lines[i].low.wholeSamples() > 0;
            m_hasHigh = m_hasHigh || m_lines[i].highSections > 0;
        }
        m_lanes = n < 2 || !stretched ? 0 : (n == 2 ? 2 : 4);
        for (size_t i = 0; i < c_maxSprings; ++i)
        {
            if (i < n)
            {
                m_lowBank.setLane(i, m_lines[i].low);
            }
            else
            {
                m_lowBank.clearLane(i);
            }
            if (i < n && m_lines[i].highSections > 0)
            {
                m_highBank.setLane(i, m_lines[i].high);
            }
            else
            {
                m_highBank.clearLane(i);
            }
        }
    }

    [[nodiscard]] std::array<float, c_maxSprings> delayedLoops() const noexcept
    {
        std::array<float, c_maxSprings> delayed{};
        for (size_t i = 0; i < m_tank.springCount; ++i)
        {
            delayed[i] = m_lines[i].delayed();
        }
        return delayed;
    }

    /// Row i of the coupling on the delayed loops, one spring at a time: an array of all rows costs speed.
    [[nodiscard]] float coupledLoop(const size_t i, const std::array<float, c_maxSprings>& delayed) const noexcept
    {
        float coupled{0.f};
        for (size_t j = 0; j < m_tank.springCount; ++j)
        {
            coupled += m_coupling[i][j] * delayed[j];
        }
        return coupled;
    }

    [[nodiscard]] float processPerSpring(const float in) noexcept
    {
        const auto delayed = delayedLoops();
        float low{0.f};
        float high{0.f};
        for (size_t i = 0; i < m_tank.springCount; ++i)
        {
            low += m_lines[i].stepLow(in, coupledLoop(i, delayed));
            high += m_lines[i].stepHigh(in);
        }
        return mix(low, high);
    }

    template <size_t Lanes>
    [[nodiscard]] float processSideBySide(const float in) noexcept
    {
        const size_t n = m_tank.springCount;
        const auto delayed = delayedLoops();
        Bank::Frame lowIn{};
        Bank::Frame highIn{};
        for (size_t i = 0; i < n; ++i)
        {
            lowIn[i] = m_lines[i].lowInput(in, coupledLoop(i, delayed));
            highIn[i] = m_lines[i].highSections > 0 ? m_lines[i].highInput(in) : 0.f;
        }
        const auto lowOut = m_lowBank.stepStretched<Lanes>(lowIn);
        const auto highOut = m_hasHigh ? m_highBank.stepUnit<Lanes>(highIn) : Bank::Frame{};
        float low{0.f};
        float high{0.f};
        for (size_t i = 0; i < n; ++i)
        {
            low += m_lines[i].lowOutput(lowOut[i]);
            if (m_lines[i].highSections > 0)
            {
                m_lines[i].highOutput(highOut[i]);
                high += highOut[i];
            }
        }
        return mix(low, high);
    }

    [[nodiscard]] float mix(const float low, const float high) const noexcept
    {
        const float scale = 1.f / static_cast<float>(m_tank.springCount);
        return scale * (low + m_highGain * high);
    }

    /// Givens rotations (https://en.wikipedia.org/wiki/Givens_rotation) by the coupling angle between neighbours,
    /// cyclic from three springs on: orthogonal, so the loop gains alone set the decay.
    void computeCoupling() noexcept
    {
        const size_t n = m_tank.springCount;
        std::array<std::array<double, c_maxSprings>, c_maxSprings> m{};
        for (size_t i = 0; i < c_maxSprings; ++i)
        {
            m[i][i] = 1.0;
        }
        const double c = std::cos(static_cast<double>(m_tank.couplingRadians));
        const double s = std::sin(static_cast<double>(m_tank.couplingRadians));
        const size_t rotations = n < 2 ? 0 : (n == 2 ? 1 : n);
        for (size_t r = 0; r < rotations; ++r)
        {
            const size_t a = r;
            const size_t b = (r + 1) % n;
            for (size_t col = 0; col < n; ++col)
            {
                const double x = m[a][col];
                const double y = m[b][col];
                m[a][col] = c * x + s * y;
                m[b][col] = -s * x + c * y;
            }
        }
        for (size_t i = 0; i < c_maxSprings; ++i)
        {
            for (size_t j = 0; j < c_maxSprings; ++j)
            {
                m_coupling[i][j] = static_cast<float>(m[i][j]);
            }
        }
    }

    float m_sampleRate;
    Limits m_limits;
    Bank m_lowBank;
    Bank m_highBank;
    size_t m_lanes{0};
    bool m_hasHigh{false};
    std::vector<Line> m_lines;
    Tank m_tank{};
    Decay m_decay{};
    std::array<std::array<float, c_maxSprings>, c_maxSprings> m_coupling{};
    float m_highGain{0.f};
};

}
