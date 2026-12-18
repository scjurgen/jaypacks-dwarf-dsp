#pragma once

#include <algorithm>
#include <cmath>
#include <cstddef>

#include "dsp/Modulation/DimensionChorus.h"
#include "dsp/Parameters/ParameterSmoothing.h"

namespace jp
{

/**
 * @brief The pedal Jays Chorus: DimensionChorus with the Speed and Depth knobs of Jays Twin and a stereo or mono input.
 *
 * Speed 0 to 10 is geometric from 0.1 to 4 Hz, Depth 0 to 10 a swing of up to 3 ms (the mapping of AbacDsp's Jays
 * Twin, examples/jaystwin); Depth 0 is the exact bypass. With the input set to mono the left input takes the place of
 * the right one, for the delay and the dry signal. Depth and the input switch glide in 20 ms; a speed change only
 * changes the rate of the LFO, its phase goes on. No latency.
 *
 * setSampleRate() allocates; process() and the setters are real-time safe. process() works in place.
 */
class JaysChorusPedal
{
  public:
    static constexpr float c_minHz{0.1f};
    static constexpr float c_maxHz{4.f};
    static constexpr float c_maxDepthMs{3.f};
    static constexpr float c_offMs{1e-3f}; ///< a smoothed depth below this is off
    static constexpr float c_smoothingMs{20.f};
    static constexpr float c_defaultKnob{5.f};

    JaysChorusPedal()
    {
        m_depth.setTimeMs(c_smoothingMs);
        m_mono.setTimeMs(c_smoothingMs);
        setSpeed(c_defaultKnob);
        setDepth(c_defaultKnob);
        setSampleRate(48000.f);
    }

    void setSampleRate(const float sampleRate)
    {
        m_chorus.setSampleRate(sampleRate);
        m_depth.setSampleRate(sampleRate);
        m_mono.setSampleRate(sampleRate);
        reset();
    }

    void setSpeed(const float knob) noexcept
    {
        m_chorus.setSpeedHz(c_minHz * std::pow(c_maxHz / c_minHz, std::clamp(knob, 0.f, 10.f) / 10.f));
    }

    void setDepth(const float knob) noexcept
    {
        m_depth.setTarget(std::clamp(knob, 0.f, 10.f) / 10.f * c_maxDepthMs);
    }

    /// 0: stereo, 1: mono from the left input.
    void setInput(const float value) noexcept
    {
        m_mono.setTarget(value > 0.5f ? 1.f : 0.f);
    }

    /// Clears the delays and snaps the settings to their targets.
    void reset() noexcept
    {
        m_depth.snapTo(m_depth.getTarget());
        m_mono.snapTo(m_mono.getTarget());
        m_chorus.reset();
    }

    void process(const float* const* in, float* const* out, const size_t numSamples) noexcept
    {
        for (size_t i = 0; i < numSamples; ++i)
        {
            const float left = in[0][i];
            const float other = in[1][i];
            const float mono = m_mono.next();
            const float right = mono == 1.f ? left : other + mono * (left - other);
            const float depth = m_depth.next();
            m_chorus.setDepthMs(depth < c_offMs ? 0.f : depth);
            const auto [l, r] = m_chorus.step(left, right);
            out[0][i] = l;
            out[1][i] = r;
        }
    }

  private:
    DimensionChorus m_chorus;
    OnePoleSmoother m_depth; // ms
    OnePoleSmoother m_mono;  // 0 stereo, 1 mono
};

}
