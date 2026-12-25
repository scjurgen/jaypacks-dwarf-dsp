#pragma once

#include <algorithm>
#include <arm_neon.h>
#include <array>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <limits>

#include "dsp/Numbers/Random.h"
#include "dsp/Wavetables/WaveTableBank.h"

namespace jp
{

/**
 * @brief Wavetable oscillator for one waveform of a WaveTableBank, with pulse-width modulation by phase
 * distortion and white noise as a waveform.
 *
 * The phase is a 64 bit integer (a cycle is 2^64), so it wraps by itself and the pitch is exact to the rounding of the
 * frequency (worst error 1e-4 cent from 20 Hz to 12 kHz; a float phase would drift by about 0.3 cent at 20 Hz). The
 * samples are read four at a time with NEON (the Dwarf and the Mac are both ARM; there is no version for other
 * processors), what is left of a block one at a time with the same arithmetic. The output reads, with linear
 * interpolation, the level of the bank's set that is safe for the pitch, chosen from twice the phase increment
 * (headroom in the bank's brief). The level is chosen when the frequency or the waveform is set, not per sample, and a
 * new frequency searches the levels only when it leaves the range in which those of all slots hold. The frequency is
 * limited to [0, sampleRate / 2]; a negative or NaN value stops the oscillator. The harmonics of saw, square and shark
 * fin from 55 Hz to 11 kHz are free of aliasing: everything that is not a harmonic (interpolation images) stays below
 * -64 dB relative to the total power, and the RMS of a tonal wave at 100 Hz is 0.5 (0.499 for saw and square,
 * whose 135 harmonics lose a little to the band limit).
 *
 * Pulse-width modulation subtracts a copy of the waveform read at the phase plus an offset, out = w(p) - g w(p + o),
 * with g = 1/4 (Soft) or 1 (Strong); o is the pwm value in [0, 1] (a cycle is 1). It works on any waveform: a saw
 * minus its copy at o = 1/2 has only odd harmonics, at o = 1/4 every fourth harmonic is missing. A change of the
 * pwm value moves o linearly over 10 ms, per sample, so the output does not depend on how the calls are cut into
 * blocks. The White waveform is a noise source: uniform noise in [-2, 2] (RMS 1.15, seeded per oscillator) added to
 * its near-silent table.
 *
 * Morph: three waveform slots (setWaveset(), slot 0 is what setWave() selects) and a position in [0, 1] over them,
 * 0 the first, 0.5 the second, 1 the third, crossfaded linearly between two neighbours, each read at the level that
 * is safe for the pitch. Position 0 reads the first slot alone, exactly as an oscillator that never morphs; a
 * position that is a slot reads that slot alone. A change of the position moves linearly in 10 ms, per sample, so a
 * sweep is free of clicks and the output does not depend on how the calls are cut into blocks. A White slot adds its
 * noise in proportion to its weight. Cost: while the position is not 0 (or on its way to it) two tables are read per
 * sample instead of one; while it moves the weights are calculated per sample as well.
 *
 * The oscillator does not own the tables: the bank must outlive it. Real-time safe: no allocation, no locks.
 */
class WaveTableOscillator
{
  public:
    /// Weight g of the subtracted copy.
    enum class PwmMode
    {
        Off,
        Soft,
        Strong
    };

    static constexpr double c_pwmRampSeconds{0.01};
    static constexpr double c_morphRampSeconds{0.01};
    static constexpr size_t c_slotCount{3};

    WaveTableOscillator(const float sampleRate, const WaveTableBank& bank, const uint64_t seed = Random::c_defaultSeed)
        : m_sampleRate(sampleRate)
        , m_bank(&bank)
        , m_random(seed)
    {
        setWave(BasicWave::Sine);
    }

    /// Selects the waveform (slot 0); one that the bank has not built is ignored.
    void setWave(const BasicWave wave) noexcept
    {
        setWaveset(0, wave);
    }

    /// Selects the waveform of a slot of the morph (0 to 2); one that the bank has not built is ignored. A slot that
    /// was never set reads as slot 0.
    void setWaveset(const size_t slot, const BasicWave wave) noexcept
    {
        if (slot >= c_slotCount)
        {
            return;
        }
        if (const WaveTableSet* set = m_bank->find(wave))
        {
            m_slotSets[slot] = set;
            m_slotWhite[slot] = wave == BasicWave::White;
            m_anyWhite = m_slotWhite[0] || m_slotWhite[1] || m_slotWhite[2];
            if (slot == 0)
            {
                m_set = set;
            }
            updateLevel();
            updateMorph();
        }
    }

    /// The position of the morph over the three slots, clamped to [0, 1], reached linearly in 10 ms.
    void setMorph(const float position) noexcept
    {
        const double target = std::clamp(static_cast<double>(position), 0.0, 1.0);
        const auto steps = static_cast<size_t>(c_morphRampSeconds * static_cast<double>(m_sampleRate));
        m_morphTarget = target;
        if (steps == 0 || target == m_morphPosition)
        {
            m_morphPosition = target;
            m_morphStepsLeft = 0;
            updateMorph();
            return;
        }
        m_morphStepsLeft = steps;
        m_morphStep = (target - m_morphPosition) / static_cast<double>(steps);
    }

    /// Ends a move of the position at once (a new note does not start in the middle of a move made while it was
    /// silent).
    void finishMorph() noexcept
    {
        if (m_morphStepsLeft != 0)
        {
            m_morphStepsLeft = 0;
            m_morphPosition = m_morphTarget;
            updateMorph();
        }
    }

    /// The position in use now: the one that was set, or on its way to it.
    [[nodiscard]] double getMorph() const noexcept
    {
        return m_morphPosition;
    }

    [[nodiscard]] bool hasWave() const noexcept
    {
        return m_set != nullptr;
    }

    void setFrequency(const float frequency) noexcept
    {
        if (frequency == m_frequency)
        {
            return;
        }
        m_frequency = frequency;
        // a negative or NaN frequency stops the oscillator
        const double increment =
            frequency > 0.0f ? std::min(static_cast<double>(frequency) / static_cast<double>(m_sampleRate), 0.5) : 0.0;
        m_phaseIncrement = toPhase(increment);
        m_levelIncrement = static_cast<float>(2.0 * increment);
        if (m_levelIncrement < m_levelsFrom || m_levelIncrement >= m_levelsTo)
        {
            updateLevel();
        }
    }

    void setPwmMode(const PwmMode mode) noexcept
    {
        m_pwmMode = mode;
    }

    /// The offset o of the subtracted copy, clamped to [0, 1], reached linearly in 10 ms.
    void setPwm(const float pwm) noexcept
    {
        const double target = std::clamp(static_cast<double>(pwm), 0.0, 1.0);
        const auto steps = static_cast<size_t>(c_pwmRampSeconds * static_cast<double>(m_sampleRate));
        m_pwmTarget = target;
        if (steps == 0 || target == m_pwmOffset)
        {
            m_pwmOffset = target;
            m_pwmStepsLeft = 0;
            return;
        }
        m_pwmStepsLeft = steps;
        m_pwmStep = (target - m_pwmOffset) / static_cast<double>(steps);
    }

    /// The offset o in use now: the pwm value, or on its way to it.
    [[nodiscard]] double getPwm() const noexcept
    {
        return m_pwmOffset;
    }

    void setPhase(const double phase) noexcept
    {
        m_phase = toPhase(phase - std::floor(phase));
    }

    /// The phase in [0, 1).
    [[nodiscard]] double getPhase() const noexcept
    {
        constexpr double c_belowOne{1.0 - 0.5 * std::numeric_limits<double>::epsilon()};
        return std::min(static_cast<double>(m_phase) / c_cycle, c_belowOne);
    }

    void processBlock(float* target, const size_t numSamples) noexcept
    {
        if (m_set == nullptr)
        {
            std::fill_n(target, numSamples, 0.0f);
            return;
        }
        size_t done = 0;
        if (m_pwmStepsLeft != 0 || m_morphStepsLeft != 0)
        {
            done = std::min(numSamples, std::max(m_pwmStepsLeft, m_morphStepsLeft));
            m_pwmMode == PwmMode::Off ? processMoving<false>(target, done) : processMoving<true>(target, done);
        }
        if (done < numSamples)
        {
            processSettled(target + done, numSamples - done);
        }
    }

  private:
    static constexpr size_t c_lanes{4};
    static constexpr double c_cycle{18446744073709551616.0}; // 2^64
    static constexpr float c_fractionScale{1.0f / 4294967296.0f};

    /// The tables of the two slots around the position, or the same one twice.
    struct TablePair
    {
        const WaveTable* first;
        const WaveTable* second;
    };

    /// Phases of four samples: each for the index, the upper halves together for the fractions.
    struct PhaseGroup
    {
        std::array<uint64_t, c_lanes> phase;
        uint32x4_t upper;
    };

    /// 1 (or a value that rounds to it) is the start of the next cycle.
    [[nodiscard]] static uint64_t toPhase(const double cycles) noexcept
    {
        return cycles < 1.0 ? static_cast<uint64_t>(cycles * c_cycle) : 0;
    }

    [[nodiscard]] static float readOne(const WaveTable& table, const uint64_t phase) noexcept
    {
        const float* at = table.data.data() + (phase >> (64 - table.sizeBits));
        const auto fraction = static_cast<uint32_t>(phase >> 32) << table.sizeBits;
        return std::fma(at[1] - at[0], static_cast<float>(fraction) * c_fractionScale, at[0]);
    }

    [[nodiscard]] static float32x4_t readFour(const WaveTable& table, const PhaseGroup& group) noexcept
    {
        const float* data = table.data.data();
        const int shift = 64 - table.sizeBits;
        // each pair is a sample and the one after it
        const float32x4_t pairs01 =
            vcombine_f32(vld1_f32(data + (group.phase[0] >> shift)), vld1_f32(data + (group.phase[1] >> shift)));
        const float32x4_t pairs23 =
            vcombine_f32(vld1_f32(data + (group.phase[2] >> shift)), vld1_f32(data + (group.phase[3] >> shift)));
        const float32x4_t from = vuzp1q_f32(pairs01, pairs23);
        const float32x4_t to = vuzp2q_f32(pairs01, pairs23);
        const uint32x4_t fraction = vshlq_u32(group.upper, vdupq_n_s32(table.sizeBits));
        return vfmaq_f32(from, vsubq_f32(to, from), vcvtq_n_f32_u32(fraction, 32));
    }

    [[nodiscard]] static float mixOne(const TablePair& tables, const float weight, const uint64_t phase) noexcept
    {
        return std::fma(readOne(*tables.second, phase), weight, (1.0f - weight) * readOne(*tables.first, phase));
    }

    [[nodiscard]] static float32x4_t mixFour(const TablePair& tables, const float32x4_t weight,
                                             const PhaseGroup& group) noexcept
    {
        const float32x4_t other = vsubq_f32(vdupq_n_f32(1.0f), weight);
        return vfmaq_f32(vmulq_f32(other, readFour(*tables.first, group)), readFour(*tables.second, group), weight);
    }

    [[nodiscard]] float pwmGain() const noexcept
    {
        return m_pwmMode == PwmMode::Soft ? 0.25f : 1.0f;
    }

    [[nodiscard]] float nextNoise() noexcept
    {
        return 4.0f * m_random.uniform() - 2.0f;
    }

    /// Pulse width and position stand still.
    void processSettled(float* target, const size_t numSamples) noexcept
    {
        const bool pwmOn = m_pwmMode != PwmMode::Off;
        if (m_morphWeight == 0.0 || m_morphWeight == 1.0)
        {
            // the position is a slot: that slot alone, as an oscillator that never morphs would read it
            const WaveTable& table = tableOf(m_morphFirst + (m_morphWeight == 1.0 ? 1 : 0));
            const auto one = [&table](const uint64_t phase) { return readOne(table, phase); };
            const auto four = [&table](const PhaseGroup& group) { return readFour(table, group); };
            pwmOn ? readBlock<true>(target, numSamples, one, four) : readBlock<false>(target, numSamples, one, four);
        }
        else
        {
            const TablePair tables{&tableOf(m_morphFirst), &tableOf(m_morphFirst + 1)};
            const auto weight = static_cast<float>(m_morphWeight);
            const auto one = [&tables, weight](const uint64_t phase) { return mixOne(tables, weight, phase); };
            const auto four = [&tables, weights = vdupq_n_f32(weight)](const PhaseGroup& group)
            { return mixFour(tables, weights, group); };
            pwmOn ? readBlock<true>(target, numSamples, one, four) : readBlock<false>(target, numSamples, one, four);
        }
        if (m_noiseGain != 0.0f)
        {
            for (size_t i = 0; i < numSamples; ++i)
            {
                target[i] = std::fma(m_noiseGain, nextNoise(), target[i]);
            }
        }
    }

    template <bool PwmOn, typename ReadOne, typename ReadFour>
    void readBlock(float* target, const size_t numSamples, const ReadOne& one, const ReadFour& four) noexcept
    {
        const uint64_t increment = m_phaseIncrement;
        const uint64_t offset = toPhase(m_pwmOffset);
        const float gain = pwmGain();
        uint64_t phase = m_phase;
        uint64x2_t phases01 = vcombine_u64(vcreate_u64(phase), vcreate_u64(phase + increment));
        uint64x2_t phases23 = vaddq_u64(phases01, vdupq_n_u64(2 * increment));
        const uint64x2_t step = vdupq_n_u64(c_lanes * increment);
        size_t i = 0;
        for (; i + c_lanes <= numSamples; i += c_lanes)
        {
            const PhaseGroup group{{phase, phase + increment, phase + 2 * increment, phase + 3 * increment},
                                   vshrn_high_n_u64(vshrn_n_u64(phases01, 32), phases23, 32)};
            float32x4_t value = four(group);
            if constexpr (PwmOn)
            {
                const uint64x2_t offsets = vdupq_n_u64(offset);
                const PhaseGroup copy{
                    {group.phase[0] + offset, group.phase[1] + offset, group.phase[2] + offset,
                     group.phase[3] + offset},
                    vshrn_high_n_u64(vshrn_n_u64(vaddq_u64(phases01, offsets), 32), vaddq_u64(phases23, offsets), 32)};
                value = vfmsq_f32(value, vdupq_n_f32(gain), four(copy));
            }
            vst1q_f32(target + i, value);
            phase += c_lanes * increment;
            phases01 = vaddq_u64(phases01, step);
            phases23 = vaddq_u64(phases23, step);
        }
        for (; i < numSamples; ++i)
        {
            float value = one(phase);
            if constexpr (PwmOn)
            {
                value = std::fma(-gain, one(phase + offset), value);
            }
            target[i] = value;
            phase += increment;
        }
        m_phase = phase;
    }

    /// While the pulse width or the position moves: both are stepped per sample, the tables read four samples at a
    /// time.
    template <bool PwmOn>
    void processMoving(float* target, const size_t numSamples) noexcept
    {
        const float gain = pwmGain();
        PhaseGroup group;
        [[maybe_unused]] PhaseGroup copy;
        std::array<size_t, c_lanes> first;
        std::array<float, c_lanes> weight;
        std::array<float, c_lanes> noiseGain;
        for (size_t done = 0; done < numSamples; done += c_lanes)
        {
            const size_t count = std::min(c_lanes, numSamples - done);
            float* out = target + done;
            for (size_t i = 0; i < count; ++i)
            {
                group.phase[i] = m_phase;
                first[i] = m_morphFirst;
                weight[i] = static_cast<float>(m_morphWeight);
                noiseGain[i] = m_noiseGain;
                if constexpr (PwmOn)
                {
                    copy.phase[i] = m_phase + toPhase(m_pwmOffset);
                }
                m_phase += m_phaseIncrement;
                stepPwm();
                stepMorph();
            }
            // the pair of tables changes where the position passes the middle slot
            if (count == c_lanes && first[0] == first[c_lanes - 1])
            {
                const TablePair tables{&tableOf(first[0]), &tableOf(first[0] + 1)};
                const float32x4_t weights = vld1q_f32(weight.data());
                group.upper = upperHalves(group.phase);
                float32x4_t value = mixFour(tables, weights, group);
                if constexpr (PwmOn)
                {
                    copy.upper = upperHalves(copy.phase);
                    value = vfmsq_f32(value, vdupq_n_f32(gain), mixFour(tables, weights, copy));
                }
                vst1q_f32(out, value);
            }
            else
            {
                for (size_t i = 0; i < count; ++i)
                {
                    const TablePair tables{&tableOf(first[i]), &tableOf(first[i] + 1)};
                    out[i] = mixOne(tables, weight[i], group.phase[i]);
                    if constexpr (PwmOn)
                    {
                        out[i] = std::fma(-gain, mixOne(tables, weight[i], copy.phase[i]), out[i]);
                    }
                }
            }
            if (m_anyWhite)
            {
                for (size_t i = 0; i < count; ++i)
                {
                    if (noiseGain[i] != 0.0f)
                    {
                        out[i] = std::fma(noiseGain[i], nextNoise(), out[i]);
                    }
                }
            }
        }
    }

    [[nodiscard]] static uint32x4_t upperHalves(const std::array<uint64_t, c_lanes>& phase) noexcept
    {
        return vshrn_high_n_u64(vshrn_n_u64(vld1q_u64(phase.data()), 32), vld1q_u64(phase.data() + 2), 32);
    }

    void stepPwm() noexcept
    {
        if (m_pwmStepsLeft != 0)
        {
            --m_pwmStepsLeft;
            m_pwmOffset = m_pwmStepsLeft == 0 ? m_pwmTarget : m_pwmOffset + m_pwmStep;
        }
    }

    void stepMorph() noexcept
    {
        if (m_morphStepsLeft != 0)
        {
            --m_morphStepsLeft;
            m_morphPosition = m_morphStepsLeft == 0 ? m_morphTarget : m_morphPosition + m_morphStep;
            updateMorph();
        }
    }

    [[nodiscard]] const WaveTableSet* setOf(const size_t slot) const noexcept
    {
        return m_slotSets[slot] != nullptr ? m_slotSets[slot] : m_set;
    }

    [[nodiscard]] const WaveTable& tableOf(const size_t slot) const noexcept
    {
        return setOf(slot)->tables[m_slotLevels[slot]];
    }

    /// The two slots the position lies between, the weight of the second, and the noise that the white slots add.
    void updateMorph() noexcept
    {
        const double scaled = std::clamp(m_morphPosition, 0.0, 1.0) * 2.0;
        m_morphFirst = scaled >= 1.0 ? 1 : 0;
        m_morphWeight = scaled - static_cast<double>(m_morphFirst);
        if (!m_anyWhite)
        {
            m_noiseGain = 0.0f;
            return;
        }
        const auto weight = static_cast<float>(m_morphWeight);
        const auto white = [this](const size_t slot)
        { return m_slotWhite[m_slotSets[slot] != nullptr ? slot : 0] ? 1.0f : 0.0f; };
        m_noiseGain = (1.0f - weight) * white(m_morphFirst) + weight * white(m_morphFirst + 1);
    }

    /// Chooses the level of every slot and the range of increments, [from, to), in which all of them stay the same.
    void updateLevel() noexcept
    {
        if (m_set == nullptr)
        {
            return;
        }
        m_levelsFrom = 0.0f;
        m_levelsTo = std::numeric_limits<float>::infinity();
        for (size_t slot = 0; slot < c_slotCount; ++slot)
        {
            const auto& tables = setOf(slot)->tables;
            const size_t level = setOf(slot)->levelFor(m_levelIncrement);
            m_slotLevels[slot] = level;
            if (level > 0)
            {
                m_levelsFrom = std::max(m_levelsFrom, tables[level - 1].topFreq);
            }
            if (level + 1 < tables.size())
            {
                m_levelsTo = std::min(m_levelsTo, tables[level].topFreq);
            }
        }
    }

    float m_sampleRate;
    const WaveTableBank* m_bank;
    const WaveTableSet* m_set{nullptr};
    float m_levelsFrom{0.0f}; // an empty range: the first frequency searches
    float m_levelsTo{0.0f};
    uint64_t m_phase{0};
    uint64_t m_phaseIncrement{0};
    float m_levelIncrement{0.0f}; // the increment the levels are chosen by, in cycles: twice that of the phase
    float m_frequency{0.0f};
    PwmMode m_pwmMode{PwmMode::Off};
    double m_pwmOffset{0.5};
    double m_pwmTarget{0.5};
    double m_pwmStep{0.0};
    size_t m_pwmStepsLeft{0};
    std::array<const WaveTableSet*, c_slotCount> m_slotSets{};
    std::array<size_t, c_slotCount> m_slotLevels{};
    std::array<bool, c_slotCount> m_slotWhite{};
    bool m_anyWhite{false};
    double m_morphPosition{0.0};
    double m_morphTarget{0.0};
    double m_morphStep{0.0};
    size_t m_morphStepsLeft{0};
    size_t m_morphFirst{0};
    double m_morphWeight{0.0};
    float m_noiseGain{0.0f};
    Random m_random;
};

}
