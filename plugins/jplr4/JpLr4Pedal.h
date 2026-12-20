#pragma once

#include <algorithm>
#include <cmath>
#include <cstddef>

#include "dsp/Delays/CrossfadeDelay.h"
#include "dsp/Filters/LinkwitzRileySplit.h"
#include "dsp/Parameters/ParameterSmoothing.h"

namespace jp
{

/**
 * @brief The pedal JP LR4: a mono input split into a low and a high output by a Linkwitz-Riley crossover, each with
 * its own level and delay.
 *
 * With the levels at 0 dB and no delay, low + high is flat in magnitude in both slopes; "invert high" flips the high
 * output on top of that. The delays (whole samples) make up for the latency of what an output runs through: with an
 * effect on the high output, the low one is delayed. A level at c_offDb or below is exactly silent. No latency at
 * delay 0.
 *
 * Changes take c_smoothingMs: the cutoff glides in octaves (coefficients every c_coefficientSamples), levels and
 * polarity glide per sample (time constant), slope and delays crossfade. Both slopes run all the time, so a switch
 * finds settled filters.
 *
 * setSampleRate() allocates; process() and the setters are real-time safe. process() works in place.
 */
class JpLr4Pedal
{
  public:
    static constexpr float c_offDb{-60.f};
    static constexpr float c_maxDb{12.f};
    static constexpr float c_maxDelayMs{50.f};
    static constexpr float c_smoothingMs{20.f};
    static constexpr float c_defaultCutoffHz{500.f};
    static constexpr size_t c_coefficientSamples{4};

    JpLr4Pedal()
    {
        for (auto* smoother : {&m_octave, &m_lowGain, &m_highGain, &m_fourth, &m_polarity})
        {
            smoother->setTimeMs(c_smoothingMs);
        }
        m_octave.snapTo(std::log2(c_defaultCutoffHz));
        m_lowGain.snapTo(1.f);
        m_highGain.snapTo(1.f);
        m_fourth.snapTo(1.f);
        m_polarity.snapTo(1.f);
        setSampleRate(48000.f);
    }

    void setSampleRate(const float sampleRate)
    {
        m_sampleRate = sampleRate;
        m_second.setSampleRate(sampleRate);
        m_fourthOrder.setSampleRate(sampleRate);
        for (auto* smoother : {&m_lowGain, &m_highGain, &m_fourth, &m_polarity})
        {
            smoother->setSampleRate(sampleRate);
        }
        // the cutoff smoother advances once per coefficient update
        m_octave.setSampleRate(sampleRate / static_cast<float>(c_coefficientSamples));
        const auto maxDelay = delaySamples(c_maxDelayMs);
        const auto fade = static_cast<size_t>(std::lround(c_smoothingMs * 0.001f * sampleRate));
        m_lowDelay.setMaxDelaySamples(maxDelay, fade);
        m_highDelay.setMaxDelaySamples(maxDelay, fade);
        m_lowDelay.setDelaySamples(delaySamples(m_lowDelayMs));
        m_highDelay.setDelaySamples(delaySamples(m_highDelayMs));
        reset();
    }

    void setCutoff(const float hz) noexcept
    {
        m_octave.setTarget(std::log2(std::max(hz, LinkwitzRileySplit::c_minFrequency)));
    }

    /// 0: 12 dB per octave, 1: 24 dB per octave.
    void setSlope(const float value) noexcept
    {
        m_fourth.setTarget(value > 0.5f ? 1.f : 0.f);
    }

    void setLowLevel(const float db) noexcept
    {
        m_lowGain.setTarget(gain(db));
    }

    void setHighLevel(const float db) noexcept
    {
        m_highGain.setTarget(gain(db));
    }

    void setLowDelay(const float milliseconds) noexcept
    {
        m_lowDelayMs = milliseconds;
        m_lowDelay.setDelaySamples(delaySamples(milliseconds));
    }

    void setHighDelay(const float milliseconds) noexcept
    {
        m_highDelayMs = milliseconds;
        m_highDelay.setDelaySamples(delaySamples(milliseconds));
    }

    void setInvertHigh(const float value) noexcept
    {
        m_polarity.setTarget(value > 0.5f ? -1.f : 1.f);
    }

    /// Clears filters and delays and snaps the settings to their targets.
    void reset() noexcept
    {
        for (auto* smoother : {&m_octave, &m_lowGain, &m_highGain, &m_fourth, &m_polarity})
        {
            smoother->snapTo(smoother->getTarget());
        }
        m_second.reset();
        m_fourthOrder.reset();
        m_lowDelay.reset();
        m_highDelay.reset();
        m_countdown = 0;
        m_frequencyHz = 0.f;
    }

    void process(const float* const* in, float* const* out, const size_t numSamples) noexcept
    {
        for (size_t i = 0; i < numSamples; ++i)
        {
            const float x = in[0][i];
            if (m_countdown == 0)
            {
                updateCutoff();
                m_countdown = c_coefficientSamples;
            }
            --m_countdown;
            const auto second = m_second.step(x);
            const auto fourth = m_fourthOrder.step(x);
            const float mix = m_fourth.next();
            const float low = second.low + mix * (fourth.low - second.low);
            const float high = second.high + mix * (fourth.high - second.high);
            out[0][i] = m_lowDelay.step(low * m_lowGain.next());
            out[1][i] = m_highDelay.step(high * m_highGain.next() * m_polarity.next());
        }
    }

  private:
    [[nodiscard]] static float gain(const float db) noexcept
    {
        return db <= c_offDb ? 0.f : std::pow(10.f, std::min(db, c_maxDb) / 20.f);
    }

    [[nodiscard]] size_t delaySamples(const float milliseconds) const noexcept
    {
        const float ms = std::clamp(milliseconds, 0.f, c_maxDelayMs);
        return static_cast<size_t>(std::lround(ms * 0.001f * m_sampleRate));
    }

    void updateCutoff() noexcept
    {
        const float hz = std::exp2(m_octave.next());
        if (hz != m_frequencyHz)
        {
            m_frequencyHz = hz;
            m_second.setFrequency(hz);
            m_fourthOrder.setFrequency(hz);
        }
    }

    LinkwitzRileySplit m_second{LinkwitzRileySplit::Order::Second};
    LinkwitzRileySplit m_fourthOrder{LinkwitzRileySplit::Order::Fourth};
    CrossfadeDelay m_lowDelay;
    CrossfadeDelay m_highDelay;
    OnePoleSmoother m_octave; // log2 of the cutoff in Hz
    OnePoleSmoother m_lowGain;
    OnePoleSmoother m_highGain;
    OnePoleSmoother m_fourth;   // 0 is 2nd order, 1 is 4th
    OnePoleSmoother m_polarity; // of the high output, 1 or -1
    float m_sampleRate{48000.f};
    float m_frequencyHz{0.f};
    float m_lowDelayMs{0.f};
    float m_highDelayMs{0.f};
    size_t m_countdown{0};
};

}
