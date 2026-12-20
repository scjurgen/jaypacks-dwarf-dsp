#pragma once

#include <algorithm>
#include <cstddef>
#include <vector>

#include "dsp/Modulation/RotaryMics.h"
#include "dsp/Numbers/Interpolation.h"
#include "dsp/Parameters/ParameterSmoothing.h"

namespace jp
{

/**
 * @brief The drum of a rotary speaker as two virtual mics hear it: amplitude modulation from the direction of its
 * opening, behind the same base delay as the horn (RotaryMics), and optionally a small Doppler shift.
 *
 * step() takes one sample and the rotor angle in turns and keeps no phase of its own. For each mic
 * - gain = 1 - depth (1 - cos(2 pi (theta - phi))) / 2,
 * - delay = base delay - swing cos(2 pi (theta - phi)), shortest when the opening faces the mic, as for the horn;
 *   swing is the setDoppler() value in milliseconds, 0 by default. The line is read with a 4-point Hermite
 *   interpolation (RotaryHorn); with a swing of 0 the read is the whole-sample delay and the output is the plain
 *   delayed, weighted input.
 * followed by the crosstalk. The base delay makes this path arrive with the horn's, so that the two bands of a
 * crossover sum as they did before it. The peak pitch deviation of a turning rotor is f 2 pi f_rot swing.
 *
 * Depth, mic angle, crosstalk and Doppler glide with a time constant of c_smoothingMs. The Doppler setting is an
 * experimental clamp (c_maxDopplerMs), not a measured property of a drum.
 *
 * setSampleRate() allocates; everything else is real-time safe.
 */
class RotaryDrum
{
  public:
    static constexpr float c_smoothingMs{20.f};
    static constexpr float c_maxDopplerMs{0.75f};

    struct Frame
    {
        float left{0.f};
        float right{0.f};
    };

    void setSampleRate(const float sampleRate)
    {
        m_sampleRate = sampleRate;
        m_baseDelay = static_cast<float>(RotaryMics::baseDelaySamples(sampleRate));
        const auto longest = static_cast<size_t>(m_baseDelay + 0.001f * c_maxDopplerMs * sampleRate) + 4;
        size_t size = 1;
        while (size < longest)
        {
            size *= 2;
        }
        m_buffer.assign(size, 0.f);
        for (auto* smoother : {&m_depth, &m_micAngle, &m_crosstalk, &m_doppler})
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

    /// The peak swing of the delay in milliseconds, 0 to c_maxDopplerMs.
    void setDoppler(const float milliseconds) noexcept
    {
        m_doppler.setTarget(std::clamp(milliseconds, 0.f, c_maxDopplerMs));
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
        for (auto* smoother : {&m_depth, &m_micAngle, &m_crosstalk, &m_doppler})
        {
            smoother->snapTo(smoother->getTarget());
        }
        m_write = 0;
    }

    [[nodiscard]] Frame step(const float in, const float theta) noexcept
    {
        m_buffer[m_write] = in;
        const float swing = m_doppler.next() * 0.001f * m_sampleRate;
        const float depth = m_depth.next();
        const float half = 0.5f * m_micAngle.next();
        Frame out{mic(theta, -half, swing, depth), mic(theta, half, swing, depth)};
        RotaryMics::mix(out.left, out.right, m_crosstalk.next());
        m_write = (m_write + 1) & (m_buffer.size() - 1);
        return out;
    }

  private:
    [[nodiscard]] float mic(const float theta, const float phi, const float swing, const float depth) const noexcept
    {
        const float facing = RotaryMics::facing(theta, phi);
        return (1.f - 0.5f * depth * (1.f - facing)) * read(m_baseDelay - swing * facing);
    }

    /// The signal `delay` samples ago; the delay is at least 1. A delay of whole samples (a swing of 0) is read as it
    /// is, without the interpolation.
    [[nodiscard]] float read(const float delay) const noexcept
    {
        const auto whole = static_cast<size_t>(delay);
        const size_t mask = m_buffer.size() - 1;
        const size_t newest = m_write + m_buffer.size() - whole + 1;
        const float fraction = delay - static_cast<float>(whole);
        if (fraction == 0.f)
        {
            return m_buffer[(newest - 1) & mask];
        }
        const float window[4]{m_buffer[newest & mask], m_buffer[(newest - 1) & mask], m_buffer[(newest - 2) & mask],
                              m_buffer[(newest - 3) & mask]};
        return hermite43x(window, fraction);
    }

    std::vector<float> m_buffer;
    OnePoleSmoother m_depth;     // 0 to 1
    OnePoleSmoother m_micAngle;  // turns
    OnePoleSmoother m_crosstalk; // 0 to 1
    OnePoleSmoother m_doppler;   // ms
    float m_sampleRate{48000.f};
    float m_baseDelay{44.f};
    size_t m_write{0};
};

}
