#pragma once

#include <algorithm>
#include <cmath>
#include <cstddef>
#include <vector>

#include "dsp/Modulation/RotaryMics.h"
#include "dsp/Numbers/Interpolation.h"
#include "dsp/Parameters/ParameterSmoothing.h"

namespace jp
{

/**
 * @brief The horn of a rotary speaker as two virtual mics hear it: Doppler shift by a delay that follows the distance
 * to the turning mouth, and amplitude modulation from its direction.
 *
 * step() takes one sample and the rotor angle in turns (RotaryMics) and keeps no phase of its own. For each mic
 * - delay = base delay - (radius / c) cos(2 pi (theta - phi)): shortest when the horn faces the mic. The line is read
 *   with a 4-point Hermite interpolation, which is exact at whole delays and loses level towards a quarter of the
 *   sample rate and above between them.
 * - gain = 1 - depth (1 - cos(2 pi (theta - phi))) / 2: 1 facing the mic, 1 - depth facing away.
 * followed by the crosstalk. The peak pitch deviation of a turning rotor is radius * 2 pi * f / c.
 *
 * Radius, depth, mic angle and crosstalk glide with a time constant of c_smoothingMs; theta is used as it comes, so
 * the source of the angle must be continuous (a wrap from 1 to 0 is).
 * @see J. O. Smith, S. Serafin, J. Abel, D. Berners, "Doppler simulation and the Leslie", DAFx-02, 2002
 *
 * setSampleRate() allocates; everything else is real-time safe.
 */
class RotaryHorn
{
  public:
    static constexpr float c_minRadius{0.05f};
    static constexpr float c_smoothingMs{20.f};

    struct Frame
    {
        float left{0.f};
        float right{0.f};
    };

    void setSampleRate(const float sampleRate)
    {
        m_sampleRate = sampleRate;
        m_baseDelay = static_cast<float>(RotaryMics::baseDelaySamples(sampleRate));
        size_t size = 1;
        while (size < static_cast<size_t>(c_bufferSeconds * sampleRate))
        {
            size *= 2;
        }
        m_buffer.assign(size, 0.f);
        for (auto* smoother : {&m_radius, &m_depth, &m_micAngle, &m_crosstalk})
        {
            smoother->setTimeMs(c_smoothingMs);
            smoother->setSampleRate(sampleRate);
        }
        reset();
    }

    void setRadius(const float metres) noexcept
    {
        m_radius.setTarget(std::clamp(metres, c_minRadius, RotaryMics::c_maxRadius));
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

    /// Clears the line and snaps the settings to their targets.
    void reset() noexcept
    {
        std::fill(m_buffer.begin(), m_buffer.end(), 0.f);
        for (auto* smoother : {&m_radius, &m_depth, &m_micAngle, &m_crosstalk})
        {
            smoother->snapTo(smoother->getTarget());
        }
        m_write = 0;
    }

    [[nodiscard]] Frame step(const float in, const float theta) noexcept
    {
        m_buffer[m_write] = in;
        const float swing = m_radius.next() / RotaryMics::c_speedOfSound * m_sampleRate;
        const float depth = m_depth.next();
        const float half = 0.5f * m_micAngle.next();
        Frame out{mic(theta, -half, swing, depth), mic(theta, half, swing, depth)};
        RotaryMics::mix(out.left, out.right, m_crosstalk.next());
        m_write = (m_write + 1) & (m_buffer.size() - 1);
        return out;
    }

  private:
    static constexpr float c_bufferSeconds{0.01f};

    [[nodiscard]] float mic(const float theta, const float phi, const float swing, const float depth) const noexcept
    {
        const float facing = RotaryMics::facing(theta, phi);
        const float gain = 1.f - 0.5f * depth * (1.f - facing);
        return gain * read(m_baseDelay - swing * facing);
    }

    /// The signal `delay` samples ago; the delay is at least 1.
    [[nodiscard]] float read(const float delay) const noexcept
    {
        const auto whole = static_cast<size_t>(delay);
        const size_t mask = m_buffer.size() - 1;
        const size_t newest = m_write + m_buffer.size() - whole + 1;
        const float window[4]{m_buffer[newest & mask], m_buffer[(newest - 1) & mask], m_buffer[(newest - 2) & mask],
                              m_buffer[(newest - 3) & mask]};
        return hermite43x(window, delay - static_cast<float>(whole));
    }

    std::vector<float> m_buffer;
    OnePoleSmoother m_radius;    // m
    OnePoleSmoother m_depth;     // 0 to 1
    OnePoleSmoother m_micAngle;  // turns
    OnePoleSmoother m_crosstalk; // 0 to 1
    float m_sampleRate{48000.f};
    float m_baseDelay{44.f};
    size_t m_write{0};
};

}
