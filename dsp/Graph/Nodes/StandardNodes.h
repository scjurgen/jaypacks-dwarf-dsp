#pragma once

#include <cstdint>
#include <memory>

#include "dsp/Graph/NodeRegistry.h"
#include "dsp/Graph/Nodes/MathNodes.h"
#include "dsp/Graph/Nodes/MidiNodes.h"
#include "dsp/Graph/Nodes/ModulationNodes.h"
#include "dsp/Graph/Nodes/ReadNode.h"
#include "dsp/Graph/Nodes/SignalNodes.h"

namespace jp::graph
{

/// Every node type, with its ports and the defaults of its parameters.
[[nodiscard]] inline NodeRegistry standardNodes()
{
    NodeRegistry registry;
    registry.add("Constant",
                 {{}, {"out"}, {{"value", 0.0f}}, [](float, uint64_t) { return std::make_unique<ConstantNode>(); }});
    registry.add("Add", {{"a", "b"}, {"out"}, {}, [](float, uint64_t) { return std::make_unique<AddNode>(); }});
    registry.add("Multiply",
                 {{"a", "b"}, {"out"}, {}, [](float, uint64_t) { return std::make_unique<MultiplyNode>(); }});
    registry.add("ScaleOffset", {{"in"},
                                 {"out"},
                                 {{"scale", 1.0f}, {"offset", 0.0f}},
                                 [](float, uint64_t) { return std::make_unique<ScaleOffsetNode>(); }});
    registry.add("Clamp", {{"in"},
                           {"out"},
                           {{"min", 0.0f}, {"max", 1.0f}},
                           [](float, uint64_t) { return std::make_unique<ClampNode>(); }});
    registry.add("Map", {{"in"},
                         {"out"},
                         {{"inMin", 0.0f}, {"inMax", 1.0f}, {"outMin", 0.0f}, {"outMax", 1.0f}},
                         [](float, uint64_t) { return std::make_unique<MapNode>(false); }});
    registry.add("ExpMap", {{"in"},
                            {"out"},
                            {{"inMin", 0.0f}, {"inMax", 1.0f}, {"outMin", 1.0f}, {"outMax", 2.0f}},
                            [](float, uint64_t) { return std::make_unique<MapNode>(true); }});
    registry.add(
        "Curve",
        {{"in"}, {"out"}, {{"exponent", 1.0f}}, [](float, uint64_t) { return std::make_unique<CurveNode>(); }});
    registry.add("SampleHold",
                 {{"in", "trigger"}, {"out"}, {}, [](float, uint64_t) { return std::make_unique<SampleHoldNode>(); }});
    registry.add("Slew", {{"in"},
                          {"out"},
                          {{"ms", 20.0f}},
                          [](const float rate, uint64_t) { return std::make_unique<SlewNode>(rate); }});
    registry.add("Lfo", {{},
                         {"out"},
                         {{"rate", 1.0f}, {"wave", 0.0f}, {"amplitude", 1.0f}, {"offset", 0.0f}},
                         [](const float rate, const uint64_t seed) { return std::make_unique<LfoNode>(rate, seed); }});
    registry.add("Envelope", {{"in"},
                              {"out"},
                              {{"attack", 5.0f}, {"release", 50.0f}},
                              [](const float rate, uint64_t) { return std::make_unique<EnvelopeNode>(rate); }});
    registry.add("Threshold", {{"in"},
                               {"out"},
                               {{"on", 1.0f}, {"off", 0.5f}, {"high", 10.0f}},
                               [](float, uint64_t) { return std::make_unique<ThresholdNode>(); }});
    registry.add("Timeline", {{},
                              {"out"},
                              {{"loop", 0.0f}},
                              [](const float rate, uint64_t) { return std::make_unique<TimelineNode>(rate); }});
    registry.add("Sine", {{},
                          {"out"},
                          {{"freq", 440.0f}, {"level", -20.0f}},
                          [](const float rate, uint64_t) { return std::make_unique<SineNode>(rate); }});
    registry.add("Noise", {{},
                           {"out"},
                           {{"level", -20.0f}},
                           [](float, const uint64_t seed) { return std::make_unique<NoiseNode>(seed); }});
    registry.add("NoteCv", {{},
                            {"pitch", "gate", "velocity"},
                            {{"channel", 0.0f}, {"zeroNote", 60.0f}, {"gateVolts", 10.0f}},
                            [](float, uint64_t) { return std::make_unique<NoteCvNode>(); }});
    registry.add("CcCv", {{},
                          {"out"},
                          {{"channel", 0.0f}, {"controller", 1.0f}, {"min", 0.0f}, {"max", 10.0f}},
                          [](float, uint64_t) { return std::make_unique<CcCvNode>(); }});
    registry.add("CvCc", {{"in"},
                          {},
                          {{"channel", 1.0f}, {"controller", 1.0f}, {"min", 0.0f}, {"max", 10.0f}},
                          [](const float rate, uint64_t) { return std::make_unique<CvCcNode>(rate); }});
    registry.add("CvNote", {{"pitch", "gate"},
                            {},
                            {{"channel", 1.0f}, {"zeroNote", 60.0f}, {"velocity", 100.0f}, {"threshold", 1.0f}},
                            [](float, uint64_t) { return std::make_unique<CvNoteNode>(); }});
    registry.add("Read", {{"in"},
                          {},
                          {{"what", 0.0f}, {"window", 0.1f}},
                          [](const float rate, uint64_t) { return std::make_unique<ReadNode>(rate); }});
    return registry;
}

}
