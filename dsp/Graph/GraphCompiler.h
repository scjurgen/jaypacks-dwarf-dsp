#pragma once

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <memory>
#include <string>
#include <utility>
#include <vector>

#include "dsp/Graph/CompiledGraph.h"
#include "dsp/Graph/GraphDescription.h"
#include "dsp/Graph/NodeRegistry.h"

namespace jp::graph
{

/// A graph, or the first reason why the description is none.
struct CompileResult
{
    std::unique_ptr<CompiledGraph> graph;
    std::string error;
};

/**
 * @brief Checks a GraphDescription against a NodeRegistry and builds the CompiledGraph. Not for the audio thread.
 *
 * Errors: two nodes or a node and a graph port with one name, a '.' in a node name, an unknown type, parameter or
 * port, two wires into one input, output or parameter, and a cycle (the message names the nodes on it). A node runs
 * after every node that feeds one of its inputs or parameters; nodes that do not depend on each other keep the order
 * of the description. The random seed of a node comes from its name, so its noise does not change when other nodes
 * are added.
 */
class GraphCompiler
{
  public:
    [[nodiscard]] static CompileResult compile(const GraphDescription& description, const NodeRegistry& registry,
                                               const size_t maxBlockSize, const float sampleRate)
    {
        Builder builder(description, registry, maxBlockSize, sampleRate);
        CompileResult result;
        if (builder.makeNodes() && builder.wire() && builder.schedule())
        {
            result.graph = std::move(builder.m_graph);
        }
        result.error = std::move(builder.m_error);
        return result;
    }

    /// FNV-1a of the name: the random seed of the node.
    [[nodiscard]] static uint64_t seedOf(const std::string& id) noexcept
    {
        uint64_t hash{0xcbf29ce484222325ULL};
        for (const char c : id)
        {
            hash = (hash ^ static_cast<uint8_t>(c)) * 0x100000001b3ULL;
        }
        return hash;
    }

  private:
    static constexpr size_t c_silence{0};

    struct Wire
    {
        size_t node{0};
        std::vector<int> inputSources;    ///< buffer of each input, -1 without a wire
        std::vector<size_t> dependencies; ///< nodes that must run first
    };

    struct Builder
    {
        Builder(const GraphDescription& description, const NodeRegistry& registry, const size_t maxBlockSize,
                const float sampleRate)
            : m_description(description)
            , m_registry(registry)
            , m_sampleRate(sampleRate)
            , m_graph(new CompiledGraph(maxBlockSize))
        {
        }

        bool fail(const std::string& message)
        {
            m_error = message;
            return false;
        }

        size_t addBuffer()
        {
            m_graph->m_buffers.emplace_back(m_graph->m_maxBlockSize, 0.0f);
            return m_graph->m_buffers.size() - 1;
        }

        bool isPort(const std::string& name) const
        {
            const auto has = [&name](const std::vector<std::string>& ports)
            { return std::find(ports.begin(), ports.end(), name) != ports.end(); };
            return has(m_description.inputs) || has(m_description.outputs);
        }

        bool makeNodes()
        {
            addBuffer(); // c_silence
            for (size_t i = 0; i < m_description.inputs.size(); ++i)
            {
                m_graph->m_inputs.push_back(addBuffer());
            }
            for (const NodeDescription& node : m_description.nodes)
            {
                if (node.id.empty() || node.id.find('.') != std::string::npos)
                {
                    return fail("a node name is not empty and has no dot: '" + node.id + "'");
                }
                if (isPort(node.id))
                {
                    return fail("'" + node.id + "' is a port of the graph, not a node name");
                }
                if (m_graph->nodeIndex(node.id) != m_graph->nodeCount())
                {
                    return fail("two nodes are named '" + node.id + "'");
                }
                const NodeType* type = m_registry.find(node.type);
                if (type == nullptr)
                {
                    return fail(node.id + ": unknown node type " + node.type);
                }
                std::unique_ptr<Node> made = type->make(m_sampleRate, seedOf(node.id));
                for (size_t i = 0; i < type->parameters.size(); ++i)
                {
                    made->setParameter(i, type->parameters[i].defaultValue);
                }
                for (const auto& [name, value] : node.parameters)
                {
                    const int index = type->parameterIndex(name);
                    if (index < 0)
                    {
                        return fail(node.id + ": " + node.type + " has no parameter " + name);
                    }
                    made->setParameter(static_cast<size_t>(index), value);
                }
                for (const auto& [time, value] : node.points)
                {
                    made->addPoint(time, value);
                }
                made->restart();
                m_types.push_back(type);
                m_graph->m_nodes.push_back(std::move(made));
                m_graph->m_ids.push_back(node.id);
            }
            return true;
        }

        /// The buffer a wire starts at, and the node that fills it (nodeCount() for a graph input).
        bool source(const std::string& name, size_t& buffer, size_t& node)
        {
            const auto port = std::find(m_description.inputs.begin(), m_description.inputs.end(), name);
            if (port != m_description.inputs.end())
            {
                buffer = m_graph->m_inputs[static_cast<size_t>(port - m_description.inputs.begin())];
                node = m_graph->nodeCount();
                return true;
            }
            const size_t dot = name.find('.');
            const std::string id = name.substr(0, dot);
            node = m_graph->nodeIndex(id);
            if (node == m_graph->nodeCount())
            {
                return fail("nothing called '" + id + "' can be a source");
            }
            const std::vector<std::string>& outputs = m_types[node]->outputs;
            size_t output = 0;
            if (dot != std::string::npos)
            {
                const auto found = std::find(outputs.begin(), outputs.end(), name.substr(dot + 1));
                output = static_cast<size_t>(found - outputs.begin());
            }
            if (output >= outputs.size())
            {
                return fail("'" + name + "' is not an output");
            }
            buffer = m_outputBuffers[node][output];
            return true;
        }

        bool wire()
        {
            const size_t count = m_graph->nodeCount();
            m_wires.resize(count);
            m_outputBuffers.resize(count);
            m_graph->m_steps.resize(count);
            std::vector<std::vector<bool>> driven(count);
            for (size_t i = 0; i < count; ++i)
            {
                m_wires[i].node = i;
                m_wires[i].inputSources.assign(m_types[i]->inputs.size(), -1);
                driven[i].assign(m_types[i]->parameters.size(), false);
                for (size_t output = 0; output < m_types[i]->outputs.size(); ++output)
                {
                    m_outputBuffers[i].push_back(addBuffer());
                }
            }
            std::vector<int> outputSources(m_description.outputs.size(), -1);
            for (const Connection& connection : m_description.connections)
            {
                size_t buffer = 0;
                size_t from = 0;
                if (!source(connection.from, buffer, from))
                {
                    return false;
                }
                const auto port = std::find(m_description.outputs.begin(), m_description.outputs.end(), connection.to);
                if (port != m_description.outputs.end())
                {
                    int& target = outputSources[static_cast<size_t>(port - m_description.outputs.begin())];
                    if (target >= 0)
                    {
                        return fail("two wires into " + connection.to);
                    }
                    target = static_cast<int>(buffer);
                    continue;
                }
                if (!wireToNode(connection.to, buffer, from, driven))
                {
                    return false;
                }
            }
            for (const int buffer : outputSources)
            {
                m_graph->m_outputs.push_back(
                    m_graph->m_buffers[buffer < 0 ? c_silence : static_cast<size_t>(buffer)].data());
            }
            return true;
        }

        bool wireToNode(const std::string& to, const size_t buffer, const size_t from,
                        std::vector<std::vector<bool>>& driven)
        {
            const size_t dot = to.find('.');
            const std::string id = to.substr(0, dot);
            const size_t node = m_graph->nodeIndex(id);
            if (node == m_graph->nodeCount())
            {
                return fail("nothing called '" + id + "' can be a destination");
            }
            const std::vector<std::string>& inputs = m_types[node]->inputs;
            const std::string name = dot == std::string::npos ? std::string() : to.substr(dot + 1);
            const auto found =
                dot == std::string::npos ? inputs.begin() : std::find(inputs.begin(), inputs.end(), name);
            if (found != inputs.end())
            {
                int& target = m_wires[node].inputSources[static_cast<size_t>(found - inputs.begin())];
                if (target >= 0)
                {
                    return fail("two wires into " + to);
                }
                target = static_cast<int>(buffer);
            }
            else
            {
                const int parameter = m_types[node]->parameterIndex(name);
                if (parameter < 0)
                {
                    return fail("'" + to + "' is not an input or a parameter");
                }
                if (driven[node][static_cast<size_t>(parameter)])
                {
                    return fail("two wires into " + to);
                }
                driven[node][static_cast<size_t>(parameter)] = true;
                m_graph->m_steps[node].controls.push_back(
                    {m_graph->m_buffers[buffer].data(), static_cast<size_t>(parameter), 0.0f, false});
            }
            if (from != m_graph->nodeCount())
            {
                m_wires[node].dependencies.push_back(from);
            }
            return true;
        }

        /// Takes the nodes whose dependencies have run, the first of the description first, until none is left.
        bool schedule()
        {
            const size_t count = m_graph->nodeCount();
            std::vector<CompiledGraph::Step> unordered = std::move(m_graph->m_steps);
            m_graph->m_steps.clear();
            std::vector<bool> done(count, false);
            bool progress = true;
            while (progress)
            {
                progress = false;
                for (size_t i = 0; i < count && !progress; ++i)
                {
                    const std::vector<size_t>& needed = m_wires[i].dependencies;
                    if (done[i] ||
                        !std::all_of(needed.begin(), needed.end(), [&done](const size_t n) { return done[n]; }))
                    {
                        continue;
                    }
                    addStep(i, std::move(unordered[i]));
                    done[i] = true;
                    progress = true;
                }
            }
            if (m_graph->m_steps.size() == count)
            {
                return true;
            }
            std::string message = "the wires make a cycle through:";
            for (size_t i = 0; i < count; ++i)
            {
                message += done[i] ? "" : " " + m_graph->m_ids[i];
            }
            return fail(message);
        }

        void addStep(const size_t node, CompiledGraph::Step&& step)
        {
            step.node = m_graph->m_nodes[node].get();
            for (const int buffer : m_wires[node].inputSources)
            {
                step.inputs.push_back(m_graph->m_buffers[buffer < 0 ? c_silence : static_cast<size_t>(buffer)].data());
            }
            for (const size_t buffer : m_outputBuffers[node])
            {
                step.outputs.push_back(m_graph->m_buffers[buffer].data());
            }
            m_graph->m_steps.push_back(std::move(step));
        }

        const GraphDescription& m_description;
        const NodeRegistry& m_registry;
        float m_sampleRate;
        std::unique_ptr<CompiledGraph> m_graph;
        std::string m_error;
        std::vector<const NodeType*> m_types;
        std::vector<Wire> m_wires;
        std::vector<std::vector<size_t>> m_outputBuffers;
    };
};

}
