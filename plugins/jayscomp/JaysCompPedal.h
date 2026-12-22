#pragma once

#include <algorithm>
#include <array>
#include <cmath>
#include <cstddef>

#include "dsp/Dynamics/Compressor.h"
#include "dsp/Filters/Biquad.h"
#include "dsp/Parameters/ParameterSmoothing.h"

namespace jp
{

/**
 * @brief A mono guitar compressor with a side chain input, parallel blend and control voltage outputs of the
 * detector envelope and the gain reduction.
 *
 * Inputs: the audio and a side chain (key). Source picks which of them drives the detector (a crossfade of
 * c_smoothingMs), Low Cut sends that key through a second order Butterworth highpass (20 Hz is off, the key then
 * passes unfiltered), and jp::Compressor turns it into a gain for the audio input: threshold, ratio and knee of its
 * gain computer, attack and release of its envelope follower (the times to move 12 dB). The mean square window of the
 * detector is c_rmsMs, short on purpose: with the 20 ms of the bass compressor the pick of a guitar passes by the same
 * amount at any attack; with 1 ms the attack knob decides how much of it passes (documentation/JaysComp).
 *
 * The compressed path gets the auto gain, a static makeup of what a signal at c_autoGainReferenceDb detector level
 * loses, computed from threshold, ratio and knee (it does not follow the signal, so it cannot pump). Blend mixes the
 * dry input with that path (no latency, so both are in phase) and Level scales the mix. At Blend 0 and Level 0 dB the
 * output is the input bit for bit.
 *
 * Outputs: the audio, then two control voltages from 0 to c_cvMaxVolts: the detector envelope (0 V at
 * c_envelopeFloorDb and below, 10 V at 0 dB) and the gain reduction (10 V at c_reductionRangeDb). Both belong to the
 * key, are valid at ratio 1, and do not depend on Blend, Level or Auto Gain. getGainReduction() is the reduction in
 * dB (positive) held for the meter: it follows a rise at once and falls by c_meterFallDbPerSecond, so a short
 * reduction is still seen by a host that reads it some tens of times per second.
 *
 * Threshold, knee, ratio (as its reciprocal), blend, level, the source and low cut switches, auto gain and the low cut
 * frequency (its logarithm) are smoothed per sample; attack and release take effect at once. The highpass is designed
 * again every c_designInterval samples while its frequency moves, counted per sample, so the output does not depend on
 * how the host splits the audio into blocks. Real-time safe after construction; works in place.
 *
 * Setters take the plugin port values: threshold in dB, ratio 1 to 20, attack and release in ms, blend in percent,
 * level and knee in dB, autoGain 0 or 1, lowCut in Hz, source 0 (input) or 1 (side chain).
 */
class JaysCompPedal
{
  public:
    static constexpr float c_smoothingMs{20.0f};
    static constexpr float c_rmsMs{1.0f};
    static constexpr float c_autoGainReferenceDb{-24.0f};
    static constexpr float c_cvMaxVolts{10.0f};
    static constexpr float c_envelopeFloorDb{-60.0f};
    static constexpr float c_reductionRangeDb{30.0f};
    static constexpr float c_meterFallDbPerSecond{60.0f};
    static constexpr float c_lowCutOffHz{20.0f};
    static constexpr float c_maxRatio{20.0f};
    static constexpr size_t c_designInterval{16};

    static constexpr float c_defaultThreshold{-30.0f};
    static constexpr float c_defaultRatio{4.0f};
    static constexpr float c_defaultAttack{10.0f};
    static constexpr float c_defaultRelease{200.0f};
    static constexpr float c_defaultBlend{100.0f};
    static constexpr float c_defaultLevel{0.0f};
    static constexpr float c_defaultKnee{6.0f};
    static constexpr float c_defaultAutoGain{1.0f};
    static constexpr float c_defaultLowCut{c_lowCutOffHz};
    static constexpr float c_defaultSource{0.0f};

    JaysCompPedal() noexcept
    {
        for (auto* smoother : smoothers())
        {
            smoother->setTimeMs(c_smoothingMs);
        }
        m_compressor.setRmsMs(c_rmsMs);
        setSampleRate(48000.0f);
        setThreshold(c_defaultThreshold);
        setRatio(c_defaultRatio);
        setAttack(c_defaultAttack);
        setRelease(c_defaultRelease);
        setBlend(c_defaultBlend);
        setLevel(c_defaultLevel);
        setKnee(c_defaultKnee);
        setAutoGain(c_defaultAutoGain);
        setLowCut(c_defaultLowCut);
        setSource(c_defaultSource);
        reset();
    }

    void setSampleRate(const float sampleRate) noexcept
    {
        m_sampleRate = sampleRate;
        for (auto* smoother : smoothers())
        {
            smoother->setSampleRate(sampleRate);
        }
        m_compressor.setSampleRate(sampleRate);
        m_meterFall = c_meterFallDbPerSecond / sampleRate;
        m_designedLowCut = -1.0f;
    }

    void setThreshold(const float db) noexcept
    {
        m_threshold.setTarget(db);
    }

    void setRatio(const float ratio) noexcept
    {
        m_inverseRatio.setTarget(1.0f / std::clamp(ratio, 1.0f, c_maxRatio));
    }

    void setAttack(const float milliseconds) noexcept
    {
        m_compressor.setAttackMs(milliseconds);
    }

    void setRelease(const float milliseconds) noexcept
    {
        m_compressor.setReleaseMs(milliseconds);
    }

    void setBlend(const float percent) noexcept
    {
        m_blend.setTarget(std::clamp(percent, 0.0f, 100.0f) / 100.0f);
    }

    void setLevel(const float db) noexcept
    {
        m_level.setTarget(std::pow(10.0f, db / 20.0f));
    }

    void setKnee(const float db) noexcept
    {
        m_knee.setTarget(db);
    }

    void setAutoGain(const float on) noexcept
    {
        m_autoGain.setTarget(on > 0.5f ? 1.0f : 0.0f);
    }

    void setLowCut(const float hz) noexcept
    {
        const float clamped = std::max(hz, c_lowCutOffHz);
        m_logLowCut.setTarget(std::log(clamped));
        m_lowCutMix.setTarget(clamped > c_lowCutOffHz ? 1.0f : 0.0f);
    }

    void setSource(const float source) noexcept
    {
        m_sideChain.setTarget(source > 0.5f ? 1.0f : 0.0f);
    }

    /// Snaps the smoothed knobs to their targets and clears the detector, the highpass and the meter.
    void reset() noexcept
    {
        for (auto* smoother : smoothers())
        {
            smoother->snapTo(smoother->getTarget());
        }
        m_highpass = {};
        m_designedLowCut = -1.0f;
        design();
        m_countdown = c_designInterval;
        m_compressor.reset();
        updateCurve();
        m_meterDb = 0.0f;
    }

    /// in[0] the audio, in[1] the side chain; out[0] the audio, out[1] the envelope CV, out[2] the reduction CV.
    void process(const float* const* in, float* const* out, const size_t numSamples) noexcept
    {
        for (size_t i = 0; i < numSamples; ++i)
        {
            const float input = in[0][i];
            const float side = in[1][i];
            processSample(input, side, out[0][i], out[1][i], out[2][i]);
        }
    }

    [[nodiscard]] float getGainReduction() const noexcept
    {
        return std::min(m_meterDb, c_reductionRangeDb);
    }

    /// Auto gain in dB at the current settings (0 while it is off).
    [[nodiscard]] float getAutoGainDb() const noexcept
    {
        return m_autoGainDb;
    }

    [[nodiscard]] const Compressor& getCompressor() const noexcept
    {
        return m_compressor;
    }

  private:
    [[nodiscard]] std::array<OnePoleSmoother*, 9> smoothers() noexcept
    {
        return {&m_threshold, &m_inverseRatio, &m_knee,      &m_blend,    &m_level,
                &m_autoGain,  &m_sideChain,    &m_logLowCut, &m_lowCutMix};
    }

    void design() noexcept
    {
        const float logLowCut = m_logLowCut.getCurrent();
        if (logLowCut != m_designedLowCut)
        {
            m_highpass.computeCoefficients(m_sampleRate, std::exp(logLowCut), 0.70710678f, 0.0f);
            m_designedLowCut = logLowCut;
        }
    }

    /// The curve settings and the auto gain that follows from them.
    void updateCurve() noexcept
    {
        const float threshold = m_threshold.getCurrent();
        const float ratio = 1.0f / m_inverseRatio.getCurrent();
        const float knee = m_knee.getCurrent();
        m_compressor.setThresholdDb(threshold);
        m_compressor.setRatio(ratio);
        m_compressor.setKneeDb(knee);
        m_autoGainDb = -compressorGainDb(c_autoGainReferenceDb, threshold, ratio, knee) * m_autoGain.getCurrent();
        m_makeup = std::pow(10.0f, m_autoGainDb / 20.0f);
    }

    [[nodiscard]] bool curveMoves() const noexcept
    {
        return !(m_threshold.isSettled() && m_inverseRatio.isSettled() && m_knee.isSettled() && m_autoGain.isSettled());
    }

    void processSample(const float input, const float side, float& audio, float& envelopeCv,
                       float& reductionCv) noexcept
    {
        if (curveMoves())
        {
            static_cast<void>(m_threshold.next());
            static_cast<void>(m_inverseRatio.next());
            static_cast<void>(m_knee.next());
            static_cast<void>(m_autoGain.next());
            updateCurve();
        }
        static_cast<void>(m_logLowCut.next());
        if (--m_countdown == 0)
        {
            m_countdown = c_designInterval;
            design();
        }
        const float source = m_sideChain.next();
        const float key = input + source * (side - input);
        const float filtered = m_highpass.process(key);
        const float cut = m_lowCutMix.next();
        const float gain = m_compressor.gainFor(key + cut * (filtered - key));

        const float wet = input * gain * m_makeup;
        audio = (input + m_blend.next() * (wet - input)) * m_level.next();

        const float levelDb = 20.0f * std::log10(m_compressor.getEnvelope() + Compressor::c_levelFloor);
        envelopeCv = c_cvMaxVolts * std::clamp(1.0f - levelDb / c_envelopeFloorDb, 0.0f, 1.0f);
        const float reductionDb = -m_compressor.getGainDb();
        reductionCv = c_cvMaxVolts * std::clamp(reductionDb / c_reductionRangeDb, 0.0f, 1.0f);
        m_meterDb = std::max(reductionDb, m_meterDb - m_meterFall);
    }

    float m_sampleRate{48000.0f};
    float m_meterFall{0.0f};
    float m_meterDb{0.0f};
    float m_autoGainDb{0.0f};
    float m_makeup{1.0f};
    float m_designedLowCut{-1.0f};
    size_t m_countdown{c_designInterval};

    OnePoleSmoother m_threshold;
    OnePoleSmoother m_inverseRatio;
    OnePoleSmoother m_knee;
    OnePoleSmoother m_blend;
    OnePoleSmoother m_level;
    OnePoleSmoother m_autoGain;
    OnePoleSmoother m_sideChain;
    OnePoleSmoother m_logLowCut;
    OnePoleSmoother m_lowCutMix;

    Compressor m_compressor;
    Biquad<BiquadFilterType::HighPass> m_highpass;
};

}
