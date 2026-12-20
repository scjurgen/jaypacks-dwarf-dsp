#pragma once

#include <algorithm>
#include <cmath>
#include <cstddef>

#include "dsp/Modulation/RotaryHorn.h"
#include "dsp/Parameters/ParameterSmoothing.h"

namespace jp
{

/**
 * @brief The pedal JP Rotor Horn: the treble horn of a rotary speaker (jp::RotaryHorn), turned by a control voltage.
 *
 * Input 0 is the audio (the high band of a crossover), input 1 the rotor angle, 10 V per turn (RotaryMics::turnsFromCv,
 * as JP Rotor Motor writes it); outputs are the left and the right mic. A level at c_offDb or below is exactly silent,
 * and level changes glide in c_smoothingMs.
 *
 * setSampleRate() allocates; process() and the setters are real-time safe. process() works in place.
 */
class RotorHornPedal
{
  public:
    static constexpr float c_offDb{-60.f};
    static constexpr float c_maxDb{12.f};
    static constexpr float c_smoothingMs{20.f};

    RotorHornPedal()
    {
        m_level.setTimeMs(c_smoothingMs);
        m_level.snapTo(1.f);
        setRadius(0.15f);
        setDepth(0.5f);
        setMicAngle(90.f);
        setCrosstalk(0.3f);
        setSampleRate(48000.f);
    }

    void setSampleRate(const float sampleRate)
    {
        m_horn.setSampleRate(sampleRate);
        m_level.setSampleRate(sampleRate);
        reset();
    }

    void setRadius(const float metres) noexcept
    {
        m_horn.setRadius(metres);
    }

    void setDepth(const float depth) noexcept
    {
        m_horn.setDepth(depth);
    }

    void setMicAngle(const float degrees) noexcept
    {
        m_horn.setMicAngle(degrees);
    }

    void setCrosstalk(const float crosstalk) noexcept
    {
        m_horn.setCrosstalk(crosstalk);
    }

    /// 0: off, above 0.5: on (RotaryHorn::setReflections).
    void setReflections(const float value) noexcept
    {
        m_horn.setReflections(value > 0.5f ? 1.f : 0.f);
    }

    /// 0 to 1: how far the lowpass closes as the horn turns away from a mic (RotaryHorn::setAngleFilter).
    void setAngleFilter(const float amount) noexcept
    {
        m_horn.setAngleFilter(amount);
    }

    void setLevel(const float db) noexcept
    {
        m_level.setTarget(db <= c_offDb ? 0.f : std::pow(10.f, std::min(db, c_maxDb) / 20.f));
    }

    /// Clears the delay and snaps the settings to their targets.
    void reset() noexcept
    {
        m_level.snapTo(m_level.getTarget());
        m_horn.reset();
    }

    void process(const float* const* in, float* const* out, const size_t numSamples) noexcept
    {
        for (size_t i = 0; i < numSamples; ++i)
        {
            const float x = in[0][i];
            const float theta = RotaryMics::turnsFromCv(in[1][i]);
            const auto frame = m_horn.step(x, theta);
            const float level = m_level.next();
            out[0][i] = level * frame.left;
            out[1][i] = level * frame.right;
        }
    }

  private:
    RotaryHorn m_horn;
    OnePoleSmoother m_level;
};

}
