#pragma once

#include <algorithm>
#include <cstddef>
#include <vector>

#include "dsp/Modulation/RotaryMics.h"
#include "dsp/Parameters/ParameterSmoothing.h"

namespace jp
{

/**
 * @brief The drum of a rotary speaker as two virtual mics hear it: amplitude modulation from the direction of its
 * opening, behind the same base delay as the horn (RotaryMics), and no Doppler shift.
 *
 * step() takes one sample and the rotor angle in turns and keeps no phase of its own. For each mic
 * gain = 1 - depth (1 - cos(2 pi (theta - phi))) / 2, followed by the crosstalk. The base delay makes this path
 * arrive with the horn's, so that the two bands of a crossover sum as they did before it.
 *
 * Depth, mic angle and crosstalk glide with a time constant of c_smoothingMs.
 *
 * setSampleRate() allocates; everything else is real-time safe.
 */
class RotaryDrum
{
  public:
    static constexpr float c_smoothingMs{20.f};

    struct Frame
    {
        float left{0.f};
        float right{0.f};
    };

    void setSampleRate(const float sampleRate)
    {
        m_buffer.assign(RotaryMics::baseDelaySamples(sampleRate), 0.f);
        for (auto* smoother : {&m_depth, &m_micAngle, &m_crosstalk})
        {
            smoother->setTimeMs(c_smoothingMs);
            smoother->setSampleRate(sampleRate);
        }
        reset();
    }

    void setDepth(const float depth) noexcept
    {
        m_depth.setTarget(std::clamp(depth, 0.f, 1.f));
    }

    /// The angle between the two mics, 0 to 180 degrees.
    void setMicAngle(const float degrees) noexcept
    {
        m_micAngle.setTarget(std::clamp(degrees, 0.f, 180.f) / 360.f);
    }

    void setCrosstalk(const float crosstalk) noexcept
    {
        m_crosstalk.setTarget(std::clamp(crosstalk, 0.f, 1.f));
    }

    /// Clears the delay and snaps the settings to their targets.
    void reset() noexcept
    {
        std::fill(m_buffer.begin(), m_buffer.end(), 0.f);
        for (auto* smoother : {&m_depth, &m_micAngle, &m_crosstalk})
        {
            smoother->snapTo(smoother->getTarget());
        }
        m_position = 0;
    }

    [[nodiscard]] Frame step(const float in, const float theta) noexcept
    {
        const float delayed = m_buffer[m_position];
        m_buffer[m_position] = in;
        m_position = m_position + 1 == m_buffer.size() ? 0 : m_position + 1;
        const float depth = m_depth.next();
        const float half = 0.5f * m_micAngle.next();
        Frame out{delayed * gain(theta, -half, depth), delayed * gain(theta, half, depth)};
        RotaryMics::mix(out.left, out.right, m_crosstalk.next());
        return out;
    }

  private:
    [[nodiscard]] static float gain(const float theta, const float phi, const float depth) noexcept
    {
        return 1.f - 0.5f * depth * (1.f - RotaryMics::facing(theta, phi));
    }

    std::vector<float> m_buffer;
    OnePoleSmoother m_depth;     // 0 to 1
    OnePoleSmoother m_micAngle;  // turns
    OnePoleSmoother m_crosstalk; // 0 to 1
    size_t m_position{0};
};

}
