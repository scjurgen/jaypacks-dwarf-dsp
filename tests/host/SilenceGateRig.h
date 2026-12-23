#pragma once

// Test rig for the silence gate of lv2/Lv2Adapter.h: every plugin that can be gated, built a second time with a
// hold time the test sets at run time. Instance tag 0 is the reference (hold 0, never gated), tag 1 takes any hold.
// The port tables come from the build (<build>/gen/<plugin>/ports.h); their common alias PluginPorts is renamed per
// plugin because several tables meet in one translation unit.

#include <array>
#include <cstddef>
#include <string>
#include <utility>
#include <vector>

#include "lv2/Lv2Adapter.h"
#include "lv2/PortTable.h"

#define PluginPorts SilenceRigChronochromaPorts
#include "gen/chronochroma/ports.h"
#undef PluginPorts
#define PluginPorts SilenceRigEigenghostPorts
#include "gen/eigenghost/ports.h"
#undef PluginPorts
#define PluginPorts SilenceRigJaysbmanPorts
#include "gen/jaysbman/ports.h"
#undef PluginPorts
#define PluginPorts SilenceRigJayscopycatPorts
#include "gen/jayscopycat/ports.h"
#undef PluginPorts
#define PluginPorts SilenceRigJaysspringtankPorts
#include "gen/jaysspringtank/ports.h"
#undef PluginPorts
#define PluginPorts SilenceRigJaystwinPorts
#include "gen/jaystwin/ports.h"
#undef PluginPorts
#define PluginPorts SilenceRigJaystwincabPorts
#include "gen/jaystwincab/ports.h"
#undef PluginPorts
#define PluginPorts SilenceRigJaystwinpreampPorts
#include "gen/jaystwinpreamp/ports.h"
#undef PluginPorts
#define PluginPorts SilenceRigJaysdrivePorts
#include "gen/jaysdrive/ports.h"
#undef PluginPorts
#define PluginPorts SilenceRigStrangersghostPorts
#include "gen/strangersghost/ports.h"
#undef PluginPorts

namespace jp::test
{

/// The pedal with a hold time that the test sets (seconds, 0 = never gated), one per pedal class and tag.
template <typename PedalType, int Tag>
class HoldOverride : public PedalType
{
  public:
    static inline float s_hold{0.0f};

    float silenceTail() const noexcept
    {
        return s_hold;
    }
};

namespace detail
{
template <typename To, typename From, size_t N>
constexpr std::array<ControlInput<To>, N> rebindInputs(const std::array<ControlInput<From>, N>& in)
{
    std::array<ControlInput<To>, N> out{};
    for (size_t i = 0; i < N; ++i)
    {
        out[i] = ControlInput<To>{in[i].index,        in[i].symbol, in[i].minimum, in[i].maximum,
                                  in[i].defaultValue, in[i].setter, in[i].trigger};
    }
    return out;
}

template <typename To, typename From, size_t N>
constexpr std::array<ControlOutput<To>, N> rebindOutputs(const std::array<ControlOutput<From>, N>& in)
{
    std::array<ControlOutput<To>, N> out{};
    for (size_t i = 0; i < N; ++i)
    {
        out[i] = ControlOutput<To>{in[i].index, in[i].symbol, in[i].getter};
    }
    return out;
}
}

/// The port table of Ports with the pedal replaced by HoldOverride<Pedal, Tag>.
template <typename Ports, int Tag>
struct OverridePorts
{
    using Pedal = HoldOverride<typename Ports::Pedal, Tag>;
    static constexpr const char* c_uri{Ports::c_uri};
    static constexpr const char* c_version{Ports::c_version};
    static constexpr uint32_t c_audioInputs{Ports::c_audioInputs};
    static constexpr uint32_t c_audioOutputs{Ports::c_audioOutputs};
    static constexpr auto c_controlInputs = detail::rebindInputs<Pedal>(Ports::c_controlInputs);
    static constexpr auto c_controlOutputs = detail::rebindOutputs<Pedal>(Ports::c_controlOutputs);
    static constexpr bool c_midiInput{Ports::c_midiInput};
    static constexpr uint32_t c_midiIndex{Ports::c_midiIndex};
    static constexpr bool c_midiOutput{Ports::c_midiOutput};
    static constexpr uint32_t c_midiOutIndex{Ports::c_midiOutIndex};
    static constexpr bool c_worker{Ports::c_worker};
};

/// One gateable plugin: its bundle name and the two adapters built from its table.
struct GateSubject
{
    using Controls = std::vector<std::pair<std::string, float>>;

    const char* name;
    /// Seconds of silence a test has to leave between two bursts so that every hold the plugin can ask for has passed.
    float silenceSeconds;
    /// Controls held at a value in every test: free-running modulation, whose phase a closed gate freezes (the sound
    /// stays the same, but the next burst starts at another phase than in a run that never stopped).
    Controls pinned;
    /// The defaults with these controls changed: the setting that leaves the most state behind that the output does
    /// not show (a compressor at its hardest and slowest).
    Controls worst;
    const LV2_Descriptor* (*descriptor[2])();
    float* hold[2];
};

template <typename Ports>
GateSubject makeGateSubject(const char* name, const float silenceSeconds, GateSubject::Controls pinned = {},
                            GateSubject::Controls worst = {})
{
    using Reference = OverridePorts<Ports, 0>;
    using Probe = OverridePorts<Ports, 1>;
    return GateSubject{name,
                       silenceSeconds,
                       std::move(pinned),
                       std::move(worst),
                       {&Lv2Adapter<Reference>::descriptor, &Lv2Adapter<Probe>::descriptor},
                       {&Reference::Pedal::s_hold, &Probe::Pedal::s_hold}};
}

inline std::vector<GateSubject> gateSubjects()
{
    using namespace jp::generated;
    return {
        makeGateSubject<SilenceRigJaysbmanPorts>(
            "jaysbman", 16.0f, {},
            {{"threshold", -60.0f}, {"ratio", 20.0f}, {"attack", 5.0f}, {"release", 1000.0f}, {"gain", 10.0f}}),
        makeGateSubject<SilenceRigJaystwinpreampPorts>("jaystwinpreamp", 3.0f),
        makeGateSubject<SilenceRigJaysdrivePorts>("jaysdrive", 3.0f, {}, {{"gain", 10.0f}, {"output", 10.0f}}),
        makeGateSubject<SilenceRigJaystwincabPorts>("jaystwincab", 3.0f),
        makeGateSubject<SilenceRigJaystwinPorts>("jaystwin", 8.0f),
        makeGateSubject<SilenceRigJaysspringtankPorts>("jaysspringtank", 8.0f),
        makeGateSubject<SilenceRigEigenghostPorts>("eigenghost", 8.0f, {{"modDepth", 0.0f}, {"shimmer", 0.0f}},
                                                   {{"decay", 1.0f}, {"predelay", 200.0f}, {"size", 40.0f}}),
        makeGateSubject<SilenceRigChronochromaPorts>("chronochroma", 30.0f),
        makeGateSubject<SilenceRigJayscopycatPorts>("jayscopycat", 12.0f),
        makeGateSubject<SilenceRigStrangersghostPorts>("strangersghost", 8.0f, {{"modDepth", 0.0f}},
                                                       {{"decay", 1.0f}, {"predelay", 200.0f}, {"size", 40.0f}}),
    };
}

}
