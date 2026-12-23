#pragma once

#include <array>
#include <cstddef>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <memory>
#include <string>
#include <utility>
#include <vector>

#include "dsp/Graph/GraphCompiler.h"
#include "dsp/Graph/Nodes/StandardNodes.h"
#include "plugins/midiscript/MidiScript.h"
#include "scripting/Binding.h"
#include "scripting/ScriptHost.h"
#include "scripting/SpscQueue.h"
#include "scripting/Timers.h"

namespace jp
{

/// What a command of a running script asks the pedal to do: send MIDI, or set a parameter of a node.
struct LabCommand
{
    enum class Kind : uint8_t
    {
        Midi,
        Set
    };

    Kind kind{Kind::Midi};
    MidiScriptCommand midi{};
    uint16_t node{0};
    uint16_t parameter{0};
    float value{0.0f};
};

inline constexpr size_t c_labReads{8};
inline constexpr size_t c_labTick{32};

/// A compiled graph on its way to the audio thread.
struct LabGraph
{
    std::unique_ptr<graph::CompiledGraph> graph;
    uint32_t generation{0};
    std::array<size_t, c_labReads> reads{}; ///< node of each Read slot, nodeCount() for a slot the script leaves
};

namespace lab_script
{

using script::CommandSpec;
using script::EnumEntry;
using script::EnumSpec;
using script::GetterSpec;
using script::HookSpec;
using script::ValueKind;
using script::ValueSpec;

inline constexpr std::array<ValueSpec, 1> c_idArgs{
    {{"id", ValueKind::Text, 0.0, 0.0, 0.0, "name of the node, without a dot"}}};

inline constexpr std::array<ValueSpec, 1> c_constantFields{
    {{"value", ValueKind::Number, -100000.0, 100000.0, 0.0, "the number on the output"}}};
inline constexpr std::array<ValueSpec, 2> c_scaleOffsetFields{
    {{"scale", ValueKind::Number, -100000.0, 100000.0, 1.0, "factor"},
     {"offset", ValueKind::Number, -100000.0, 100000.0, 0.0, "added after the factor"}}};
inline constexpr std::array<ValueSpec, 2> c_clampFields{
    {{"min", ValueKind::Number, -100000.0, 100000.0, 0.0, "lower end"},
     {"max", ValueKind::Number, -100000.0, 100000.0, 1.0, "upper end"}}};
inline constexpr std::array<ValueSpec, 4> c_mapFields{
    {{"inMin", ValueKind::Number, -100000.0, 100000.0, 0.0, "input that gives outMin"},
     {"inMax", ValueKind::Number, -100000.0, 100000.0, 1.0, "input that gives outMax"},
     {"outMin", ValueKind::Number, -100000.0, 100000.0, 0.0, "output at inMin"},
     {"outMax", ValueKind::Number, -100000.0, 100000.0, 1.0, "output at inMax"}}};
inline constexpr std::array<ValueSpec, 4> c_expMapFields{
    {{"inMin", ValueKind::Number, -100000.0, 100000.0, 0.0, "input that gives outMin"},
     {"inMax", ValueKind::Number, -100000.0, 100000.0, 1.0, "input that gives outMax"},
     {"outMin", ValueKind::Number, 0.000001, 100000.0, 1.0, "output at inMin, above 0"},
     {"outMax", ValueKind::Number, 0.000001, 100000.0, 2.0, "output at inMax, above 0"}}};
inline constexpr std::array<ValueSpec, 1> c_curveFields{
    {{"exponent", ValueKind::Number, 0.01, 100.0, 1.0, "power of the input, which is clamped to 0 to 1"}}};
inline constexpr std::array<ValueSpec, 1> c_slewFields{
    {{"ms", ValueKind::Number, 0.0, 60000.0, 20.0, "time to cover 90 % of a step"}}};
inline constexpr std::array<ValueSpec, 4> c_lfoFields{
    {{"rate", ValueKind::Number, 0.0, 20000.0, 1.0, "cycles per second; 0 stops it"},
     {"wave", ValueKind::Integer, 0.0, 7.0, 0.0, "waveform", "Wave"},
     {"amplitude", ValueKind::Number, -100000.0, 100000.0, 1.0, "peak around the offset"},
     {"offset", ValueKind::Number, -100000.0, 100000.0, 0.0, "middle of the swing"}}};
inline constexpr std::array<ValueSpec, 2> c_envelopeFields{
    {{"attack", ValueKind::Number, 0.0, 10000.0, 5.0, "rise time in ms (60 dB)"},
     {"release", ValueKind::Number, 0.0, 10000.0, 50.0, "fall time in ms (60 dB)"}}};
inline constexpr std::array<ValueSpec, 3> c_thresholdFields{
    {{"on", ValueKind::Number, -100000.0, 100000.0, 1.0, "the gate opens at this input"},
     {"off", ValueKind::Number, -100000.0, 100000.0, 0.5, "and closes below this one"},
     {"high", ValueKind::Number, -100000.0, 100000.0, 10.0, "output of the open gate"}}};
inline constexpr std::array<ValueSpec, 1> c_timelineFields{
    {{"loop", ValueKind::Flag, 0.0, 1.0, 0.0, "start again at the time of the last point"}}};
inline constexpr std::array<ValueSpec, 2> c_sineFields{
    {{"freq", ValueKind::Number, 0.0, 24000.0, 440.0, "frequency in Hz"},
     {"level", ValueKind::Number, -120.0, 24.0, -20.0, "peak level in dB (0 dB: 1.0)"}}};
inline constexpr std::array<ValueSpec, 1> c_noiseFields{
    {{"level", ValueKind::Number, -120.0, 24.0, -20.0, "peak level in dB (0 dB: 1.0)"}}};
inline constexpr std::array<ValueSpec, 3> c_noteCvFields{
    {{"channel", ValueKind::Integer, 0.0, 16.0, 0.0, "MIDI channel, 0 for every channel"},
     {"zeroNote", ValueKind::Integer, 0.0, 127.0, 60.0, "the note that gives 0 V"},
     {"gateVolts", ValueKind::Number, -100.0, 100.0, 10.0, "gate output while a note is held"}}};
inline constexpr std::array<ValueSpec, 4> c_ccCvFields{
    {{"channel", ValueKind::Integer, 0.0, 16.0, 0.0, "MIDI channel, 0 for every channel"},
     {"controller", ValueKind::Integer, 0.0, 127.0, 1.0, "controller number"},
     {"min", ValueKind::Number, -100000.0, 100000.0, 0.0, "output at value 0"},
     {"max", ValueKind::Number, -100000.0, 100000.0, 10.0, "output at value 127"}}};
inline constexpr std::array<ValueSpec, 4> c_cvCcFields{
    {{"channel", ValueKind::Integer, 1.0, 16.0, 1.0, "MIDI channel 1 to 16"},
     {"controller", ValueKind::Integer, 0.0, 127.0, 1.0, "controller number"},
     {"min", ValueKind::Number, -100000.0, 100000.0, 0.0, "input that gives value 0"},
     {"max", ValueKind::Number, -100000.0, 100000.0, 10.0, "input that gives value 127"}}};
inline constexpr std::array<ValueSpec, 4> c_cvNoteFields{
    {{"channel", ValueKind::Integer, 1.0, 16.0, 1.0, "MIDI channel 1 to 16"},
     {"zeroNote", ValueKind::Integer, 0.0, 127.0, 60.0, "the note of 0 V"},
     {"velocity", ValueKind::Integer, 1.0, 127.0, 100.0, "velocity of the note on"},
     {"threshold", ValueKind::Number, 0.001, 100.0, 1.0, "gate voltage that starts a note; half of it ends it"}}};

inline constexpr std::array<ValueSpec, 3> c_pointArgs{
    {{"id", ValueKind::Text, 0.0, 0.0, 0.0, "name of the node, without a dot"},
     {"ms", ValueKind::Number, 0.0, 3600000.0, 0.0, "time from the start in ms"},
     {"value", ValueKind::Number, -100000.0, 100000.0, 0.0, "value at that time"}}};
inline constexpr std::array<ValueSpec, 2> c_connectArgs{
    {{"from", ValueKind::Text, 0.0, 0.0, 0.0, "graph input or node output"},
     {"to", ValueKind::Text, 0.0, 0.0, 0.0, "graph output, node input or node parameter"}}};
inline constexpr std::array<ValueSpec, 3> c_setArgs{
    {{"id", ValueKind::Text, 0.0, 0.0, 0.0, "name of the node, without a dot"},
     {"parameter", ValueKind::Text, 0.0, 0.0, 0.0, "name of a field of the node's command"},
     {"value", ValueKind::Number, -1000000.0, 1000000.0, 0.0, "new value"}}};
inline constexpr std::array<ValueSpec, 2> c_readArgs{
    {{"slot", ValueKind::Integer, 1.0, 8.0, 1.0, "which of the outputs Read 1 to Read 8"},
     {"source", ValueKind::Text, 0.0, 0.0, 0.0, "graph input or node output to measure"}}};
inline constexpr std::array<ValueSpec, 2> c_readFields{
    {{"what", ValueKind::Integer, 0.0, 3.0, 0.0, "what to report of each window", "Reading"},
     {"window", ValueKind::Number, 0.001, 10.0, 0.1, "length of a window in seconds"}}};

/// The first command that is not a node type.
inline constexpr size_t c_pointCommand{20};
inline constexpr size_t c_connectCommand{21};
inline constexpr size_t c_setCommand{22};
inline constexpr size_t c_readCommand{23};
/// The MIDI commands of MIDI Script, in its order, start here.
inline constexpr size_t c_midiCommandBase{24};
/// SetTimer and StopTimer are the last two.
inline constexpr size_t c_timerCommandBase{32};

inline constexpr std::array<CommandSpec, 34> c_commands{{
    {"Constant", "Node: a fixed number. Output out.", c_idArgs.data(), 1, c_constantFields.data(), 1},
    {"Add", "Node: a + b. Inputs a, b; output out.", c_idArgs.data(), 1, nullptr, 0},
    {"Multiply", "Node: a * b. Inputs a, b; output out.", c_idArgs.data(), 1, nullptr, 0},
    {"ScaleOffset", "Node: in * scale + offset.", c_idArgs.data(), 1, c_scaleOffsetFields.data(), 2},
    {"Clamp", "Node: in kept between min and max.", c_idArgs.data(), 1, c_clampFields.data(), 2},
    {"Map", "Node: linear map of inMin..inMax onto outMin..outMax, not clamped.", c_idArgs.data(), 1,
     c_mapFields.data(), 4},
    {"ExpMap", "Node: as Map, in equal ratios from outMin to outMax.", c_idArgs.data(), 1, c_expMapFields.data(), 4},
    {"Curve", "Node: in (0 to 1) to the power of exponent.", c_idArgs.data(), 1, c_curveFields.data(), 1},
    {"SampleHold", "Node: holds in at each rise of trigger through 0.5. Inputs in, trigger.", c_idArgs.data(), 1,
     nullptr, 0},
    {"Slew", "Node: lag on in.", c_idArgs.data(), 1, c_slewFields.data(), 1},
    {"Lfo", "Node: low frequency oscillator. Output out.", c_idArgs.data(), 1, c_lfoFields.data(), 4},
    {"Envelope", "Node: peak envelope of in, linear.", c_idArgs.data(), 1, c_envelopeFields.data(), 2},
    {"Threshold", "Node: gate with hysteresis on in.", c_idArgs.data(), 1, c_thresholdFields.data(), 3},
    {"Timeline", "Node: straight lines between the points given with Point(). Output out.", c_idArgs.data(), 1,
     c_timelineFields.data(), 1},
    {"Sine", "Node: audio sine. Output out.", c_idArgs.data(), 1, c_sineFields.data(), 2},
    {"Noise", "Node: white noise, the same on every machine. Output out.", c_idArgs.data(), 1, c_noiseFields.data(), 1},
    {"NoteCv", "Node: notes of the MIDI input as voltages. Outputs pitch (1 V per octave), gate, velocity.",
     c_idArgs.data(), 1, c_noteCvFields.data(), 3},
    {"CcCv", "Node: a controller of the MIDI input as a voltage. Output out.", c_idArgs.data(), 1, c_ccCvFields.data(),
     4},
    {"CvCc", "Node: in as a controller on the MIDI output.", c_idArgs.data(), 1, c_cvCcFields.data(), 4},
    {"CvNote", "Node: inputs pitch and gate as notes on the MIDI output.", c_idArgs.data(), 1, c_cvNoteFields.data(),
     4},
    {"Point", "Adds a point to a Timeline.", c_pointArgs.data(), 3, nullptr, 0},
    {"Connect",
     "Wires from into to. A node name alone means its first output (from) or first input (to); name.port names one, "
     "name.parameter drives a parameter every 32 samples.",
     c_connectArgs.data(), 2, nullptr, 0},
    {"Set", "Sets a parameter of a node; also from a hook.", c_setArgs.data(), 3, nullptr, 0},
    {"Read", "Measures a signal for one of the outputs Read 1 to Read 8.", c_readArgs.data(), 2, c_readFields.data(),
     2},
    {"Note", "Sends a note on and, one length later, its note off.", midi_script::c_noteArgs.data(), 3,
     midi_script::c_noteFields.data(), 4},
    {"NoteOn", "Sends a note on.", midi_script::c_noteArgs.data(), 3, midi_script::c_delayFields.data(), 2},
    {"NoteOff", "Sends a note off.", midi_script::c_noteOffArgs.data(), 2, midi_script::c_delayFields.data(), 2},
    {"CC", "Sends a control change.", midi_script::c_ccArgs.data(), 3, midi_script::c_delayFields.data(), 2},
    {"PitchBend", "Sends a pitch bend.", midi_script::c_bendArgs.data(), 2, midi_script::c_delayFields.data(), 2},
    {"ProgramChange", "Sends a program change.", midi_script::c_programArgs.data(), 2,
     midi_script::c_delayFields.data(), 2},
    {"Pass", "Sends the message of the MIDI event being handled on, unchanged.", nullptr, 0,
     midi_script::c_delayFields.data(), 2},
    {"Panic", "Ends every sounding note now and sends All Notes Off on all channels.", nullptr, 0, nullptr, 0},
    script::c_timerCommands[0],
    script::c_timerCommands[1],
}};

inline constexpr std::array<const char*, 3> c_noteHookArguments{"channel", "note", "velocity"};
inline constexpr std::array<const char*, 3> c_ccHookArguments{"channel", "controller", "value"};
inline constexpr std::array<const char*, 2> c_bendHookArguments{"channel", "value"};
inline constexpr std::array<const char*, 2> c_programHookArguments{"channel", "program"};
inline constexpr std::array<const char*, 3> c_otherHookArguments{"status", "data1", "data2"};

/// OnStart and the MIDI hooks in the order of MIDI Script (its hookOf() gives the index), then the core hooks.
inline constexpr std::array<HookSpec, 9> c_hooks{{
    {"OnStart", "Runs once after the script is loaded.", nullptr, 0},
    {"OnNoteOn", "A note on arrived. Channels count from 1.", c_noteHookArguments.data(), 3},
    {"OnNoteOff", "A note off arrived.", c_noteHookArguments.data(), 3},
    {"OnCC", "A control change arrived.", c_ccHookArguments.data(), 3},
    {"OnPitchBend", "A pitch bend arrived; value is -8192 to 8191.", c_bendHookArguments.data(), 2},
    {"OnProgramChange", "A program change arrived.", c_programHookArguments.data(), 2},
    {"OnOther", "Any other message of 1 to 3 bytes except the real-time messages.", c_otherHookArguments.data(), 3},
    script::c_coreHooks[0],
    script::c_coreHooks[3],
}};

inline constexpr std::array<GetterSpec, 2> c_getters{{
    {"GetX", "The X knob of the plugin, whose meaning the script decides.", 0.0, 100.0},
    {"GetY", "The Y knob of the plugin, whose meaning the script decides.", 0.0, 100.0},
}};

inline constexpr std::array<EnumEntry, 8> c_waveEntries{{{"Sine", 0},
                                                         {"Triangle", 1},
                                                         {"Saw", 2},
                                                         {"Square", 3},
                                                         {"Noise", 4},
                                                         {"SampleHold", 5},
                                                         {"SampleHoldFlipFlop", 6},
                                                         {"Brown", 7}}};
inline constexpr std::array<EnumEntry, 4> c_readingEntries{{{"Last", 0}, {"Smallest", 1}, {"Largest", 2}, {"Rms", 3}}};
inline constexpr std::array<EnumEntry, 8> c_tickEntries{{{"Whole", 96},
                                                         {"Half", 48},
                                                         {"Quarter", 24},
                                                         {"Eighth", 12},
                                                         {"EighthTriplet", 8},
                                                         {"Sixteenth", 6},
                                                         {"SixteenthTriplet", 4},
                                                         {"ThirtySecond", 3}}};

inline constexpr std::array<EnumSpec, 3> c_enums{
    {{"Wave", "Waveforms of Lfo.", c_waveEntries.data(), 8},
     {"Reading", "What Read reports of a window.", c_readingEntries.data(), 4},
     {"Ticks", "Lengths in ticks of the clock (24 per quarter note).", c_tickEntries.data(), 8}}};

inline const script::BindingSet& bindings()
{
    static const script::BindingSet set{
        "Lab",          c_commands.data(), c_commands.size(), c_hooks.data(),   c_hooks.size(),
        c_enums.data(), c_enums.size(),    nullptr,           c_getters.data(), c_getters.size()};
    return set;
}

/// The ports of the graph, in the order of the pedal's buffers.
inline const std::vector<std::string>& graphInputs()
{
    static const std::vector<std::string> names{"in1", "in2", "cvin1", "cvin2", "x", "y"};
    return names;
}

inline const std::vector<std::string>& graphOutputs()
{
    static const std::vector<std::string> names{"out1", "out2", "cv1", "cv2", "cv3", "cv4"};
    return names;
}

}

/**
 * @brief The Lab side of scripting: the calls of a load become a signal graph (dsp/Graph), compiled in the worker and
 * handed to the audio thread; calls of hooks become commands (MIDI, as MIDI Script sends it, or a parameter of a
 * node).
 *
 * The hand over is two lock-free queues: finishLoad() puts the graph into one, the audio thread takes it with
 * pending() once its script has taken over, and gives the old one back with retire(); the next load frees it.
 * Nothing is allocated or freed on the audio thread.
 */
class LabBinder : public script::ScriptBinder<MidiScriptEvent, LabCommand>
{
  public:
    LabBinder()
        : m_registry(graph::standardNodes())
    {
    }

    ~LabBinder() override
    {
        LabGraph* graph = nullptr;
        while (m_incoming.pop(graph) || m_retired.pop(graph))
        {
            delete graph;
        }
    }

    LabBinder(const LabBinder&) = delete;
    LabBinder& operator=(const LabBinder&) = delete;

    /// Before the first load.
    void setSampleRate(const float sampleRate) noexcept
    {
        m_sampleRate = sampleRate;
    }

    // -- audio thread

    /// The next graph whose script has taken over (generation up to readyGeneration), or nullptr. The caller owns it
    /// until retire().
    [[nodiscard]] LabGraph* pending(const uint32_t readyGeneration) noexcept
    {
        LabGraph* graph = nullptr;
        if (!m_incoming.peek(graph) || graph->generation > readyGeneration)
        {
            return nullptr;
        }
        m_incoming.discard();
        return graph;
    }

    void retire(LabGraph* graph) noexcept
    {
        m_retired.push(graph);
    }

    // -- worker thread

    [[nodiscard]] const script::BindingSet& bindings() const noexcept override
    {
        return lab_script::bindings();
    }

    void beginLoad() noexcept override
    {
        m_loading = true;
        m_building = graph::GraphDescription{};
        m_building.inputs = lab_script::graphInputs();
        m_building.outputs = lab_script::graphOutputs();
    }

    void abandonLoad() noexcept override
    {
        m_loading = false;
    }

    bool takeCall(const script::CommandCall& call, char* error, const size_t errorSize) noexcept override
    {
        if (call.command >= lab_script::c_midiCommandBase)
        {
            return false;
        }
        if (!m_loading)
        {
            if (call.command != lab_script::c_setCommand)
            {
                std::snprintf(error, errorSize, "%s() builds the graph: only while the script loads",
                              lab_script::c_commands[call.command].name);
            }
            return false;
        }
        return build(call, error, errorSize);
    }

    bool finishLoad(const uint32_t generation, std::string& reason) override
    {
        m_loading = false;
        LabGraph* old = nullptr;
        while (m_retired.pop(old))
        {
            delete old;
        }
        graph::CompileResult result = graph::GraphCompiler::compile(m_building, m_registry, c_labTick, m_sampleRate);
        if (result.graph == nullptr)
        {
            reason = result.error;
            return false;
        }
        auto next = std::make_unique<LabGraph>();
        next->graph = std::move(result.graph);
        next->generation = generation;
        for (size_t slot = 0; slot < c_labReads; ++slot)
        {
            next->reads[slot] = next->graph->nodeIndex("read" + std::to_string(slot + 1));
        }
        if (!m_incoming.push(next.get()))
        {
            reason = "too many loaded graphs wait for the audio to run";
            return false;
        }
        static_cast<void>(next.release()); // the queue owns it now
        m_loaded = m_building;
        return true;
    }

    bool makeCommand(const script::CommandCall& call, LabCommand& command, char* error,
                     const size_t errorSize) noexcept override
    {
        command = LabCommand{};
        if (call.command == lab_script::c_setCommand)
        {
            command.kind = LabCommand::Kind::Set;
            return resolve(call, command, error, errorSize);
        }
        script::CommandCall midi = call;
        midi.command -= lab_script::c_midiCommandBase;
        return m_midi.makeCommand(midi, command.midi, error, errorSize);
    }

    script::Status dispatch(script::Runtime& runtime, const MidiScriptEvent& event) override
    {
        return m_midi.dispatch(runtime, event);
    }

  private:
    static constexpr size_t c_maxNodes{128};

    /// The node with this name in a description, or nullptr.
    [[nodiscard]] static graph::NodeDescription* find(graph::GraphDescription& description, const char* id) noexcept
    {
        for (graph::NodeDescription& node : description.nodes)
        {
            if (node.id == id)
            {
                return &node;
            }
        }
        return nullptr;
    }

    bool build(const script::CommandCall& call, char* error, const size_t errorSize) noexcept
    {
        if (call.command == lab_script::c_connectCommand)
        {
            m_building.connections.push_back({call.string(0), call.string(1)});
            return true;
        }
        if (m_building.nodes.size() >= c_maxNodes && call.command != lab_script::c_pointCommand &&
            call.command != lab_script::c_setCommand)
        {
            std::snprintf(error, errorSize, "more than %zu nodes", c_maxNodes);
            return false;
        }
        if (call.command == lab_script::c_readCommand)
        {
            const std::string id = "read" + std::to_string(call.integer(0));
            m_building.nodes.push_back({id, "Read", {{"what", call.real(2)}, {"window", call.real(3)}}, {}});
            m_building.connections.push_back({call.string(1), id});
            return true;
        }
        if (call.command == lab_script::c_pointCommand || call.command == lab_script::c_setCommand)
        {
            return change(call, error, errorSize);
        }
        const script::CommandSpec& spec = lab_script::c_commands[call.command];
        graph::NodeDescription node{call.string(0), spec.name, {}, {}};
        for (size_t field = 0; field < spec.fieldCount; ++field)
        {
            const size_t value = spec.argCount + field;
            if (call.given[value])
            {
                node.parameters.emplace_back(spec.fields[field].name, call.real(value));
            }
        }
        m_building.nodes.push_back(std::move(node));
        return true;
    }

    /// Point() and Set() while the script loads: they change a node that is already there.
    bool change(const script::CommandCall& call, char* error, const size_t errorSize) noexcept
    {
        graph::NodeDescription* node = find(m_building, call.string(0));
        if (node == nullptr)
        {
            std::snprintf(error, errorSize, "no node named %s yet", call.string(0));
            return false;
        }
        if (call.command == lab_script::c_pointCommand)
        {
            node->points.emplace_back(call.real(1), call.real(2));
        }
        else
        {
            node->parameters.emplace_back(call.string(1), call.real(2)); // the later value wins
        }
        return true;
    }

    /// Set() from a hook: the numbers of the node and its parameter in the running graph.
    bool resolve(const script::CommandCall& call, LabCommand& command, char* error, const size_t errorSize) noexcept
    {
        const graph::NodeDescription* node = find(m_loaded, call.string(0));
        const graph::NodeType* type = node != nullptr ? m_registry.find(node->type) : nullptr;
        const int parameter = type != nullptr ? type->parameterIndex(call.string(1)) : -1;
        if (parameter < 0)
        {
            std::snprintf(error, errorSize, "Set: no parameter %s.%s", call.string(0), call.string(1));
            return false;
        }
        command.node = static_cast<uint16_t>(node - m_loaded.nodes.data());
        command.parameter = static_cast<uint16_t>(parameter);
        command.value = call.real(2);
        return true;
    }

    graph::NodeRegistry m_registry;
    MidiScriptBinder m_midi;
    float m_sampleRate{48000.0f};
    bool m_loading{false};
    graph::GraphDescription m_building;
    graph::GraphDescription m_loaded;
    script::SpscQueue<LabGraph*, 8> m_incoming;
    script::SpscQueue<LabGraph*, 16> m_retired;
};

}
