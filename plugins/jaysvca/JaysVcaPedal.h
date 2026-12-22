#pragma once

#include <algorithm>
#include <array>
#include <cmath>
#include <cstddef>

#include "dsp/Numbers/ThreePointCurve.h"
#include "dsp/Parameters/ParameterSmoothing.h"

namespace jp
{

/**
 * @brief A stereo gain steered by a control voltage through a curve of three points, made to duck the wet signal of a
 * delay or reverb with the gain reduction output of Jays Comp.
 *
 * The CV gives a position t = (cv - CV at Start) / (CV at End - CV at Start), clamped to 0..1 (the CV itself to
 * 0..c_cvMaxVolts; CV at End may lie below CV at Start). The gain in dB is the curve of jp::ThreePointCurve at t,
 * through Gain at Start, Gain at Mid and Gain at End. It moves towards that target by a one-pole smoother in dB with
 * the time constant Smooth, the same for falling and rising. A gain at or below c_muteDb is silence. Both channels get
 * the same gain.
 *
 * With Jays Comp's Gain Red (10 V = 30 dB of reduction) the defaults 0, -15, -30 dB drop the signal by exactly what
 * the compressor reduces. Without a cable the CV is 0 V: the gain is Gain at Start, and at 0 dB the output is the
 * input bit for bit.
 *
 * The three gains and the two CV ends are smoothed per sample (c_smoothingMs). Moving one CV end past the other turns
 * the curve round: a CV between them then switches from Start to End, as fast as Smooth lets it. Real-time safe, works
 * in place.
 *
 * Setters take the plugin port values: gains in dB, smooth in ms, CV ends in volts.
 */
class JaysVcaPedal
{
  public:
    static constexpr float c_smoothingMs{20.0f};
    static constexpr float c_muteDb{-60.0f};
    static constexpr float c_maxDb{12.0f};
    static constexpr float c_cvMaxVolts{10.0f};
    /// The CV ends are kept at least this far apart, so that equal ends switch instead of dividing by 0.
    static constexpr float c_minSpanVolts{0.01f};

    static constexpr float c_defaultStart{0.0f};
    static constexpr float c_defaultMid{-15.0f};
    static constexpr float c_defaultEnd{-30.0f};
    static constexpr float c_defaultSmooth{1.0f};
    static constexpr float c_defaultCvStart{0.0f};
    static constexpr float c_defaultCvEnd{c_cvMaxVolts};

    JaysVcaPedal() noexcept
    {
        for (auto* smoother : knobSmoothers())
        {
            smoother->setTimeMs(c_smoothingMs);
        }
        setSampleRate(48000.0f);
        setStart(c_defaultStart);
        setMid(c_defaultMid);
        setEnd(c_defaultEnd);
        setSmooth(c_defaultSmooth);
        setCvStart(c_defaultCvStart);
        setCvEnd(c_defaultCvEnd);
        reset();
    }

    void setSampleRate(const float sampleRate) noexcept
    {
        for (auto* smoother : knobSmoothers())
        {
            smoother->setSampleRate(sampleRate);
        }
        m_gainDb.setSampleRate(sampleRate);
    }

    void setStart(const float db) noexcept
    {
        m_start.setTarget(std::clamp(db, c_muteDb, c_maxDb));
    }

    void setMid(const float db) noexcept
    {
        m_mid.setTarget(std::clamp(db, c_muteDb, c_maxDb));
    }

    void setEnd(const float db) noexcept
    {
        m_end.setTarget(std::clamp(db, c_muteDb, c_maxDb));
    }

    void setSmooth(const float milliseconds) noexcept
    {
        m_gainDb.setTimeMs(std::max(milliseconds, 0.0f));
    }

    void setCvStart(const float volts) noexcept
    {
        m_cvStart.setTarget(std::clamp(volts, 0.0f, c_cvMaxVolts));
    }

    void setCvEnd(const float volts) noexcept
    {
        m_cvEnd.setTarget(std::clamp(volts, 0.0f, c_cvMaxVolts));
    }

    /// Snaps the knobs to their targets; the gain starts where a CV of 0 V puts it.
    void reset() noexcept
    {
        for (auto* smoother : knobSmoothers())
        {
            smoother->snapTo(smoother->getTarget());
        }
        m_curve.setPoints(m_start.getCurrent(), m_mid.getCurrent(), m_end.getCurrent());
        m_gainDb.snapTo(targetDb(0.0f));
        m_lastDb = m_gainDb.getCurrent();
        m_gain = toGain(m_lastDb);
    }

    /// in[0], in[1] the two channels, in[2] the CV; out[0], out[1] the two channels.
    void process(const float* const* in, float* const* out, const size_t numSamples) noexcept
    {
        for (size_t i = 0; i < numSamples; ++i)
        {
            const float left = in[0][i];
            const float right = in[1][i];
            const float cv = in[2][i];
            if (!(m_start.isSettled() && m_mid.isSettled() && m_end.isSettled()))
            {
                const float start = m_start.next();
                const float mid = m_mid.next();
                m_curve.setPoints(start, mid, m_end.next());
            }
            m_gainDb.setTarget(targetDb(cv));
            const float db = m_gainDb.next();
            if (db != m_lastDb)
            {
                m_lastDb = db;
                m_gain = toGain(db);
            }
            out[0][i] = left * m_gain;
            out[1][i] = right * m_gain;
        }
    }

    /// The gain in dB of the last sample (c_muteDb and below: silence).
    [[nodiscard]] float getGainDb() const noexcept
    {
        return m_lastDb;
    }

  private:
    [[nodiscard]] std::array<OnePoleSmoother*, 5> knobSmoothers() noexcept
    {
        return {&m_start, &m_mid, &m_end, &m_cvStart, &m_cvEnd};
    }

    [[nodiscard]] static float toGain(const float db) noexcept
    {
        return db <= c_muteDb ? 0.0f : std::pow(10.0f, db / 20.0f);
    }

    /// Advances the CV ends and gives the curve's gain for a CV. A CV that is not a number counts as 0 V.
    [[nodiscard]] float targetDb(const float cv) noexcept
    {
        const float volts = std::max(0.0f, std::min(cv, c_cvMaxVolts));
        const float start = m_cvStart.next();
        float span = m_cvEnd.next() - start;
        if (std::fabs(span) < c_minSpanVolts)
        {
            span = c_minSpanVolts;
        }
        return m_curve.value((volts - start) / span);
    }

    ThreePointCurve m_curve;
    OnePoleSmoother m_start;
    OnePoleSmoother m_mid;
    OnePoleSmoother m_end;
    OnePoleSmoother m_cvStart;
    OnePoleSmoother m_cvEnd;
    OnePoleSmoother m_gainDb;
    float m_lastDb{0.0f};
    float m_gain{1.0f};
};

}
