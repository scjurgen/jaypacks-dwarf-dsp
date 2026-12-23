#include "dsp/Graph/Nodes/StandardNodes.h"

#include <gtest/gtest.h>

#include <algorithm>
#include <array>
#include <cmath>
#include <initializer_list>
#include <memory>
#include <string>
#include <utility>
#include <vector>

namespace
{

using jp::graph::Node;
using jp::graph::NodeType;

constexpr float c_rate{48000.0f};

struct Message
{
    uint32_t frame;
    std::array<uint8_t, 3> bytes;

    bool operator==(const Message& other) const
    {
        return frame == other.frame && bytes == other.bytes;
    }
};

class Sink : public jp::graph::MidiSink
{
  public:
    void send(const uint32_t frame, const uint8_t* message, uint32_t) noexcept override
    {
        messages.push_back({frame, {message[0], message[1], message[2]}});
    }

    std::vector<Message> messages;
};

/// A node of a type with its defaults, then the given parameters.
struct Built
{
    explicit Built(const std::string& name, std::initializer_list<std::pair<const char*, float>> parameters = {})
    {
        static const jp::graph::NodeRegistry registry = jp::graph::standardNodes();
        type = registry.find(name);
        node = type->make(c_rate, 1u);
        for (size_t i = 0; i < type->parameters.size(); ++i)
        {
            node->setParameter(i, type->parameters[i].defaultValue);
        }
        for (const auto& [parameter, value] : parameters)
        {
            set(parameter, value);
        }
        node->restart();
    }

    void set(const std::string& parameter, const float value) const
    {
        const int index = type->parameterIndex(parameter);
        EXPECT_GE(index, 0) << parameter;
        node->setParameter(static_cast<size_t>(index), value);
    }

    /// Runs length samples with the given inputs (one vector each) and returns the outputs.
    std::vector<std::vector<float>> run(const size_t length, const std::vector<std::vector<float>>& inputs = {}) const
    {
        std::vector<std::vector<float>> in = inputs;
        in.resize(type->inputs.size(), std::vector<float>(length, 0.0f));
        std::vector<std::vector<float>> out(type->outputs.size(), std::vector<float>(length, 0.0f));
        std::vector<const float*> from;
        std::vector<float*> to;
        for (const auto& buffer : in)
        {
            from.push_back(buffer.data());
        }
        for (auto& buffer : out)
        {
            to.push_back(buffer.data());
        }
        node->process(from.data(), to.data(), length);
        return out;
    }

    void midi(const uint8_t status, const uint8_t first, const uint8_t second) const
    {
        const uint8_t message[3]{status, first, second};
        node->midi(message, 3);
    }

    const NodeType* type{nullptr};
    std::unique_ptr<Node> node;
};

std::vector<float> repeated(const std::initializer_list<float> values, const size_t times)
{
    std::vector<float> out;
    for (const float v : values)
    {
        out.insert(out.end(), times, v);
    }
    return out;
}

TEST(GraphNodes, TheMathNodesDoTheirFormulas)
{
    const std::vector<float> a{-2.0f, 0.25f, 3.0f};
    const std::vector<float> b{4.0f, 4.0f, -1.0f};
    EXPECT_EQ(Built("Add").run(3, {a, b})[0], (std::vector<float>{2.0f, 4.25f, 2.0f}));
    EXPECT_EQ(Built("Multiply").run(3, {a, b})[0], (std::vector<float>{-8.0f, 1.0f, -3.0f}));
    EXPECT_EQ(Built("ScaleOffset", {{"scale", 2.0f}, {"offset", 1.0f}}).run(3, {a})[0],
              (std::vector<float>{-3.0f, 1.5f, 7.0f}));
    EXPECT_EQ(Built("Clamp", {{"min", 1.0f}, {"max", -1.0f}}).run(3, {a})[0], (std::vector<float>{-1.0f, 0.25f, 1.0f}));
    EXPECT_EQ(Built("Map", {{"inMin", -2.0f}, {"inMax", 3.0f}, {"outMin", 0.0f}, {"outMax", 10.0f}}).run(3, {a})[0],
              (std::vector<float>{0.0f, 4.5f, 10.0f}));
    EXPECT_EQ(Built("Curve", {{"exponent", 2.0f}}).run(3, {a})[0], (std::vector<float>{0.0f, 0.0625f, 1.0f}));
    const auto exponential =
        Built("ExpMap", {{"inMin", 0.0f}, {"inMax", 2.0f}, {"outMin", 100.0f}, {"outMax", 10000.0f}})
            .run(3, {{0.0f, 1.0f, 2.0f}})[0];
    EXPECT_NEAR(exponential[0], 100.0f, 1e-3f);
    EXPECT_NEAR(exponential[1], 1000.0f, 1e-2f);
    EXPECT_NEAR(exponential[2], 10000.0f, 1e-1f);
}

TEST(GraphNodes, SlewCoversNinetyPercentOfAStepInItsTime)
{
    const Built slew("Slew", {{"ms", 10.0f}});
    const auto out = slew.run(960, {std::vector<float>(960, 1.0f)})[0];
    EXPECT_NEAR(out[479], 0.9f, 1e-3f); // 10 ms
    EXPECT_NEAR(out[959], 0.99f, 1e-3f);
    const Built instant("Slew", {{"ms", 0.0f}});
    EXPECT_EQ(instant.run(1, {{5.0f}})[0][0], 5.0f);
}

TEST(GraphNodes, SampleHoldTakesTheValueAtARisingTrigger)
{
    const auto out = Built("SampleHold").run(6, {{1, 2, 3, 4, 5, 6}, {0, 1, 1, 0, 0.5f, 0}})[0];
    EXPECT_EQ(out, (std::vector<float>{0, 2, 2, 2, 5, 5}));
}

TEST(GraphNodes, AThresholdHasHysteresis)
{
    const Built gate("Threshold", {{"on", 2.0f}, {"off", 1.0f}, {"high", 5.0f}});
    EXPECT_EQ(gate.run(6, {{0.0f, 1.9f, 2.0f, 1.1f, 0.9f, 1.5f}})[0], (std::vector<float>{0, 0, 5, 5, 0, 0}));
}

TEST(GraphNodes, ATimelineDrawsStraightLinesBetweenItsPoints)
{
    const Built line("Timeline");
    line.node->addPoint(2.0f, 10.0f); // 96 samples, out of order on purpose
    line.node->addPoint(1.0f, 2.0f);
    const auto out = line.run(144)[0];
    EXPECT_EQ(out[0], 2.0f);
    EXPECT_EQ(out[48], 2.0f);
    EXPECT_EQ(out[72], 6.0f);
    EXPECT_EQ(out[96], 10.0f);
    EXPECT_EQ(out[143], 10.0f);
    line.node->restart();
    EXPECT_EQ(line.run(73)[0][72], 6.0f);
}

TEST(GraphNodes, ALoopingTimelineStartsAgainAtTheTimeOfItsLastPoint)
{
    const Built saw("Timeline", {{"loop", 1.0f}});
    saw.node->addPoint(0.0f, 0.0f);
    saw.node->addPoint(1.0f, 48.0f);
    const auto out = saw.run(100)[0];
    EXPECT_EQ(out[47], 47.0f);
    EXPECT_EQ(out[48], 0.0f);
    EXPECT_EQ(out[99], 3.0f);
}

TEST(GraphNodes, TwoPointsAtOneTimeAreAStepAndNoPointsAreSilence)
{
    const Built step("Timeline");
    step.node->addPoint(0.0f, 1.0f);
    step.node->addPoint(1.0f, 1.0f);
    step.node->addPoint(1.0f, 7.0f);
    const auto out = step.run(50)[0];
    EXPECT_EQ(out[47], 1.0f);
    EXPECT_EQ(out[48], 7.0f);
    EXPECT_EQ(Built("Timeline").run(2)[0], (std::vector<float>{0.0f, 0.0f}));
}

TEST(GraphNodes, ASineHasItsFrequencyAndLevel)
{
    const Built sine("Sine", {{"freq", 1000.0f}, {"level", 0.0f}});
    const auto out = sine.run(96)[0];
    for (size_t i = 0; i < out.size(); ++i)
    {
        EXPECT_NEAR(out[i], std::sin(2.0 * 3.141592653589793 * 1000.0 * static_cast<double>(i) / 48000.0), 1e-6);
    }
    sine.node->restart();
    EXPECT_EQ(sine.run(1)[0][0], 0.0f);
}

TEST(GraphNodes, NoiseStaysInItsLevelAndRepeatsAfterARestart)
{
    const Built noise("Noise", {{"level", -6.0206f}});
    const auto first = noise.run(4000)[0];
    const auto [low, high] = std::minmax_element(first.begin(), first.end());
    EXPECT_GE(*low, -0.5001f);
    EXPECT_LE(*high, 0.5001f);
    EXPECT_GT(*high, 0.49f);
    noise.node->restart();
    EXPECT_EQ(noise.run(4000)[0], first);
}

TEST(GraphNodes, AnLfoHasOffsetAmplitudeAndRate)
{
    const Built lfo("Lfo", {{"rate", 12000.0f}, {"wave", 0.0f}, {"amplitude", 2.0f}, {"offset", 3.0f}});
    const auto out = lfo.run(4)[0]; // a quarter cycle per sample, the phase advances before the value
    EXPECT_NEAR(out[0], 5.0f, 1e-5f);
    EXPECT_NEAR(out[1], 3.0f, 1e-5f);
    EXPECT_NEAR(out[2], 1.0f, 1e-5f);
    lfo.node->restart();
    EXPECT_NEAR(lfo.run(1)[0][0], 5.0f, 1e-5f);
}

TEST(GraphNodes, AnEnvelopeFollowsThePeak)
{
    const Built envelope("Envelope", {{"attack", 0.0f}, {"release", 10.0f}});
    std::vector<float> in(961, 0.0f);
    in[0] = -0.5f;
    const auto out = envelope.run(961, {in})[0];
    EXPECT_NEAR(out[0], 0.5f, 1e-3f);
    EXPECT_NEAR(out[480], 0.0005f, 1e-5f); // 60 dB down after the release time
}

TEST(GraphNodes, TheControllerPositionKeepsEndsAndCentre)
{
    EXPECT_EQ(jp::graph::positionOf7Bit(0), 0.0);
    EXPECT_EQ(jp::graph::positionOf7Bit(64), 0.5);
    EXPECT_EQ(jp::graph::positionOf7Bit(127), 1.0);
    for (int v = 0; v < 128; ++v)
    {
        EXPECT_EQ(jp::graph::valueOfPosition(jp::graph::positionOf7Bit(v)), v);
    }
    EXPECT_EQ(jp::graph::valueOfPosition(-1.0), 0);
    EXPECT_EQ(jp::graph::valueOfPosition(2.0), 127);
    EXPECT_EQ(jp::graph::valueOfPosition(std::nan("")), 0);
}

TEST(GraphNodes, ACcBecomesAVoltageBetweenMinAndMax)
{
    const Built cv("CcCv", {{"channel", 2.0f}, {"controller", 11.0f}, {"min", -5.0f}, {"max", 5.0f}});
    EXPECT_EQ(cv.run(1)[0][0], -5.0f);
    cv.midi(0xB0, 11, 127); // channel 1: not for this node
    cv.midi(0xB1, 12, 127); // another controller
    EXPECT_EQ(cv.run(1)[0][0], -5.0f);
    cv.midi(0xB1, 11, 64);
    EXPECT_EQ(cv.run(1)[0][0], 0.0f);
    cv.midi(0xB1, 11, 127);
    EXPECT_EQ(cv.run(1)[0][0], 5.0f);
}

TEST(GraphNodes, NotesBecomePitchGateAndVelocity)
{
    const Built note("NoteCv");
    auto out = note.run(1);
    EXPECT_EQ(out[1][0], 0.0f);
    note.midi(0x90, 72, 127);
    out = note.run(1);
    EXPECT_EQ(out[0][0], 1.0f);
    EXPECT_EQ(out[1][0], 10.0f);
    EXPECT_EQ(out[2][0], 10.0f);
    note.midi(0x93, 48, 64); // any channel: the newer note counts
    out = note.run(1);
    EXPECT_EQ(out[0][0], -1.0f);
    EXPECT_EQ(out[2][0], 5.0f) << "64 is the centre of the velocities";
    note.midi(0x83, 48, 0);
    out = note.run(1);
    EXPECT_EQ(out[0][0], 1.0f);
    EXPECT_EQ(out[1][0], 10.0f);
    note.midi(0x90, 72, 0); // note on with velocity 0 releases
    out = note.run(1);
    EXPECT_EQ(out[1][0], 0.0f);
    EXPECT_EQ(out[0][0], 1.0f); // the pitch stays
    note.midi(0x90, 60, 100);
    note.midi(0xB0, 123, 0);
    EXPECT_EQ(note.run(1)[1][0], 0.0f);
}

TEST(GraphNodes, AVoltageBecomesAControllerAtMostOncePerMillisecond)
{
    const Built cc("CvCc", {{"channel", 3.0f}, {"controller", 7.0f}});
    Sink sink;
    cc.node->setMidiSink(&sink);
    std::vector<float> in = repeated({0.0f, 10.0f, 5.0f}, 2); // 0, 0, 10, 10, 5, 5
    in.resize(120, 5.0f);
    cc.run(in.size(), {in});
    // the first value at once, then nothing for 48 samples, then the value that holds
    const std::vector<Message> expected{{0, {0xB2, 7, 0}}, {49, {0xB2, 7, 64}}};
    EXPECT_EQ(sink.messages, expected);
}

TEST(GraphNodes, PitchAndGateBecomeANoteAndItsOff)
{
    const Built note("CvNote", {{"channel", 2.0f}, {"velocity", 90.0f}});
    Sink sink;
    note.node->setMidiSink(&sink);
    note.run(6, {{1.0f, 1.0f, 2.0f, 2.0f, 2.0f, 2.0f}, {0.0f, 1.0f, 0.7f, 0.4f, 5.0f, 5.0f}});
    note.node->release();
    note.node->release(); // nothing left to end
    const std::vector<Message> expected{
        {1, {0x91, 72, 90}}, {3, {0x81, 72, 64}}, {4, {0x91, 84, 90}}, {0, {0x81, 84, 64}}};
    EXPECT_EQ(sink.messages, expected);
}

TEST(GraphNodes, AReadReportsItsWindow)
{
    const std::vector<float> in{1.0f, -3.0f, 2.0f, std::nanf("")};
    const std::array<std::pair<float, float>, 4> expected{
        {{0.0f, 2.0f}, {1.0f, -3.0f}, {2.0f, 2.0f}, {3.0f, std::sqrt(14.0f / 3.0f)}}};
    for (const auto& [what, result] : expected)
    {
        const Built read("Read", {{"what", what}, {"window", 4.0f / c_rate}});
        read.run(3, {{in[0], in[1], in[2]}});
        EXPECT_EQ(read.node->value(), 0.0f); // the window is not full
        read.run(1, {{in[3]}});
        EXPECT_FLOAT_EQ(read.node->value(), result) << what;
    }
}

}
