#pragma once

#include <algorithm>
#include <cmath>
#include <cstddef>

#include "dsp/Modulation/RotaryDrum.h"
#include "dsp/Parameters/ParameterSmoothing.h"

namespace jp
{

/**
 * @brief The pedal JP Rotor Drum: the bass drum of a rotary speaker (jp::RotaryDrum), turned by a control voltage.
 *
 * Input 0 is the audio (the low band of a crossover), input 1 the rotor angle, 10 V per turn (RotaryMics::turnsFromCv,
 * as JP Rotor Motor writes it); outputs are the left and the right mic. The default level, c_defaultDb, puts the drum
 * at 0.4 of the horn. A level at c_offDb or below is exactly silent, and level changes glide in c_smoothingMs.
 *
 * setSampleRate() allocates; process() and the setters are real-time safe. process() works in place.
 */
class RotorDrumPedal
{
  public:
    static constexpr float c_offDb{-60.f};
    static constexpr float c_maxDb{12.f};
    static constexpr float c_smoothingMs{20.f};
    static constexpr float c_defaultDb{-8.f};

    RotorDrumPedal()
    {
        m_level.setTimeMs(c_smoothingMs);
        setLevel(c_defaultDb);
        setDepth(0.4f);
        setMicAngle(90.f);
        setCrosstalk(0.3f);
        setSampleRate(48000.f);
    }

    void setSampleRate(const float sampleRate)
    {
        m_drum.setSampleRate(sampleRate);
        m_level.setSampleRate(sampleRate);
        reset();
    }

    void setDepth(const float depth) noexcept
    {
        m_drum.setDepth(depth);
    }

    void setMicAngle(const float degrees) noexcept
    {
        m_drum.setMicAngle(degrees);
    }

    void setCrosstalk(const float crosstalk) noexcept
    {
        m_drum.setCrosstalk(crosstalk);
    }

    /// The peak swing of the delay in milliseconds (RotaryDrum::setDoppler).
    void setDoppler(const float milliseconds) noexcept
    {
        m_drum.setDoppler(milliseconds);
    }

    void setLevel(const float db) noexcept
    {
        m_level.setTarget(db <= c_offDb ? 0.f : std::pow(10.f, std::min(db, c_maxDb) / 20.f));
    }

    /// Clears the delay and snaps the settings to their targets.
    void reset() noexcept
    {
        m_level.snapTo(m_level.getTarget());
        m_drum.reset();
    }

    void process(const float* const* in, float* const* out, const size_t numSamples) noexcept
    {
        for (size_t i = 0; i < numSamples; ++i)
        {
            const float x = in[0][i];
            const float theta = RotaryMics::turnsFromCv(in[1][i]);
            const auto frame = m_drum.step(x, theta);
            const float level = m_level.next();
            out[0][i] = level * frame.left;
            out[1][i] = level * frame.right;
        }
    }

  private:
    RotaryDrum m_drum;
    OnePoleSmoother m_level;
};

}
