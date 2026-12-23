#pragma once

#include <algorithm>
#include <cmath>
#include <cstddef>
#include <cstdint>

#include "dsp/Graph/Node.h"
#include "dsp/Numbers/Random.h"

namespace jp::graph
{

/// A sine at audio rate, phase 0 at the start. Parameters: freq (Hz), level (peak, dBFS).
class SineNode : public Node
{
  public:
    explicit SineNode(const float sampleRate) noexcept
        : m_inverseRate(1.0 / static_cast<double>(sampleRate))
    {
    }

    void process(const float* const*, float* const* outputs, const size_t numSamples) noexcept override
    {
        for (size_t i = 0; i < numSamples; ++i)
        {
            outputs[0][i] = m_gain * static_cast<float>(std::sin(m_phase * 6.283185307179586476925));
            m_phase += m_advance;
            m_phase -= m_phase >= 1.0 ? 1.0 : 0.0;
        }
    }

    void setParameter(const size_t index, const float value) noexcept override
    {
        if (index == 0)
        {
            m_advance = std::clamp(static_cast<double>(value) * m_inverseRate, 0.0, 0.5);
        }
        else
        {
            m_gain = std::pow(10.0f, value / 20.0f);
        }
    }

    void restart() noexcept override
    {
        m_phase = 0.0;
    }

  private:
    double m_inverseRate;
    double m_phase{0.0};
    double m_advance{0.0};
    float m_gain{0.0f};
};

/// White noise, uniform, from a seeded jp::Random: the same on the Mac and the Dwarf. Parameter: level (peak, dBFS).
class NoiseNode : public Node
{
  public:
    explicit NoiseNode(const uint64_t seed) noexcept
        : m_seed(seed)
        , m_random(seed)
    {
    }

    void process(const float* const*, float* const* outputs, const size_t numSamples) noexcept override
    {
        for (size_t i = 0; i < numSamples; ++i)
        {
            outputs[0][i] = m_gain * (2.0f * m_random.uniform() - 1.0f);
        }
    }

    void setParameter(size_t, const float decibels) noexcept override
    {
        m_gain = std::pow(10.0f, decibels / 20.0f);
    }

    void restart() noexcept override
    {
        m_random.seed(m_seed);
    }

  private:
    uint64_t m_seed;
    Random m_random;
    float m_gain{0.0f};
};

}
