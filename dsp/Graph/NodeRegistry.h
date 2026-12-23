#pragma once

#include <cstddef>
#include <cstdint>
#include <functional>
#include <map>
#include <memory>
#include <string>
#include <vector>

#include "dsp/Graph/Node.h"

namespace jp::graph
{

struct ParameterInfo
{
    std::string name;
    float defaultValue{0.0f};
};

/// What a node type has and how one is made. A parameter's position in parameters is its number for setParameter().
struct NodeType
{
    std::vector<std::string> inputs;
    std::vector<std::string> outputs;
    std::vector<ParameterInfo> parameters;
    std::function<std::unique_ptr<Node>(float sampleRate, uint64_t seed)> make;

    [[nodiscard]] int parameterIndex(const std::string& name) const noexcept
    {
        for (size_t i = 0; i < parameters.size(); ++i)
        {
            if (parameters[i].name == name)
            {
                return static_cast<int>(i);
            }
        }
        return -1;
    }
};

/// The node types a graph can use, by name. Filled once, outside the audio thread.
class NodeRegistry
{
  public:
    void add(const std::string& name, NodeType type)
    {
        m_types.emplace(name, std::move(type));
    }

    [[nodiscard]] const NodeType* find(const std::string& name) const noexcept
    {
        const auto found = m_types.find(name);
        return found == m_types.end() ? nullptr : &found->second;
    }

  private:
    std::map<std::string, NodeType> m_types;
};

}
