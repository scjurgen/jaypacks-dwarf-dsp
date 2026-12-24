#pragma once

#include <algorithm>
#include <array>
#include <cmath>
#include <cstddef>

#include "dsp/Diffuser/SchroederAllpass.h"
#include "dsp/Filters/Biquad.h"
#include "dsp/Filters/BiquadCascade.h"
#include "dsp/Filters/HalfbandFir.h"
#include "dsp/Filters/OnePoleHighpass.h"
#include "dsp/Filters/OnePoleLowpass.h"
#include "dsp/Filters/RampedBiquad.h"
#include "dsp/NonLinear/TriodeStage.h"
#include "dsp/Parameters/ParameterSmoothing.h"
#include "dsp/Reverbs/SpringReverb.h"
#include "plugins/twinparts/TwinCircuit.h"

namespace jp
{

/**
 * @brief The reverb of a Twin Reverb (AB763) from V2B's plate to V4B's grid node, with a tone control and settings
 * beyond the real tank: dwell, 500 pF into the 12AT7 driver, transformer, input diffuser, spring tank, 12AX7
 * recovery, 3 nF into the Reverb pot, tone, and the sum with the dry signal.
 *
 * In and out are volts of V2B's plate: the output is what V4B's grid sees, dry + c_returnWeight x wet (the dry
 * source through 3.3M, the wiper through 470k), so Reverb 0 passes the input exactly; processOutputs() also returns
 * the wet alone before the Reverb pot (c_returnWeight x the return, what Reverb 10 adds). Circuit, tank gain, diffuser
 * and reverb quality as in JaysTwinPedal: High runs diffuser and tank at the host rate, Econ at half the rate
 * between a half-band decimator and interpolator (21 samples of delay at 48 kHz) with half the sections, Off skips
 * the wet path. No kick.
 *
 * Tone is not a circuit of the amp: two RBJ shelves (Audio EQ cookbook, Q 1 / sqrt(2)) between the return's
 * highpass and the Reverb pot, inside the wet band (401 Hz highpass of the return, 4.3 kHz fC of the tank). At 5
 * both are at 0 dB and skipped once their ramps have ended, so the wet path is exactly the amp's (a cookbook shelf
 * at 0 dB designs to b = a, but with fused multiply-adds its state keeps a rounding residue); towards 0 the high shelf
 * at c_toneHighHz falls linearly in dB to -c_toneCutDb, towards 10 the low shelf at c_toneLowHz. Length scales every
 * spring's round trip (-50 to +100 %; a stereo pair of tanks at -3 and +3 % returns uncorrelated tails from the same
 * input); Decay and Dwell reach beyond the long Fender tank.
 *
 * Reverb In off takes the signal from the driver: nothing new reaches the tank, what is in it rings out, and the dry
 * signal stays.
 *
 * Dwell, Reverb In, Reverb and Tone are smoothed per sample (c_smoothingMs), the shelves redesigned every
 * c_designInterval samples while Tone moves and ramped to each design. Spring type, Length, Decay and quality are
 * settings: a new spring type or Length clears the tank and the diffuser, a new quality the whole wet path (the tail
 * stops). The constructor and setSampleRate() at a new rate build the tables and tanks (allocates); the setters and
 * process() are real-time safe.
 */
class TwinSpringTankBlock
{
  public:
    static constexpr float c_minDecay{0.5f};
    static constexpr float c_maxDecay{10.0f};
    static constexpr float c_minDwellDb{-24.0f};
    static constexpr float c_maxDwellDb{24.0f};
    static constexpr float c_minLengthPercent{-50.0f};
    static constexpr float c_maxLengthPercent{100.0f};
    /// Longest round trip: the longer spring (x 1.07) of a tank stretched by c_maxLengthPercent, with a margin.
    static constexpr float c_maxRoundTripSeconds{0.13f};
    static constexpr float c_toneCentre{5.0f};
    static constexpr float c_toneCutDb{12.0f};
    /// Shelf corners, chosen inside the wet band (to be confirmed by listening).
    static constexpr float c_toneHighHz{2000.0f};
    static constexpr float c_toneLowHz{500.0f};
    static constexpr float c_toneQ{0.70710678f};
    static constexpr float c_defaultDwell{0.0f};
    static constexpr float c_defaultTone{c_toneCentre};
    static constexpr float c_defaultReverb{2.0f};
    static constexpr float c_defaultReverbIn{1.0f};
    static constexpr float c_defaultSpring{0.0f};
    static constexpr float c_defaultLength{0.0f};
    static constexpr float c_defaultDecay{3.4f};
    static constexpr float c_defaultQuality{2.0f};

    using ReverbQuality = TwinCircuit::ReverbQuality;

    struct Stages
    {
        TriodeStage driver;
        TriodeStage recovery;
    };

    TwinSpringTankBlock()
        : m_stages{TriodeStage{TwinCircuit::driverCircuit(), TwinCircuit::c_buildRate},
                   TriodeStage{TwinCircuit::recoveryCircuit(), TwinCircuit::c_buildRate}}
        , m_spring{TwinCircuit::c_buildRate, c_springLimits}
        , m_diffuser{makeDiffuser(TwinCircuit::c_buildRate)}
        , m_econSpring{0.5f * TwinCircuit::c_buildRate, c_econSpringLimits}
        , m_econDiffuser{makeDiffuser(0.5f * TwinCircuit::c_buildRate)}
        , m_decimator{designHalfband<TwinCircuit::c_halfbandTaps>(TwinCircuit::c_halfbandAttenuationDb)}
        , m_interpolator{designHalfband<TwinCircuit::c_halfbandTaps>(TwinCircuit::c_halfbandAttenuationDb)}
    {
        for (auto* smoother : smoothers())
        {
            smoother->setTimeMs(TwinCircuit::c_smoothingMs);
        }
        m_returnHighpassHz = static_cast<float>(
            1.0 /
            (2.0 * 3.14159265358979323846 *
             (TwinCircuit::plateOutputResistance(TwinCircuit::recoveryCircuit().stage) + TwinCircuit::c_reverbPot) *
             TwinCircuit::c_returnCap));
        m_econTrim = std::pow(10.0f, TwinCircuit::c_econTrimDb / 20.0f);
        m_spring.setTank(TwinCircuit::springType(m_springType, TwinCircuit::c_highSections, m_roundTripScale));
        m_spring.setDecay(TwinCircuit::springDecay(m_decaySeconds));
        m_econSpring.setTank(TwinCircuit::springType(m_springType, TwinCircuit::c_econSections, m_roundTripScale));
        m_econSpring.setDecay(TwinCircuit::springDecay(m_decaySeconds));
        setSampleRate(TwinCircuit::c_buildRate);
        setDwell(c_defaultDwell);
        setTone(c_defaultTone);
        setReverb(c_defaultReverb);
        setReverbIn(c_defaultReverbIn);
        reset();
    }

    /// Rebuilds the stage tables, tanks and diffusers when the rate is new (allocates); the filters always.
    void setSampleRate(const float sampleRate)
    {
        for (auto* smoother : smoothers())
        {
            smoother->setSampleRate(sampleRate);
        }
        if (sampleRate != m_stageRate)
        {
            m_stages.driver.setSampleRate(sampleRate);
            m_stages.recovery.setSampleRate(sampleRate);
            m_spring = SpringReverb{sampleRate, c_springLimits};
            m_spring.setTank(TwinCircuit::springType(m_springType, TwinCircuit::c_highSections, m_roundTripScale));
            m_spring.setDecay(TwinCircuit::springDecay(m_decaySeconds));
            m_diffuser = makeDiffuser(sampleRate);
            m_econSpring = SpringReverb{0.5f * sampleRate, c_econSpringLimits};
            m_econSpring.setTank(TwinCircuit::springType(m_springType, TwinCircuit::c_econSections, m_roundTripScale));
            m_econSpring.setDecay(TwinCircuit::springDecay(m_decaySeconds));
            m_econDiffuser = makeDiffuser(0.5f * sampleRate);
            m_stageRate = sampleRate;
        }
        m_returnHighpass.setPole(onePoleLowpassPole(m_returnHighpassHz, sampleRate));
        m_highShelf.setRampSamples(TwinCircuit::c_designInterval);
        m_lowShelf.setRampSamples(TwinCircuit::c_designInterval);
        m_designedTone = -1.0f;
    }

    /// Send level into the driver in dB (0 = the amp).
    void setDwell(const float db) noexcept
    {
        m_dwell.setTarget(std::pow(10.0f, std::clamp(db, c_minDwellDb, c_maxDwellDb) / 20.0f));
    }

    /// 0 or 1: whether the signal reaches the driver.
    void setReverbIn(const float value) noexcept
    {
        m_reverbIn.setTarget(value >= 0.5f ? 1.0f : 0.0f);
    }

    /// 0 to 10, 5 neutral.
    void setTone(const float value) noexcept
    {
        m_tone.setTarget(std::clamp(value, 0.0f, 10.0f));
    }

    /// The 100k linear Reverb pot: knob / 10 is the wiper's share.
    void setReverb(const float value) noexcept
    {
        m_reverb.setTarget(TwinCircuit::knob(value));
    }

    /// Spring type 0 to 2 (two, three, one spring); a new type clears the tank and the diffuser.
    void setSpring(const float value) noexcept
    {
        const size_t type = TwinCircuit::choice(value, TwinCircuit::c_springTypes);
        if (type != m_springType)
        {
            m_springType = type;
            applyTank();
        }
    }

    /// Change of every spring's round trip in percent; a new length clears the tank and the diffuser.
    void setLength(const float percent) noexcept
    {
        const float scale = 1.0f + std::clamp(percent, c_minLengthPercent, c_maxLengthPercent) / 100.0f;
        if (scale != m_roundTripScale)
        {
            m_roundTripScale = scale;
            applyTank();
        }
    }

    /// T60 of the tank at low frequencies in seconds.
    void setDecay(const float seconds) noexcept
    {
        const float clamped = std::clamp(seconds, c_minDecay, c_maxDecay);
        if (clamped != m_decaySeconds)
        {
            m_decaySeconds = clamped;
            m_spring.setDecay(TwinCircuit::springDecay(clamped));
            m_econSpring.setDecay(TwinCircuit::springDecay(clamped));
        }
    }

    /// Reverb quality 0 to 2 (off, econ, high). A change clears the whole wet path.
    void setQuality(const float value) noexcept
    {
        const auto quality = static_cast<ReverbQuality>(TwinCircuit::choice(value, TwinCircuit::c_reverbQualities));
        if (quality != m_quality)
        {
            m_quality = quality;
            resetWet();
        }
    }

    /// Snaps the smoothed knobs to their targets, designs the shelves for them and puts the wet path at rest.
    void reset() noexcept
    {
        for (auto* smoother : smoothers())
        {
            smoother->snapTo(smoother->getTarget());
        }
        design();
        m_highShelf.snapToTarget();
        m_lowShelf.snapToTarget();
        resetWet();
        m_countdown = TwinCircuit::c_designInterval;
    }

    /// V4B's grid node (out) and the wet alone at full Reverb (wet = c_returnWeight x the return after Tone, what
    /// Reverb 10 adds to out), in volts of V2B's plate.
    struct Outputs
    {
        float out;
        float wet;
    };

    /// V4B's grid node, in volts of V2B's plate, for V2B's plate swing.
    [[nodiscard]] float process(const float plate) noexcept
    {
        return processOutputs(plate).out;
    }

    /// process() and the wet before the Reverb knob, for V2B's plate swing.
    [[nodiscard]] Outputs processOutputs(const float plate) noexcept
    {
        static_cast<void>(m_tone.next());
        if (--m_countdown == 0)
        {
            m_countdown = TwinCircuit::c_designInterval;
            design();
        }
        const float dwell = m_dwell.next() * m_reverbIn.next();
        const float reverb = m_reverb.next();
        float back = 0.0f;
        if (m_quality != ReverbQuality::Off)
        {
            const float driver = m_stages.driver.process(plate * dwell);
            const float returned = tank(driver * TwinCircuit::c_turnsRatio * TwinCircuit::c_tankGain);
            back = m_returnHighpass.process(m_stages.recovery.process(returned));
            if (!toneBypassed())
            {
                back = m_highShelf.process(m_lowShelf.process(back));
            }
        }
        const float wet = back * reverb;
        return {plate + TwinCircuit::c_returnWeight * wet, TwinCircuit::c_returnWeight * back};
    }

    /// Gains of the high and the low shelf in dB for a tone value (0 to 10).
    [[nodiscard]] static std::array<float, 2> toneShelvesDb(const float tone) noexcept
    {
        const float t = std::clamp(tone, 0.0f, 10.0f);
        const float high = t < c_toneCentre ? -c_toneCutDb * (c_toneCentre - t) / c_toneCentre : 0.0f;
        const float low = t > c_toneCentre ? -c_toneCutDb * (t - c_toneCentre) / (10.0f - c_toneCentre) : 0.0f;
        return {high, low};
    }

    [[nodiscard]] ReverbQuality getQuality() const noexcept
    {
        return m_quality;
    }

    [[nodiscard]] const Stages& getStages() const noexcept
    {
        return m_stages;
    }

    /// The tank of High, at the host rate.
    [[nodiscard]] const SpringReverb& getSpring() const noexcept
    {
        return m_spring;
    }

    /// The tank of Econ, at half the host rate.
    [[nodiscard]] const SpringReverb& getEconSpring() const noexcept
    {
        return m_econSpring;
    }

    [[nodiscard]] float getReturnHighpassHz() const noexcept
    {
        return m_returnHighpassHz;
    }

    [[nodiscard]] const RampedBiquad& getHighShelf() const noexcept
    {
        return m_highShelf;
    }

    [[nodiscard]] const RampedBiquad& getLowShelf() const noexcept
    {
        return m_lowShelf;
    }

  private:
    static constexpr SpringReverb::Limits c_springLimits{c_maxRoundTripSeconds, 4000.0f, TwinCircuit::c_highSections,
                                                         0};
    static constexpr SpringReverb::Limits c_econSpringLimits{c_maxRoundTripSeconds, 4000.0f,
                                                             TwinCircuit::c_econSections, 0};
    /// Longest diffuser stage at 48 kHz with a margin (1223 samples); the buffers scale with the rate.
    static constexpr size_t c_diffuserMax48kHz{1280};
    using DiffuserStage = SchroederAllPassSoftTransition<c_diffuserMax48kHz, 16>;
    using Diffuser = std::array<DiffuserStage, TwinCircuit::c_diffuserStages>;

    /// Allocates the stage buffers.
    [[nodiscard]] static Diffuser makeDiffuser(const float sampleRate)
    {
        Diffuser diffuser{DiffuserStage{sampleRate}, DiffuserStage{sampleRate}, DiffuserStage{sampleRate},
                          DiffuserStage{sampleRate}};
        for (size_t i = 0; i < TwinCircuit::c_diffuserStages; ++i)
        {
            diffuser[i].setSize(TwinCircuit::diffuserLength(i, sampleRate), true);
            diffuser[i].setGain(TwinCircuit::c_diffuserGains[i]);
        }
        return diffuser;
    }

    [[nodiscard]] static float diffuse(Diffuser& diffuser, const float in) noexcept
    {
        float x = in;
        for (auto& stage : diffuser)
        {
            x = stage.step(x);
        }
        return x;
    }

    void clearDiffuser() noexcept
    {
        for (auto& stage : m_diffuser)
        {
            stage.clear();
        }
        for (auto& stage : m_econDiffuser)
        {
            stage.clear();
        }
    }

    /// Both tanks for the spring type and length (clears them), and the diffusers.
    void applyTank() noexcept
    {
        m_spring.setTank(TwinCircuit::springType(m_springType, TwinCircuit::c_highSections, m_roundTripScale));
        m_econSpring.setTank(TwinCircuit::springType(m_springType, TwinCircuit::c_econSections, m_roundTripScale));
        clearDiffuser();
    }

    /// Puts the wet path at rest: driver, diffusers, both tanks, the half-band pair, recovery, return, shelves.
    void resetWet() noexcept
    {
        m_stages.driver.reset();
        clearDiffuser();
        m_spring.reset();
        m_econSpring.reset();
        m_decimator.reset();
        m_interpolator.reset();
        m_econHeld = 0.0f;
        m_econNext = 0.0f;
        m_econOdd = false;
        m_stages.recovery.reset();
        m_returnHighpass.reset();
        m_highShelf.reset();
        m_lowShelf.reset();
    }

    /// The tank's output for its input at the host rate. Econ decimates every second sample, runs the tank once and
    /// hands out the two interpolated samples in turn.
    [[nodiscard]] float tank(const float send) noexcept
    {
        if (m_quality == ReverbQuality::High)
        {
            return m_spring.process(diffuse(m_diffuser, send));
        }
        if (!m_econOdd)
        {
            m_econOdd = true;
            m_econHeld = send;
            return m_econNext;
        }
        m_econOdd = false;
        const float low = m_decimator.process(m_econHeld, send);
        const float out = m_econTrim * m_econSpring.process(diffuse(m_econDiffuser, low));
        float first = 0.0f;
        m_interpolator.process(out, first, m_econNext);
        return first;
    }

    /// True while Tone rests at the centre and the shelves have ramped to 0 dB: they are skipped (and cleared once,
    /// so they start from rest when Tone moves again).
    [[nodiscard]] bool toneBypassed() noexcept
    {
        const bool bypassed = m_designedTone == c_toneCentre && !m_highShelf.isRamping() && !m_lowShelf.isRamping();
        if (bypassed && !m_toneBypassed)
        {
            m_highShelf.reset();
            m_lowShelf.reset();
        }
        m_toneBypassed = bypassed;
        return bypassed;
    }

    void design() noexcept
    {
        const float tone = m_tone.getCurrent();
        if (tone != m_designedTone)
        {
            const std::array<float, 2> db = toneShelvesDb(tone);
            m_highShelf.setTarget(designBiquad({BiquadFilterType::HiShelf, c_toneHighHz, c_toneQ, db[0]}, m_stageRate));
            m_lowShelf.setTarget(designBiquad({BiquadFilterType::LoShelf, c_toneLowHz, c_toneQ, db[1]}, m_stageRate));
            m_designedTone = tone;
        }
    }

    [[nodiscard]] std::array<OnePoleSmoother*, 4> smoothers() noexcept
    {
        return {&m_dwell, &m_tone, &m_reverb, &m_reverbIn};
    }

    OnePoleSmoother m_dwell;
    OnePoleSmoother m_tone;
    OnePoleSmoother m_reverb;
    OnePoleSmoother m_reverbIn;

    Stages m_stages;
    OnePoleHighpass m_returnHighpass;
    RampedBiquad m_highShelf;
    RampedBiquad m_lowShelf;
    SpringReverb m_spring;
    Diffuser m_diffuser;
    SpringReverb m_econSpring;
    Diffuser m_econDiffuser;
    HalfbandDecimator<TwinCircuit::c_halfbandTaps> m_decimator;
    HalfbandInterpolator<TwinCircuit::c_halfbandTaps> m_interpolator;

    float m_stageRate{TwinCircuit::c_buildRate};
    float m_returnHighpassHz{400.0f};
    float m_roundTripScale{1.0f};
    float m_decaySeconds{c_defaultDecay};
    size_t m_springType{static_cast<size_t>(c_defaultSpring)};
    ReverbQuality m_quality{static_cast<ReverbQuality>(static_cast<size_t>(c_defaultQuality))};
    float m_econTrim{1.0f};
    float m_econHeld{0.0f};
    float m_econNext{0.0f};
    bool m_econOdd{false};
    size_t m_countdown{TwinCircuit::c_designInterval};
    float m_designedTone{-1.0f};
    bool m_toneBypassed{false};
};

}
