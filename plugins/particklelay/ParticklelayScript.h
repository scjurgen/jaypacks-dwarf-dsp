#pragma once

#include <array>
#include <cstddef>
#include <cstdint>

#include "dsp/Delays/ParticleDelay.h"
#include "scripting/Binding.h"
#include "scripting/LuaRuntime.h"
#include "scripting/ScriptHost.h"

namespace jp
{

/// The longest distance a particle can read, in seconds: the length of the delay line.
inline constexpr double c_particklelayMaxDelaySeconds{16.0};

/// What the pedal asks a script when a particle has finished: which one, how often it has run, when, and where the
/// finished one was (its distance, rate and the pan it ended at), so that a script can step from it. Times in seconds.
struct ParticleEvent
{
    uint32_t tap{0};
    uint32_t cycle{0};
    double time{0.0};
    float distance{0.0f};
    float rate{1.0f};
    float pan{0.0f};
    float x{0.0f};
    float y{0.0f};
};

/// The answer of a script: the next particle of a tap. Times in seconds, fades as a share of the life; the pedal turns
/// them into samples.
struct ParticleCommand
{
    uint32_t tap{0};
    float distance{0.5f};
    float rate{1.0f};
    float life{0.5f};
    float fadeIn{0.25f};
    float fadeOut{0.25f};
    float pan{0.0f};
    float panEnd{0.0f};
    float level{1.0f};
    float wait{0.0f};
};

namespace particklelay_script
{

using script::CommandSpec;
using script::GetterSpec;
using script::HookSpec;
using script::ValueKind;
using script::ValueSpec;

inline constexpr double c_maxLifeSeconds{60.0};
inline constexpr double c_maxWaitSeconds{60.0};
inline constexpr double c_maxLevel{4.0};
// the limits of the engine, as numbers the API extractor of the lua-editor can read (checked against it below)
inline constexpr double c_lastTap{63.0};
inline constexpr double c_tapCount{64.0};
inline constexpr double c_rateLimit{4.0};
static_assert(c_tapCount == static_cast<double>(ParticleDelay::c_maxTaps) && c_lastTap == c_tapCount - 1.0 &&
                  c_rateLimit == static_cast<double>(ParticleDelay::c_maxRate),
              "the limits of the script API are those of the engine");

inline constexpr std::array<ValueSpec, 1> c_setTapArgs{{
    {"tap", ValueKind::Integer, 0.0, c_lastTap, 0.0,
     "the particle to give its next life: the tap argument of assignNextTap; counts from 0"},
}};

inline constexpr std::array<ValueSpec, 9> c_setTapFields{{
    {"distance", ValueKind::Number, 0.0, c_particklelayMaxDelaySeconds, 0.5,
     "how far behind the write head the particle starts reading, in seconds; the engine keeps it between 4 samples and "
     "16 s"},
    {"rate", ValueKind::Number, -c_rateLimit, c_rateLimit, 1.0,
     "how fast the read position moves through the delayed sound for the whole life: 1 the speed of the write head, "
     "0.5 an octave down, 2 an octave up, negative reversed"},
    {"life", ValueKind::Number, 0.001, c_maxLifeSeconds, 0.5,
     "how long the particle plays, in seconds, fades included; at least 64 samples"},
    {"fadeIn", ValueKind::Number, 0.0, 1.0, 0.25,
     "length of the fade in as a share of the life (a fade lasts at least 32 samples)"},
    {"fadeOut", ValueKind::Number, 0.0, 1.0, 0.25,
     "length of the fade out as a share of the life; if both fades together are longer than the life, the fade out "
     "keeps its length"},
    {"pan", ValueKind::Number, -1.0, 1.0, 0.0, "the pan at the start of the life, -1 left, 0 centre, 1 right"},
    {"panEnd", ValueKind::Number, -1.0, 1.0, 0.0,
     "the pan at the end of the life, reached in a straight line; if left out it is the value of pan"},
    {"level", ValueKind::Number, 0.0, c_maxLevel, 1.0, "linear level of the particle, before the Wet knob"},
    {"wait", ValueKind::Number, 0.0, c_maxWaitSeconds, 0.0,
     "start this many seconds from now: silence until then, then the life begins"},
}};

inline constexpr std::array<CommandSpec, 1> c_commands{{
    {"SetTap",
     "Gives a tap its next particle. The particle starts at once (or after wait) with the distance, rate and pan "
     "given and plays for its life with a fade in and a fade out. Rate is constant for the whole life, so the read "
     "position moves away from or towards the write head by (1 - rate) per sample; the engine shortens the life or "
     "limits the rate so that the read position stays between 4 samples and the length of the line. A tap that is "
     "not answered stays silent. A call for a tap that is not waiting for one (it is playing, or above the Taps knob) "
     "is ignored.",
     c_setTapArgs.data(), 1, c_setTapFields.data(), 9},
}};

inline constexpr std::array<const char*, 8> c_assignArguments{"tap",  "cycle", "time", "distance",
                                                              "rate", "pan",   "x",    "y"};

/// The order is the index that hookOf() gives: OnStart, assignNextTap.
inline constexpr std::array<HookSpec, 2> c_hooks{{
    {"OnStart", "Runs once after the script is loaded.", nullptr, 0},
    {"assignNextTap",
     "A particle has finished (or a tap is wanted for the first time) and the tap asks for its next one: answer with "
     "SetTap(tap, { ... }). tap is the index of the tap from 0; cycle counts how many particles the tap has had "
     "since the script was loaded (0 for the first request); time is the time in seconds since the script was loaded "
     "(not the audio clock: it stops while the plugin is bypassed); distance, rate and pan are those of the particle "
     "that has just finished (the pan is where it ended), or 0, 1 and 0 when cycle is 0 (there was none); "
     "x and y are the two knobs, 0 to 100. The tap is silent until the answer arrives. Called once per finished "
     "particle, up to about 750 times a second for each tap if the lives are short.",
     c_assignArguments.data(), 8},
}};

/// The getters: the knobs and the number of taps.
inline constexpr std::array<GetterSpec, 3> c_getters{{
    {"GetX", "The X knob of the plugin, whose meaning the script decides.", 0.0, 100.0},
    {"GetY", "The Y knob of the plugin, whose meaning the script decides.", 0.0, 100.0},
    {"GetTaps", "The number of taps that run (the Taps knob); taps with a higher index are not asked for.", 1.0,
     c_tapCount},
}};

inline const script::BindingSet& bindings()
{
    static const script::BindingSet set{
        "Particklelay", c_commands.data(), c_commands.size(), c_hooks.data(), c_hooks.size(), nullptr, 0,
        nullptr,        c_getters.data(),  c_getters.size()};
    return set;
}

/// The index in c_hooks of assignNextTap, and the indices of the getters.
inline constexpr size_t c_assignHook{1};
inline constexpr size_t c_getX{0};
inline constexpr size_t c_getY{1};
inline constexpr size_t c_getTaps{2};

static_assert(c_assignArguments.size() <= script::Runtime::c_maxHookArguments, "the Lua runtime passes 8 arguments");

}

/**
 * @brief The Particklelay side of scripting: turns a checked call of SetTap into a ParticleCommand and a finished
 * particle into the call of assignNextTap.
 *
 * A call of SetTap with panEnd left out ends where it starts: given[] of the call says whether the script supplied it,
 * which a default of 0 could not tell from a pan of 0. dispatch() and makeCommand() both run in the worker thread.
 */
class ParticklelayBinder : public script::ScriptBinder<ParticleEvent, ParticleCommand>
{
  public:
    [[nodiscard]] const script::BindingSet& bindings() const noexcept override
    {
        return particklelay_script::bindings();
    }

    bool makeCommand(const script::CommandCall& call, ParticleCommand& command, char* /*error*/,
                     const size_t /*errorSize*/) noexcept override
    {
        command = ParticleCommand{};
        command.tap = static_cast<uint32_t>(call.integer(0));
        command.distance = call.real(1);
        command.rate = call.real(2);
        command.life = call.real(3);
        command.fadeIn = call.real(4);
        command.fadeOut = call.real(5);
        command.pan = call.real(6);
        command.panEnd = call.given[7] ? call.real(7) : command.pan;
        command.level = call.real(8);
        command.wait = call.real(9);
        return true;
    }

    script::Status dispatch(script::Runtime& runtime, const ParticleEvent& event) override
    {
        const std::array<double, 8> arguments{
            static_cast<double>(event.tap),      static_cast<double>(event.cycle), event.time,
            static_cast<double>(event.distance), static_cast<double>(event.rate),  static_cast<double>(event.pan),
            static_cast<double>(event.x),        static_cast<double>(event.y)};
        return runtime.call("assignNextTap", arguments.data(), arguments.size());
    }
};

}
