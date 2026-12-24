#pragma once

#include <algorithm>
#include <array>
#include <cmath>
#include <cstddef>

#include "dsp/Diffuser/SchroederAllpass.h"
#include "dsp/Filters/BiquadCascade.h"
#include "dsp/Filters/FenderToneStack.h"
#include "dsp/Filters/HalfbandFir.h"
#include "dsp/Filters/OnePoleHighpass.h"
#include "dsp/Filters/OnePoleLowpass.h"
#include "dsp/Filters/TwinCabinet.h"
#include "dsp/Filters/VolumeBright.h"
#include "dsp/Generators/TankKick.h"
#include "dsp/NonLinear/KorenTube.h"
#include "dsp/NonLinear/PushPullPowerStage.h"
#include "dsp/NonLinear/TriodeStage.h"
#include "dsp/Parameters/ParameterSmoothing.h"
#include "dsp/Reverbs/SpringReverb.h"

namespace jp
{

/**
 * @brief A Fender Twin Reverb (AB763, vibrato channel) for guitar: its tube stages with their dynamics, tone
 * stack, bright cap, spring reverb, 2x12 cabinet, level.
 *
 * in (x c_inputVolts) -> V2A -> tone stack -> volume pot + bright -> V2B -> dry mix -> V4B -> channel mix, 1 nF
 *    into the phase inverter -> phase inverter + 4 x 6L6GC with feedback -> cabinet -> level (x c_outputDb) -> out
 * V2B -> dwell -> 500 pF -> V3 driver -> transformer -> diffuser -> spring tank -> V4A recovery -> 3 nF -> Reverb
 *    pot -> 470k -> V4B's grid, summed with the dry mix
 *
 * Everything between input and cabinet is in volts, with the component values of the AB763 (step 1 of the Jays
 * Twin overdrive plan, documentation/JaysTwin/README.md). The triodes are TriodeStage (Koren's 12AX7 on its load
 * line, grid current, cathode bypass), the power section PushPullPowerStage (12AT7 long-tailed pair, power grids
 * that take a bias shift from grid current, push-pull 6L6GC, the 820 / 47 ohm feedback solved per sample), so
 * the drive depends on what came before: loud peaks bias the power tubes colder and the sound recovers over tens
 * of ms. V2A is DC-coupled (the guitar's 1M at the jack, 68k stopper) and drives the tone stack as a Thevenin
 * source (its plate on the 100k load line, the stack with the plate's output resistance and the 1M volume pot as
 * load), so the stack has its real loss and no makeup. V2B hangs on the pot's wiper with no coupling cap (grid
 * current through the wiper's resistance at volume 7, no bias shift); V4B gets the 3.3M dry path into
 * 220k || 470k (Reverb at 0) with 22 nF; the channel mix halves the signal and the 1 nF into the inverter's 1M
 * makes a highpass. The reverb send (Robinette's layout and "How the AB763 Deluxe Reverb works"): V2B's 22 nF
 * and the 500 pF in series into V3's 1M, V3 a 12AT7 with both halves in parallel (one half modelled with the
 * shared 2.2k cathode and twice the 25k primary of the 125A20B as load, plate at B, 458 V; the primary's DC
 * resistance is not published and neglected), the transformer's 25k:8 ohm turns ratio; no core saturation and no
 * coil inductance (no model with known values for either). The tank is SpringReverb (springType(): the
 * Leem Pro KA-1210 spring of Gamper et al. and its spread, main series only); its output volts per volt on the
 * secondary, c_tankGain, is not published either: it sets the wet level (see c_tankGain). In front of the tank
 * sit four Schroeder allpasses with Dattorro's input diffuser values (lengths doubled): not part of the circuit, a
 * choice by listening. Every echo of the tank comes back after a round trip of the spring (56 and 60 ms), and
 * on short damped notes the clean onset of each one was heard as a fast repeat (the author, 2026-12-03); the
 * diffuser spreads the onset over its 61 ms, so the repeats lose their edge (the envelope's periodicity at the
 * echo period of a click falls from 0.35 to 0.06, documentation/JaysTwin, "Spring reverb"). A kick (TankKick, a
 * few half-sine jolts) is added at the tank's input after the diffuser: the springs are pushed by the moving frame,
 * not through the drive coil, and far harder than it: a full jolt is c_kickOverDrive times the driver's largest
 * swing. The crash then takes the wet path, so Reverb 0 silences it. The recovery V4A is
 * a 12AX7 on the tank's 2250 ohm coil with 220k, cathode shared with V4B; its 3 nF into the 100k linear Reverb pot is a
 * highpass, and the wiper drives V4B's grid node through 470k: with the dry source through 3.3M that node is
 * V4B's source plus (3.3M / 470k) x wiper (the wiper's own resistance, at most 25k, neglected). Reverb 0 is
 * exactly the dry amp. The gain knob is the volume pot from the amp's 1.5 (Gain 0) to 10 with the audio taper of
 * the 1M pot, and from 10 to 11 drives up to 1.5 times harder; it also steers the bright cap. c_inputVolts puts
 * the breakup where the amp has it: a chord peaking at -12 dBFS (250 mV) drives the power section into 10 % THD
 * between Gain 5 and 7. The cabinet is one of two fitted biquad chains (TwinCabinet.h: Jensen or Bludotone, from
 * measured cabinet simulations); c_outputDb, one per cabinet, makes the defaults as loud as the dry input. Not
 * modelled: vibrato, sag, the screen grids, the output transformer's inductance, the 10 pF across the 3.3M.
 * Antialiasing: the stages' first-order ADAA.
 *
 * The reverb quality saves CPU on the Dwarf (the tank is about 28 of 48 points at the defaults): High runs diffuser,
 * kick and tank at the host rate with c_highSections per spring. Econ runs them at half the rate between a
 * half-band decimator and interpolator (HalfbandFir.h, c_halfbandTaps; what the tank returns is lowpassed at its fC
 * of 4.3 kHz, so half the rate loses nothing it plays; the pair adds 21 samples of delay at 48 kHz), with
 * c_econSections per spring: half the cascade at half the rate, a quarter of the work; fewer sections disperse
 * less, the chirp of a pass is about half as long, and at 24 kHz (a 48 kHz host) every spring's chirp peaks at 4.0 kHz
 * (SpectralDelayFilter's stretch ends at 3 samples there; documentation/JaysTwin, "Reverb quality"). Both tanks are
 * made when the rate is set, so a switch allocates nothing. Off skips the wet path (driver, diffuser, kick, tank,
 * recovery): the output is that of Reverb 0, and the Reverb knob and the kick do nothing.
 *
 * Reverb In off takes the signal from the driver: nothing new reaches the tank, what is in it rings out and the amp is
 * as before (the kick still enters the tank).
 *
 * All knobs, the dwell and Reverb In are smoothed per sample (c_smoothingMs); spring type, decay, cabinet and reverb
 * quality are settings, applied when they change (a new spring type clears the tank, a new cabinet its filters, a new
 * quality the whole wet path: the tail stops). The tone stack and the bright cap are redesigned every c_designInterval
 * samples while their knobs move and ramp to each new design; the volume taper is applied per sample. The countdown
 * runs per sample, so the output does not depend on the host's block size. The stages' tables are built by the
 * constructor and by setSampleRate() at a new rate (allocates, tens of ms); process() is real-time safe.
 *
 * Setters take the plugin port values: bass, mid and treble 0 to 10, gain 0 to 11, level in dB, bright 0 or 1,
 * reverb 0 to 10, spring 0 to 2 (two, three, one spring), decay in seconds, dwell in dB, kick 0 or 1 (a rising edge
 * kicks; the port is an LV2 trigger, which the host returns to 0), cabinet 0 or 1 (Jensen, Bludotone), quality 0 to 2
 * (off, econ, high), reverb in 0 or 1.
 */
class JaysTwinPedal
{
  public:
    static constexpr float c_smoothingMs{20.0f};
    static constexpr size_t c_designInterval{16};
    static constexpr float c_inputVolts{1.0f};
    static constexpr float c_potAtGainZero{0.5f / 9.0f};
    static constexpr float c_elevenGain{1.5f};
    static constexpr float c_maxGain{11.0f};
    /// Output trim per cabinet (Jensen, Bludotone): the defaults (Reverb 0) as loud as the dry input.
    static constexpr std::array<float, c_twinCabinetTypes> c_outputDb{-42.3f, -43.0f};

    static constexpr float c_defaultBass{5.0f};
    static constexpr float c_defaultMid{5.0f};
    static constexpr float c_defaultTreble{5.0f};
    static constexpr float c_defaultGain{3.0f};
    static constexpr float c_defaultLevel{0.0f};
    static constexpr float c_defaultBright{0.0f};
    static constexpr float c_defaultReverb{2.0f};
    static constexpr float c_defaultReverbIn{1.0f};
    static constexpr float c_defaultSpring{0.0f};
    static constexpr float c_defaultDecay{3.4f};
    static constexpr float c_defaultDwell{0.0f};
    static constexpr float c_defaultCabinet{0.0f};
    static constexpr float c_defaultQuality{2.0f};

    /// The reverb quality setting, in the order of the plugin's port.
    enum class ReverbQuality : size_t
    {
        Off = 0,
        Econ = 1,
        High = 2,
    };
    static constexpr size_t c_reverbQualities{3};
    /// Allpass sections per spring: High as Gamper et al.'s calibrated spring; Econ half, a choice for CPU (the
    /// author's listening decides).
    static constexpr size_t c_highSections{100};
    static constexpr size_t c_econSections{50};
    /// Half-band filter of Econ: 23 taps at Kaiser's 90 dB give 0.0003 dB of ripple up to 5 kHz and -89 dB from
    /// 19 kHz, what folds below 5 kHz at half the rate (documentation/Filters/Halfband).
    static constexpr size_t c_halfbandTaps{23};
    static constexpr double c_halfbandAttenuationDb{90.0};
    /// Econ's tank output against High's: half the rate made the wet 0.80 dB louder for the clean chord at
    /// Reverb 10 (48 kHz; the cause is not isolated: the tank alone on band-limited noise is 0.1 dB louder at half
    /// the rate with one spring and 0.5 to 0.7 dB with two, documentation/JaysTwin, "Reverb quality"); measured, so
    /// that Econ and High sit at the same Reverb level.
    static constexpr float c_econTrimDb{-0.8f};

    static constexpr size_t c_springTypes{3};
    static constexpr float c_minDecay{1.2f};
    static constexpr float c_maxDecay{4.0f};
    static constexpr float c_minDwellDb{-24.0f};
    static constexpr float c_maxDwellDb{12.0f};
    /// Tank output volts per volt on the transformer's secondary (8 ohm coil), not published for any tank. Set by
    /// listening (the author, 2026-12-03): Reverb 2 sounds right where a tank gain of 0.0206 (Reverb 10 as loud as
    /// the dry amp) had it at Reverb 0.3, so the gain is 0.0206 x 0.3 / 2 and Reverb 10 is 16.5 dB below the dry
    /// amp (with the C12K cabinet of 0.3.0; 16.0 dB with the Jensen cabinet, documentation/JaysTwin, "Spring reverb").
    static constexpr float c_tankGain{0.00309f};

    /// Input diffuser: J. Dattorro, "Effect Design, Part 1", JAES 1997, figure 1, the four input diffusers
    /// (lengths in samples at his 29761 Hz, gains), lengths times c_diffuserStretch (the author's listening,
    /// 2026-12-03).
    static constexpr size_t c_diffuserStages{4};
    static constexpr float c_dattorroRate{29761.0f};
    static constexpr std::array<float, c_diffuserStages> c_diffuserDattorroSamples{142.0f, 107.0f, 379.0f, 277.0f};
    static constexpr std::array<float, c_diffuserStages> c_diffuserGains{0.75f, 0.75f, 0.625f, 0.625f};
    static constexpr float c_diffuserStretch{2.0f};

    /// The driver's largest swing on the reverb transformer's primary: its plate from rest down to -361 V with 20 V
    /// on the grid (grid current; up only to +99 V, cut-off).
    static constexpr float c_driverSwingVolts{361.0f};
    /// A full jolt of the kick against the driver's largest swing. A kicked tank moves its springs and transducers
    /// far harder than the drive coil can (the author, 2026-12-03: the kick must be heard at a low Reverb setting);
    /// 10 makes a kick at Reverb 2 peak at -12 to -20 dBFS on silence (Jensen cabinet), above a fading strum, and
    /// at Reverb 10 at -4 to -7 dBFS; from 30 on the recovery tube and V4B clip and the kicks lose their differences
    /// (documentation/JaysTwin, "Spring reverb").
    static constexpr float c_kickOverDrive{10.0f};

    /// The tube stages, in signal order.
    struct Stages
    {
        TriodeStage v2a;
        TriodeStage v2b;
        TriodeStage driver;
        TriodeStage recovery;
        TriodeStage v4b;
        PushPullPowerStage power;
    };

    JaysTwinPedal()
        : m_stages{TriodeStage{v2aCircuit(), c_buildRate},    TriodeStage{v2bCircuit(), c_buildRate},
                   TriodeStage{driverCircuit(), c_buildRate}, TriodeStage{recoveryCircuit(), c_buildRate},
                   TriodeStage{v4bCircuit(), c_buildRate},    PushPullPowerStage{powerCircuit(), c_buildRate}}
        , m_spring{c_buildRate, c_springLimits}
        , m_diffuser{makeDiffuser(c_buildRate)}
        , m_econSpring{0.5f * c_buildRate, c_econSpringLimits}
        , m_econDiffuser{makeDiffuser(0.5f * c_buildRate)}
        , m_decimator{designHalfband<c_halfbandTaps>(c_halfbandAttenuationDb)}
        , m_interpolator{designHalfband<c_halfbandTaps>(c_halfbandAttenuationDb)}
        , m_kick{c_buildRate}
    {
        for (auto* smoother : smoothers())
        {
            smoother->setTimeMs(c_smoothingMs);
        }
        ToneStackComponents stack = c_toneStackTwinReverbAB763;
        stack.rSource = plateOutputResistance(v2aCircuit().stage);
        stack.rLoad = c_volumePot;
        m_toneStack.setComponents(stack);
        const double rThevenin = (c_mixResistor + plateOutputResistance(v4bCircuit().stage)) / 2.0;
        m_inverterDivider = static_cast<float>(c_mixShare * c_inverterGridLeak / (c_inverterGridLeak + rThevenin));
        m_inverterHighpassHz =
            static_cast<float>(1.0 / (2.0 * 3.14159265358979323846 * (c_inverterGridLeak + rThevenin) * c_inverterCap));
        m_returnHighpassHz =
            static_cast<float>(1.0 / (2.0 * 3.14159265358979323846 *
                                      (plateOutputResistance(recoveryCircuit().stage) + c_reverbPot) * c_returnCap));
        setSampleRate(c_buildRate);
        setBass(c_defaultBass);
        setMid(c_defaultMid);
        setTreble(c_defaultTreble);
        setGain(c_defaultGain);
        setLevel(c_defaultLevel);
        setBright(c_defaultBright);
        setReverb(c_defaultReverb);
        setDwell(c_defaultDwell);
        setReverbIn(c_defaultReverbIn);
        m_spring.setTank(springType(static_cast<size_t>(c_defaultSpring), c_highSections));
        m_spring.setDecay(springDecay(c_defaultDecay));
        m_econSpring.setTank(springType(static_cast<size_t>(c_defaultSpring), c_econSections));
        m_econSpring.setDecay(springDecay(c_defaultDecay));
        for (size_t i = 0; i < c_twinCabinetTypes; ++i)
        {
            m_outputGains[i] = std::pow(10.0f, c_outputDb[i] / 20.0f);
        }
        m_econTrim = std::pow(10.0f, c_econTrimDb / 20.0f);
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
            m_stages.driver.setSampleRate(sampleRate);
            m_stages.recovery.setSampleRate(sampleRate);
            m_stages.v4b.setSampleRate(sampleRate);
            m_stages.power.setSampleRate(sampleRate);
            const SpringReverb::Tank tank = m_spring.tank();
            const SpringReverb::Decay decay = m_spring.decay();
            m_spring = SpringReverb{sampleRate, c_springLimits};
            m_spring.setTank(tank);
            m_spring.setDecay(decay);
            m_diffuser = makeDiffuser(sampleRate);
            m_econSpring = SpringReverb{0.5f * sampleRate, c_econSpringLimits};
            m_econSpring.setTank(springType(m_springType, c_econSections));
            m_econSpring.setDecay(decay);
            m_econDiffuser = makeDiffuser(0.5f * sampleRate);
            m_stageRate = sampleRate;
            m_kick.setSampleRate(tankRate());
        }
        m_toneStack.setSampleRate(sampleRate);
        m_toneStack.setRampSamples(c_designInterval);
        m_bright.setSampleRate(sampleRate);
        m_bright.setRampSamples(c_designInterval);
        m_inverterHighpass.setPole(onePoleLowpassPole(m_inverterHighpassHz, sampleRate));
        m_returnHighpass.setPole(onePoleLowpassPole(m_returnHighpassHz, sampleRate));
        for (size_t i = 0; i < c_twinCabinetTypes; ++i)
        {
            m_cabinetDesigns[i] = designTwinCabinet(static_cast<TwinCabinetType>(i), sampleRate);
        }
        setTwinCabinet(m_cabinet, m_cabinetDesigns[m_cabinetType]);
        m_designedBass = -1.0f;
        m_designedGain = -1.0f;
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

    void setBright(const float toggle) noexcept
    {
        m_brightAmount.setTarget(toggle >= 0.5f ? 1.0f : 0.0f);
    }

    /// The 100k linear Reverb pot: knob / 10 is the wiper's share.
    void setReverb(const float value) noexcept
    {
        m_reverb.setTarget(knob(value));
    }

    /// 0 or 1: whether the signal reaches the reverb driver. At 0 the tail rings out and the amp is as before.
    void setReverbIn(const float value) noexcept
    {
        m_reverbIn.setTarget(value >= 0.5f ? 1.0f : 0.0f);
    }

    /// Spring type (two, three, one spring); a new type clears the tank and the diffuser.
    void setSpring(const float value) noexcept
    {
        const auto type = static_cast<size_t>(std::clamp(std::lround(value), 0L, static_cast<long>(c_springTypes) - 1));
        if (type != m_springType)
        {
            m_springType = type;
            m_spring.setTank(springType(type, c_highSections));
            m_econSpring.setTank(springType(type, c_econSections));
            clearDiffuser();
        }
    }

    /// T60 of the tank at low frequencies in seconds.
    void setDecay(const float seconds) noexcept
    {
        const float clamped = std::clamp(seconds, c_minDecay, c_maxDecay);
        if (clamped != m_spring.decay().seconds)
        {
            m_spring.setDecay(springDecay(clamped));
            m_econSpring.setDecay(springDecay(clamped));
        }
    }

    /// Send level into the driver in dB (0 = the amp).
    void setDwell(const float db) noexcept
    {
        m_dwell.setTarget(std::pow(10.0f, std::clamp(db, c_minDwellDb, c_maxDwellDb) / 20.0f));
    }

    /// The kick switch: a rising edge (0 to 1) kicks the tank once; holding it or a falling edge does nothing.
    void setKick(const float value) noexcept
    {
        const bool pressed = value >= 0.5f;
        if (pressed && !m_kickPressed && m_quality != ReverbQuality::Off)
        {
            m_kick.kick();
        }
        m_kickPressed = pressed;
    }

    /// Cabinet: 0 Jensen, 1 Bludotone. A change exchanges the cabinet's coefficients and clears
    /// its state at once: a click, accepted (nobody switches the cabinet within a song, the author,
    /// 2026-12-04).
    void setCabinet(const float value) noexcept
    {
        const auto type =
            static_cast<size_t>(std::clamp(std::lround(value), 0L, static_cast<long>(c_twinCabinetTypes) - 1));
        if (type != m_cabinetType)
        {
            m_cabinetType = type;
            setTwinCabinet(m_cabinet, m_cabinetDesigns[type]);
            m_cabinet.reset();
        }
    }

    /// Reverb quality: 0 off, 1 econ, 2 high. A change clears the whole wet path (the tail stops; a click is
    /// possible, as with the cabinet: not a setting to change within a song).
    void setQuality(const float value) noexcept
    {
        const auto quality =
            static_cast<ReverbQuality>(std::clamp(std::lround(value), 0L, static_cast<long>(c_reverbQualities) - 1));
        if (quality != m_quality)
        {
            m_quality = quality;
            m_kick.setSampleRate(tankRate());
            resetWet();
        }
    }

    /// Snaps the smoothed knobs to their targets, designs the filters for them and puts every stage at rest.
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
        m_cabinet.reset();
        m_inverterHighpass.reset();
        resetWet();
        m_stages.v2a.reset();
        m_stages.v2b.reset();
        m_stages.v4b.reset();
        m_stages.power.reset();
        m_countdown = c_designInterval;
    }

    void process(const float* in, float* out, const size_t numSamples) noexcept
    {
        for (size_t i = 0; i < numSamples; ++i)
        {
            out[i] = processSample(in[i]);
        }
    }

    /// Voltage gain of the volume pot (taper, and the drive beyond 10) for a gain knob value 0 to 11.
    [[nodiscard]] static float volumeForGain(const float gain) noexcept
    {
        return volumeForTravel(gainTravel(gain));
    }

    /// Position of the volume pot (0 to 1) for a gain knob value; it ends at 10.
    [[nodiscard]] static float potForGain(const float gain) noexcept
    {
        return potForTravel(gainTravel(gain));
    }

    [[nodiscard]] const FenderToneStack& getToneStack() const noexcept
    {
        return m_toneStack;
    }

    [[nodiscard]] const VolumeBright& getBright() const noexcept
    {
        return m_bright;
    }

    [[nodiscard]] const BiquadCascade<c_twinCabinetSections>& getCabinet() const noexcept
    {
        return m_cabinet;
    }

    [[nodiscard]] TwinCabinetType getCabinetType() const noexcept
    {
        return static_cast<TwinCabinetType>(m_cabinetType);
    }

    [[nodiscard]] ReverbQuality getQuality() const noexcept
    {
        return m_quality;
    }

    [[nodiscard]] const Stages& getStages() const noexcept
    {
        return m_stages;
    }

    /// Channel mix and the inverter's grid divider (volts at the inverter grid per volt at V4B's plate).
    [[nodiscard]] float getInverterDivider() const noexcept
    {
        return m_inverterDivider;
    }

    [[nodiscard]] float getInverterHighpassHz() const noexcept
    {
        return m_inverterHighpassHz;
    }

    [[nodiscard]] const OnePoleHighpass& getInverterHighpass() const noexcept
    {
        return m_inverterHighpass;
    }

    [[nodiscard]] const OnePoleHighpass& getReturnHighpass() const noexcept
    {
        return m_returnHighpass;
    }

    /// Corner of the 3 nF into the Reverb pot behind V4A's plate.
    [[nodiscard]] float getReturnHighpassHz() const noexcept
    {
        return m_returnHighpassHz;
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

    [[nodiscard]] const TankKick& getKick() const noexcept
    {
        return m_kick;
    }

    /// Length in samples of a diffuser stage as running.
    [[nodiscard]] size_t getDiffuserLength(const size_t stage) const noexcept
    {
        return m_diffuser[stage].size();
    }

    /// Length in samples of a diffuser stage at a sample rate.
    [[nodiscard]] static size_t diffuserLength(const size_t stage, const float sampleRate) noexcept
    {
        return static_cast<size_t>(
            std::lround(c_diffuserDattorroSamples[stage] * c_diffuserStretch * sampleRate / c_dattorroRate));
    }

    /// The tank of a spring type with sections allpass sections per spring: 0 two springs (the Twin's 4AB3C1B is a long
    /// two-spring tank), 1 three springs, 2 one spring. The spring is the one calibrated spring in the literature, a
    /// Leem Pro KA-1210 (Gamper et al., DAFx-11, table 1, manual column: 56 ms, 4300 Hz, 100 sections at 0.62); the
    /// second is 7 % longer with fC 5 % lower, the third 7 % shorter with fC 5 % higher, coupled by 0.1 rad (the spread
    /// of AbacDsp documentation/Reverbs/Spring, chosen there, not measured). No wide-band series: with it the pedal
    /// overran the Dwarf (the author, 2026-12-03: dropped).
    [[nodiscard]] static SpringReverb::Tank springType(const size_t type, const size_t sections) noexcept
    {
        SpringReverb::Spring first{};
        first.lowSections = sections;
        first.highSections = 0;
        SpringReverb::Spring longer = first;
        longer.roundTripSeconds = first.roundTripSeconds * 1.07f;
        longer.transitionHz = first.transitionHz * 0.95f;
        SpringReverb::Spring shorter = first;
        shorter.roundTripSeconds = first.roundTripSeconds * 0.93f;
        shorter.transitionHz = first.transitionHz * 1.05f;
        SpringReverb::Tank tank{};
        tank.springs = {first, longer, shorter, first};
        tank.springCount = type == 0 ? 2 : (type == 1 ? 3 : 1);
        return tank;
    }

    /// Decay of the tank: T60 at low frequencies, the papers' undamped fC, the wide-band series 1.3 times longer.
    [[nodiscard]] static SpringReverb::Decay springDecay(const float seconds) noexcept
    {
        return {seconds, 1.0f, 1.3f};
    }

    // AB763 values (ohm, farad, volt); see the class brief.
    static constexpr double c_volumePot{1e6};
    static constexpr double c_mixResistor{220e3};
    static constexpr double c_mixShare{0.5};
    static constexpr double c_inverterGridLeak{1e6};
    static constexpr double c_inverterCap{1e-9};
    static constexpr double c_preampSupply{410.0};
    static constexpr double c_wiperResistanceAtSeven{200e3};
    static constexpr double c_screenSupply{458.0};
    static constexpr double c_sendCap{1.0 / (1.0 / 22e-9 + 1.0 / 500e-12)};
    static constexpr double c_driverGridLeak{1e6};
    static constexpr double c_reverbPrimary{25e3};
    static constexpr double c_reverbSecondary{8.0};
    static constexpr double c_tankOutput{2250.0};
    static constexpr double c_recoveryGridLeak{220e3};
    static constexpr double c_returnCap{3e-9};
    static constexpr double c_reverbPot{100e3};
    static constexpr double c_reverbAttenuation{470e3};

    [[nodiscard]] static TriodeStageCircuit v2aCircuit() noexcept
    {
        // DC-coupled: 1M at the jack, 68k stopper; the 1 F stands for the missing capacitor. Table span +-20 V
        // (the grid sees the input directly; a wide span would make small signals piecewise linear)
        return {{Koren::c_12AX7, c_preampSupply, 100e3, 1.5e3, 1, 100e3}, 25e-6, {0.0, 1.0, 1e6, 68e3, 0.0}, 20.0};
    }

    [[nodiscard]] static TriodeStageCircuit v2bCircuit() noexcept
    {
        // on the wiper, DC path through the pot: no coupling cap, no grid leak beyond the pot
        return {{Koren::c_12AX7, c_preampSupply, 100e3, 820.0, 2, 88e3},
                25e-6,
                {c_wiperResistanceAtSeven, 1.0, 1e9, 0.0, 0.0},
                40.0};
    }

    [[nodiscard]] static TriodeStageCircuit driverCircuit() noexcept
    {
        // one half of V3 with the shared cathode and its share of the primary; 1 ohm stands for the unpublished DC
        // resistance of the primary; the source is V2B's plate (32.2k) through 22 nF and 500 pF in series
        return {{Koren::c_12AT7, c_screenSupply, 1.0, 2.2e3, 2, 2.0 * c_reverbPrimary},
                25e-6,
                {32.2e3, c_sendCap, c_driverGridLeak, 0.0, 0.0},
                400.0};
    }

    [[nodiscard]] static TriodeStageCircuit recoveryCircuit() noexcept
    {
        // V4A: DC-coupled to the tank's coil (the 1 F stands for the missing capacitor), 220k across it; load the
        // 100k plate resistor and the 100k pot behind 3 nF (the capacitor's reactance neglected for the load line)
        return {{Koren::c_12AX7, c_preampSupply, 100e3, 820.0, 2, 1.0 / (1.0 / 100e3 + 1.0 / c_reverbPot)},
                25e-6,
                {c_tankOutput, 1.0, c_recoveryGridLeak, 0.0, 0.0},
                20.0};
    }

    [[nodiscard]] static TriodeStageCircuit v4bCircuit() noexcept
    {
        return {{Koren::c_12AX7, c_preampSupply, 100e3, 820.0, 2, 81e3},
                25e-6,
                {3.3e6 + 32.2e3, 22e-9, 149.9e3, 0.0, 0.0},
                400.0};
    }

    [[nodiscard]] static PushPullPowerStageCircuit powerCircuit() noexcept
    {
        return {{Koren::c_12AT7, 450.0, 82e3, 100e3, 470.0, 22e3, 47.0, 129e3},
                {Koren::c_6L6GC, 460.0, 458.0, -52.0, 2000.0, 4.0, 2},
                0.1e-6,
                220e3,
                1.5e3,
                820.0,
                47.0,
                40.0,
                500.0};
    }

  private:
    static constexpr float c_buildRate{48000.0f};
    /// Secondary volts per primary volt of the 125A20B (25k:8 ohm).
    static constexpr float c_turnsRatio{0.01788854f};
    /// V4B's source resistance over the return's 470k: the wiper's weight against V2B's plate at the grid node.
    static constexpr float c_returnWeight{static_cast<float>((3.3e6 + 32.2e3) / c_reverbAttenuation)};
    static constexpr SpringReverb::Limits c_springLimits{0.1f, 4000.0f, c_highSections, 0};
    static constexpr SpringReverb::Limits c_econSpringLimits{0.1f, 4000.0f, c_econSections, 0};
    /// A full jolt at the tank's input.
    static constexpr float c_kickVolts{c_kickOverDrive * c_driverSwingVolts * c_turnsRatio * c_tankGain};
    /// Longest diffuser stage at 48 kHz with a margin (1223 samples); the buffers scale with the rate.
    static constexpr size_t c_diffuserMax48kHz{1280};
    using DiffuserStage = SchroederAllPassSoftTransition<c_diffuserMax48kHz, 16>;
    using Diffuser = std::array<DiffuserStage, c_diffuserStages>;

    /// Allocates the stage buffers.
    [[nodiscard]] static Diffuser makeDiffuser(const float sampleRate)
    {
        Diffuser diffuser{DiffuserStage{sampleRate}, DiffuserStage{sampleRate}, DiffuserStage{sampleRate},
                          DiffuserStage{sampleRate}};
        for (size_t i = 0; i < c_diffuserStages; ++i)
        {
            diffuser[i].setSize(diffuserLength(i, sampleRate), true);
            diffuser[i].setGain(c_diffuserGains[i]);
        }
        return diffuser;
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

    [[nodiscard]] static float diffuse(Diffuser& diffuser, const float in) noexcept
    {
        float x = in;
        for (auto& stage : diffuser)
        {
            x = stage.step(x);
        }
        return x;
    }

    /// Rate of the tank, the diffuser and the kick: half the host rate for Econ.
    [[nodiscard]] float tankRate() const noexcept
    {
        return m_quality == ReverbQuality::Econ ? 0.5f * m_stageRate : m_stageRate;
    }

    /// Puts the wet path at rest: driver, diffusers, kick, both tanks, the half-band pair, recovery, return.
    void resetWet() noexcept
    {
        m_stages.driver.reset();
        clearDiffuser();
        m_kick.reset();
        m_spring.reset();
        m_econSpring.reset();
        m_decimator.reset();
        m_interpolator.reset();
        m_econHeld = 0.0f;
        m_econNext = 0.0f;
        m_econOdd = false;
        m_stages.recovery.reset();
        m_returnHighpass.reset();
    }

    /// The tank's output for its input at the host rate (secondary volts times c_tankGain, the kick added after the
    /// diffuser). Econ decimates every second sample, runs the tank once, and hands out the two interpolated
    /// samples in turn.
    [[nodiscard]] float tank(const float send) noexcept
    {
        if (m_quality == ReverbQuality::High)
        {
            return m_spring.process(diffuse(m_diffuser, send) + m_kick.next() * c_kickVolts);
        }
        if (!m_econOdd)
        {
            m_econOdd = true;
            m_econHeld = send;
            return m_econNext;
        }
        m_econOdd = false;
        const float low = m_decimator.process(m_econHeld, send);
        const float out = m_econTrim * m_econSpring.process(diffuse(m_econDiffuser, low) + m_kick.next() * c_kickVolts);
        float first = 0.0f;
        m_interpolator.process(out, first, m_econNext);
        return first;
    }

    /// Plate resistance in parallel with the plate resistor, at the stage's operating point.
    [[nodiscard]] static double plateOutputResistance(const Koren::CommonCathode& stage)
    {
        const auto op = Koren::operatingPoint(stage);
        const double rp = Koren::plateResistance(stage.tube, op.plate - op.cathode, -op.cathode);
        return 1.0 / (1.0 / rp + 1.0 / stage.plateResistor);
    }

    /// Gain knob value 0 to 11 as travel 0 to 1.1 (1 at 10).
    [[nodiscard]] static float gainTravel(const float value) noexcept
    {
        return std::clamp(value, 0.0f, c_maxGain) / 10.0f;
    }

    [[nodiscard]] static float potForTravel(const float travel) noexcept
    {
        return c_potAtGainZero + (1.0f - c_potAtGainZero) * std::min(travel, 1.0f);
    }

    [[nodiscard]] static float volumeForTravel(const float travel) noexcept
    {
        const auto taper = static_cast<float>(audioTaper(static_cast<double>(potForTravel(travel))));
        const float beyondTen = std::max(travel - 1.0f, 0.0f) * 10.0f;
        return taper * std::pow(c_elevenGain, beyondTen);
    }

    /// Knob value 0 to 10 as travel 0 to 1.
    [[nodiscard]] static float knob(const float value) noexcept
    {
        return std::clamp(value, 0.0f, 10.0f) / 10.0f;
    }

    [[nodiscard]] std::array<OnePoleSmoother*, 9> smoothers() noexcept
    {
        return {&m_bass, &m_mid, &m_treble, &m_gain, &m_level, &m_brightAmount, &m_reverb, &m_dwell, &m_reverbIn};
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
            m_bright.setVolume(static_cast<double>(potForTravel(gain)));
            m_designedGain = gain;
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
        m_bright.setAmount(m_brightAmount.next());
        const float v2a = m_stages.v2a.process(in * c_inputVolts);
        const float wiper = m_bright.process(m_toneStack.process(v2a)) * volumeForTravel(gain);
        const float v2b = m_stages.v2b.process(wiper);
        const float dwell = m_dwell.next() * m_reverbIn.next();
        const float reverb = m_reverb.next();
        float wet = 0.0f;
        if (m_quality != ReverbQuality::Off)
        {
            const float driver = m_stages.driver.process(v2b * dwell);
            const float returned = tank(driver * c_turnsRatio * c_tankGain);
            wet = m_returnHighpass.process(m_stages.recovery.process(returned)) * reverb;
        }
        const float v4b = m_stages.v4b.process(v2b + c_returnWeight * wet);
        const float grid = m_inverterHighpass.process(v4b * m_inverterDivider);
        const float secondary = m_stages.power.process(grid);
        return m_cabinet.process(secondary) * m_level.next() * m_outputGains[m_cabinetType];
    }

    std::array<float, c_twinCabinetTypes> m_outputGains{};
    std::array<TwinCabinetDesign, c_twinCabinetTypes> m_cabinetDesigns{};

    OnePoleSmoother m_bass;
    OnePoleSmoother m_mid;
    OnePoleSmoother m_treble;
    OnePoleSmoother m_gain;
    OnePoleSmoother m_level;
    OnePoleSmoother m_brightAmount;
    OnePoleSmoother m_reverb;
    OnePoleSmoother m_dwell;
    OnePoleSmoother m_reverbIn;

    Stages m_stages;
    FenderToneStack m_toneStack;
    VolumeBright m_bright;
    OnePoleHighpass m_inverterHighpass;
    OnePoleHighpass m_returnHighpass;
    SpringReverb m_spring;
    Diffuser m_diffuser;
    SpringReverb m_econSpring;
    Diffuser m_econDiffuser;
    HalfbandDecimator<c_halfbandTaps> m_decimator;
    HalfbandInterpolator<c_halfbandTaps> m_interpolator;
    TankKick m_kick;
    BiquadCascade<c_twinCabinetSections> m_cabinet;

    float m_stageRate{c_buildRate};
    float m_inverterDivider{1.0f};
    float m_inverterHighpassHz{140.0f};
    float m_returnHighpassHz{400.0f};
    size_t m_springType{static_cast<size_t>(c_defaultSpring)};
    size_t m_cabinetType{static_cast<size_t>(c_defaultCabinet)};
    ReverbQuality m_quality{static_cast<ReverbQuality>(static_cast<size_t>(c_defaultQuality))};
    float m_econTrim{1.0f};
    float m_econHeld{0.0f};
    float m_econNext{0.0f};
    bool m_econOdd{false};
    bool m_kickPressed{false};
    size_t m_countdown{c_designInterval};
    float m_designedBass{-1.0f};
    float m_designedMid{-1.0f};
    float m_designedTreble{-1.0f};
    float m_designedGain{-1.0f};
};

}
