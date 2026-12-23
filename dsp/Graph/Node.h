#pragma once

#include <cstddef>
#include <cstdint>

namespace jp::graph
{

/**
 * @brief Where the nodes of a graph send MIDI: messages of 1 to 3 bytes, frame counted from the start of the
 * process() call that sends them.
 */
class MidiSink
{
  public:
    virtual ~MidiSink() = default;

    virtual void send(uint32_t frame, const uint8_t* message, uint32_t size) noexcept = 0;
};

/**
 * @brief One node of a compiled graph: signals in, signals out, parameters set by number.
 *
 * A signal is a buffer of samples; audio is full scale +-1, a control voltage is in volts. process(),
 * setParameter(), midi(), restart() and release() run on the audio thread and must not allocate, lock or throw.
 * addPoint() is part of building the graph and may allocate. The design (description, registry, compiler, compiled
 * graph with a fixed schedule) is AbacDsp's src/includes/Graph, trimmed to graphs without feedback cycles.
 */
class Node
{
  public:
    virtual ~Node() = default;

    virtual void process(const float* const* inputs, float* const* outputs, size_t numSamples) noexcept = 0;

    virtual void setParameter(size_t /*index*/, float /*value*/) noexcept {}

    /// A message of the MIDI input, between two process() calls.
    virtual void midi(const uint8_t* /*message*/, uint32_t /*size*/) noexcept {}

    virtual void setMidiSink(MidiSink* /*sink*/) noexcept {}

    /// Back to the state after building: phases, timelines, held values.
    virtual void restart() noexcept {}

    /// Ends what the node has started outside the graph (a sounding note), at frame 0.
    virtual void release() noexcept {}

    /// The number a reading node has measured; 0 for every other node.
    [[nodiscard]] virtual float value() const noexcept
    {
        return 0.0f;
    }

    /// A point of a timeline; ignored by every other node. Not for the audio thread.
    virtual void addPoint(float /*milliseconds*/, float /*value*/) {}
};

}
