#pragma once

#include <algorithm>
#include <array>
#include <cmath>
#include <cstddef>
#include <cstdint>

#include "dsp/Numbers/Random.h"

namespace jp
{

/**
 * @brief Key click of a drawbar organ: a noise burst of nine bumps, one per bouncing contact, for any number of keys.
 *
 * A bouncing contact switches its tone at random about every 0.1 ms. The spectrum of such a random telegraph signal is
 * that of white noise behind a one-pole lowpass (3.2 kHz at that rate), so noise stands in for the single bounces.
 *
 * Every strike adds its bumps to one power envelope, over one noise source: keys struck together add in power, as
 * independent bursts do, and cost nothing extra. Bump times, bump powers and the strike's loudness are drawn from a
 * seeded Random, so strikes differ and runs repeat. Silent and free of cost between strikes. Real-time safe.
 * @see https://doi.org/10.1121/1.5003796 (Moro, McPherson, Sandler 2017, contact bounces of the Hammond organ)
 * @see https://en.wikipedia.org/wiki/Telegraph_process
 */
class KeyClick
{
  public:
    static constexpr size_t c_contacts{9};
    static constexpr float c_defaultSeconds{0.008f};
    static constexpr float c_defaultBrightness{3200.0f};
    /// Loudness of a strike varies by up to this much in both directions.
    static constexpr float c_spreadDb{6.0f};

    explicit KeyClick(const float sampleRate, const uint64_t seedValue = Random::c_defaultSeed) noexcept
        : m_sampleRate{sampleRate}
        , m_seed{seedValue}
        , m_random{seedValue}
    {
        setLength(c_defaultSeconds);
        setBrightness(c_defaultBrightness);
    }

    /// Time that holds 95 % of the energy of a strike, for the strikes from now on.
    void setLength(const float seconds) noexcept
    {
        constexpr float c_shortest{0.0005f};
        const float samples = std::max(seconds, c_shortest) * m_sampleRate;
        m_spread = std::min(samples * c_spreadShare, static_cast<float>(c_longestSpread));
        m_decay = std::exp(-1.0f / (samples * c_decayShare));
    }

    /// Corner of the lowpass in Hz; the power of the click stays the same.
    void setBrightness(const float hz) noexcept
    {
        const float w = 2.0f * c_pi * std::min(hz / m_sampleRate, 0.45f);
        m_smoothing = 1.0f - std::exp(-w);
        m_makeUp = std::sqrt((2.0f - m_smoothing) / m_smoothing);
    }

    /// Drops everything that sounds or waits and reseeds.
    void reset() noexcept
    {
        m_waiting = {};
        m_power = 0.0f;
        m_lowpass = 0.0f;
        m_remaining = 0;
        m_random.seed(m_seed);
    }

    /// A key goes down at the next sample. The powers of the nine bumps sum to gain squared on average.
    void strike(const float gain) noexcept
    {
        const float loudness =
            std::pow(10.0f, c_spreadDb / 10.0f * (2.0f * m_random.uniform() - 1.0f)) * c_meanLoudness;
        const float power = gain * gain * loudness / static_cast<float>(c_contacts);
        for (size_t i = 0; i < c_contacts; ++i)
        {
            const float at = m_random.uniform() * m_spread;
            const float weight = -std::log(1.0f - m_random.uniform());
            m_waiting[(m_position + static_cast<size_t>(at)) & c_mask] += power * weight;
        }
        m_remaining = static_cast<size_t>(m_spread + c_tailDecays / -std::log(m_decay)) + 1;
    }

    [[nodiscard]] bool isActive() const noexcept
    {
        return m_remaining > 0;
    }

    [[nodiscard]] float step() noexcept
    {
        if (!isActive())
        {
            return 0.0f;
        }
        m_power = m_power * m_decay + m_waiting[m_position];
        m_waiting[m_position] = 0.0f;
        m_position = (m_position + 1) & c_mask;
        // Uniform noise from -1 to 1 has the power 1/3.
        const float noise = c_sqrt3 * (2.0f * m_random.uniform() - 1.0f);
        m_lowpass += m_smoothing * (noise - m_lowpass);
        const float out = m_lowpass * m_makeUp * std::sqrt(m_power);
        if (--m_remaining == 0)
        {
            m_power = 0.0f;
        }
        return out;
    }

    /// Adds the click to a block.
    void processAdding(float* block, const size_t count) noexcept
    {
        if (!isActive())
        {
            return;
        }
        for (size_t n = 0; n < count; ++n)
        {
            block[n] += step();
        }
    }

  private:
    static constexpr float c_pi{3.14159265f};
    static constexpr float c_sqrt3{1.73205081f};
    static constexpr size_t c_slots{4096};
    static constexpr size_t c_mask{c_slots - 1};
    static constexpr size_t c_longestSpread{c_slots - 1};
    /// Window of the bumps and time constant of their power as shares of the length, fitted to recorded clicks.
    static constexpr float c_spreadShare{0.75f};
    static constexpr float c_decayShare{0.175f};
    /// After this many time constants a bump is 100 dB down.
    static constexpr float c_tailDecays{23.0f};
    /// Inverse mean of 10^(x / 10) for x evenly spread over +/- c_spreadDb.
    static constexpr float c_meanLoudness{0.7408f};

    float m_sampleRate;
    uint64_t m_seed;
    Random m_random;
    std::array<float, c_slots> m_waiting{};
    size_t m_position{0};
    size_t m_remaining{0};
    float m_spread{0.0f};
    float m_decay{0.0f};
    float m_smoothing{1.0f};
    float m_makeUp{1.0f};
    float m_power{0.0f};
    float m_lowpass{0.0f};
};

}
