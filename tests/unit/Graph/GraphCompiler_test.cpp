#include "dsp/Graph/GraphCompiler.h"

#include <gtest/gtest.h>

#include <string>
#include <vector>

#include "dsp/Graph/Nodes/StandardNodes.h"

namespace
{

using jp::graph::CompileResult;
using jp::graph::GraphCompiler;
using jp::graph::GraphDescription;

constexpr size_t c_block{8};
constexpr float c_rate{48000.0f};

GraphDescription description()
{
    GraphDescription d;
    d.inputs = {"in1", "in2"};
    d.outputs = {"out1", "out2"};
    return d;
}

CompileResult compile(const GraphDescription& d)
{
    static const jp::graph::NodeRegistry registry = jp::graph::standardNodes();
    return GraphCompiler::compile(d, registry, c_block, c_rate);
}

/// One call of process() with constant inputs; returns the two outputs' first samples.
std::vector<float> run(jp::graph::CompiledGraph& graph, const float in1, const float in2, const bool tick = true)
{
    const std::vector<float> a(c_block, in1);
    const std::vector<float> b(c_block, in2);
    std::vector<float> c(c_block);
    std::vector<float> d(c_block);
    const float* inputs[2]{a.data(), b.data()};
    float* outputs[2]{c.data(), d.data()};
    graph.process(inputs, outputs, c_block, tick);
    return {c[0], d[0]};
}

std::string errorOf(const GraphDescription& d)
{
    const CompileResult result = compile(d);
    EXPECT_EQ(result.graph == nullptr, !result.error.empty());
    return result.error;
}

TEST(GraphCompiler, AWireFromAnInputToAnOutputPassesItAndAnUnwiredOutputIsSilent)
{
    GraphDescription d = description();
    d.connections = {{"in2", "out1"}};
    CompileResult result = compile(d);
    ASSERT_NE(result.graph, nullptr) << result.error;
    EXPECT_EQ(run(*result.graph, 0.25f, 0.5f), (std::vector<float>{0.5f, 0.0f}));
}

TEST(GraphCompiler, NodesRunAfterWhatFeedsThemWhateverTheOrderOfTheDescription)
{
    GraphDescription d = description();
    d.nodes = {{"double", "ScaleOffset", {{"scale", 2.0f}}, {}}, {"sum", "Add", {}, {}}};
    d.connections = {{"double", "out1"}, {"sum", "double"}, {"in1", "sum.a"}, {"in2", "sum.b"}};
    CompileResult result = compile(d);
    ASSERT_NE(result.graph, nullptr) << result.error;
    EXPECT_EQ(run(*result.graph, 1.0f, 3.0f), (std::vector<float>{8.0f, 0.0f}));
}

TEST(GraphCompiler, AnUnwiredNodeInputIsSilentAndABareNameMeansTheFirstPort)
{
    GraphDescription d = description();
    d.nodes = {{"sum", "Add", {}, {}}};
    d.connections = {{"in1", "sum"}, {"sum.out", "out1"}};
    CompileResult result = compile(d);
    ASSERT_NE(result.graph, nullptr) << result.error;
    EXPECT_EQ(run(*result.graph, 1.5f, 9.0f)[0], 1.5f);
}

TEST(GraphCompiler, AWireIntoAParameterActsOnlyOnAControlTick)
{
    GraphDescription d = description();
    d.nodes = {{"gain", "ScaleOffset", {}, {}}};
    d.connections = {{"in1", "gain"}, {"in2", "gain.scale"}, {"gain", "out1"}};
    CompileResult result = compile(d);
    ASSERT_NE(result.graph, nullptr) << result.error;
    EXPECT_EQ(run(*result.graph, 2.0f, 3.0f, true)[0], 6.0f);
    EXPECT_EQ(run(*result.graph, 2.0f, 5.0f, false)[0], 6.0f); // no tick: the scale stays
    EXPECT_EQ(run(*result.graph, 2.0f, 5.0f, true)[0], 10.0f);
}

TEST(GraphCompiler, AnOutputMayBeTheBufferOfAnInput)
{
    GraphDescription d = description();
    d.connections = {{"in1", "out2"}, {"in2", "out1"}};
    CompileResult result = compile(d);
    ASSERT_NE(result.graph, nullptr) << result.error;
    std::vector<float> a(c_block, 1.0f);
    std::vector<float> b(c_block, 2.0f);
    const float* inputs[2]{a.data(), b.data()};
    float* outputs[2]{a.data(), b.data()};
    result.graph->process(inputs, outputs, c_block, true);
    EXPECT_EQ(a[0], 2.0f);
    EXPECT_EQ(b[0], 1.0f);
}

TEST(GraphCompiler, ACycleIsAnErrorThatNamesItsNodes)
{
    GraphDescription d = description();
    d.nodes = {{"first", "Add", {}, {}}, {"second", "Add", {}, {}}};
    d.connections = {{"first", "second.a"}, {"second", "first.a"}};
    const std::string error = errorOf(d);
    EXPECT_NE(error.find("cycle"), std::string::npos) << error;
    EXPECT_NE(error.find("first"), std::string::npos) << error;
    EXPECT_NE(error.find("second"), std::string::npos) << error;
}

TEST(GraphCompiler, WhatIsWrongIsNamed)
{
    struct Case
    {
        std::vector<jp::graph::NodeDescription> nodes;
        std::vector<jp::graph::Connection> connections;
        const char* expected;
    };
    const std::vector<Case> cases{
        {{{"a", "Nothing", {}, {}}}, {}, "unknown node type"},
        {{{"a", "Add", {}, {}}, {"a", "Add", {}, {}}}, {}, "two nodes"},
        {{{"a.b", "Add", {}, {}}}, {}, "dot"},
        {{{"in1", "Add", {}, {}}}, {}, "port of the graph"},
        {{{"a", "Add", {{"gain", 1.0f}}, {}}}, {}, "no parameter"},
        {{}, {{"nobody", "out1"}}, "source"},
        {{}, {{"in1", "nowhere"}}, "destination"},
        {{{"a", "Add", {}, {}}}, {{"a.sum", "out1"}}, "not an output"},
        {{{"a", "Add", {}, {}}}, {{"in1", "a.c"}}, "not an input or a parameter"},
        {{{"a", "Add", {}, {}}}, {{"in1", "a.a"}, {"in2", "a.a"}}, "two wires"},
        {{}, {{"in1", "out1"}, {"in2", "out1"}}, "two wires"},
    };
    for (const Case& c : cases)
    {
        GraphDescription d = description();
        d.nodes = c.nodes;
        d.connections = c.connections;
        const std::string error = errorOf(d);
        EXPECT_NE(error.find(c.expected), std::string::npos) << c.expected << " / got: " << error;
    }
}

TEST(GraphCompiler, ParametersAreSetByNumberFromOutside)
{
    GraphDescription d = description();
    d.nodes = {{"level", "Constant", {{"value", 1.0f}}, {}}};
    d.connections = {{"level", "out1"}};
    CompileResult result = compile(d);
    ASSERT_NE(result.graph, nullptr) << result.error;
    EXPECT_EQ(result.graph->nodeCount(), 1u);
    EXPECT_EQ(result.graph->nodeIndex("level"), 0u);
    EXPECT_EQ(result.graph->nodeIndex("missing"), 1u);
    result.graph->setParameter(0, 0, 4.0f);
    result.graph->setParameter(7, 0, 9.0f); // out of range: ignored
    EXPECT_EQ(run(*result.graph, 0.0f, 0.0f)[0], 4.0f);
}

TEST(GraphCompiler, TheSeedComesFromTheNameSoAddingANodeKeepsTheNoise)
{
    GraphDescription d = description();
    d.nodes = {{"hiss", "Noise", {}, {}}};
    d.connections = {{"hiss", "out1"}};
    CompileResult alone = compile(d);
    d.nodes.insert(d.nodes.begin(), {"other", "Noise", {}, {}});
    d.connections.push_back({"other", "out2"});
    CompileResult two = compile(d);
    ASSERT_NE(alone.graph, nullptr);
    ASSERT_NE(two.graph, nullptr);
    const auto a = run(*alone.graph, 0.0f, 0.0f);
    const auto b = run(*two.graph, 0.0f, 0.0f);
    EXPECT_EQ(a[0], b[0]);
    EXPECT_NE(b[0], b[1]);
}

}
