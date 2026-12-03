#pragma once

#include <algorithm>
#include <array>
#include <cmath>
#include <cstddef>

#include "dsp/Filters/BiquadCascade.h"
#include "dsp/Filters/FenderToneStack.h"
#include "dsp/Filters/OnePoleHighpass.h"
#include "dsp/Filters/OnePoleLowpass.h"
#include "dsp/Filters/TwinCabinet.h"
#include "dsp/Filters/VolumeBright.h"
#include "dsp/NonLinear/KorenTube.h"
#include "dsp/NonLinear/PushPullPowerStage.h"
#include "dsp/NonLinear/TriodeStage.h"
#include "dsp/Parameters/ParameterSmoothing.h"

namespace jp
{

/**
 * @brief A Fender Twin Reverb (AB763, vibrato channel) for guitar: its tube stages with their dynamics, tone
 * stack, bright cap, 2x12 cabinet, level.
 *
 * in (x c_inputVolts) -> V2A -> tone stack -> volume pot + bright -> V2B -> dry mix -> V4B -> channel mix, 1 nF
 *    into the phase inverter -> phase inverter + 4 x 6L6GC with feedback -> cabinet -> level (x c_outputDb) -> out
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
 * makes a highpass. The gain knob is the volume pot from the amp's 1.5 (Gain 0) to 10 with the audio taper of
 * the 1M pot, and from 10 to 11 drives up to 1.5 times harder; it also steers the bright cap. c_inputVolts puts
 * the breakup where the amp has it: a chord peaking at -12 dBFS (250 mV) drives the power section into 10 % THD
 * between Gain 5 and 7. c_outputDb makes the defaults as loud as the dry input. Not modelled: reverb, vibrato,
 * sag, the screen grids, the output transformer's inductance. Antialiasing: the stages' first-order ADAA.
 *
 * All knobs are smoothed per sample (c_smoothingMs). The tone stack and the bright cap are redesigned every
 * c_designInterval samples while their knobs move and ramp to each new design; the volume taper is applied per
 * sample. The countdown runs per sample, so the output does not depend on the host's block size. The stages'
 * tables are built by the constructor and by setSampleRate() at a new rate (allocates, tens of ms); process()
 * is real-time safe.
 *
 * Setters take the plugin port values: bass, mid and treble 0 to 10, gain 0 to 11, level in dB, bright 0 or 1.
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
    static constexpr float c_outputDb{-38.2f};

    static constexpr float c_defaultBass{5.0f};
    static constexpr float c_defaultMid{5.0f};
    static constexpr float c_defaultTreble{5.0f};
    static constexpr float c_defaultGain{3.0f};
    static constexpr float c_defaultLevel{0.0f};
    static constexpr float c_defaultBright{0.0f};

    /// The tube stages, in signal order.
    struct Stages
    {
        TriodeStage v2a;
        TriodeStage v2b;
        TriodeStage v4b;
        PushPullPowerStage power;
    };

    JaysTwinPedal()
        : m_stages{TriodeStage{v2aCircuit(), c_buildRate}, TriodeStage{v2bCircuit(), c_buildRate},
                   TriodeStage{v4bCircuit(), c_buildRate}, PushPullPowerStage{powerCircuit(), c_buildRate}}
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
        setSampleRate(c_buildRate);
        setBass(c_defaultBass);
        setMid(c_defaultMid);
        setTreble(c_defaultTreble);
        setGain(c_defaultGain);
        setLevel(c_defaultLevel);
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
            m_stages.v4b.setSampleRate(sampleRate);
            m_stages.power.setSampleRate(sampleRate);
            m_stageRate = sampleRate;
        }
        m_toneStack.setSampleRate(sampleRate);
        m_toneStack.setRampSamples(c_designInterval);
        m_bright.setSampleRate(sampleRate);
        m_bright.setRampSamples(c_designInterval);
        m_inverterHighpass.setPole(onePoleLowpassPole(m_inverterHighpassHz, sampleRate));
        designTwinCabinet(m_cabinet, sampleRate);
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

    // AB763 values (ohm, farad, volt); see the class brief.
    static constexpr double c_volumePot{1e6};
    static constexpr double c_mixResistor{220e3};
    static constexpr double c_mixShare{0.5};
    static constexpr double c_inverterGridLeak{1e6};
    static constexpr double c_inverterCap{1e-9};
    static constexpr double c_preampSupply{410.0};
    static constexpr double c_wiperResistanceAtSeven{200e3};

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

    [[nodiscard]] std::array<OnePoleSmoother*, 6> smoothers() noexcept
    {
        return {&m_bass, &m_mid, &m_treble, &m_gain, &m_level, &m_brightAmount};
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
        const float v4b = m_stages.v4b.process(m_stages.v2b.process(wiper));
        const float grid = m_inverterHighpass.process(v4b * m_inverterDivider);
        const float secondary = m_stages.power.process(grid);
        return m_cabinet.process(secondary) * m_level.next() * m_outputGain;
    }

    const float m_outputGain{std::pow(10.0f, c_outputDb / 20.0f)};

    OnePoleSmoother m_bass;
    OnePoleSmoother m_mid;
    OnePoleSmoother m_treble;
    OnePoleSmoother m_gain;
    OnePoleSmoother m_level;
    OnePoleSmoother m_brightAmount;

    Stages m_stages;
    FenderToneStack m_toneStack;
    VolumeBright m_bright;
    OnePoleHighpass m_inverterHighpass;
    BiquadCascade<c_twinCabinetSections> m_cabinet;

    float m_stageRate{c_buildRate};
    float m_inverterDivider{1.0f};
    float m_inverterHighpassHz{140.0f};
    size_t m_countdown{c_designInterval};
    float m_designedBass{-1.0f};
    float m_designedMid{-1.0f};
    float m_designedTreble{-1.0f};
    float m_designedGain{-1.0f};
};

}
