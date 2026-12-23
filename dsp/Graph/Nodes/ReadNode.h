#pragma once

#include <algorithm>
#include <cmath>
#include <cstddef>
#include <cstdint>

#include "dsp/Graph/Node.h"

namespace jp::graph
{

/// What a ReadNode reports of its window.
enum class Reading : uint8_t
{
    Last,
    Smallest,
    Largest,
    Rms
};

/**
 * @brief Measures its input in windows, one after the other, and keeps the result of the last full one for value().
 * Parameters: what (Reading), window (seconds). 0 until the first window is full. A sample that is not finite is
 * left out.
 */
class ReadNode : public Node
{
  public:
    explicit ReadNode(const float sampleRate) noexcept
        : m_sampleRate(sampleRate)
    {
        begin();
    }

    void process(const float* const* inputs, float* const*, const size_t numSamples) noexcept override
    {
        for (size_t i = 0; i < numSamples; ++i)
        {
            const float x = inputs[0][i];
            if (std::abs(x) <= 1e30f)
            {
                m_last = x;
                m_smallest = std::min(m_smallest, x);
                m_largest = std::max(m_largest, x);
                m_squares += static_cast<double>(x) * x;
                ++m_counted;
            }
            if (++m_taken >= m_window)
            {
                finish();
            }
        }
    }

    void setParameter(const size_t index, const float value) noexcept override
    {
        if (index == 0)
        {
            m_reading = static_cast<Reading>(std::clamp(static_cast<int>(value), 0, 3));
        }
        else
        {
            m_window = std::max<uint32_t>(1, static_cast<uint32_t>(std::lround(value * m_sampleRate)));
        }
    }

    [[nodiscard]] float value() const noexcept override
    {
        return m_value;
    }

    void restart() noexcept override
    {
        m_value = 0.0f;
        begin();
    }

  private:
    void begin() noexcept
    {
        m_taken = 0;
        m_counted = 0;
        m_last = 0.0f;
        m_smallest = 1e30f;
        m_largest = -1e30f;
        m_squares = 0.0;
    }

    void finish() noexcept
    {
        const bool any = m_counted > 0;
        switch (m_reading)
        {
            case Reading::Last:
                m_value = m_last;
                break;
            case Reading::Smallest:
                m_value = any ? m_smallest : 0.0f;
                break;
            case Reading::Largest:
                m_value = any ? m_largest : 0.0f;
                break;
            case Reading::Rms:
                m_value = any ? static_cast<float>(std::sqrt(m_squares / m_counted)) : 0.0f;
                break;
        }
        begin();
    }

    float m_sampleRate;
    uint32_t m_window{4800};
    uint32_t m_taken{0};
    uint32_t m_counted{0};
    Reading m_reading{Reading::Last};
    float m_last{0.0f};
    float m_smallest{0.0f};
    float m_largest{0.0f};
    double m_squares{0.0};
    float m_value{0.0f};
};

}
