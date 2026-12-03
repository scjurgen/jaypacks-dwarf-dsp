#pragma once

#include <array>
#include <cmath>
#include <cstddef>
#include <cstdint>

#include "dsp/Numbers/Random.h"

namespace jp
{

/**
 * @brief The jolts of a spring tank when its amplifier is kicked: a few half-sine pulses per kick, to be added at the
 * tank's input.
 *
 * A kicked or pushed combo moves the tank's frame and transducers while the springs lag behind; the transducers'
 * magnets swing against their pole pieces and the springs get a broadband push at their ends, which they turn into
 * the familiar crash (R. Elliott, "Care and Feeding of Spring Reverb Tanks": tanks need protection against
 * vibration, and a bump that lets the magnets touch "generate[s] lots of unpleasant noise"). No source gives the
 * shape of that push, so the episode below is a choice by listening, not a measurement:
 * - the main bump, strength c_mainStrength (uniform), random sign;
 * - 0 to c_maxRattles rattles (a spring or magnet touching the frame), each c_rattleDelay after the main bump,
 *   c_rattleStrength of it, random sign;
 * - the cabinet rocking back once, c_rockBackDelay after the main bump, c_rockBackStrength of it, opposite sign.
 * Every pulse is one half-sine of c_pulseSeconds (uniform), so it starts and ends at zero. next() returns the sum
 * of the running pulses in units of a full jolt (a pulse of strength 1 peaks at 1).
 *
 * kick() starts a new episode now: pulses already running end as they are (no click), pulses of the previous
 * episode that have not started yet are dropped. The draws come from a seeded jp::Random, so a seed gives the same
 * episodes on every platform; reset() reseeds. No allocation; everything is real-time safe.
 */
class TankKick
{
  public:
    struct Range
    {
        float low;
        float high;
    };

    struct Pulse
    {
        uint64_t start;
        uint64_t length;
        float strength;
    };

    static constexpr Range c_mainStrength{0.6f, 1.0f};
    static constexpr size_t c_maxRattles{2};
    static constexpr Range c_rattleDelay{0.020f, 0.060f};
    static constexpr Range c_rattleStrength{0.15f, 0.35f};
    static constexpr Range c_rockBackDelay{0.3f, 0.6f};
    static constexpr Range c_rockBackStrength{0.2f, 0.4f};
    static constexpr Range c_pulseSeconds{0.003f, 0.008f};
    /// Pulses of one episode: the main bump, the rattles, the rock back.
    static constexpr size_t c_episodePulses{2 + c_maxRattles};
    /// Room for a new episode plus the running pulses of the one before.
    static constexpr size_t c_maxPulses{2 * c_episodePulses};

    explicit TankKick(const float sampleRate, const uint64_t seedValue = Random::c_defaultSeed) noexcept
        : m_sampleRate{sampleRate}
        , m_seed{seedValue}
        , m_random{seedValue}
    {
    }

    void setSampleRate(const float sampleRate) noexcept
    {
        m_sampleRate = sampleRate;
    }

    /// Drops every pulse and reseeds: the next kicks repeat those after construction.
    void reset() noexcept
    {
        m_random.seed(m_seed);
        m_count = 0;
        m_time = 0;
    }

    /// Starts an episode at the next sample.
    void kick() noexcept
    {
        size_t kept = 0;
        for (size_t i = 0; i < m_count; ++i)
        {
            if (m_pulses[i].start < m_time)
            {
                m_pulses[kept++] = m_pulses[i];
            }
        }
        m_count = kept;
        const float main = draw(c_mainStrength) * (m_random.uniform() < 0.5f ? -1.0f : 1.0f);
        add(0.0f, main);
        const auto rattles = static_cast<size_t>(m_random.uniform() * static_cast<float>(c_maxRattles + 1));
        for (size_t i = 0; i < rattles && i < c_maxRattles; ++i)
        {
            const float delay = draw(c_rattleDelay);
            const float sign = m_random.uniform() < 0.5f ? -1.0f : 1.0f;
            add(delay, std::abs(main) * draw(c_rattleStrength) * sign);
        }
        const float delay = draw(c_rockBackDelay);
        add(delay, -main * draw(c_rockBackStrength));
    }

    [[nodiscard]] float next() noexcept
    {
        float sum = 0.0f;
        size_t kept = 0;
        for (size_t i = 0; i < m_count; ++i)
        {
            const Pulse& p = m_pulses[i];
            if (m_time >= p.start + p.length)
            {
                continue;
            }
            if (m_time >= p.start)
            {
                const auto phase = static_cast<float>(m_time - p.start) / static_cast<float>(p.length);
                sum += p.strength * std::sin(c_pi * phase);
            }
            m_pulses[kept++] = p;
        }
        m_count = kept;
        ++m_time;
        return sum;
    }

    /// True while a pulse is running or waiting.
    [[nodiscard]] bool active() const noexcept
    {
        return m_count != 0;
    }

    /// Number of pulses running or waiting (for tests).
    [[nodiscard]] size_t pulseCount() const noexcept
    {
        return m_count;
    }

    /// A running or waiting pulse; start and length in samples, start counted from the last reset().
    [[nodiscard]] const Pulse& pulse(const size_t index) const noexcept
    {
        return m_pulses[index];
    }

    /// Samples since the last reset().
    [[nodiscard]] uint64_t time() const noexcept
    {
        return m_time;
    }

  private:
    static constexpr float c_pi{3.14159265358979f};

    [[nodiscard]] float draw(const Range& range) noexcept
    {
        return range.low + (range.high - range.low) * m_random.uniform();
    }

    void add(const float delaySeconds, const float strength) noexcept
    {
        if (m_count == c_maxPulses)
        {
            return;
        }
        const auto length = static_cast<uint64_t>(std::lround(draw(c_pulseSeconds) * m_sampleRate));
        m_pulses[m_count++] = {m_time + static_cast<uint64_t>(std::lround(delaySeconds * m_sampleRate)),
                               length > 1 ? length : 2, strength};
    }

    float m_sampleRate;
    uint64_t m_seed;
    Random m_random;
    std::array<Pulse, c_maxPulses> m_pulses{};
    size_t m_count{0};
    uint64_t m_time{0};
};

}
