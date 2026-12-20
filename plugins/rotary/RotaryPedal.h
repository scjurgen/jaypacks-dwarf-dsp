#pragma once

#include <algorithm>
#include <cmath>
#include <cstddef>

#include "dsp/Filters/LinkwitzRileySplit.h"
#include "dsp/Modulation/RotaryDrum.h"
#include "dsp/Modulation/RotaryHorn.h"
#include "dsp/Modulation/RotorMotor.h"
#include "dsp/Parameters/ParameterSmoothing.h"

namespace jp
{

/**
 * @brief The pedal JP Rotary: a whole rotary speaker in one block, the four plugins JP LR4, JP Rotor Motor, Horn and
 * Drum wired together.
 *
 * The input is split at the crossover (LinkwitzRileySplit); the high band goes through the horn (RotaryHorn), the low
 * band through the drum (RotaryDrum), both turned by their own RotorMotor, and the two are summed per mic into the two
 * outputs. The drum has its own level against the horn, the output level is common. A level at c_offDb or below is
 * exactly silent, and level changes glide in c_smoothingMs. The crossover jumps its coefficients (see
 * LinkwitzRileySplit): a caller sweeping it sets it in small steps.
 *
 * Without a cable there are no CV ports: the rotor angles stay inside. The settings and their meaning are those of
 * the three pedals; Speed, Switch Delay, Stop Mode and Ramp Curve act on both rotors, Crosstalk and Mic Angle on horn
 * and drum.
 *
 * setSampleRate() allocates; process() and the setters are real-time safe. process() works in place.
 */
class RotaryPedal
{
  public:
    static constexpr float c_offDb{-60.f};
    static constexpr float c_maxDb{12.f};
    static constexpr float c_smoothingMs{20.f};
    static constexpr float c_defaultDrumDb{-8.f};
    static constexpr float c_defaultCrossoverHz{800.f};

    RotaryPedal()
    {
        for (auto* smoother : {&m_level, &m_drumLevel})
        {
            smoother->setTimeMs(c_smoothingMs);
        }
        setLevel(0.f);
        setDrumLevel(c_defaultDrumDb);
        setCrossover(c_defaultCrossoverHz);
        setRadius(0.15f);
        setHornDepth(0.5f);
        setDrumDepth(0.4f);
        setMicAngle(90.f);
        setCrosstalk(0.3f);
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
        m_split.setSampleRate(sampleRate);
        m_horn.setSampleRate(sampleRate);
        m_drum.setSampleRate(sampleRate);
        m_hornMotor.setSampleRate(sampleRate);
        m_drumMotor.setSampleRate(sampleRate);
        m_level.setSampleRate(sampleRate);
        m_drumLevel.setSampleRate(sampleRate);
        reset();
    }

    /// 0: stop, 1: slow, 2: fast.
    void setSpeed(const float value) noexcept
    {
        const auto mode =
            value > 1.5f ? RotorMotor::Mode::Fast : (value > 0.5f ? RotorMotor::Mode::Slow : RotorMotor::Mode::Stop);
        m_hornMotor.setMode(mode);
        m_drumMotor.setMode(mode);
    }

    void setCrossover(const float hz) noexcept
    {
        m_split.setFrequency(hz);
    }

    void setRadius(const float metres) noexcept
    {
        m_horn.setRadius(metres);
    }

    void setHornDepth(const float depth) noexcept
    {
        m_horn.setDepth(depth);
    }

    void setDrumDepth(const float depth) noexcept
    {
        m_drum.setDepth(depth);
    }

    void setMicAngle(const float degrees) noexcept
    {
        m_horn.setMicAngle(degrees);
        m_drum.setMicAngle(degrees);
    }

    void setCrosstalk(const float crosstalk) noexcept
    {
        m_horn.setCrosstalk(crosstalk);
        m_drum.setCrosstalk(crosstalk);
    }

    /// 0 to 1: how far the horn's lowpass closes as it turns away from a mic (RotaryHorn::setAngleFilter).
    void setAngleFilter(const float amount) noexcept
    {
        m_horn.setAngleFilter(amount);
    }

    /// 0: off, above 0.5: on (RotaryHorn::setReflections).
    void setReflections(const float value) noexcept
    {
        m_horn.setReflections(value > 0.5f ? 1.f : 0.f);
    }

    /// The peak swing of the drum's delay in milliseconds (RotaryDrum::setDoppler).
    void setDoppler(const float milliseconds) noexcept
    {
        m_drum.setDoppler(milliseconds);
    }

    void setHornSlow(const float hz) noexcept
    {
        m_hornMotor.setSlowHz(hz);
    }

    void setHornFast(const float hz) noexcept
    {
        m_hornMotor.setFastHz(hz);
    }

    void setDrumSlow(const float hz) noexcept
    {
        m_drumMotor.setSlowHz(hz);
    }

    void setDrumFast(const float hz) noexcept
    {
        m_drumMotor.setFastHz(hz);
    }

    void setHornAccel(const float seconds) noexcept
    {
        m_hornMotor.setAccelSeconds(seconds);
    }

    void setHornBrake(const float seconds) noexcept
    {
        m_hornMotor.setBrakeSeconds(seconds);
    }

    void setDrumAccel(const float seconds) noexcept
    {
        m_drumMotor.setAccelSeconds(seconds);
    }

    void setDrumBrake(const float seconds) noexcept
    {
        m_drumMotor.setBrakeSeconds(seconds);
    }

    /// 0: linear ramps, 1: first-order lag (RotorMotor::setCurve).
    void setRampCurve(const float curve) noexcept
    {
        m_hornMotor.setCurve(curve);
        m_drumMotor.setCurve(curve);
    }

    void setSwitchDelay(const float seconds) noexcept
    {
        m_hornMotor.setSwitchDelaySeconds(seconds);
        m_drumMotor.setSwitchDelaySeconds(seconds);
    }

    /// 0: random, 1: aligned.
    void setStopMode(const float value) noexcept
    {
        m_hornMotor.setStopAligned(value > 0.5f);
        m_drumMotor.setStopAligned(value > 0.5f);
    }

    void setHornStopAngle(const float degrees) noexcept
    {
        m_hornMotor.setStopAngle(degrees / 360.f);
    }

    void setDrumStopAngle(const float degrees) noexcept
    {
        m_drumMotor.setStopAngle(degrees / 360.f);
    }

    void setLevel(const float db) noexcept
    {
        m_level.setTarget(gainOf(db));
    }

    /// The drum against the horn.
    void setDrumLevel(const float db) noexcept
    {
        m_drumLevel.setTarget(gainOf(db));
    }

    /// Clears the split, the delays and the filters, puts both rotors at the speed of the mode and snaps the levels.
    void reset() noexcept
    {
        m_level.snapTo(m_level.getTarget());
        m_drumLevel.snapTo(m_drumLevel.getTarget());
        m_split.reset();
        m_hornMotor.reset();
        m_drumMotor.reset();
        m_horn.reset();
        m_drum.reset();
    }

    void process(const float* const* in, float* const* out, const size_t numSamples) noexcept
    {
        for (size_t i = 0; i < numSamples; ++i)
        {
            const auto bands = m_split.step(in[0][i]);
            const auto horn = m_horn.step(bands.high, m_hornMotor.step());
            const auto drum = m_drum.step(bands.low, m_drumMotor.step());
            const float drumLevel = m_drumLevel.next();
            const float level = m_level.next();
            out[0][i] = level * (horn.left + drumLevel * drum.left);
            out[1][i] = level * (horn.right + drumLevel * drum.right);
        }
    }

  private:
    static float gainOf(const float db) noexcept
    {
        return db <= c_offDb ? 0.f : std::pow(10.f, std::min(db, c_maxDb) / 20.f);
    }

    LinkwitzRileySplit m_split;
    RotaryHorn m_horn;
    RotaryDrum m_drum;
    RotorMotor m_hornMotor;
    RotorMotor m_drumMotor;
    OnePoleSmoother m_level;
    OnePoleSmoother m_drumLevel;
};

}
