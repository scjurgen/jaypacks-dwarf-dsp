#pragma once

#include <cstddef>

#include "dsp/Filters/TwinCabinet.h"
#include "plugins/twinparts/TwinCircuit.h"
#include "plugins/twinparts/TwinPowerCabBlock.h"

namespace jp
{

/**
 * @brief The output of a Fender Twin Reverb (AB763) as a stereo pedal: per channel a TwinPowerCabBlock (V4B, phase
 * inverter and 6L6GC power section with feedback, one speaker of a 2x12 cabinet, level).
 *
 * Each input is read as V4B's grid node over TwinCircuit::c_lineVolts, so after Jays TwinPreamp (and Jays SpringTank)
 * the pedal finishes the amp; at Spread 0, fed the same signal on both inputs, both outputs are Jays Twin's. The left
 * channel runs the left speaker (peaks a little lower and deeper), the right channel the right one (higher,
 * shallower), Spread times the cabinet's spread apart; the channels share only their settings. Real-time rules as
 * TwinPowerCabBlock; process() reads both inputs of a sample before it writes, so any buffer sharing works.
 *
 * Setters take the plugin port values: level in dB, cabinet 0 or 1 (Jensen, Bludotone), spread 0 to 2.
 */
class JaysTwinCabPedal
{
  public:
    static constexpr float c_defaultLevel{TwinPowerCabBlock::c_defaultLevel};
    static constexpr float c_defaultCabinet{TwinPowerCabBlock::c_defaultCabinet};
    static constexpr float c_defaultSpread{1.0f};

    JaysTwinCabPedal()
    {
        setSpread(c_defaultSpread);
        reset();
    }

    void setSampleRate(const float sampleRate)
    {
        m_left.setSampleRate(sampleRate);
        m_right.setSampleRate(sampleRate, m_left);
    }

    void setLevel(const float db) noexcept
    {
        m_left.setLevel(db);
        m_right.setLevel(db);
    }

    void setCabinet(const float value) noexcept
    {
        m_left.setCabinet(value);
        m_right.setCabinet(value);
    }

    void setSpread(const float value) noexcept
    {
        m_left.setSpread(value);
        m_right.setSpread(value);
    }

    void reset() noexcept
    {
        m_left.reset();
        m_right.reset();
    }

    void process(const float* const* in, float* const* out, const size_t numSamples) noexcept
    {
        for (size_t i = 0; i < numSamples; ++i)
        {
            const float left = in[0][i] * TwinCircuit::c_lineVolts;
            const float right = in[1][i] * TwinCircuit::c_lineVolts;
            out[0][i] = m_left.process(left);
            out[1][i] = m_right.process(right);
        }
    }

    [[nodiscard]] const TwinPowerCabBlock& getLeft() const noexcept
    {
        return m_left;
    }

    [[nodiscard]] const TwinPowerCabBlock& getRight() const noexcept
    {
        return m_right;
    }

  private:
    TwinPowerCabBlock m_left{TwinCabinetSide::Left};
    TwinPowerCabBlock m_right{m_left, TwinCabinetSide::Right}; ///< after m_left: copies its stage tables
};

}
