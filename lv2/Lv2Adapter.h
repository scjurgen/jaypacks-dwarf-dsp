#pragma once

#include <array>
#include <cstddef>
#include <cstdint>
#include <cstring>
#include <new>
#include <type_traits>
#include <utility>

#include "lv2/FlushDenormals.h"
#include "lv2/PedalServices.h"
#include "lv2/PortTable.h"
#include "dsp/Analysis/SilenceGate.h"
#include "lv2/atom/atom.h"
#include "lv2/atom/util.h"
#include "lv2/core/lv2.h"
#include "lv2/core/lv2_util.h"
#include "lv2/midi/midi.h"
#include "lv2/time/time.h"
#include "lv2/urid/urid.h"
#include "lv2/worker/worker.h"

namespace jp
{

namespace detail
{

/// Whether a pedal wants to know the folder of its bundle: setBundlePath(const char*).
template <typename Pedal, typename = void>
struct WantsBundlePath : std::false_type
{
};

template <typename Pedal>
struct WantsBundlePath<Pedal,
                       std::void_t<decltype(std::declval<Pedal&>().setBundlePath(static_cast<const char*>(nullptr)))>>
    : std::true_type
{
};

/// Whether a pedal takes system exclusive messages: sysex(const uint8_t*, uint32_t).
template <typename Pedal, typename = void>
struct WantsSysex : std::false_type
{
};

template <typename Pedal>
struct WantsSysex<
    Pedal, std::void_t<decltype(std::declval<Pedal&>().sysex(static_cast<const uint8_t*>(nullptr), uint32_t{0}))>>
    : std::true_type
{
};

/// Whether a pedal changes one of its own settings and wants the host told: setControlRequest(ControlRequest&) and a
/// static c_requestedControl that holds the setter of that control.
template <typename Pedal, typename = void>
struct WantsControlRequest : std::false_type
{
};

template <typename Pedal>
struct WantsControlRequest<
    Pedal, std::void_t<decltype(std::declval<Pedal&>().setControlRequest(std::declval<ControlRequest&>()))>>
    : std::true_type
{
};

/// The constant hold time of a plugin's silence gate in seconds: Ports::c_silenceTail, 0 if the port table has none.
template <typename Ports, typename = void>
struct PortsSilenceTail
{
    static constexpr float value{0.0f};
};

template <typename Ports>
struct PortsSilenceTail<Ports, std::void_t<decltype(Ports::c_silenceTail)>>
{
    static constexpr float value{Ports::c_silenceTail};
};

/// The transport input of a plugin: Ports::c_timeInput and c_timeIndex, none if the port table has no such member.
template <typename Ports, typename = void>
struct PortsTime
{
    static constexpr bool c_input{false};
    static constexpr uint32_t c_index{0};
};

template <typename Ports>
struct PortsTime<Ports, std::void_t<decltype(Ports::c_timeInput), decltype(Ports::c_timeIndex)>>
{
    static constexpr bool c_input{Ports::c_timeInput};
    static constexpr uint32_t c_index{Ports::c_timeIndex};
};

/// The control voltage ports of a plugin: Ports::c_cvInputs and c_cvOutputs, 0 if the port table has none.
template <typename Ports, typename = void>
struct PortsCv
{
    static constexpr uint32_t c_inputs{0};
    static constexpr uint32_t c_outputs{0};
};

template <typename Ports>
struct PortsCv<Ports, std::void_t<decltype(Ports::c_cvInputs), decltype(Ports::c_cvOutputs)>>
{
    static constexpr uint32_t c_inputs{Ports::c_cvInputs};
    static constexpr uint32_t c_outputs{Ports::c_cvOutputs};
};

/// Whether a pedal states its silence hold time itself: silenceTail() const, in seconds.
template <typename Pedal, typename = void>
struct HasSilenceTail : std::false_type
{
};

template <typename Pedal>
struct HasSilenceTail<Pedal, std::void_t<decltype(std::declval<const Pedal&>().silenceTail())>> : std::true_type
{
};

}

/**
 * @brief The LV2 plugin interface for one pedal class, driven by a generated port table.
 *
 * Ports describes the plugin (generator/jpgen.py writes it into ports.h):
 *   using Pedal = ...;                         the DSP class
 *   static constexpr const char* c_uri;        plugin URI, as in the TTL
 *   static constexpr uint32_t c_audioInputs, c_audioOutputs;
 *   static constexpr std::array<ControlInput<Pedal>, N> c_controlInputs;
 *   static constexpr std::array<ControlOutput<Pedal>, M> c_controlOutputs;
 *   static constexpr bool c_midiInput;         whether the plugin has a MIDI input
 *   static constexpr uint32_t c_midiIndex;     its port index (only used if c_midiInput)
 *   static constexpr bool c_midiOutput;        whether the plugin has a MIDI output
 *   static constexpr uint32_t c_midiOutIndex;  its port index (only used if c_midiOutput)
 *   static constexpr bool c_worker;            whether the plugin uses the host's worker thread
 *   static constexpr bool c_timeInput;         whether the plugin has a transport input (may be left out)
 *   static constexpr uint32_t c_timeIndex;     its port index (only used if c_timeInput)
 * Port indices are audio inputs, audio outputs, CV inputs, CV outputs (c_cvInputs, c_cvOutputs, 0 if absent), then
 * the control inputs, then the control outputs, each in table order, then the MIDI input, then the MIDI output, then
 * the transport input (checked at compile time).
 *
 * A control voltage port is a buffer like an audio port. process() sees the CV inputs after the audio inputs in one
 * array and the CV outputs after the audio outputs, and its signature follows these totals. The silence gate looks
 * at audio ports only; a plugin with CV outputs is never gated (checked at compile time).
 *
 * Pedal needs setSampleRate(float), reset(), one setter per control input taking the port
 * value and one const getter per control output; for one input and one output
 * process(const float* in, float* out, size_t n), for no input and one output (a signal
 * source) process(float* out, size_t n), otherwise
 * process(const float* const* in, float* const* out, size_t n). process() must work in place
 * (LV2 hosts may pass the same buffer as input and output) and for any n. A plugin with neither
 * audio input nor audio output (a MIDI processor) has process(size_t n).
 *
 * A plugin with a MIDI input (an atom sequence port that supports midi:MidiEvent) also needs
 * midi(const uint8_t* msg, uint32_t size). run() cuts the block at the frame of every MIDI event: the
 * audio before the event is processed first, then midi() is called, so events act sample accurately and
 * the output does not depend on the block size. msg points at 3 readable bytes (the bytes beyond size
 * are 0); events of 1 to 3 bytes are forwarded (channel voice and system messages), longer ones
 * (system exclusive) are dropped. Controls are applied once per block, before the first event.
 *
 * A pedal that also has sysex(const uint8_t* msg, uint32_t size) receives system exclusive data there, at the
 * event's frame like midi(): every event that starts with F0 and every event longer than 3 bytes, as the host
 * delivered it (msg points into the host's buffer, valid for the call only, size bytes). The adapter does not
 * check that the message ends with F7: a transport that splits long messages shows up in the pedal, which
 * validates what it reads. Pedals without sysex() keep the behaviour above, so a short F0 ... F7 still goes to midi().
 *
 * A pedal that has setBundlePath(const char* folder) is told the folder of its bundle (with the trailing slash the host
 * gives, valid for the call only: the pedal copies it) before setSampleRate(), for the files it ships.
 *
 * A plugin with a MIDI output needs setMidiOutput(MidiOutput&), called once after construction: the pedal
 * writes messages from process(), midi() and sysex() through it (lv2/PedalServices.h), at frames counted from the start
 * of the call, and the adapter empties the output sequence at the start of every run(). The sequence is in the order of
 * the frames written.
 *
 * A pedal that has setControlRequest(ControlRequest&) and c_requestedControl (the setter of one of its controls) may
 * ask the host to change that control (the optional feature of lv2/ControlInputPortChangeRequest.h). The host writes
 * the port, so the setter is then called with the value the pedal asked for: it must accept that without acting twice.
 *
 * A plugin with a transport input (an atom sequence port that supports time:Position) needs
 * transport(const TransportPosition&). Every position event of the block is passed on in order, after the controls and
 * before any audio of the block, whatever its frame (mod-host writes it at frame 0). A host sends an event when the
 * transport changes, mod-host in every block while the transport rolls, so a pedal keeps what it was told last.
 * Numbers of any of the four atom number types are read; other properties and other objects are ignored.
 *
 * A plugin with c_worker (the host feature work:schedule is required, instantiate() fails without it) needs
 * setWorkScheduler(WorkScheduler&), called once after construction, work(const void* data, uint32_t size,
 * WorkResponder&) and workResponse(const void* data, uint32_t size). work() runs on the host's worker thread at
 * any time during or after a run(), concurrently with it, so the pedal synchronises what both sides touch (the
 * adapter does not); it may allocate and block. workResponse() runs on the audio thread at the start of a later
 * run(), before the controls are applied, and must follow the real-time rules of run(), but does not write MIDI.
 *
 * Silence gate (dsp/Analysis/SilenceGate.h): a plugin with an audio input and an audio output whose port table has
 * c_silenceTail > 0 (blueprint key "silence-tail", seconds) or whose pedal has silenceTail() const (seconds, read at
 * every run(), wins over the constant) stops calling process() once every input and every output has been at or
 * below -80 dBFS for that long, and passes the input to the output instead (outputs without a matching input get 0).
 * The first input sample above the threshold starts the pedal again, at that very sample, without a reset and
 * without smoothing. The hold time covers what the output cannot show (a delay line that still holds sound, a
 * compressor's envelope); decays and repeats keep the gate open by themselves because the output is measured too.
 * midi(), sysex(), the control setters and the control outputs run as usual while the gate is closed. activate()
 * opens the gate, and so does every control value that changes: a pedal that is not run cannot ramp to a new setting,
 * so the ramp would be heard in the next note (a send switched off would still let its first milliseconds in), and a
 * trigger may sound without any input. A hold of 0 (the default) never gates.
 *
 * Contract towards the host: the pedal is created with new and destroyed with delete (it may
 * hold non-trivial members); run() handles any block length, allocates nothing, takes no
 * locks, does no I/O and runs with flush-to-zero (ScopedFlushDenormals). A control value is
 * clamped to its range and passed to the setter only when it differs from the last one
 * applied; NaN is ignored (tested on the bit pattern, so it also holds under -ffast-math). Smoothing is the pedal's
 * job, so the adapter has no block-rate steps. A trigger port (ControlInput::trigger, LV2 pprops:trigger) is read
 * again at the end of run(): mod-host writes a press from another thread at any time and returns the port to its
 * default right after the run, so a press that lands while the pedal runs would otherwise never be seen (measured on
 * the Dwarf, 2026-12-03: with Jays Twin at about half of each period, half the kicks were lost); a press caught at
 * the end reaches the setter before the next block. activate() applies all connected controls and calls reset(), which
 * clears the DSP state and snaps smoothed parameters to the host's values instead of gliding from the constructor
 * defaults. After process() every connected control output receives its getter's value (block rate, which is
 * what hosts read anyway). No extension data; the only required feature is urid:map, and only for a
 * plugin with a MIDI or transport port (instantiate() fails without it).
 */
template <typename Ports>
class Lv2Adapter
{
  public:
    using Pedal = typename Ports::Pedal;
    static constexpr uint32_t c_audioInputs{Ports::c_audioInputs};
    static constexpr uint32_t c_audioOutputs{Ports::c_audioOutputs};
    static constexpr uint32_t c_cvInputs{detail::PortsCv<Ports>::c_inputs};
    static constexpr uint32_t c_cvOutputs{detail::PortsCv<Ports>::c_outputs};
    static constexpr uint32_t c_inputs{c_audioInputs + c_cvInputs};
    static constexpr uint32_t c_outputs{c_audioOutputs + c_cvOutputs};
    static constexpr size_t c_controlCount{Ports::c_controlInputs.size()};
    static constexpr size_t c_outputCount{Ports::c_controlOutputs.size()};
    static constexpr uint32_t c_firstControl{c_inputs + c_outputs};
    static constexpr uint32_t c_firstOutput{c_firstControl + static_cast<uint32_t>(c_controlCount)};
    static constexpr bool c_midiInput{Ports::c_midiInput};
    static constexpr uint32_t c_midiIndex{Ports::c_midiIndex};
    static constexpr bool c_midiOutput{Ports::c_midiOutput};
    static constexpr uint32_t c_midiOutIndex{Ports::c_midiOutIndex};
    static constexpr bool c_worker{Ports::c_worker};
    static constexpr bool c_timeInput{detail::PortsTime<Ports>::c_input};
    static constexpr uint32_t c_timeIndex{detail::PortsTime<Ports>::c_index};
    static constexpr bool c_silenceGated{
        c_audioInputs > 0 && c_audioOutputs > 0 &&
        (detail::PortsSilenceTail<Ports>::value > 0.0f || detail::HasSilenceTail<Pedal>::value)};

    static const LV2_Descriptor* descriptor() noexcept
    {
        static const LV2_Descriptor descriptor{Ports::c_uri, instantiate, connectPort, activate,
                                               run,          deactivate,  cleanup,     extensionData};
        return &descriptor;
    }

  private:
    static constexpr bool indicesFollowTheLayout() noexcept
    {
        for (size_t i = 0; i < c_controlCount; ++i)
        {
            if (Ports::c_controlInputs[i].index != c_firstControl + i)
            {
                return false;
            }
        }
        for (size_t i = 0; i < c_outputCount; ++i)
        {
            if (Ports::c_controlOutputs[i].index != c_firstOutput + i)
            {
                return false;
            }
        }
        return true;
    }
    static_assert(indicesFollowTheLayout(), "control port indices must follow the audio ports in table order");
    static_assert(!c_midiInput || c_midiIndex == c_firstOutput + c_outputCount,
                  "the MIDI input follows the control outputs");
    static_assert(!c_midiOutput || c_midiOutIndex == c_firstOutput + c_outputCount + (c_midiInput ? 1u : 0u),
                  "the MIDI output follows the MIDI input");
    static_assert(!c_timeInput ||
                      c_timeIndex == c_firstOutput + c_outputCount + (c_midiInput ? 1u : 0u) + (c_midiOutput ? 1u : 0u),
                  "the transport input is the last port");
    static_assert(c_outputs > 0 || c_midiOutput, "a pedal has audio, CV or MIDI outputs");
    static_assert(!c_silenceGated || c_cvOutputs == 0, "the silence gate cannot stop a CV output");

    /// The URIDs a transport input is read with.
    struct TimeUrids
    {
        LV2_URID object{0};
        LV2_URID blank{0};
        LV2_URID floating{0};
        LV2_URID doubled{0};
        LV2_URID integer{0};
        LV2_URID longer{0};
        LV2_URID position{0};
        LV2_URID speed{0};
        LV2_URID frame{0};
        LV2_URID bar{0};
        LV2_URID barBeat{0};
        LV2_URID beatsPerBar{0};
        LV2_URID beatsPerMinute{0};

        void map(const LV2_URID_Map& host) noexcept
        {
            const auto id = [&host](const char* uri) { return host.map(host.handle, uri); };
            object = id(LV2_ATOM__Object);
            blank = id(LV2_ATOM__Blank);
            floating = id(LV2_ATOM__Float);
            doubled = id(LV2_ATOM__Double);
            integer = id(LV2_ATOM__Int);
            longer = id(LV2_ATOM__Long);
            position = id(LV2_TIME__Position);
            speed = id(LV2_TIME__speed);
            frame = id(LV2_TIME__frame);
            bar = id(LV2_TIME__bar);
            barBeat = id(LV2_TIME__barBeat);
            beatsPerBar = id(LV2_TIME__beatsPerBar);
            beatsPerMinute = id(LV2_TIME__beatsPerMinute);
        }
    };

    /// What instantiate() takes from the host's features.
    struct HostFeatures
    {
        LV2_URID midiEvent{0};
        LV2_URID sequence{0};
        const LV2_Worker_Schedule* schedule{nullptr};
        const char* bundlePath{""};
        const LV2_ControlInputPort_Change_Request* controlRequest{nullptr};
        TimeUrids time;
    };

    explicit Lv2Adapter(const double sampleRate, const HostFeatures& features)
        : m_midiEventUrid(features.midiEvent)
        , m_sequenceUrid(features.sequence)
        , m_time(features.time)
    {
        if constexpr (detail::WantsBundlePath<Pedal>::value)
        {
            m_pedal.setBundlePath(features.bundlePath);
        }
        m_pedal.setSampleRate(static_cast<float>(sampleRate));
        m_gate.setSampleRate(static_cast<float>(sampleRate));
        if constexpr (c_midiOutput)
        {
            m_pedal.setMidiOutput(m_midiOut);
        }
        if constexpr (c_worker)
        {
            m_scheduler.setSchedule(features.schedule);
            m_pedal.setWorkScheduler(m_scheduler);
        }
        if constexpr (detail::WantsControlRequest<Pedal>::value)
        {
            for (const auto& port : Ports::c_controlInputs)
            {
                if (port.setter == Pedal::c_requestedControl)
                {
                    m_controlRequest.bind(features.controlRequest, port.index);
                }
            }
            m_pedal.setControlRequest(m_controlRequest);
        }
    }

    static LV2_Handle instantiate(const LV2_Descriptor* /*descriptor*/, const double sampleRate, const char* bundlePath,
                                  [[maybe_unused]] const LV2_Feature* const* features)
    {
        HostFeatures host;
        host.bundlePath = bundlePath != nullptr ? bundlePath : "";
        if constexpr (c_midiInput || c_midiOutput || c_timeInput)
        {
            const auto* map = static_cast<const LV2_URID_Map*>(lv2_features_data(features, LV2_URID__map));
            if (map == nullptr || map->map == nullptr)
            {
                return nullptr; // urid:map is a required feature of this plugin
            }
            host.midiEvent = map->map(map->handle, LV2_MIDI__MidiEvent);
            host.sequence = map->map(map->handle, LV2_ATOM__Sequence);
            if constexpr (c_timeInput)
            {
                host.time.map(*map);
            }
        }
        if constexpr (c_worker)
        {
            host.schedule = static_cast<const LV2_Worker_Schedule*>(lv2_features_data(features, LV2_WORKER__schedule));
            if (host.schedule == nullptr || host.schedule->schedule_work == nullptr)
            {
                return nullptr; // work:schedule is a required feature of this plugin
            }
        }
        if constexpr (detail::WantsControlRequest<Pedal>::value)
        {
            // optional: without it the pedal still works, the host's user interface does not follow
            host.controlRequest = static_cast<const LV2_ControlInputPort_Change_Request*>(
                lv2_features_data(features, LV2_CONTROL_INPUT_PORT_CHANGE_REQUEST_URI));
        }
        return new (std::nothrow) Lv2Adapter(sampleRate, host);
    }

    static void connectPort(LV2_Handle instance, const uint32_t port, void* data) noexcept
    {
        auto& self = *static_cast<Lv2Adapter*>(instance);
        if (port < c_firstControl)
        {
            self.connectSignal(port, data);
        }
        else if (port < c_firstOutput)
        {
            self.m_controls[port - c_firstControl] = static_cast<const float*>(data);
        }
        else if (port - c_firstOutput < c_outputCount)
        {
            self.m_reports[port - c_firstOutput] = static_cast<float*>(data);
        }
        else if (c_midiInput && port == c_midiIndex)
        {
            self.m_midiIn = static_cast<const LV2_Atom_Sequence*>(data);
        }
        else if (c_midiOutput && port == c_midiOutIndex)
        {
            self.m_midiOutPort = static_cast<LV2_Atom_Sequence*>(data);
        }
        else if (c_timeInput && port == c_timeIndex)
        {
            self.m_timeIn = static_cast<const LV2_Atom_Sequence*>(data);
        }
    }

    /// Ports below c_firstControl: audio inputs, audio outputs, CV inputs, CV outputs.
    void connectSignal(const uint32_t port, void* data) noexcept
    {
        constexpr uint32_t firstCv{c_audioInputs + c_audioOutputs};
        if (port < c_audioInputs)
        {
            m_inputs[port] = static_cast<const float*>(data);
        }
        else if (port < firstCv)
        {
            m_outputs[port - c_audioInputs] = static_cast<float*>(data);
        }
        else if (port < firstCv + c_cvInputs)
        {
            m_inputs[c_audioInputs + port - firstCv] = static_cast<const float*>(data);
        }
        else
        {
            m_outputs[c_audioOutputs + port - firstCv - c_cvInputs] = static_cast<float*>(data);
        }
    }

    static void activate(LV2_Handle instance) noexcept
    {
        auto& self = *static_cast<Lv2Adapter*>(instance);
        self.m_hasApplied.fill(false);
        self.applyControls();
        self.m_pedal.reset();
        self.m_gate.reset();
        self.writeReports();
    }

    static void run(LV2_Handle instance, const uint32_t sampleCount) noexcept
    {
        auto& self = *static_cast<Lv2Adapter*>(instance);
        if constexpr (c_midiOutput)
        {
            self.m_midiOut.begin(self.m_midiOutPort, self.m_sequenceUrid, self.m_midiEventUrid, sampleCount);
        }
        for (const float* input : self.m_inputs)
        {
            if (input == nullptr)
            {
                return;
            }
        }
        for (float* output : self.m_outputs)
        {
            if (output == nullptr)
            {
                return;
            }
        }
        const ScopedFlushDenormals flushDenormals;
        self.applyControls();
        if constexpr (c_timeInput)
        {
            self.readTransport();
        }
        if constexpr (c_silenceGated)
        {
            if constexpr (detail::HasSilenceTail<Pedal>::value)
            {
                self.m_gate.setHoldSeconds(self.m_pedal.silenceTail());
            }
            else
            {
                self.m_gate.setHoldSeconds(detail::PortsSilenceTail<Ports>::value);
            }
        }
        if constexpr (c_midiInput)
        {
            self.processWithMidi(sampleCount);
        }
        else
        {
            self.processRange(0, sampleCount);
        }
        self.applyControls(true);
        self.writeReports();
    }

    static void deactivate(LV2_Handle /*instance*/) noexcept {}

    static void cleanup(LV2_Handle instance) noexcept
    {
        delete static_cast<Lv2Adapter*>(instance);
    }

    static const void* extensionData(const char* uri) noexcept
    {
        if constexpr (c_worker)
        {
            if (uri != nullptr && std::strcmp(uri, LV2_WORKER__interface) == 0)
            {
                static const LV2_Worker_Interface interface{work, workResponse, endRun};
                return &interface;
            }
        }
        (void) uri;
        return nullptr;
    }

    static LV2_Worker_Status work(LV2_Handle instance, const LV2_Worker_Respond_Function respond,
                                  const LV2_Worker_Respond_Handle handle, const uint32_t size,
                                  const void* data) noexcept
    {
        WorkResponder responder(respond, handle);
        static_cast<Lv2Adapter*>(instance)->m_pedal.work(data, size, responder);
        return LV2_WORKER_SUCCESS;
    }

    static LV2_Worker_Status workResponse(LV2_Handle instance, const uint32_t size, const void* body) noexcept
    {
        static_cast<Lv2Adapter*>(instance)->m_pedal.workResponse(body, size);
        return LV2_WORKER_SUCCESS;
    }

    static LV2_Worker_Status endRun(LV2_Handle /*instance*/) noexcept
    {
        return LV2_WORKER_SUCCESS;
    }

    /// The value of a number atom of any width; empty for anything else.
    [[nodiscard]] std::optional<double> numberOf(const LV2_Atom& atom) const noexcept
    {
        const void* body = LV2_ATOM_BODY_CONST(&atom);
        const auto read = [body](auto value)
        {
            std::memcpy(&value, body, sizeof(value));
            return static_cast<double>(value);
        };
        if (atom.type == m_time.floating && atom.size >= sizeof(float))
        {
            return read(float{});
        }
        if (atom.type == m_time.doubled && atom.size >= sizeof(double))
        {
            return read(double{});
        }
        if (atom.type == m_time.integer && atom.size >= sizeof(int32_t))
        {
            return read(int32_t{});
        }
        if (atom.type == m_time.longer && atom.size >= sizeof(int64_t))
        {
            return read(int64_t{});
        }
        return std::nullopt;
    }

    /// One property of a position object into position.
    void readProperty(const LV2_Atom_Property_Body& property, TransportPosition& position) const noexcept
    {
        const std::optional<double> value = numberOf(property.value);
        if (!value || !isFinite(*value))
        {
            return;
        }
        if (property.key == m_time.speed)
        {
            position.speed = static_cast<float>(*value);
        }
        else if (property.key == m_time.frame)
        {
            position.frame = static_cast<int64_t>(*value);
        }
        else if (property.key == m_time.bar)
        {
            position.bar = static_cast<int64_t>(*value);
        }
        else if (property.key == m_time.barBeat)
        {
            position.barBeat = *value;
        }
        else if (property.key == m_time.beatsPerBar)
        {
            position.beatsPerBar = static_cast<float>(*value);
        }
        else if (property.key == m_time.beatsPerMinute)
        {
            position.beatsPerMinute = static_cast<float>(*value);
        }
    }

    /// Every position object of the transport input to the pedal.
    void readTransport() noexcept
    {
        static_assert(c_timeInput);
        if (m_timeIn == nullptr)
        {
            return;
        }
        LV2_ATOM_SEQUENCE_FOREACH(m_timeIn, event)
        {
            if (event->body.type != m_time.object && event->body.type != m_time.blank)
            {
                continue;
            }
            const auto* object = reinterpret_cast<const LV2_Atom_Object*>(&event->body);
            if (object->body.otype != m_time.position)
            {
                continue;
            }
            TransportPosition position;
            LV2_ATOM_OBJECT_FOREACH(object, property)
            {
                readProperty(*property, position);
            }
            m_pedal.transport(position);
        }
    }

    /// Finite and small enough for any of the integer fields; tested on the bit pattern, so it holds under -ffast-math.
    [[nodiscard]] static bool isFinite(const double value) noexcept
    {
        uint64_t bits;
        std::memcpy(&bits, &value, sizeof(bits));
        constexpr uint64_t c_limit{0x4340000000000000ull}; // 2^53
        return (bits & 0x7fffffffffffffffull) <= c_limit;
    }

    /// Runs the pedal over the frames [offset, offset + count) of the block, or passes the input on while the
    /// silence gate is closed.
    void processRange(const uint32_t offset, const uint32_t count) noexcept
    {
        if (count == 0)
        {
            return;
        }
        if constexpr (c_silenceGated)
        {
            processGated(offset, count);
        }
        else
        {
            runPedal(offset, count);
        }
    }

    /// The silence gate around runPedal(): bypass up to the first loud input sample while closed, then process and
    /// measure. The input is measured before the pedal runs (the host may pass one buffer for input and output).
    void processGated(const uint32_t offset, const uint32_t count) noexcept
    {
        std::array<const float*, c_audioInputs> inputs{};
        std::array<float*, c_audioOutputs> outputs{};
        uint32_t start = 0;
        if (m_gate.isClosed())
        {
            for (size_t i = 0; i < c_audioInputs; ++i)
            {
                inputs[i] = m_inputs[i] + offset;
            }
            start = static_cast<uint32_t>(SilenceGate::firstLoud(inputs.data(), c_audioInputs, count));
            bypass(offset, start);
            if (start == count)
            {
                return;
            }
            m_gate.open();
        }
        const uint32_t frames = count - start;
        for (size_t i = 0; i < c_audioInputs; ++i)
        {
            inputs[i] = m_inputs[i] + offset + start;
        }
        for (size_t i = 0; i < c_audioOutputs; ++i)
        {
            outputs[i] = m_outputs[i] + offset + start;
        }
        const size_t inputQuiet = SilenceGate::trailingQuiet(inputs.data(), c_audioInputs, frames);
        runPedal(offset + start, frames);
        const size_t outputQuiet = SilenceGate::trailingQuiet(outputs.data(), c_audioOutputs, frames);
        m_gate.update(frames, inputQuiet < outputQuiet ? inputQuiet : outputQuiet);
    }

    /// The input of the frames [offset, offset + count) to the outputs; outputs without an input are cleared.
    void bypass(const uint32_t offset, const uint32_t count) noexcept
    {
        for (size_t i = 0; i < c_audioOutputs; ++i)
        {
            float* out = m_outputs[i] + offset;
            if (i >= c_audioInputs)
            {
                std::memset(out, 0, count * sizeof(float));
            }
            else if (m_inputs[i] + offset != out)
            {
                std::memcpy(out, m_inputs[i] + offset, count * sizeof(float));
            }
        }
    }

    /// Runs the pedal over the frames [offset, offset + count) of the block.
    void runPedal(const uint32_t offset, const uint32_t count) noexcept
    {
        if constexpr (c_midiOutput)
        {
            m_midiOut.setCallOffset(offset);
        }
        if constexpr (c_inputs == 0 && c_outputs == 0)
        {
            m_pedal.process(count);
        }
        else if constexpr (c_inputs == 1 && c_outputs == 1)
        {
            m_pedal.process(m_inputs[0] + offset, m_outputs[0] + offset, count);
        }
        else if constexpr (c_inputs == 0 && c_outputs == 1)
        {
            m_pedal.process(m_outputs[0] + offset, count);
        }
        else if (offset == 0)
        {
            m_pedal.process(m_inputs.data(), m_outputs.data(), count);
        }
        else
        {
            std::array<const float*, c_inputs> inputs{};
            std::array<float*, c_outputs> outputs{};
            for (size_t i = 0; i < c_inputs; ++i)
            {
                inputs[i] = m_inputs[i] + offset;
            }
            for (size_t i = 0; i < c_outputs; ++i)
            {
                outputs[i] = m_outputs[i] + offset;
            }
            m_pedal.process(inputs.data(), outputs.data(), count);
        }
    }

    /// Cuts the block at the frame of every MIDI event: audio up to the event, then the event.
    /// Events outside the block are moved to its edges, events out of order keep the position of the
    /// one before.
    void processWithMidi(const uint32_t sampleCount) noexcept
    {
        uint32_t done = 0;
        if (m_midiIn != nullptr)
        {
            LV2_ATOM_SEQUENCE_FOREACH(m_midiIn, event)
            {
                const uint32_t size = event->body.size;
                if (event->body.type != m_midiEventUrid || size == 0)
                {
                    continue;
                }
                const auto* body = static_cast<const uint8_t*>(LV2_ATOM_BODY_CONST(&event->body));
                const bool toSysex = detail::WantsSysex<Pedal>::value && (body[0] == 0xF0 || size > 3);
                if (!toSysex && size > 3)
                {
                    continue;
                }
                uint32_t frame = event->time.frames <= 0 ? 0u : sampleCount;
                if (event->time.frames > 0 && event->time.frames < static_cast<int64_t>(sampleCount))
                {
                    frame = static_cast<uint32_t>(event->time.frames);
                }
                frame = frame < done ? done : frame;
                processRange(done, frame - done);
                done = frame;
                if constexpr (c_midiOutput)
                {
                    m_midiOut.setCallOffset(frame);
                }
                if constexpr (detail::WantsSysex<Pedal>::value)
                {
                    if (toSysex)
                    {
                        m_pedal.sysex(body, size);
                        continue;
                    }
                }
                std::array<uint8_t, 3> message{};
                std::memcpy(message.data(), body, size);
                m_pedal.midi(message.data(), size);
            }
        }
        processRange(done, sampleCount - done);
    }

    [[nodiscard]] static bool isNan(const float value) noexcept
    {
        uint32_t bits;
        std::memcpy(&bits, &value, sizeof(bits));
        return (bits & 0x7fffffffu) > 0x7f800000u;
    }

    /// Passes changed control values to the setters; with triggersOnly, only the trigger ports.
    void applyControls(const bool triggersOnly = false) noexcept
    {
        for (size_t i = 0; i < c_controlCount; ++i)
        {
            if (m_controls[i] == nullptr || (triggersOnly && !Ports::c_controlInputs[i].trigger))
            {
                continue;
            }
            const float raw = *m_controls[i];
            if (isNan(raw))
            {
                continue;
            }
            const auto& port = Ports::c_controlInputs[i];
            const float value = raw < port.minimum ? port.minimum : (raw > port.maximum ? port.maximum : raw);
            if (!m_hasApplied[i] || value != m_applied[i])
            {
                m_hasApplied[i] = true;
                m_applied[i] = value;
                (m_pedal.*port.setter)(value);
                m_gate.open(); // the pedal runs again, so that it ramps to the setting while nothing is heard
            }
        }
    }

    void writeReports() const noexcept
    {
        for (size_t i = 0; i < c_outputCount; ++i)
        {
            if (m_reports[i] != nullptr)
            {
                *m_reports[i] = (m_pedal.*Ports::c_controlOutputs[i].getter)();
            }
        }
    }

    Pedal m_pedal;
    std::array<const float*, c_inputs> m_inputs{};
    std::array<float*, c_outputs> m_outputs{};
    std::array<const float*, c_controlCount> m_controls{};
    std::array<float, c_controlCount> m_applied{};
    std::array<bool, c_controlCount> m_hasApplied{};
    std::array<float*, c_outputCount> m_reports{};
    const LV2_Atom_Sequence* m_midiIn{nullptr};
    LV2_Atom_Sequence* m_midiOutPort{nullptr};
    const LV2_Atom_Sequence* m_timeIn{nullptr};
    MidiOutput m_midiOut;
    SilenceGate m_gate;
    WorkScheduler m_scheduler;
    ControlRequest m_controlRequest;
    LV2_URID m_midiEventUrid{0};
    LV2_URID m_sequenceUrid{0};
    TimeUrids m_time;
};

}
