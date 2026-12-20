#pragma once

#include <cstddef>

#include "dsp/Modulation/RotorMotor.h"

namespace jp
{

/**
 * @brief The pedal JP Rotor Motor: the two rotors of a rotary speaker as control voltages, one phase ramp each.
 *
 * Output 0 is the horn, output 1 the drum: 0 to c_voltsPerTurn volts for one turn, held while the rotor rests. Speed
 * (stop, slow, fast), switch delay and stop mode are common, the speeds, times and stop angles are per rotor
 * (jp::RotorMotor). No inputs.
 *
 * process() and the setters are real-time safe.
 */
class RotorMotorPedal
{
  public:
    static constexpr float c_voltsPerTurn{10.f};

    RotorMotorPedal()
    {
        setHornSlow(0.8f);
        setHornFast(6.7f);
        setDrumSlow(0.67f);
        setDrumFast(5.7f);
        setHornAccel(1.2f);
        setHornBrake(1.8f);
        setDrumAccel(6.f);
        setDrumBrake(7.f);
        setSampleRate(48000.f);
    }

    void setSampleRate(const float sampleRate)
    {
        m_horn.setSampleRate(sampleRate);
        m_drum.setSampleRate(sampleRate);
        reset();
    }

    /// 0: stop, 1: slow, 2: fast.
    void setSpeed(const float value) noexcept
    {
        const auto mode =
            value > 1.5f ? RotorMotor::Mode::Fast : (value > 0.5f ? RotorMotor::Mode::Slow : RotorMotor::Mode::Stop);
        m_horn.setMode(mode);
        m_drum.setMode(mode);
    }

    void setHornSlow(const float hz) noexcept
    {
        m_horn.setSlowHz(hz);
    }

    void setHornFast(const float hz) noexcept
    {
        m_horn.setFastHz(hz);
    }

    void setDrumSlow(const float hz) noexcept
    {
        m_drum.setSlowHz(hz);
    }

    void setDrumFast(const float hz) noexcept
    {
        m_drum.setFastHz(hz);
    }

    void setHornAccel(const float seconds) noexcept
    {
        m_horn.setAccelSeconds(seconds);
    }

    void setHornBrake(const float seconds) noexcept
    {
        m_horn.setBrakeSeconds(seconds);
    }

    void setDrumAccel(const float seconds) noexcept
    {
        m_drum.setAccelSeconds(seconds);
    }

    void setDrumBrake(const float seconds) noexcept
    {
        m_drum.setBrakeSeconds(seconds);
    }

    /// 0: linear ramps, 1: first-order lag (RotorMotor::setCurve).
    void setRampCurve(const float curve) noexcept
    {
        m_horn.setCurve(curve);
        m_drum.setCurve(curve);
    }

    void setSwitchDelay(const float seconds) noexcept
    {
        m_horn.setSwitchDelaySeconds(seconds);
        m_drum.setSwitchDelaySeconds(seconds);
    }

    /// 0: random, 1: aligned.
    void setStopMode(const float value) noexcept
    {
        m_horn.setStopAligned(value > 0.5f);
        m_drum.setStopAligned(value > 0.5f);
    }

    void setHornStopAngle(const float degrees) noexcept
    {
        m_horn.setStopAngle(degrees / 360.f);
    }

    void setDrumStopAngle(const float degrees) noexcept
    {
        m_drum.setStopAngle(degrees / 360.f);
    }

    /// Puts both rotors at the speed of the mode, without a ramp.
    void reset() noexcept
    {
        m_horn.reset();
        m_drum.reset();
    }

    void process(const float* const* /*in*/, float* const* out, const size_t numSamples) noexcept
    {
        for (size_t i = 0; i < numSamples; ++i)
        {
            out[0][i] = c_voltsPerTurn * m_horn.step();
            out[1][i] = c_voltsPerTurn * m_drum.step();
        }
    }

  private:
    RotorMotor m_horn;
    RotorMotor m_drum;
};

}
