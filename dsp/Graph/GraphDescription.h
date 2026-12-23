#pragma once

#include <string>
#include <utility>
#include <vector>

namespace jp::graph
{

/// One node as a script describes it. parameters that are not named keep the default of the node type.
struct NodeDescription
{
    std::string id;
    std::string type;
    std::vector<std::pair<std::string, float>> parameters;
    std::vector<std::pair<float, float>> points; ///< milliseconds and value, for a timeline
};

/**
 * @brief One wire. from is a graph input ("cvin1") or a node output ("lfo", "note.gate"); to is a graph output
 * ("cv1"), a node input ("add.b") or a node parameter ("osc.freq"). A node name alone means its first output
 * (from) or first input (to).
 */
struct Connection
{
    std::string from;
    std::string to;
};

struct GraphDescription
{
    std::vector<std::string> inputs;  ///< names of the graph inputs, in the order process() takes them
    std::vector<std::string> outputs; ///< names of the graph outputs, in the order process() takes them
    std::vector<NodeDescription> nodes;
    std::vector<Connection> connections;
};

}
