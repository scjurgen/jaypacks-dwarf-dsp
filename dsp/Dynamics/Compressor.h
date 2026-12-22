#pragma once

#include <algorithm>
#include <cmath>
#include <cstddef>

#include "dsp/Analysis/EnvelopeFollower.h"

namespace jp
{

/**
 * @brief Static curve of a downward compressor with a quadratic soft knee: the gain change in dB
 * (zero or negative) for an input level in dB.
 *
 * With o = level - threshold and s = 1 / ratio - 1: 0 below the knee (o <= -knee / 2), s o above
 * it (o >= knee / 2), and s (o + knee / 2)^2 / (2 knee) inside, which joins both with the same
 * value and slope. A knee of 0 is the hard corner. Ratio 1 is the identity. This is the gain
 * computer of Giannoulis, Massberg and Reiss (2012), written as a gain change.
 * @see https://www.eecs.qmul.ac.uk/~josh/documents/2012/GiannoulisMassbergReiss-dynamicrangecompression-JAES2012.pdf
 */
[[nodiscard]] inline float compressorGainDb(const float levelDb, const float thresholdDb, const float ratio,
                                            const float kneeDb) noexcept
{
    const float slope = 1.0f / std::max(ratio, 1.0f) - 1.0f;
    const float overshoot = levelDb - thresholdDb;
    if (overshoot <= -0.5f * kneeDb)
    {
        return 0.0f;
    }
    if (overshoot >= 0.5f * kneeDb)
    {
        return slope * overshoot;
    }
    const float x = overshoot + 0.5f * kneeDb;
    return slope * x * x / (2.0f * kneeDb);
}

/**
 * @brief Feedforward compressor, mono: RMS or peak level detector, attack and release ballistics,
 * soft-knee gain computer, the gain applied to the same sample (no lookahead, no latency).
 *
 * Detector: the mean square of the key in a one-pole with time constant setRmsMs() (default
 * c_rmsMs), its root through a PeakEnvelopeFollower (12 dB range, so attack and release are the
 * times to move 12 dB, see there), the level in dB through compressorGainDb() with the knee of
 * setKneeDb() (default c_kneeDb). The output is quieter than the input by exactly that gain change:
 * makeup is the caller's. A sine reads 3 dB lower than with a window of 0, which is a peak detector.
 *
 * The key is the input itself (process()) or any other signal (gainFor(), the gain is then applied by
 * the caller): a side chain, or the input behind a filter.
 *
 * The default RMS stage is there for low notes. A peak follower follows the waveform: a 40 Hz sine at
 * -12 dBFS (threshold -30 dB, ratio 4, attack 20 ms, release 100 ms) ripples the gain by 0.32 dB
 * and puts the harmonics at -40 dB; with the RMS stage the ripple is 0.03 dB and the harmonics are
 * -60 dB. A highpass in the detector was tried and rejected: at 150 Hz the compressor does not
 * hear the notes below it (the gain stays at 0 dB for a 40 Hz sine). The price of the RMS stage is
 * that the attack cannot be faster than about c_rmsMs. Numbers: documentation/Compressor.
 *
 * Threshold, ratio and knee take effect at once: the caller smooths them per sample if they move. At
 * ratio 1 the output equals the input bit for bit (the logarithm and the power are skipped, the
 * detector keeps running, so getEnvelope() stays valid). Levels are floored at -120 dB. Real-time
 * safe, no allocation.
 *
 * Derived from the compressor of AbacDsp's DynamicRangeCompression (docs/references.md).
 */
class Compressor
{
  public:
    static constexpr float c_kneeDb{6.0f};
    static constexpr float c_rmsMs{20.0f};
    static constexpr float c_levelFloor{1e-6f};
    static constexpr size_t c_envelopeDbRange{12};

    Compressor() noexcept
    {
        setSampleRate(m_sampleRate);
    }

    void setSampleRate(const float sampleRate) noexcept
    {
        m_sampleRate = sampleRate;
        m_envelope.setSampleRate(sampleRate);
        updateRmsFactor();
    }

    /// Time constant of the mean square in milliseconds; 0 makes the detector a peak detector.
    void setRmsMs(const float milliseconds) noexcept
    {
        m_rmsMs = std::max(milliseconds, 0.0f);
        updateRmsFactor();
    }

    /// Width of the soft knee in dB, 0 is the hard corner.
    void setKneeDb(const float kneeDb) noexcept
    {
        m_kneeDb = std::max(kneeDb, 0.0f);
    }

    void setThresholdDb(const float thresholdDb) noexcept
    {
        m_thresholdDb = thresholdDb;
    }

    void setRatio(const float ratio) noexcept
    {
        m_ratio = std::max(ratio, 1.0f);
    }

    void setAttackMs(const float milliseconds) noexcept
    {
        m_envelope.setAttackMs(milliseconds);
    }

    void setReleaseMs(const float milliseconds) noexcept
    {
        m_envelope.setReleaseMs(milliseconds);
    }

    void reset() noexcept
    {
        m_envelope.reset();
        m_meanSquare = 0.0f;
        m_gainDb = 0.0f;
        m_levelDb = -120.0f;
    }

    [[nodiscard]] float process(const float in) noexcept
    {
        return in * gainFor(in);
    }

    /// Advances the detector by one sample of the key and returns the linear gain (1 or below) for the
    /// signal it controls.
    [[nodiscard]] float gainFor(const float key) noexcept
    {
        m_meanSquare = key * key + m_rmsFactor * (m_meanSquare - key * key);
        const float envelope = m_envelope.process(std::sqrt(m_meanSquare));
        if (m_ratio == 1.0f)
        {
            m_gainDb = 0.0f;
            return 1.0f;
        }
        m_levelDb = 20.0f * std::log10(envelope + c_levelFloor);
        m_gainDb = compressorGainDb(m_levelDb, m_thresholdDb, m_ratio, m_kneeDb);
        return std::pow(10.0f, m_gainDb / 20.0f);
    }

    /// Detector envelope of the last sample, linear (also updated while the ratio is 1).
    [[nodiscard]] float getEnvelope() const noexcept
    {
        return m_envelope.getEnvelope();
    }

    /// Gain change of the last sample in dB (zero or negative).
    [[nodiscard]] float getGainDb() const noexcept
    {
        return m_gainDb;
    }

    /// Detector level of the last sample in dB (not updated while the ratio is 1).
    [[nodiscard]] float getLevelDb() const noexcept
    {
        return m_levelDb;
    }

  private:
    void updateRmsFactor() noexcept
    {
        m_rmsFactor = m_rmsMs > 0.0f ? std::exp(-1000.0f / (m_rmsMs * m_sampleRate)) : 0.0f;
    }

    float m_sampleRate{48000.0f};
    float m_thresholdDb{0.0f};
    float m_ratio{1.0f};
    float m_kneeDb{c_kneeDb};
    float m_rmsMs{c_rmsMs};
    float m_rmsFactor{0.0f};
    float m_meanSquare{0.0f};
    float m_gainDb{0.0f};
    float m_levelDb{-120.0f};

    PeakEnvelopeFollower<c_envelopeDbRange> m_envelope;
};

}
