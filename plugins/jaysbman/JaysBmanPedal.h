#pragma once

#include <algorithm>
#include <array>
#include <cmath>
#include <cstddef>

#include "dsp/Filters/BassmanCabinet.h"
#include "dsp/Filters/BiquadCascade.h"
#include "dsp/Dynamics/Compressor.h"
#include "dsp/Filters/FenderToneStack.h"
#include "dsp/NonLinear/AtanDrive.h"
#include "dsp/Parameters/ParameterSmoothing.h"

namespace jp
{

/**
 * @brief A simple Fender Bassman 5F6-A for bass: compressor, tone stack, atan drive, 4x10 cabinet,
 * level.
 *
 * in -> compressor -> makeup -> tone stack (x c_toneStackMakeupDb) -> atan drive -> cabinet ->
 * level (x c_outputDb) -> out
 *
 * The compressor is a stage in front of the amp, as a bass player puts a compressor pedal (see
 * dsp/Dynamics/Compressor.h): threshold, ratio, attack and release, and a makeup gain behind it
 * that sets how hard the compressed signal hits the tone stack and the drive (it is not a second
 * level control). At ratio 1 and makeup 0 dB the stage is transparent bit for bit, and its
 * defaults are those. The amp's order is kept for the rest (the tone stack follows the preamp),
 * reduced to what is modelled. The
 * tone stack is the 5F6-A circuit with its own losses and with the amp's source (the cathode
 * follower) and load (the phase inverter's grid leak), see FenderToneStack.h; the fixed makeup
 * gain puts its maximum at bass, mid and treble 5 at 0 dB. The pots follow the amp: the bass pot
 * (1M) has an audio taper, the mid and treble pots are linear, so the knob travel is the
 * resistance fraction for those two. The gain knob sets the drive d = 10^(c_driveDbAtTen / 20 *
 * gain / 10) of y = atan(d x) / atan(d) (d from 1 at 0 to 63 at 10): small signals gain d /
 * atan(d), so turning up is louder and more compressed. The cabinet is the Jensen P10R fit with
 * the open-back highpass (dsp/Filters/BassmanCabinet.h). There is no highpass before the drive:
 * the tone stack already blocks DC and a corner at the lowest note changes the distortion by a
 * dB or two (documentation/JaysBman/README.md). c_outputDb makes the defaults (gain 3, level
 * 0 dB) about as loud as the dry input (a bass chord peaking at -12 dBFS). Not modelled: the
 * preamp tubes, the phase inverter and the power amp (no sag, no power-amp clipping), the amp's
 * bright channel and presence control.
 *
 * All knobs but attack and release are smoothed per sample (c_smoothingMs; attack and release are
 * coefficients of the level detector and take effect at once). The ratio is smoothed as its
 * reciprocal, in which the gain change in dB is linear: smoothed as the ratio itself, the first
 * samples of a move away from 1 changed the gain by 0.3 dB each (a click, measured). The tone stack is redesigned every
 * c_designInterval samples while its knobs move (the design factors a cubic; per sample it would
 * cost more than the audio), and its coefficients ramp linearly to each new design over the
 * interval (RampedBiquad: applied at once, a fast treble move clicked). The countdown runs per
 * sample, so the output does not depend on how the host splits the audio into blocks. Real-time
 * safe after construction.
 *
 * Setters take the plugin port values: bass, mid and treble 0 to 10, gain 0 to 10, level in dB,
 * threshold in dB, ratio 1 to 20, attack and release in ms, makeup in dB.
 */
class JaysBmanPedal
{
  public:
    static constexpr float c_smoothingMs{20.0f};
    static constexpr size_t c_designInterval{16};
    static constexpr float c_toneStackMakeupDb{5.1f};
    static constexpr float c_driveDbAtTen{36.0f};
    static constexpr float c_maxGain{10.0f};
    static constexpr float c_maxRatio{20.0f};
    static constexpr float c_outputDb{-3.6f};

    static constexpr float c_defaultBass{5.0f};
    static constexpr float c_defaultMid{5.0f};
    static constexpr float c_defaultTreble{5.0f};
    static constexpr float c_defaultGain{3.0f};
    static constexpr float c_defaultLevel{0.0f};
    static constexpr float c_defaultThreshold{0.0f};
    static constexpr float c_defaultRatio{1.0f};
    static constexpr float c_defaultAttack{20.0f};
    static constexpr float c_defaultRelease{100.0f};
    static constexpr float c_defaultMakeup{0.0f};

    JaysBmanPedal() noexcept
    {
        for (auto* smoother : smoothers())
        {
            smoother->setTimeMs(c_smoothingMs);
        }
        m_toneStack.setComponents(c_toneStackBassman5F6A);
        setSampleRate(48000.0f);
        setBass(c_defaultBass);
        setMid(c_defaultMid);
        setTreble(c_defaultTreble);
        setGain(c_defaultGain);
        setLevel(c_defaultLevel);
        setThreshold(c_defaultThreshold);
        setRatio(c_defaultRatio);
        setAttack(c_defaultAttack);
        setRelease(c_defaultRelease);
        setMakeup(c_defaultMakeup);
        reset();
    }

    void setSampleRate(const float sampleRate) noexcept
    {
        for (auto* smoother : smoothers())
        {
            smoother->setSampleRate(sampleRate);
        }
        m_compressor.setSampleRate(sampleRate);
        m_toneStack.setSampleRate(sampleRate);
        m_toneStack.setRampSamples(c_designInterval);
        designBassmanCabinet(m_cabinet, sampleRate);
        m_designedBass = -1.0f;
    }

    void setBass(const float value) noexcept
    {
        m_bass.setTarget(knob(value));
    }

    void setMid(const float value) noexcept
    {
        m_mid.setTarget(knob(value));
    }

    void setTreble(const float value) noexcept
    {
        m_treble.setTarget(knob(value));
    }

    void setGain(const float value) noexcept
    {
        m_gain.setTarget(gainTravel(value));
    }

    void setLevel(const float db) noexcept
    {
        m_level.setTarget(std::pow(10.0f, db / 20.0f));
    }

    void setThreshold(const float db) noexcept
    {
        m_threshold.setTarget(db);
    }

    void setRatio(const float ratio) noexcept
    {
        m_inverseRatio.setTarget(1.0f / std::clamp(ratio, 1.0f, c_maxRatio));
    }

    void setAttack(const float milliseconds) noexcept
    {
        m_compressor.setAttackMs(milliseconds);
    }

    void setRelease(const float milliseconds) noexcept
    {
        m_releaseMs = milliseconds;
        m_compressor.setReleaseMs(milliseconds);
    }

    /// Seconds after which a silent input and output leave nothing the output would show later
    /// (dsp/Analysis/SilenceGate.h): the gain error of a compressor that stops with up to 57 dB of reduction falls by
    /// 12 dB per release time (measured, documentation/SilenceGate), so c_silenceReleases release times leave it 80 dB
    /// below the loudest output; never less than c_silenceFloorSeconds.
    [[nodiscard]] float silenceTail() const noexcept
    {
        return c_silenceFloorSeconds + c_silenceReleases * m_releaseMs * 0.001f;
    }

    void setMakeup(const float db) noexcept
    {
        m_compressorMakeup.setTarget(std::pow(10.0f, db / 20.0f));
    }

    /// Snaps the smoothed knobs to their targets, designs the filters for them and clears the
    /// filter states.
    void reset() noexcept
    {
        for (auto* smoother : smoothers())
        {
            smoother->snapTo(smoother->getTarget());
        }
        design();
        updateDrive(m_gain.getCurrent());
        m_compressor.setThresholdDb(m_threshold.getCurrent());
        m_compressor.setRatio(1.0f / m_inverseRatio.getCurrent());
        m_compressor.reset();
        m_toneStack.reset();
        m_cabinet.reset();
        m_countdown = c_designInterval;
    }

    void process(const float* in, float* out, const size_t numSamples) noexcept
    {
        for (size_t i = 0; i < numSamples; ++i)
        {
            out[i] = processSample(in[i]);
        }
    }

    /// Drive d of the atan stage for a gain knob value (0 to 10).
    [[nodiscard]] static float driveForGain(const float gain) noexcept
    {
        return driveForTravel(gainTravel(gain));
    }

    /// The pot fractions of the tone stack for knob travels in [0, 1]: bass audio taper, mid and
    /// treble linear (the 5F6-A's pots).
    [[nodiscard]] static double bassFraction(const double travel) noexcept
    {
        return audioTaper(travel);
    }

    [[nodiscard]] const Compressor& getCompressor() const noexcept
    {
        return m_compressor;
    }

    [[nodiscard]] const FenderToneStack& getToneStack() const noexcept
    {
        return m_toneStack;
    }

    [[nodiscard]] const AtanDrive& getDrive() const noexcept
    {
        return m_drive;
    }

    [[nodiscard]] const BiquadCascade<c_bassmanCabinetSections>& getCabinet() const noexcept
    {
        return m_cabinet;
    }

  private:
    static constexpr float c_silenceFloorSeconds{0.1f};
    static constexpr float c_silenceReleases{9.0f};
    /// Gain knob value 0 to 10 as travel 0 to 1.
    [[nodiscard]] static float gainTravel(const float value) noexcept
    {
        return std::clamp(value, 0.0f, c_maxGain) / 10.0f;
    }

    /// Knob value 0 to 10 as travel 0 to 1.
    [[nodiscard]] static float knob(const float value) noexcept
    {
        return std::clamp(value, 0.0f, 10.0f) / 10.0f;
    }

    [[nodiscard]] static float driveForTravel(const float travel) noexcept
    {
        return std::pow(10.0f, c_driveDbAtTen / 20.0f * travel);
    }

    void updateDrive(const float gain) noexcept
    {
        if (gain != m_drivenGain)
        {
            m_drive.setDrive(driveForTravel(gain));
            m_drivenGain = gain;
        }
    }

    [[nodiscard]] std::array<OnePoleSmoother*, 8> smoothers() noexcept
    {
        return {&m_bass, &m_mid, &m_treble, &m_gain, &m_level, &m_threshold, &m_inverseRatio, &m_compressorMakeup};
    }

    void design() noexcept
    {
        const float bass = m_bass.getCurrent();
        const float mid = m_mid.getCurrent();
        const float treble = m_treble.getCurrent();
        if (bass != m_designedBass || mid != m_designedMid || treble != m_designedTreble)
        {
            m_toneStack.setPotFractions(bassFraction(static_cast<double>(bass)), static_cast<double>(mid),
                                        static_cast<double>(treble));
            m_designedBass = bass;
            m_designedMid = mid;
            m_designedTreble = treble;
        }
    }

    [[nodiscard]] float processSample(const float in) noexcept
    {
        // advanced per sample, read by design() every c_designInterval samples
        static_cast<void>(m_bass.next());
        static_cast<void>(m_mid.next());
        static_cast<void>(m_treble.next());
        const float gain = m_gain.next();
        if (--m_countdown == 0)
        {
            m_countdown = c_designInterval;
            design();
        }
        updateDrive(gain);
        m_compressor.setThresholdDb(m_threshold.next());
        m_compressor.setRatio(1.0f / m_inverseRatio.next());
        const float compressed = m_compressor.process(in) * m_compressorMakeup.next();
        const float driven = m_drive.process(m_toneStack.process(compressed) * m_makeup);
        return m_cabinet.process(driven) * m_level.next() * m_outputGain;
    }

    const float m_makeup{std::pow(10.0f, c_toneStackMakeupDb / 20.0f)};
    const float m_outputGain{std::pow(10.0f, c_outputDb / 20.0f)};

    OnePoleSmoother m_bass;
    OnePoleSmoother m_mid;
    OnePoleSmoother m_treble;
    OnePoleSmoother m_gain;
    OnePoleSmoother m_level;
    OnePoleSmoother m_threshold;
    OnePoleSmoother m_inverseRatio;
    OnePoleSmoother m_compressorMakeup;

    Compressor m_compressor;
    float m_releaseMs{c_defaultRelease};
    FenderToneStack m_toneStack;
    AtanDrive m_drive;
    BiquadCascade<c_bassmanCabinetSections> m_cabinet;

    size_t m_countdown{c_designInterval};
    float m_designedBass{-1.0f};
    float m_designedMid{-1.0f};
    float m_designedTreble{-1.0f};
    float m_drivenGain{-1.0f};
};

}
