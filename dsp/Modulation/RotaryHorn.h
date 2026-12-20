#pragma once

#include <algorithm>
#include <array>
#include <cmath>
#include <cstddef>
#include <vector>

#include "dsp/Modulation/RotaryMics.h"
#include "dsp/Numbers/Interpolation.h"
#include "dsp/Parameters/ParameterSmoothing.h"

namespace jp
{

/// The walls of the horn's cabinet as bounces (RotaryHorn): the direction the ray leaves along, measured in turns from
/// the mic, the path it adds (out and back, 2 w) and its weight. A box 0.7 m wide and 0.5 m deep, the horn at its
/// centre, the mic 0.75 m away, the wall reflection 0.5: the experimental numbers of the plan, not a measured cabinet.
struct RotaryCabinet
{
    struct Bounce
    {
        float offset;
        float extraMetres;
        float weight;
    };

    static constexpr float c_wallReflection{0.5f};
    static constexpr float c_micMetres{0.75f};
    static constexpr float c_halfDepth{0.25f};
    static constexpr float c_halfWidth{0.35f};

    static constexpr Bounce bounce(const float offset, const float wallMetres) noexcept
    {
        return {offset, 2.f * wallMetres, c_wallReflection * c_micMetres / (c_micMetres + 2.f * wallMetres)};
    }

    static constexpr Bounce rear() noexcept
    {
        return bounce(0.5f, c_halfDepth);
    }

    static constexpr Bounce left() noexcept
    {
        return bounce(0.25f, c_halfWidth);
    }

    static constexpr Bounce right() noexcept
    {
        return bounce(-0.25f, c_halfWidth);
    }
};

/**
 * @brief The horn of a rotary speaker as two virtual mics hear it: Doppler shift by a delay that follows the distance
 * to the turning mouth, and amplitude modulation from its direction.
 *
 * step() takes one sample and the rotor angle in turns (RotaryMics) and keeps no phase of its own. For each mic
 * - delay = base delay - (radius / c) cos(2 pi (theta - phi)): shortest when the horn faces the mic. The line is read
 *   with a 4-point Hermite interpolation, which is exact at whole delays and loses level towards a quarter of the
 *   sample rate and above between them.
 * - gain = 1 - depth (1 - cos(2 pi (theta - phi))) / 2: 1 facing the mic, 1 - depth facing away.
 * - lowpass, by setAngleFilter(amount): a real horn radiates the highs more narrowly, so the treble falls faster than
 *   the bass as it turns away from a mic. A one-pole lowpass per mic whose coefficient moves linearly with how far
 *   the horn has turned away: a = 1 - t (1 - a_away), t = amount (1 - cos(2 pi (theta - phi))) / 2, 0 facing the mic.
 *   a_away is the coefficient of a one-pole at c_awayHz (w / (1 + w), w = 2 pi c_awayHz / fs): the cutoff at full
 *   amount, facing directly away. Linear in the coefficient, so that no exp or pow runs per sample. At an amount of 0
 *   the output is the unfiltered one. The numbers are a choice by ear, not a measured horn (Smith et al. calibrate such
 *   filters on a real horn).
 * - early reflections, by setReflections(amount): the cabinet's walls as three bounces per mic (rear, left, right of
 *   the horn). A bounce leaves the horn along a fixed direction relative to the mic (c_bounces: 180, +90 and -90
 *   degrees), goes to the wall and back, and reaches the mic later, so for each bounce
 *   delay = base delay + 2 w / c - (radius / c) cos(2 pi (theta - phi - offset)) and the gain of the horn's amplitude
 *   modulation along that ray; a rear bounce is loudest when the horn faces away from the mic. Each bounce is weighted
 *   by RotaryCabinet::c_wallReflection x c_micMetres / (c_micMetres + 2 w); the sum goes through a one-pole lowpass at
 *   c_reflectionHz (absorption) and is added to the direct signal, scaled by the amount. The cabinet (0.7 m wide,
 *   0.5 m deep, the horn at its centre, the mic 0.75 m away) and the coefficient are the experimental numbers of the
 *   plan, not a measured cabinet. A mic outside the cabinet gets no bounce off the front, whose image would arrive
 *   before the direct sound, so the image method (Allen and Berkley) is only the model for the delays and the
 *   weights, not a simulation of the room. At an amount of 0 nothing is computed and the output is the one without.
 * followed by the crosstalk. The peak pitch deviation of a turning rotor is radius * 2 pi * f / c.
 *
 * Radius, depth, mic angle, crosstalk, the filter and the reflection amount glide with a time constant of
 * c_smoothingMs; theta is used as it comes, so the source of the angle must be continuous (a wrap from 1 to 0 is).
 * @see J. O. Smith, S. Serafin, J. Abel, D. Berners, "Doppler simulation and the Leslie", DAFx-02, 2002
 *
 * setSampleRate() allocates; everything else is real-time safe.
 */
class RotaryHorn
{
  public:
    static constexpr float c_minRadius{0.05f};
    static constexpr float c_smoothingMs{20.f};
    static constexpr float c_awayHz{2000.f};
    static constexpr float c_reflectionHz{4000.f};
    using Bounce = RotaryCabinet::Bounce;
    static constexpr std::array<Bounce, 3> c_bounces{RotaryCabinet::rear(), RotaryCabinet::left(),
                                                     RotaryCabinet::right()};

    struct Frame
    {
        float left{0.f};
        float right{0.f};
    };

    void setSampleRate(const float sampleRate)
    {
        m_sampleRate = sampleRate;
        m_baseDelay = static_cast<float>(RotaryMics::baseDelaySamples(sampleRate));
        const float w = 6.28318530717958647692f * c_awayHz / sampleRate;
        m_awayCoefficient = w / (1.f + w);
        const float wr = 6.28318530717958647692f * c_reflectionHz / sampleRate;
        m_reflectionCoefficient = wr / (1.f + wr);
        for (size_t i = 0; i < c_bounces.size(); ++i)
        {
            m_bounceSamples[i] = c_bounces[i].extraMetres / RotaryMics::c_speedOfSound * sampleRate;
        }
        size_t size = 1;
        while (size < static_cast<size_t>(c_bufferSeconds * sampleRate))
        {
            size *= 2;
        }
        m_buffer.assign(size, 0.f);
        for (auto* smoother : {&m_radius, &m_depth, &m_micAngle, &m_crosstalk, &m_angleFilter, &m_reflections})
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

    /// 0: no filter, 1: the lowpass closes to c_awayHz when the horn faces directly away from a mic.
    void setAngleFilter(const float amount) noexcept
    {
        m_angleFilter.setTarget(std::clamp(amount, 0.f, 1.f));
    }

    /// 0: no reflections, 1: the cabinet's bounces added to the direct sound; changes glide.
    void setReflections(const float amount) noexcept
    {
        m_reflections.setTarget(std::clamp(amount, 0.f, 1.f));
    }

    /// Clears the line and snaps the settings to their targets.
    void reset() noexcept
    {
        std::fill(m_buffer.begin(), m_buffer.end(), 0.f);
        for (auto* smoother : {&m_radius, &m_depth, &m_micAngle, &m_crosstalk, &m_angleFilter, &m_reflections})
        {
            smoother->snapTo(smoother->getTarget());
        }
        m_left = Channel{};
        m_right = Channel{};
        m_write = 0;
    }

    [[nodiscard]] Frame step(const float in, const float theta) noexcept
    {
        m_buffer[m_write] = in;
        const float swing = m_radius.next() / RotaryMics::c_speedOfSound * m_sampleRate;
        const float depth = m_depth.next();
        const float half = 0.5f * m_micAngle.next();
        const float filter = m_angleFilter.next();
        const float reflections = m_reflections.next();
        Frame out{mic(theta, -half, swing, depth, filter, reflections, m_left),
                  mic(theta, half, swing, depth, filter, reflections, m_right)};
        RotaryMics::mix(out.left, out.right, m_crosstalk.next());
        m_write = (m_write + 1) & (m_buffer.size() - 1);
        return out;
    }

  private:
    static constexpr float c_bufferSeconds{0.01f};

    /// The lowpass states of one mic.
    struct Channel
    {
        float angle{0.f};
        float reflection{0.f};
    };

    [[nodiscard]] float mic(const float theta, const float phi, const float swing, const float depth,
                            const float filter, const float reflections, Channel& channel) const noexcept
    {
        const float facing = RotaryMics::facing(theta, phi);
        const float gain = 1.f - 0.5f * depth * (1.f - facing);
        float x = gain * read(m_baseDelay - swing * facing);
        if (filter == 0.f)
        {
            channel.angle = x;
        }
        else
        {
            const float away = 0.5f * filter * (1.f - facing);
            channel.angle += (1.f - away * (1.f - m_awayCoefficient)) * (x - channel.angle);
            x = channel.angle;
        }
        if (reflections == 0.f)
        {
            channel.reflection = 0.f;
            return x;
        }
        channel.reflection += m_reflectionCoefficient * (bounces(theta, phi, swing, depth) - channel.reflection);
        return x + reflections * channel.reflection;
    }

    /// The sum of the wall bounces for one mic, before the absorption.
    [[nodiscard]] float bounces(const float theta, const float phi, const float swing, const float depth) const noexcept
    {
        float sum = 0.f;
        for (size_t i = 0; i < c_bounces.size(); ++i)
        {
            const float facing = RotaryMics::facing(theta, phi + c_bounces[i].offset);
            const float gain = 1.f - 0.5f * depth * (1.f - facing);
            sum += c_bounces[i].weight * gain * read(m_baseDelay + m_bounceSamples[i] - swing * facing);
        }
        return sum;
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
    OnePoleSmoother m_radius;      // m
    OnePoleSmoother m_depth;       // 0 to 1
    OnePoleSmoother m_micAngle;    // turns
    OnePoleSmoother m_crosstalk;   // 0 to 1
    OnePoleSmoother m_angleFilter; // 0 to 1
    OnePoleSmoother m_reflections; // 0 to 1
    Channel m_left;
    Channel m_right;
    std::array<float, 3> m_bounceSamples{};
    float m_sampleRate{48000.f};
    float m_baseDelay{44.f};
    float m_awayCoefficient{0.2f};
    float m_reflectionCoefficient{0.4f};
    size_t m_write{0};
};

}
