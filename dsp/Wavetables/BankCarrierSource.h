#pragma once

#include <algorithm>
#include <array>
#include <cmath>
#include <cstddef>
#include <vector>

#include "dsp/Generators/CarrierSample.h"
#include "dsp/Wavetables/WaveTableBank.h"

namespace jp
{

/**
 * @brief A carrier source on the wavetable bank: a row of three waveforms that one shape value morphs along, read at
 * a phase that the caller owns, ending zero-mean at a fixed RMS at every shape and pitch.
 *
 * The shape runs from 0 to 1: 0 is the first waveform, 0.5 the second, 1 the third, in between a linear mix of the two
 * neighbours (right for rows of waveforms that share their harmonics' character; a staircase for a pulse row, which
 * has its own source). The phase comes from outside so that two sources can run on one phase and crossfade without a
 * jump; setIncrement() tells the source the phase increment per sample, from which it picks the mipmap level whose
 * harmonics cannot alias (twice the increment, as WaveTableOscillator does: the highest harmonic lies at 0.3 of the
 * sample rate at most).
 *
 * The contract of a source: the output has no DC and an RMS of c_rms (c_carrierRms, 0.57) at every shape,
 * frequency and level. The tables have no DC and an RMS of 0.5 at the first level only, and a mix of two waveforms
 * has the power (1 - w)^2 A + w^2 B + 2 w (1 - w) C, with A and B the power of the two tables and C their
 * correlation. A, B and C are measured per level and segment of the row when the source is built (allocation: do it
 * when the plugin is created, never in the audio callback), and the gain c_rms / sqrt(power) is applied, so the level
 * does not depend on the pitch (a saw of five harmonics is 0.5 dB quieter than one of a thousand without it) nor on
 * the shape (a sine mixed with a saw is louder than either).
 *
 * Besides that equal-RMS carrier the source returns the same morph normalised to a peak of 1, from the ideal peaks of
 * the three waveforms (the plateaus of a square at +-1, not its Gibbs overshoot, which is clipped to +-1): a mix of
 * peak-normalised waveforms stays inside [-1, 1], which is what the offset blend of the carrier needs. The tables are
 * shared and must outlive the source. Real-time safe: no allocation after construction.
 */
class BankCarrierSource
{
  public:
    static constexpr float c_rms{c_carrierRms};

    using Output = CarrierSample;

    BankCarrierSource(const WaveTableBank& bank, const std::array<BasicWave, 3> row)
    {
        for (size_t slot = 0; slot < 3; ++slot)
        {
            m_sets[slot] = bank.find(row[slot]);
            if (m_sets[slot] == nullptr)
            {
                return;
            }
            m_peaks[slot] = idealPeak(row[slot], *m_sets[slot]);
        }
        m_levelCount = std::min({m_sets[0]->tables.size(), m_sets[1]->tables.size(), m_sets[2]->tables.size()});
        m_power.resize(2 * m_levelCount);
        for (size_t segment = 0; segment < 2; ++segment)
        {
            for (size_t level = 0; level < m_levelCount; ++level)
            {
                const float* a = m_sets[segment]->tables[level].data.data();
                const float* b = m_sets[segment + 1]->tables[level].data.data();
                double sumA = 0.0;
                double sumB = 0.0;
                double sumC = 0.0;
                const size_t tableSize = m_sets[segment]->tables[level].size();
                for (size_t n = 0; n < tableSize; ++n)
                {
                    sumA += static_cast<double>(a[n]) * static_cast<double>(a[n]);
                    sumB += static_cast<double>(b[n]) * static_cast<double>(b[n]);
                    sumC += static_cast<double>(a[n]) * static_cast<double>(b[n]);
                }
                const double size = static_cast<double>(tableSize);
                m_power[segment * m_levelCount + level] = {sumA / size, sumB / size, sumC / size};
            }
        }
        m_valid = true;
        setShape(0.0f);
    }

    /// The phase increment per sample (frequency over sample rate): picks the mipmap level.
    void setIncrement(const double phaseIncrement) noexcept
    {
        if (!m_valid)
        {
            return;
        }
        const size_t level = std::min(m_sets[0]->levelFor(static_cast<float>(2.0 * phaseIncrement)), m_levelCount - 1);
        if (level != m_level)
        {
            m_level = level;
            updateGain();
        }
    }

    /// The shape, 0 to 1 (clamped); a value that does not change costs nothing.
    void setShape(const float shape) noexcept
    {
        const float clamped = std::isnan(shape) ? 0.0f : std::clamp(shape, 0.0f, 1.0f);
        if (clamped != m_shape)
        {
            m_shape = clamped;
            updateGain();
        }
        else if (!m_gainValid)
        {
            updateGain();
        }
    }

    [[nodiscard]] float shape() const noexcept
    {
        return m_shape;
    }

    /// The sample at a phase in [0, 1).
    [[nodiscard]] Output process(const double phase) const noexcept
    {
        if (!m_valid)
        {
            return {};
        }
        const float* a = m_sets[m_segment]->tables[m_level].data.data();
        const float* b = m_sets[m_segment + 1]->tables[m_level].data.data();
        // a level has the same size in every waveform
        const double position = phase * static_cast<double>(m_sets[m_segment]->tables[m_level].size());
        const auto index = static_cast<size_t>(position);
        const auto fraction = static_cast<float>(position - static_cast<double>(index));
        const float va = a[index] + (a[index + 1] - a[index]) * fraction;
        const float vb = b[index] + (b[index + 1] - b[index]) * fraction;
        const float other = 1.0f - m_weight;
        Output out;
        out.equalRms = m_gain * (other * va + m_weight * vb);
        out.peakNormalised = std::clamp(other * va * m_inversePeak[0] + m_weight * vb * m_inversePeak[1], -1.0f, 1.0f);
        return out;
    }

    [[nodiscard]] bool valid() const noexcept
    {
        return m_valid;
    }

  private:
    struct Power
    {
        double a;
        double b;
        double c;
    };

    /// The peak that the ideal waveform has at the bank's RMS of 0.5; a waveform that is not listed uses the largest
    /// sample of its first level.
    [[nodiscard]] static float idealPeak(const BasicWave wave, const WaveTableSet& set) noexcept
    {
        switch (wave)
        {
            case BasicWave::Sine:
                return 0.70710678f;
            case BasicWave::Triangle:
            case BasicWave::Saw:
            case BasicWave::RoundedSaw:
                return 0.8660254f;
            case BasicWave::Square:
                return 0.5f;
            default:
                break;
        }
        float peak = 1e-6f;
        for (size_t n = 0; n < set.tables[0].size(); ++n)
        {
            peak = std::max(peak, std::abs(set.tables[0].data[n]));
        }
        return peak;
    }

    void updateGain() noexcept
    {
        if (!m_valid)
        {
            return;
        }
        const float scaled = m_shape * 2.0f;
        m_segment = scaled >= 1.0f ? 1 : 0;
        m_weight = scaled - static_cast<float>(m_segment);
        const Power& p = m_power[m_segment * m_levelCount + m_level];
        const double w = static_cast<double>(m_weight);
        const double power = (1.0 - w) * (1.0 - w) * p.a + w * w * p.b + 2.0 * w * (1.0 - w) * p.c;
        m_gain = power > 1e-12 ? static_cast<float>(static_cast<double>(c_rms) / std::sqrt(power)) : 0.0f;
        m_inversePeak = {1.0f / m_peaks[m_segment], 1.0f / m_peaks[m_segment + 1]};
        m_gainValid = true;
    }

    std::array<const WaveTableSet*, 3> m_sets{};
    std::array<float, 3> m_peaks{1.0f, 1.0f, 1.0f};
    std::vector<Power> m_power;
    size_t m_levelCount{0};
    size_t m_level{0};
    size_t m_segment{0};
    float m_weight{0.0f};
    float m_shape{-1.0f};
    float m_gain{0.0f};
    std::array<float, 2> m_inversePeak{1.0f, 1.0f};
    bool m_gainValid{false};
    bool m_valid{false};
};

}
