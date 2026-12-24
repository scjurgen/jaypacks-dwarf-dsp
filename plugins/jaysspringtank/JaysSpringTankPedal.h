#pragma once

#include <algorithm>
#include <cmath>
#include <cstddef>

#include "dsp/Parameters/ParameterSmoothing.h"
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
 * Two outputs: out[0] is the amp's sum (dry + wet as the Reverb knob mixes it), out[1] the wet alone, independent of
 * Reverb: the return after Tone as Reverb 10 adds it to out[0], times Wet level (0 dB: at Reverb 10, out[1] =
 * out[0] - in), smoothed per sample (TwinCircuit::c_smoothingMs). Quality Off leaves out[1] silent. process() works
 * in place: each sample's input is read before its outputs are written.
 *
 * Reverb In off takes the signal from the tank (TwinSpringTankBlock): the tail rings out, both outputs keep what they
 * have of the dry signal.
 *
 * Setters take the plugin port values: reverb in 0 or 1, dwell in dB, tone 0 to 10 (5 neutral), reverb 0 to 10,
 * spring 0 to 2 (two, three, one spring), decay in seconds, length in percent, quality 0 to 2 (off, econ, high),
 * wet level in dB.
 */
class JaysSpringTankPedal
{
  public:
    static constexpr float c_defaultDwell{TwinSpringTankBlock::c_defaultDwell};
    static constexpr float c_defaultTone{TwinSpringTankBlock::c_defaultTone};
    static constexpr float c_defaultReverb{TwinSpringTankBlock::c_defaultReverb};
    static constexpr float c_defaultReverbIn{TwinSpringTankBlock::c_defaultReverbIn};
    static constexpr float c_defaultSpring{TwinSpringTankBlock::c_defaultSpring};
    static constexpr float c_defaultDecay{TwinSpringTankBlock::c_defaultDecay};
    static constexpr float c_defaultLength{TwinSpringTankBlock::c_defaultLength};
    static constexpr float c_defaultQuality{TwinSpringTankBlock::c_defaultQuality};
    static constexpr float c_minWetLevelDb{-24.0f};
    static constexpr float c_maxWetLevelDb{24.0f};
    static constexpr float c_defaultWetLevel{0.0f};

    JaysSpringTankPedal()
    {
        m_wetLevel.setTimeMs(TwinCircuit::c_smoothingMs);
        m_wetLevel.setSampleRate(TwinCircuit::c_buildRate);
        setWetLevel(c_defaultWetLevel);
        m_wetLevel.snapTo(m_wetLevel.getTarget());
    }

    void setSampleRate(const float sampleRate)
    {
        m_tank.setSampleRate(sampleRate);
        m_wetLevel.setSampleRate(sampleRate);
    }

    void setDwell(const float db) noexcept
    {
        m_tank.setDwell(db);
    }

    void setReverbIn(const float value) noexcept
    {
        m_tank.setReverbIn(value);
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

    /// Gain of the wet output in dB (0: the wet that Reverb 10 adds to the sum).
    void setWetLevel(const float db) noexcept
    {
        m_wetLevel.setTarget(std::pow(10.0f, std::clamp(db, c_minWetLevelDb, c_maxWetLevelDb) / 20.0f));
    }

    void reset() noexcept
    {
        m_tank.reset();
        m_wetLevel.snapTo(m_wetLevel.getTarget());
    }

    /// in[0]: the input; out[0]: dry + wet, out[1]: the wet alone (may alias in[0]).
    void process(const float* const* in, float* const* out, const size_t numSamples) noexcept
    {
        for (size_t i = 0; i < numSamples; ++i)
        {
            const TwinSpringTankBlock::Outputs y = m_tank.processOutputs(in[0][i] * TwinCircuit::c_lineVolts);
            out[0][i] = y.out / TwinCircuit::c_lineVolts;
            out[1][i] = y.wet / TwinCircuit::c_lineVolts * m_wetLevel.next();
        }
    }

    [[nodiscard]] const TwinSpringTankBlock& getTank() const noexcept
    {
        return m_tank;
    }

  private:
    TwinSpringTankBlock m_tank;
    OnePoleSmoother m_wetLevel;
};

}
