#pragma once

#include <algorithm>
#include <array>
#include <cstddef>
#include <vector>

namespace jp
{

/**
 * @brief One delay line written a sample at a time and read by Heads independent whole-sample heads, each of which
 * crossfades linearly to a new delay instead of jumping.
 *
 * A head's delay d counts back from the sample about to be written: read(head) before write(x) returns the sample
 * written d calls of write() ago, so a head can feed the write (feedback) with a loop of exactly d samples. d is
 * clamped to [1, maxDelay]; maxDelay is fixed at construction, where the line (maxDelay + 1 floats) is allocated.
 *
 * setDelay() on a head at rest starts a fade: for fadeSamples() calls of write() the head reads both the old and
 * the new position and mixes them with a linear ramp (gain of the new one k / fadeSamples after k writes). Both
 * positions advance with the line, so neither side changes pitch: a time change is a crossfade between two copies
 * of the same signal, never a glide. A request that arrives during a fade is held, and only the last one: it starts
 * when the running fade ends, so a knob turned through many values ends on the last of them after at most two
 * fades. A request equal to the current delay (or the held one) costs nothing. While both positions are read, the
 * output comb-filters briefly (the sum of two delays), which is the price of a fade against the click of a jump.
 *
 * reset() clears the line and puts every head at its delay without a fade; it touches the whole buffer and belongs
 * outside the audio callback. clear() empties the line in constant time instead, for the audio callback: it does not
 * touch the buffer but counts the samples written since, and a read further back than that count returns 0 (the
 * buffer is overwritten as the line runs on); the heads keep their delays and fades. read(), write(), setDelay() and
 * clear() are real-time safe.
 */
template <size_t Heads>
class MultiTapDelay
{
  public:
    static constexpr size_t c_defaultFadeSamples{1440};

    explicit MultiTapDelay(const size_t maxDelay)
        : m_maxDelay(std::max<size_t>(maxDelay, 1))
        , m_buffer(m_maxDelay + 1, 0.0f)
    {
        for (auto& head : m_heads)
        {
            head = Head{};
        }
    }

    [[nodiscard]] size_t maxDelay() const noexcept
    {
        return m_maxDelay;
    }

    /// Length of a crossfade in samples (at least 1); applies to fades that start after the call.
    void setFadeSamples(const size_t samples) noexcept
    {
        m_fadeSamples = std::max<size_t>(samples, 1);
        m_fadeStep = 1.0f / static_cast<float>(m_fadeSamples);
    }

    [[nodiscard]] size_t fadeSamples() const noexcept
    {
        return m_fadeSamples;
    }

    /// The delay of a head in samples, clamped to [1, maxDelay()]; crossfaded, see the class comment.
    void setDelay(const size_t head, const size_t samples) noexcept
    {
        Head& h = m_heads[head];
        const size_t delay = std::clamp<size_t>(samples, 1, m_maxDelay);
        if (h.fading)
        {
            h.pending = delay;
            return;
        }
        if (delay != h.delay)
        {
            startFade(h, delay);
        }
    }

    /// Puts a head at a delay at once, without a fade (a step in the output if the line holds a signal).
    void jumpDelay(const size_t head, const size_t samples) noexcept
    {
        Head& h = m_heads[head];
        h.delay = std::clamp<size_t>(samples, 1, m_maxDelay);
        h.pending = h.delay;
        h.fading = false;
    }

    /// The delay a head is at or fading to (not a held request).
    [[nodiscard]] size_t delay(const size_t head) const noexcept
    {
        return m_heads[head].delay;
    }

    [[nodiscard]] bool isFading(const size_t head) const noexcept
    {
        return m_heads[head].fading;
    }

    /// The output of a head for the sample about to be written.
    [[nodiscard]] float read(const size_t head) const noexcept
    {
        const Head& h = m_heads[head];
        const float now = at(h.delay);
        if (!h.fading)
        {
            return now;
        }
        const float before = at(h.oldDelay);
        return before + (now - before) * h.gain;
    }

    /// Stores a sample and moves every head on by one.
    void write(const float sample) noexcept
    {
        m_buffer[m_write] = sample;
        m_write = m_write + 1 < m_buffer.size() ? m_write + 1 : 0;
        m_written = std::min(m_written + 1, m_buffer.size());
        for (auto& h : m_heads)
        {
            if (!h.fading)
            {
                continue;
            }
            if (++h.fadePosition < m_fadeSamples)
            {
                h.gain = static_cast<float>(h.fadePosition) * m_fadeStep;
                continue;
            }
            h.fading = false;
            if (h.pending != h.delay)
            {
                startFade(h, h.pending);
            }
        }
    }

    /// Empties the line in constant time: every read is 0 until the head's delay has been written again.
    void clear() noexcept
    {
        m_written = 0;
    }

    void reset() noexcept
    {
        std::fill(m_buffer.begin(), m_buffer.end(), 0.0f);
        m_write = 0;
        m_written = m_buffer.size();
        for (auto& h : m_heads)
        {
            h.delay = h.fading ? h.pending : h.delay;
            h.pending = h.delay;
            h.fading = false;
        }
    }

  private:
    struct Head
    {
        size_t delay{1};
        size_t oldDelay{1};
        size_t pending{1};
        size_t fadePosition{0};
        float gain{0.0f};
        bool fading{false};
    };

    void startFade(Head& h, const size_t delay) noexcept
    {
        h.oldDelay = h.delay;
        h.delay = delay;
        h.pending = delay;
        h.fadePosition = 0;
        h.gain = 0.0f;
        h.fading = true;
    }

    [[nodiscard]] float at(const size_t delay) const noexcept
    {
        if (delay > m_written)
        {
            return 0.0f;
        }
        const size_t index = m_write >= delay ? m_write - delay : m_write + m_buffer.size() - delay;
        return m_buffer[index];
    }

    size_t m_maxDelay;
    std::vector<float> m_buffer;
    size_t m_write{0};
    /// Samples written since clear(), at most the buffer size (a full line); reads further back return 0.
    size_t m_written{m_buffer.size()};
    size_t m_fadeSamples{c_defaultFadeSamples};
    float m_fadeStep{1.0f / static_cast<float>(c_defaultFadeSamples)};
    std::array<Head, Heads> m_heads{};
};

}
