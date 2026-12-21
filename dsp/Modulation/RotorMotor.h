#pragma once

#include <algorithm>
#include <cmath>
#include <cstddef>

namespace jp
{

/**
 * @brief The motion of one rotor of a rotary speaker: its angle in turns, driven towards stop, slow or fast with a
 * limited rate, and optionally braked to rest at a chosen angle.
 *
 * Accel and brake times are the time over the full range between rest and the fast speed: the speed changes by
 * fast / accel time (or fast / brake time) per second, also between slow and fast. step() advances one sample and
 * returns the angle in [0, 1); only the speed is ever ramped, the angle is its integral and never jumps.
 *
 * setCurve(c) blends that linear ramp (0) with a first-order lag (1): per sample the speed moves by (1 - c) times the
 * linear step plus c times the share 1 - exp(-1 / (tau fs)) of the way to the target, tau = time / 5 (the lag is at
 * 99.3 percent of a full-range change after the time), and snaps to the target within c_snapHz. The shape is a choice
 * by ear: no measured spin-up curve of a real Leslie is known, only rise and fall times. The curve does not touch the
 * aligned stop (below), whose exact landing needs its constant deceleration.
 *
 * A change of mode takes effect after the switch delay; a further change in between restarts the delay, and a change
 * back to the mode in effect cancels it.
 *
 * Stop with setStopAligned(true): when the stop takes effect, the rotor keeps turning (at its speed, at least the
 * slow speed) until a constant deceleration of the brake rate, v = sqrt(2 a d), brings it to rest at the stop angle
 * d turns ahead. It therefore takes longer than the brake time. The last step, at most one sample of movement, sets
 * the angle exactly. A rotor at rest in Stop is placed at once by a new stop angle (a manual turn of the rotor, so the
 * angle can be set by hand), and one still braking re-plans its landing; the rotor starts moving only with slow or
 * fast. Without alignment the speed ramps to 0 and the angle stays where it lands.
 *
 * reset() puts the rotor where the mode in effect would have it: at its speed, or at rest (at the stop angle if
 * aligned, else at 0). Real-time safe throughout.
 */
class RotorMotor
{
  public:
    enum class Mode
    {
        Stop,
        Slow,
        Fast
    };

    void setSampleRate(const float sampleRate) noexcept
    {
        m_sampleRate = static_cast<double>(sampleRate);
        updateLag();
    }

    void setSlowHz(const float hz) noexcept
    {
        m_slowHz = static_cast<double>(hz);
    }

    void setFastHz(const float hz) noexcept
    {
        m_fastHz = static_cast<double>(hz);
    }

    void setAccelSeconds(const float seconds) noexcept
    {
        m_accelSeconds = static_cast<double>(std::max(seconds, c_minSeconds));
        updateLag();
    }

    void setBrakeSeconds(const float seconds) noexcept
    {
        m_brakeSeconds = static_cast<double>(std::max(seconds, c_minSeconds));
        updateLag();
    }

    /// 0: linear ramps, 1: first-order lag; in between a blend of the two.
    void setCurve(const float curve) noexcept
    {
        m_curve = static_cast<double>(std::clamp(curve, 0.f, 1.f));
    }

    void setSwitchDelaySeconds(const float seconds) noexcept
    {
        m_delaySeconds = static_cast<double>(std::max(seconds, 0.f));
    }

    void setStopAligned(const bool aligned) noexcept
    {
        m_stopAligned = aligned;
    }

    void setStopAngle(const float turns) noexcept
    {
        m_stopAngle = wrap(static_cast<double>(turns));
        if (!m_stopAligned || m_mode != Mode::Stop)
        {
            return;
        }
        if (m_aligning)
        {
            planDistance();
        }
        else if (m_speed == 0.0)
        {
            m_angle = m_stopAngle;
        }
    }

    void setMode(const Mode mode) noexcept
    {
        if (mode == m_wanted)
        {
            return;
        }
        m_wanted = mode;
        m_delayLeft = mode == m_mode ? 0 : static_cast<size_t>(std::lround(m_delaySeconds * m_sampleRate));
    }

    void reset() noexcept
    {
        m_mode = m_wanted;
        m_delayLeft = 0;
        m_aligning = false;
        m_speed = modeHz();
        m_angle = m_mode == Mode::Stop && m_stopAligned ? m_stopAngle : 0.0;
    }

    [[nodiscard]] float step() noexcept
    {
        if (m_wanted != m_mode)
        {
            if (m_delayLeft == 0)
            {
                takeEffect();
            }
            else
            {
                --m_delayLeft;
            }
        }
        if (m_aligning)
        {
            stepAligning();
        }
        else
        {
            m_speed = curved(m_speed, modeHz());
            m_angle = wrap(m_angle + m_speed / m_sampleRate);
        }
        return static_cast<float>(m_angle);
    }

    [[nodiscard]] float speedHz() const noexcept
    {
        return static_cast<float>(m_speed);
    }

    [[nodiscard]] float angle() const noexcept
    {
        return static_cast<float>(m_angle);
    }

    [[nodiscard]] bool isAtRest() const noexcept
    {
        return m_speed == 0.0;
    }

  private:
    static constexpr float c_minSeconds{0.01f};

    [[nodiscard]] static double wrap(const double turns) noexcept
    {
        return turns - std::floor(turns);
    }

    [[nodiscard]] double modeHz() const noexcept
    {
        return m_mode == Mode::Slow ? m_slowHz : (m_mode == Mode::Fast ? m_fastHz : 0.0);
    }

    [[nodiscard]] double brakeRate() const noexcept
    {
        return m_fastHz / m_brakeSeconds;
    }

    /// The speed one sample later on its way to the target at a constant rate.
    [[nodiscard]] double slewed(const double speed, const double target) const noexcept
    {
        if (speed < target)
        {
            return std::min(target, speed + m_fastHz / (m_accelSeconds * m_sampleRate));
        }
        return std::max(target, speed - brakeRate() / m_sampleRate);
    }

    /// slewed(), blended with a first-order lag by the curve; exactly slewed() at a curve of 0.
    [[nodiscard]] double curved(const double speed, const double target) const noexcept
    {
        const double linear = slewed(speed, target);
        if (m_curve == 0.0)
        {
            return linear;
        }
        const double lag = speed + (target - speed) * (speed < target ? m_lagUp : m_lagDown);
        const double next = (1.0 - m_curve) * linear + m_curve * lag;
        return std::abs(target - next) < c_snapHz ? target : next;
    }

    void updateLag() noexcept
    {
        m_lagUp = 1.0 - std::exp(-5.0 / (m_accelSeconds * m_sampleRate));
        m_lagDown = 1.0 - std::exp(-5.0 / (m_brakeSeconds * m_sampleRate));
    }

    void takeEffect() noexcept
    {
        m_mode = m_wanted;
        m_aligning = false;
        if (m_mode != Mode::Stop || !m_stopAligned || m_speed == 0.0)
        {
            return;
        }
        m_holdSpeed = std::max(m_speed, m_slowHz);
        planDistance();
        m_aligning = true;
    }

    /// The distance ahead to the stop angle, a whole number of turns longer if the braking needs it.
    void planDistance() noexcept
    {
        const double needed = m_holdSpeed * m_holdSpeed / (2.0 * brakeRate());
        m_distance = wrap(m_stopAngle - m_angle);
        if (needed > m_distance)
        {
            m_distance += std::ceil(needed - m_distance);
        }
    }

    void stepAligning() noexcept
    {
        const double curve = std::sqrt(2.0 * brakeRate() * std::max(m_distance, 0.0));
        const double target = std::min(m_holdSpeed, curve);
        // downwards the speed follows the braking curve itself, so that no lag builds up
        m_speed = target < m_speed ? target : slewed(m_speed, target);
        const double move = m_speed / m_sampleRate;
        if (move >= m_distance || m_distance < c_arrived)
        {
            m_angle = m_stopAngle;
            m_speed = 0.0;
            m_aligning = false;
            return;
        }
        m_distance -= move;
        m_angle = wrap(m_angle + move);
    }

    static constexpr double c_arrived{1e-7};
    static constexpr double c_snapHz{0.001};

    double m_sampleRate{48000.0};
    double m_slowHz{0.8};
    double m_fastHz{6.7};
    double m_accelSeconds{1.2};
    double m_brakeSeconds{1.8};
    double m_delaySeconds{0.0};
    double m_curve{0.0};
    double m_lagUp{0.0};
    double m_lagDown{0.0};
    double m_stopAngle{0.0};
    double m_angle{0.0};
    double m_speed{0.0};
    double m_holdSpeed{0.0};
    double m_distance{0.0};
    size_t m_delayLeft{0};
    Mode m_wanted{Mode::Slow};
    Mode m_mode{Mode::Slow};
    bool m_stopAligned{false};
    bool m_aligning{false};
};

}
