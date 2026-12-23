#pragma once

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <cstring>
#include <memory>
#include <string>
#include <vector>

#include "dsp/Graph/Node.h"

namespace jp::graph
{

class GraphCompiler;

/**
 * @brief The runnable form of a graph: its nodes, one buffer per node output and the order they run in.
 *
 * Made by GraphCompiler. process() takes at most maxBlockSize() samples, allocates nothing and copies every input
 * before it writes any output, so an output may be the same buffer as an input. A wire into a parameter is applied
 * only in a call with controlTick set, from the first sample of the source in that call: a caller that starts such
 * calls at fixed sample positions gets the same output whatever the block size. An input without a wire is silent.
 */
class CompiledGraph
{
  public:
    CompiledGraph(const CompiledGraph&) = delete;
    CompiledGraph& operator=(const CompiledGraph&) = delete;

    void process(const float* const* inputs, float* const* outputs, const size_t numSamples,
                 const bool controlTick) noexcept
    {
        for (size_t i = 0; i < m_inputs.size(); ++i)
        {
            std::copy_n(inputs[i], numSamples, m_buffers[m_inputs[i]].data());
        }
        for (Step& step : m_steps)
        {
            if (controlTick)
            {
                for (Control& control : step.controls)
                {
                    apply(*step.node, control);
                }
            }
            step.node->process(step.inputs.data(), step.outputs.data(), numSamples);
        }
        for (size_t i = 0; i < m_outputs.size(); ++i)
        {
            std::copy_n(m_outputs[i], numSamples, outputs[i]);
        }
    }

    void midi(const uint8_t* message, const uint32_t size) noexcept
    {
        for (const auto& node : m_nodes)
        {
            node->midi(message, size);
        }
    }

    void setMidiSink(MidiSink* sink) noexcept
    {
        for (const auto& node : m_nodes)
        {
            node->setMidiSink(sink);
        }
    }

    void restart() noexcept
    {
        for (const auto& node : m_nodes)
        {
            node->restart();
        }
    }

    void release() noexcept
    {
        for (const auto& node : m_nodes)
        {
            node->release();
        }
    }

    /// Sets a parameter by the numbers nodeIndex() and NodeType::parameterIndex() gave; out of range is ignored.
    void setParameter(const size_t node, const size_t parameter, const float value) noexcept
    {
        if (node < m_nodes.size())
        {
            m_nodes[node]->setParameter(parameter, value);
        }
    }

    /// The number of the node with this id (a scan: for setting up, not per block), or nodeCount().
    [[nodiscard]] size_t nodeIndex(const std::string& id) const noexcept
    {
        const auto found = std::find(m_ids.begin(), m_ids.end(), id);
        return static_cast<size_t>(found - m_ids.begin());
    }

    [[nodiscard]] size_t nodeCount() const noexcept
    {
        return m_nodes.size();
    }

    [[nodiscard]] float nodeValue(const size_t node) const noexcept
    {
        return node < m_nodes.size() ? m_nodes[node]->value() : 0.0f;
    }

    [[nodiscard]] size_t maxBlockSize() const noexcept
    {
        return m_maxBlockSize;
    }

  private:
    friend class GraphCompiler;

    struct Control
    {
        const float* source{nullptr};
        size_t parameter{0};
        float last{0.0f};
        bool applied{false};
    };

    struct Step
    {
        Node* node{nullptr};
        std::vector<const float*> inputs;
        std::vector<float*> outputs;
        std::vector<Control> controls;
    };

    explicit CompiledGraph(const size_t maxBlockSize)
        : m_maxBlockSize(maxBlockSize)
    {
    }

    /// Only a changed value is passed on: a node may restart a ramp on every set.
    static void apply(Node& node, Control& control) noexcept
    {
        const float value = control.source[0];
        if (!control.applied || std::memcmp(&value, &control.last, sizeof(value)) != 0)
        {
            node.setParameter(control.parameter, value);
            control.last = value;
            control.applied = true;
        }
    }

    size_t m_maxBlockSize;
    std::vector<std::unique_ptr<Node>> m_nodes; ///< in the order of the description
    std::vector<std::string> m_ids;
    std::vector<std::vector<float>> m_buffers;
    std::vector<size_t> m_inputs;        ///< buffer of each graph input
    std::vector<const float*> m_outputs; ///< source of each graph output
    std::vector<Step> m_steps;           ///< in the order they run
};

}
