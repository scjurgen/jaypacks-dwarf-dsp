#pragma once

#include <algorithm>
#include <cmath>
#include <cstddef>
#include <vector>

namespace jp
{

/**
 * @brief Whole-sample delay whose time changes by a crossfade between two read positions, without pitch bend.
 *
 * A new delay (setDelaySamples()) is faded in linearly over the fade time; one set during a fade is taken up when that
 * fade has ended, so the latest value always wins. Delay 0 passes the input exactly. The line is written at every
 * sample, also at delay 0, so a new delay has its history.
 *
 * setMaxDelaySamples() allocates and clears; everything else is real-time safe.
 */
class CrossfadeDelay
{
  public:
    void setMaxDelaySamples(const size_t maxDelay, const size_t fadeSamples)
    {
        m_buffer.assign(maxDelay + 1, 0.f);
        m_fadeSamples = std::max<size_t>(fadeSamples, 1);
        reset();
    }

    void setDelaySamples(const size_t samples) noexcept
    {
        m_target = samples;
    }

    /// Clears the line and snaps to the delay set last.
    void reset() noexcept
    {
        std::fill(m_buffer.begin(), m_buffer.end(), 0.f);
        m_current = limited(m_target);
        m_next = m_current;
        m_fadePosition = 0;
        m_write = 0;
    }

    [[nodiscard]] float step(const float in) noexcept
    {
        m_buffer[m_write] = in;
        if (m_current == m_next)
        {
            m_next = limited(m_target);
        }
        float out = read(m_current);
        if (m_current != m_next)
        {
            const float gain = static_cast<float>(++m_fadePosition) / static_cast<float>(m_fadeSamples);
            out += gain * (read(m_next) - out);
            if (m_fadePosition >= m_fadeSamples)
            {
                m_current = m_next;
                m_fadePosition = 0;
            }
        }
        m_write = m_write + 1 == m_buffer.size() ? 0 : m_write + 1;
        return out;
    }

  private:
    [[nodiscard]] size_t limited(const size_t samples) const noexcept
    {
        return std::min(samples, m_buffer.empty() ? 0 : m_buffer.size() - 1);
    }

    [[nodiscard]] float read(const size_t delay) const noexcept
    {
        return m_buffer[m_write >= delay ? m_write - delay : m_write + m_buffer.size() - delay];
    }

    std::vector<float> m_buffer;
    size_t m_fadeSamples{1};
    size_t m_target{0};
    size_t m_current{0};
    size_t m_next{0};
    size_t m_fadePosition{0};
    size_t m_write{0};
};

}
