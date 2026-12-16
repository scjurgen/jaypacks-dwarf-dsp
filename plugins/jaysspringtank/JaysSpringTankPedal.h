#pragma once

#include <cstddef>

#include "plugins/twinparts/TwinCircuit.h"
#include "plugins/twinparts/TwinSpringTankBlock.h"

namespace jp
{

/**
 * @brief The spring reverb of a Fender Twin Reverb (AB763) as a pedal, with Tone and settings beyond the real tank:
 * TwinSpringTankBlock between the line levels of the Twin pedals.
 *
 * The input is read as V2B's plate over TwinCircuit::c_lineVolts and the output is V4B's grid node over the same,
 * so after Jays TwinPreamp and before Jays TwinCab the pedal is the amp's reverb (at Tone 5 and Length 0 the three
 * chained are Jays Twin), and Reverb 0 passes the input exactly. On other signals it works as a reverb pedal whose
 * driver clips earlier or later with the input level (Dwell sets it). Two instances with Length -3 and +3 % give
 * uncorrelated tails from one input, for a stereo pair. Real-time rules as TwinSpringTankBlock.
 *
 * Setters take the plugin port values: dwell in dB, tone 0 to 10 (5 neutral), reverb 0 to 10, spring 0 to 2 (two,
 * three, one spring), decay in seconds, length in percent, quality 0 to 2 (off, econ, high).
 */
class JaysSpringTankPedal
{
  public:
    static constexpr float c_defaultDwell{TwinSpringTankBlock::c_defaultDwell};
    static constexpr float c_defaultTone{TwinSpringTankBlock::c_defaultTone};
    static constexpr float c_defaultReverb{TwinSpringTankBlock::c_defaultReverb};
    static constexpr float c_defaultSpring{TwinSpringTankBlock::c_defaultSpring};
    static constexpr float c_defaultDecay{TwinSpringTankBlock::c_defaultDecay};
    static constexpr float c_defaultLength{TwinSpringTankBlock::c_defaultLength};
    static constexpr float c_defaultQuality{TwinSpringTankBlock::c_defaultQuality};

    void setSampleRate(const float sampleRate)
    {
        m_tank.setSampleRate(sampleRate);
    }

    void setDwell(const float db) noexcept
    {
        m_tank.setDwell(db);
    }

    void setTone(const float value) noexcept
    {
        m_tank.setTone(value);
    }

    void setReverb(const float value) noexcept
    {
        m_tank.setReverb(value);
    }

    void setSpring(const float value) noexcept
    {
        m_tank.setSpring(value);
    }

    void setDecay(const float seconds) noexcept
    {
        m_tank.setDecay(seconds);
    }

    void setLength(const float percent) noexcept
    {
        m_tank.setLength(percent);
    }

    void setQuality(const float value) noexcept
    {
        m_tank.setQuality(value);
    }

    void reset() noexcept
    {
        m_tank.reset();
    }

    void process(const float* in, float* out, const size_t numSamples) noexcept
    {
        for (size_t i = 0; i < numSamples; ++i)
        {
            out[i] = m_tank.process(in[i] * TwinCircuit::c_lineVolts) / TwinCircuit::c_lineVolts;
        }
    }

    [[nodiscard]] const TwinSpringTankBlock& getTank() const noexcept
    {
        return m_tank;
    }

  private:
    TwinSpringTankBlock m_tank;
};

}
