#pragma once

#include <algorithm>
#include <cstddef>

#include "dsp/Dynamics/NoiseGate.h"

namespace jp
{

/**
 * @brief A mono noise gate with two controls, Threshold and Release, around jp::NoiseGate (attack, hold, hysteresis
 * and the muting of a closed gate are fixed there).
 *
 * The output is the input times the gate's gain: bit for bit the input while the gate is fully open, exactly 0 while
 * it is closed. Neither control needs smoothing (see NoiseGate). Real-time safe, works in place.
 *
 * Setters take the plugin port values: threshold in dBFS, release in ms.
 */
class JaysGatePedal
{
  public:
    static constexpr float c_minThreshold{-90.0f};
    static constexpr float c_maxThreshold{-20.0f};
    static constexpr float c_defaultThreshold{-70.0f};
    static constexpr float c_minRelease{20.0f};
    static constexpr float c_maxRelease{4000.0f};
    static constexpr float c_defaultRelease{500.0f};

    JaysGatePedal() noexcept
    {
        setThreshold(c_defaultThreshold);
        setRelease(c_defaultRelease);
    }

    void setSampleRate(const float sampleRate) noexcept
    {
        m_gate.setSampleRate(sampleRate);
    }

    void setThreshold(const float db) noexcept
    {
        m_gate.setThresholdDb(std::clamp(db, c_minThreshold, c_maxThreshold));
    }

    void setRelease(const float milliseconds) noexcept
    {
        m_gate.setReleaseMs(std::clamp(milliseconds, c_minRelease, c_maxRelease));
    }

    void reset() noexcept
    {
        m_gate.reset();
    }

    void process(const float* in, float* out, const size_t numSamples) noexcept
    {
        for (size_t i = 0; i < numSamples; ++i)
        {
            const float x = in[i];
            out[i] = x * m_gate.process(x);
        }
    }

  private:
    NoiseGate m_gate;
};

}
