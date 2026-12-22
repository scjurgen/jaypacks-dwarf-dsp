#pragma once

#include <algorithm>
#include <array>
#include <cmath>
#include <cstddef>

#include "dsp/Filters/BiquadCascade.h"
#include "dsp/Filters/OnePoleHighpass.h"
#include "dsp/Filters/OnePoleLowpass.h"
#include "dsp/Filters/TwinCabinet.h"
#include "dsp/NonLinear/PushPullPowerStage.h"
#include "dsp/NonLinear/TriodeStage.h"
#include "dsp/Parameters/ParameterSmoothing.h"
#include "plugins/twinparts/TwinCircuit.h"

namespace jp
{

/**
 * @brief One side of a Twin Reverb's (AB763) output, from V4B's grid node to the speaker: V4B, the channel mix and
 * 1 nF into the phase inverter, the inverter and four 6L6GC with the amp's feedback, a 2x12 cabinet speaker, level.
 *
 * The input is V4B's grid node in volts of V2B's plate (dry plus the weighted reverb return), as JaysTwinPedal has
 * it; with spread 0 the block is JaysTwinPedal's output section. The cabinet is the fit of the chosen type, or one
 * speaker of a stereo pair (designTwinCabinet() with a side and a spread: peaks moved apart, level trimmed to the
 * fit's), c_outputDb per type makes the amp's defaults as loud as its input. Level is smoothed per sample
 * (c_smoothingMs). Cabinet and spread are settings: a new type exchanges the coefficients and clears the cabinet's
 * state (a click, accepted), a new spread exchanges the coefficients only. The constructor and setSampleRate() at a
 * new rate build the stage tables (allocates, and solves the circuit at every point); both sides of a pair have
 * the same tables, so the second side copies the first one's. A cabinet design (tens of transcendental calls, no
 * allocation) happens in setCabinet() and setSpread() when they change; process() is real-time safe.
 */
class TwinPowerCabBlock
{
  public:
    static constexpr float c_maxSpread{2.0f};
    static constexpr float c_defaultLevel{0.0f};
    static constexpr float c_defaultCabinet{0.0f};

    struct Stages
    {
        TriodeStage v4b;
        PushPullPowerStage power;
    };

    explicit TwinPowerCabBlock(const TwinCabinetSide side)
        : m_side{side}
        , m_stages{TriodeStage{TwinCircuit::v4bCircuit(), TwinCircuit::c_buildRate},
                   PushPullPowerStage{TwinCircuit::powerCircuit(), TwinCircuit::c_buildRate}}
    {
        m_level.setTimeMs(TwinCircuit::c_smoothingMs);
        const double rThevenin =
            (TwinCircuit::c_mixResistor + TwinCircuit::plateOutputResistance(TwinCircuit::v4bCircuit().stage)) / 2.0;
        m_inverterDivider = static_cast<float>(TwinCircuit::c_mixShare * TwinCircuit::c_inverterGridLeak /
                                               (TwinCircuit::c_inverterGridLeak + rThevenin));
        m_inverterHighpassHz =
            static_cast<float>(1.0 / (2.0 * 3.14159265358979323846 * (TwinCircuit::c_inverterGridLeak + rThevenin) *
                                      TwinCircuit::c_inverterCap));
        for (size_t i = 0; i < c_twinCabinetTypes; ++i)
        {
            m_outputGains[i] = std::pow(10.0f, TwinCircuit::c_outputDb[i] / 20.0f);
        }
        setSampleRate(TwinCircuit::c_buildRate);
        setLevel(c_defaultLevel);
        reset();
    }

    /// The other side of a pair: a copy of built (settings and stage tables, nothing solved again) on side, at rest.
    TwinPowerCabBlock(const TwinPowerCabBlock& built, const TwinCabinetSide side)
        : TwinPowerCabBlock(built)
    {
        m_side = side;
        applyCabinet();
        reset();
    }

    /// Rebuilds the stage tables when the rate is new (allocates); the filters always.
    void setSampleRate(const float sampleRate)
    {
        m_level.setSampleRate(sampleRate);
        if (sampleRate != m_stageRate)
        {
            m_stages.v4b.setSampleRate(sampleRate);
            m_stages.power.setSampleRate(sampleRate);
            m_stageRate = sampleRate;
        }
        m_inverterHighpass.setPole(onePoleLowpassPole(m_inverterHighpassHz, sampleRate));
        applyCabinet();
    }

    /// As setSampleRate(), but copies the stage tables of built when that already runs at the new rate (allocates).
    void setSampleRate(const float sampleRate, const TwinPowerCabBlock& built)
    {
        if (sampleRate != m_stageRate && sampleRate == built.m_stageRate)
        {
            m_stages = built.m_stages;
            m_stages.v4b.reset();
            m_stages.power.reset();
            m_stageRate = sampleRate;
        }
        setSampleRate(sampleRate);
    }

    /// Output level in dB.
    void setLevel(const float db) noexcept
    {
        m_level.setTarget(std::pow(10.0f, db / 20.0f));
    }

    /// Cabinet 0 or 1 (Jensen, Bludotone): exchanges the coefficients and clears the cabinet's state.
    void setCabinet(const float value) noexcept
    {
        const size_t type = TwinCircuit::choice(value, c_twinCabinetTypes);
        if (type != m_cabinetType)
        {
            m_cabinetType = type;
            applyCabinet();
            m_cabinet.reset();
        }
    }

    /// Spread of the speaker pair, 0 (the fit) to c_maxSpread; exchanges the coefficients.
    void setSpread(const float value) noexcept
    {
        const float spread = std::clamp(value, 0.0f, c_maxSpread);
        if (spread != m_spread)
        {
            m_spread = spread;
            applyCabinet();
        }
    }

    /// Snaps the level to its target and puts every stage at rest.
    void reset() noexcept
    {
        m_level.snapTo(m_level.getTarget());
        m_cabinet.reset();
        m_inverterHighpass.reset();
        m_stages.v4b.reset();
        m_stages.power.reset();
    }

    /// The speaker's output for V4B's grid node (volts of V2B's plate).
    [[nodiscard]] float process(const float grid) noexcept
    {
        const float v4b = m_stages.v4b.process(grid);
        const float inverter = m_inverterHighpass.process(v4b * m_inverterDivider);
        const float secondary = m_stages.power.process(inverter);
        return m_cabinet.process(secondary) * m_level.next() * m_outputGains[m_cabinetType];
    }

    [[nodiscard]] TwinCabinetType getCabinetType() const noexcept
    {
        return static_cast<TwinCabinetType>(m_cabinetType);
    }

    [[nodiscard]] TwinCabinetSide getSide() const noexcept
    {
        return m_side;
    }

    [[nodiscard]] const BiquadCascade<c_twinCabinetSections>& getCabinet() const noexcept
    {
        return m_cabinet;
    }

    [[nodiscard]] const Stages& getStages() const noexcept
    {
        return m_stages;
    }

  private:
    /// Designs the cabinet for type, side, spread and rate (keeps its state).
    void applyCabinet() noexcept
    {
        setTwinCabinet(m_cabinet,
                       designTwinCabinet(static_cast<TwinCabinetType>(m_cabinetType), m_side, m_spread, m_stageRate));
    }

    TwinCabinetSide m_side;
    std::array<float, c_twinCabinetTypes> m_outputGains{};
    OnePoleSmoother m_level;
    Stages m_stages;
    OnePoleHighpass m_inverterHighpass;
    BiquadCascade<c_twinCabinetSections> m_cabinet;

    float m_stageRate{TwinCircuit::c_buildRate};
    float m_inverterDivider{1.0f};
    float m_inverterHighpassHz{140.0f};
    size_t m_cabinetType{static_cast<size_t>(c_defaultCabinet)};
    float m_spread{0.0f};
};

}
