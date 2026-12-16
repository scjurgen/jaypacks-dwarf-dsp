#pragma once

#include <array>
#include <cstddef>

#include "dsp/Filters/FenderToneStack.h"
#include "dsp/Filters/VolumeBright.h"
#include "dsp/NonLinear/TriodeStage.h"
#include "dsp/Parameters/ParameterSmoothing.h"
#include "plugins/twinparts/TwinCircuit.h"

namespace jp
{

/**
 * @brief The preamp of a Twin Reverb (AB763, vibrato channel): V2A, tone stack, volume pot with the bright cap,
 * V2B; from the input jack's volts to V2B's plate swing in volts.
 *
 * V2A drives the tone stack as a Thevenin source (its plate output resistance; the 1M volume pot as the stack's
 * load), V2B hangs on the wiper; the stages are TriodeStage with their grid current and cathode memory. The gain
 * knob is the volume pot from the amp's 1.5 (Gain 0) to 10 with the audio taper, and up to 1.5 times harder at 11;
 * it also steers the bright cap. Bass, mid, treble, gain and bright are smoothed per sample (c_smoothingMs); the
 * tone stack and the bright cap are redesigned every c_designInterval samples while their knobs move and ramp to
 * each design, the volume taper is applied per sample; the countdown runs per sample, so the output does not depend
 * on the host's block size. The constructor and setSampleRate() at a new rate build the stage tables (allocates);
 * the setters and process() are real-time safe.
 */
class TwinPreampBlock
{
  public:
    static constexpr float c_defaultBass{5.0f};
    static constexpr float c_defaultMid{5.0f};
    static constexpr float c_defaultTreble{5.0f};
    static constexpr float c_defaultGain{3.0f};
    static constexpr float c_defaultBright{0.0f};

    struct Stages
    {
        TriodeStage v2a;
        TriodeStage v2b;
    };

    TwinPreampBlock()
        : m_stages{TriodeStage{TwinCircuit::v2aCircuit(), TwinCircuit::c_buildRate},
                   TriodeStage{TwinCircuit::v2bCircuit(), TwinCircuit::c_buildRate}}
    {
        for (auto* smoother : smoothers())
        {
            smoother->setTimeMs(TwinCircuit::c_smoothingMs);
        }
        ToneStackComponents stack = c_toneStackTwinReverbAB763;
        stack.rSource = TwinCircuit::plateOutputResistance(TwinCircuit::v2aCircuit().stage);
        stack.rLoad = TwinCircuit::c_volumePot;
        m_toneStack.setComponents(stack);
        setSampleRate(TwinCircuit::c_buildRate);
        setBass(c_defaultBass);
        setMid(c_defaultMid);
        setTreble(c_defaultTreble);
        setGain(c_defaultGain);
        setBright(c_defaultBright);
        reset();
    }

    /// Rebuilds the stage tables when the rate is new (allocates); the filters always.
    void setSampleRate(const float sampleRate)
    {
        for (auto* smoother : smoothers())
        {
            smoother->setSampleRate(sampleRate);
        }
        if (sampleRate != m_stageRate)
        {
            m_stages.v2a.setSampleRate(sampleRate);
            m_stages.v2b.setSampleRate(sampleRate);
            m_stageRate = sampleRate;
        }
        m_toneStack.setSampleRate(sampleRate);
        m_toneStack.setRampSamples(TwinCircuit::c_designInterval);
        m_bright.setSampleRate(sampleRate);
        m_bright.setRampSamples(TwinCircuit::c_designInterval);
        m_designedBass = -1.0f;
        m_designedGain = -1.0f;
    }

    /// 0 to 10.
    void setBass(const float value) noexcept
    {
        m_bass.setTarget(TwinCircuit::knob(value));
    }

    /// 0 to 10.
    void setMid(const float value) noexcept
    {
        m_mid.setTarget(TwinCircuit::knob(value));
    }

    /// 0 to 10.
    void setTreble(const float value) noexcept
    {
        m_treble.setTarget(TwinCircuit::knob(value));
    }

    /// 0 to 11.
    void setGain(const float value) noexcept
    {
        m_gain.setTarget(TwinCircuit::gainTravel(value));
    }

    /// 0 or 1.
    void setBright(const float toggle) noexcept
    {
        m_brightAmount.setTarget(toggle >= 0.5f ? 1.0f : 0.0f);
    }

    /// Snaps the smoothed knobs to their targets, designs the filters for them and puts the stages at rest.
    void reset() noexcept
    {
        for (auto* smoother : smoothers())
        {
            smoother->snapTo(smoother->getTarget());
        }
        design();
        m_bright.setAmount(m_brightAmount.getCurrent());
        m_toneStack.reset();
        m_bright.reset();
        m_stages.v2a.reset();
        m_stages.v2b.reset();
        m_countdown = TwinCircuit::c_designInterval;
    }

    /// V2B's plate swing in volts for the input jack's volts.
    [[nodiscard]] float process(const float volts) noexcept
    {
        // advanced per sample, read by design() every c_designInterval samples
        static_cast<void>(m_bass.next());
        static_cast<void>(m_mid.next());
        static_cast<void>(m_treble.next());
        const float gain = m_gain.next();
        if (--m_countdown == 0)
        {
            m_countdown = TwinCircuit::c_designInterval;
            design();
        }
        m_bright.setAmount(m_brightAmount.next());
        const float v2a = m_stages.v2a.process(volts);
        const float wiper = m_bright.process(m_toneStack.process(v2a)) * TwinCircuit::volumeForTravel(gain);
        return m_stages.v2b.process(wiper);
    }

    [[nodiscard]] const FenderToneStack& getToneStack() const noexcept
    {
        return m_toneStack;
    }

    [[nodiscard]] const VolumeBright& getBright() const noexcept
    {
        return m_bright;
    }

    [[nodiscard]] const Stages& getStages() const noexcept
    {
        return m_stages;
    }

  private:
    [[nodiscard]] std::array<OnePoleSmoother*, 5> smoothers() noexcept
    {
        return {&m_bass, &m_mid, &m_treble, &m_gain, &m_brightAmount};
    }

    void design() noexcept
    {
        const float bass = m_bass.getCurrent();
        const float mid = m_mid.getCurrent();
        const float treble = m_treble.getCurrent();
        if (bass != m_designedBass || mid != m_designedMid || treble != m_designedTreble)
        {
            m_toneStack.setControls(static_cast<double>(bass), static_cast<double>(mid), static_cast<double>(treble));
            m_designedBass = bass;
            m_designedMid = mid;
            m_designedTreble = treble;
        }
        const float gain = m_gain.getCurrent();
        if (gain != m_designedGain)
        {
            m_bright.setVolume(static_cast<double>(TwinCircuit::potForTravel(gain)));
            m_designedGain = gain;
        }
    }

    OnePoleSmoother m_bass;
    OnePoleSmoother m_mid;
    OnePoleSmoother m_treble;
    OnePoleSmoother m_gain;
    OnePoleSmoother m_brightAmount;

    Stages m_stages;
    FenderToneStack m_toneStack;
    VolumeBright m_bright;

    float m_stageRate{TwinCircuit::c_buildRate};
    size_t m_countdown{TwinCircuit::c_designInterval};
    float m_designedBass{-1.0f};
    float m_designedMid{-1.0f};
    float m_designedTreble{-1.0f};
    float m_designedGain{-1.0f};
};

}
