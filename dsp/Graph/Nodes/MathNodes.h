#pragma once

#include <algorithm>
#include <cmath>
#include <cstddef>

#include "dsp/Graph/Node.h"

namespace jp::graph
{

/**
 * @brief Nodes without state: constant, sum, product, scale and offset, clamp, linear and exponential range maps and
 * a power law. After AbacDsp's src/includes/Graph/Nodes (Constant, Add, Multiply, ScaleOffset, Clamp, Map, ExpMap,
 * Curve), same formulas.
 */
class ConstantNode : public Node
{
  public:
    void process(const float* const*, float* const* outputs, const size_t numSamples) noexcept override
    {
        std::fill_n(outputs[0], numSamples, m_value);
    }

    void setParameter(size_t, const float value) noexcept override
    {
        m_value = value;
    }

  private:
    float m_value{0.0f};
};

/// a + b
class AddNode : public Node
{
  public:
    void process(const float* const* inputs, float* const* outputs, const size_t numSamples) noexcept override
    {
        for (size_t i = 0; i < numSamples; ++i)
        {
            outputs[0][i] = inputs[0][i] + inputs[1][i];
        }
    }
};

/// a * b
class MultiplyNode : public Node
{
  public:
    void process(const float* const* inputs, float* const* outputs, const size_t numSamples) noexcept override
    {
        for (size_t i = 0; i < numSamples; ++i)
        {
            outputs[0][i] = inputs[0][i] * inputs[1][i];
        }
    }
};

/// in * scale + offset
class ScaleOffsetNode : public Node
{
  public:
    void process(const float* const* inputs, float* const* outputs, const size_t numSamples) noexcept override
    {
        for (size_t i = 0; i < numSamples; ++i)
        {
            outputs[0][i] = inputs[0][i] * m_scale + m_offset;
        }
    }

    void setParameter(const size_t index, const float value) noexcept override
    {
        (index == 0 ? m_scale : m_offset) = value;
    }

  private:
    float m_scale{1.0f};
    float m_offset{0.0f};
};

/// in kept inside [min, max] (the ends in either order)
class ClampNode : public Node
{
  public:
    void process(const float* const* inputs, float* const* outputs, const size_t numSamples) noexcept override
    {
        const float low = std::min(m_min, m_max);
        const float high = std::max(m_min, m_max);
        for (size_t i = 0; i < numSamples; ++i)
        {
            outputs[0][i] = std::clamp(inputs[0][i], low, high);
        }
    }

    void setParameter(const size_t index, const float value) noexcept override
    {
        (index == 0 ? m_min : m_max) = value;
    }

  private:
    float m_min{0.0f};
    float m_max{1.0f};
};

/// inMin..inMax onto outMin..outMax, linear and not clamped; exponential: outMin * (outMax / outMin)^t, which needs
/// both ends above 0 (otherwise the output stays at outMin).
class MapNode : public Node
{
  public:
    explicit MapNode(const bool exponential) noexcept
        : m_exponential(exponential)
    {
    }

    void process(const float* const* inputs, float* const* outputs, const size_t numSamples) noexcept override
    {
        const float span = m_values[1] - m_values[0];
        const float inverse = span != 0.0f ? 1.0f / span : 0.0f;
        const float ratio = m_values[2] > 0.0f && m_values[3] > 0.0f ? m_values[3] / m_values[2] : 1.0f;
        for (size_t i = 0; i < numSamples; ++i)
        {
            const float t = (inputs[0][i] - m_values[0]) * inverse;
            outputs[0][i] =
                m_exponential ? m_values[2] * std::pow(ratio, t) : m_values[2] + t * (m_values[3] - m_values[2]);
        }
    }

    void setParameter(const size_t index, const float value) noexcept override
    {
        if (index < 4)
        {
            m_values[index] = value;
        }
    }

  private:
    bool m_exponential;
    float m_values[4]{0.0f, 1.0f, 0.0f, 1.0f}; ///< inMin, inMax, outMin, outMax
};

/// in clamped to [0, 1], to the power of exponent
class CurveNode : public Node
{
  public:
    void process(const float* const* inputs, float* const* outputs, const size_t numSamples) noexcept override
    {
        for (size_t i = 0; i < numSamples; ++i)
        {
            outputs[0][i] = std::pow(std::clamp(inputs[0][i], 0.0f, 1.0f), m_exponent);
        }
    }

    void setParameter(size_t, const float value) noexcept override
    {
        m_exponent = std::max(value, 0.01f);
    }

  private:
    float m_exponent{1.0f};
};

}
