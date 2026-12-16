#pragma once

#include <cmath>
#include <cstddef>

#include "dsp/Parameters/ParameterSmoothing.h"
#include "plugins/twinparts/TwinCircuit.h"
#include "plugins/twinparts/TwinPreampBlock.h"

namespace jp
{

/**
 * @brief The preamp of a Fender Twin Reverb (AB763, vibrato channel) as a pedal: TwinPreampBlock (V2A, tone stack,
 * volume and bright, V2B) and a level.
 *
 * The output is V2B's plate swing over TwinCircuit::c_lineVolts times the level, so at the defaults the pedal is as
 * loud as its input (the test chord), and Jays SpringTank and Jays TwinCab, which multiply by c_lineVolts again,
 * continue the amp: at Level 0 dB the three chained are Jays Twin. Gain raises the output by up to 31 dB (at 11 the
 * test chord peaks near 9 times full scale): Level brings it back, and turned down it also drives the stages after
 * it less. Level is smoothed per sample (c_smoothingMs). The constructor and setSampleRate() at a new rate build the
 * stage tables (allocates); the setters and process() are real-time safe.
 *
 * Setters take the plugin port values: bass, mid and treble 0 to 10, gain 0 to 11, level in dB, bright 0 or 1.
 */
class JaysTwinPreampPedal
{
  public:
    static constexpr float c_defaultBass{TwinPreampBlock::c_defaultBass};
    static constexpr float c_defaultMid{TwinPreampBlock::c_defaultMid};
    static constexpr float c_defaultTreble{TwinPreampBlock::c_defaultTreble};
    static constexpr float c_defaultGain{TwinPreampBlock::c_defaultGain};
    static constexpr float c_defaultLevel{0.0f};
    static constexpr float c_defaultBright{TwinPreampBlock::c_defaultBright};

    JaysTwinPreampPedal()
    {
        m_level.setTimeMs(TwinCircuit::c_smoothingMs);
        m_level.setSampleRate(TwinCircuit::c_buildRate);
        setLevel(c_defaultLevel);
        reset();
    }

    void setSampleRate(const float sampleRate)
    {
        m_preamp.setSampleRate(sampleRate);
        m_level.setSampleRate(sampleRate);
    }

    void setBass(const float value) noexcept
    {
        m_preamp.setBass(value);
    }

    void setMid(const float value) noexcept
    {
        m_preamp.setMid(value);
    }

    void setTreble(const float value) noexcept
    {
        m_preamp.setTreble(value);
    }

    void setGain(const float value) noexcept
    {
        m_preamp.setGain(value);
    }

    void setLevel(const float db) noexcept
    {
        m_level.setTarget(std::pow(10.0f, db / 20.0f));
    }

    void setBright(const float toggle) noexcept
    {
        m_preamp.setBright(toggle);
    }

    void reset() noexcept
    {
        m_level.snapTo(m_level.getTarget());
        m_preamp.reset();
    }

    void process(const float* in, float* out, const size_t numSamples) noexcept
    {
        for (size_t i = 0; i < numSamples; ++i)
        {
            const float plate = m_preamp.process(in[i] * TwinCircuit::c_inputVolts);
            out[i] = plate / TwinCircuit::c_lineVolts * m_level.next();
        }
    }

    [[nodiscard]] const TwinPreampBlock& getPreamp() const noexcept
    {
        return m_preamp;
    }

  private:
    TwinPreampBlock m_preamp;
    OnePoleSmoother m_level;
};

}
