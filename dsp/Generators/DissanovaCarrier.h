#pragma once

#include <algorithm>
#include <array>
#include <cmath>
#include <cstddef>
#include <cstdint>

#include "dsp/Generators/CarrierPhase.h"
#include "dsp/Generators/CarrierSample.h"
#include "dsp/Generators/CutoffTrajectory.h"
#include "dsp/Generators/NoiseCarrierSource.h"
#include "dsp/Generators/PulseCarrierSource.h"
#include "dsp/Wavetables/BankCarrierSource.h"
#include "dsp/Wavetables/WaveTableBank.h"

namespace jp
{

/// The four families of the carrier; in each, one shape value moves along a row of three anchors.
enum class CarrierFamily : size_t
{
    Odd = 0, ///< sine, triangle, square
    Full,    ///< sine, rounded saw, saw
    Pulse,   ///< duty 50 %, 20 %, 5 %
    Noise,   ///< sine, pink noise, white noise
    Count
};

/**
 * @brief The carrier of Dissanova: a frequency and a phase, the source of a family at a shape, a crossfade between
 * families and the blend from a bipolar to a unipolar carrier.
 *
 * Per sample: the CarrierFrequencyPath gives the frequency, the one CarrierPhase turns it into a phase, the sources of
 * the families that have weight read that phase, the family weights are mixed, and the offset blends the result.
 * Every source ends zero-mean at the same RMS (their contract), so what follows never knows the family.
 *
 * Family change: the weights of the families move linearly to the new one in c_familyFadeMs (15 ms) on the one shared
 * phase, so the change does not click. Every family that is not the target loses 1 / n of weight per sample (n samples
 * of fade), the target has the rest, so the weights always add up to 1 and a change during a fade continues from
 * where the weights are. Only families with weight are computed: one source in steady state, two during a change.
 *
 * Offset d, 0 to 1: c' = (1 - d) c_r + d (c_p + 1) / 2, c_r being the equal-RMS carrier and c_p the same morph at a
 * peak of 1 (the weights mixed in the same way, so it stays inside [-1, 1]). d = 0 is ring modulation at an equal
 * level in every family, d = 1 a gate of 0 to 1 that opens at unity gain; in between the dry signal bleeds through
 * in proportion. The shape and the offset move on linear trajectories of a given number of samples, per sample.
 *
 * The wavetable bank (Sine, Triangle, Square, RoundedSaw and Saw built) is shared and must outlive the carrier.
 * Construction allocates (the tables of the sources); next() and every setter do not. Real-time safe after that.
 */
class DissanovaCarrier
{
  public:
    static constexpr float c_familyFadeMs{15.0f};
    static constexpr size_t c_familyCount{static_cast<size_t>(CarrierFamily::Count)};

    explicit DissanovaCarrier(const WaveTableBank& bank, const uint64_t seedValue = Random::c_defaultSeed)
        : m_odd(bank, {BasicWave::Sine, BasicWave::Triangle, BasicWave::Square})
        , m_full(bank, {BasicWave::Sine, BasicWave::RoundedSaw, BasicWave::Saw})
        , m_noise(seedValue)
        , m_path(seedValue)
    {
        setSampleRate(48000.0f);
        reset();
    }

    void setSampleRate(const float sampleRate) noexcept
    {
        m_sampleRate = sampleRate;
        m_path.setSampleRate(sampleRate);
        m_phase.setSampleRate(sampleRate);
        m_fadeStep = 1.0f / std::max(1.0f, c_familyFadeMs * 0.001f * sampleRate);
    }

    /// 440 Hz, Odd, shape 0 (a sine), offset 0, no drift; the phase, the noise and the drift restart.
    void reset() noexcept
    {
        m_path.reset();
        m_phase.reset();
        m_noise.reset();
        m_shape.setValue(0.0f);
        m_offset.setValue(0.0f);
        m_weights.fill(0.0f);
        m_weights[0] = 1.0f;
        m_target = CarrierFamily::Odd;
        m_appliedIncrement.fill(-1.0);
        m_hz = m_path.frequency();
        for (auto& source : {&m_odd, &m_full})
        {
            source->setShape(0.0f);
        }
        m_pulse.setShape(0.0f);
        m_noise.setShape(0.0f);
    }

    /// Glides the frequency to hz in glideSamples samples (linear in semitones); true if hz was clamped.
    bool setFrequency(const float hz, const int64_t glideSamples) noexcept
    {
        return m_path.setFrequency(hz, glideSamples);
    }

    void setDrift(const float depthSemitones, const float rateHz) noexcept
    {
        m_path.setDrift(depthSemitones, rateHz);
    }

    /// Crossfades to the family in c_familyFadeMs.
    void setFamily(const CarrierFamily family) noexcept
    {
        if (static_cast<size_t>(family) < c_familyCount)
        {
            m_target = family;
        }
    }

    /// The shape, 0 to 100 % as 0 to 1 (clamped), reached linearly in glideSamples samples.
    void setShape(const float shape, const int64_t glideSamples) noexcept
    {
        m_shape.retarget(std::isnan(shape) ? 0.0f : std::clamp(shape, 0.0f, 1.0f), glideSamples);
    }

    /// The offset, 0 (ring modulator) to 1 (gate), clamped, reached linearly in glideSamples samples.
    void setDcOffset(const float offset, const int64_t glideSamples) noexcept
    {
        m_offset.retarget(std::isnan(offset) ? 0.0f : std::clamp(offset, 0.0f, 1.0f), glideSamples);
    }

    /// The next sample has phase 0.
    void resetPhase() noexcept
    {
        m_phase.reset();
    }

    /// The next carrier sample.
    [[nodiscard]] float next() noexcept
    {
        m_hz = m_path.next();
        const double phase = m_phase.advance(m_hz);
        const double increment = static_cast<double>(m_hz) / static_cast<double>(m_sampleRate);
        const float shape = m_shape.next();
        const float offset = m_offset.next();
        stepWeights();

        float ring = 0.0f;
        float peak = 0.0f;
        for (size_t family = 0; family < c_familyCount; ++family)
        {
            const float weight = m_weights[family];
            if (weight <= 0.0f)
            {
                continue;
            }
            const CarrierSample sample = sourceSample(family, phase, increment, shape);
            ring += weight * sample.equalRms;
            peak += weight * sample.peakNormalised;
        }
        return (1.0f - offset) * ring + offset * 0.5f * (peak + 1.0f);
    }

    /// The frequency of the sample last returned.
    [[nodiscard]] float frequency() const noexcept
    {
        return m_hz;
    }

    [[nodiscard]] float shape() const noexcept
    {
        return m_shape.value();
    }

    [[nodiscard]] float dcOffset() const noexcept
    {
        return m_offset.value();
    }

    [[nodiscard]] CarrierFamily family() const noexcept
    {
        return m_target;
    }

    /// The weight of a family now (1 in steady state for the family in use).
    [[nodiscard]] float weight(const CarrierFamily family) const noexcept
    {
        return m_weights[static_cast<size_t>(family)];
    }

    [[nodiscard]] const CarrierFrequencyPath& frequencyPath() const noexcept
    {
        return m_path;
    }

  private:
    /// Every family but the target loses one step of weight, the target has the rest.
    void stepWeights() noexcept
    {
        const size_t target = static_cast<size_t>(m_target);
        if (m_weights[target] >= 1.0f)
        {
            return;
        }
        float others = 0.0f;
        for (size_t family = 0; family < c_familyCount; ++family)
        {
            if (family != target)
            {
                m_weights[family] = std::max(0.0f, m_weights[family] - m_fadeStep);
                others += m_weights[family];
            }
        }
        m_weights[target] = others <= 0.0f ? 1.0f : 1.0f - others;
    }

    [[nodiscard]] CarrierSample sourceSample(const size_t family, const double phase, const double increment,
                                             const float shape) noexcept
    {
        const bool incrementChanged = increment != m_appliedIncrement[family];
        m_appliedIncrement[family] = increment;
        switch (static_cast<CarrierFamily>(family))
        {
            case CarrierFamily::Odd:
                if (incrementChanged)
                {
                    m_odd.setIncrement(increment);
                }
                m_odd.setShape(shape);
                return m_odd.process(phase);
            case CarrierFamily::Full:
                if (incrementChanged)
                {
                    m_full.setIncrement(increment);
                }
                m_full.setShape(shape);
                return m_full.process(phase);
            case CarrierFamily::Pulse:
                if (incrementChanged)
                {
                    m_pulse.setIncrement(increment);
                }
                m_pulse.setShape(shape);
                return m_pulse.process(phase);
            case CarrierFamily::Noise:
            default:
                m_noise.setShape(shape);
                return m_noise.process(phase);
        }
    }

    float m_sampleRate{48000.0f};
    BankCarrierSource m_odd;
    BankCarrierSource m_full;
    PulseCarrierSource m_pulse;
    NoiseCarrierSource m_noise;
    CarrierFrequencyPath m_path;
    CarrierPhase m_phase;
    CutoffTrajectory m_shape;
    CutoffTrajectory m_offset;
    std::array<float, c_familyCount> m_weights{1.0f, 0.0f, 0.0f, 0.0f};
    std::array<double, c_familyCount> m_appliedIncrement{};
    CarrierFamily m_target{CarrierFamily::Odd};
    float m_fadeStep{0.001f};
    float m_hz{CarrierFrequencyPath::c_defaultFrequency};
};

}
