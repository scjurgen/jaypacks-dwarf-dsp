#pragma once

#include <array>
#include <cstddef>
#include <cstdint>
#include <cstdio>

#include "scripting/Binding.h"
#include "scripting/ScriptHost.h"
#include "scripting/Timers.h"

namespace jp
{

/// What the pedal tells the hooks of a script besides the clock's own events: a step of the clock, a note that was
/// played into the plugin, the end of that note, a move of X or Y.
struct DissanovaEvent
{
    enum class Kind : uint8_t
    {
        Step,     ///< OnStep(step)
        Pitch,    ///< OnNewPitch(note, hz, pitch, periodicity, level)
        PitchEnd, ///< OnPitchEnd(note)
        Control   ///< OnControl(x, y)
    };

    Kind kind{Kind::Step};
    uint32_t step{0};
    float note{0.0f};
    float hz{0.0f};
    float pitch{0.0f};
    float periodicity{0.0f};
    float level{0.0f};
    float x{0.0f};
    float y{0.0f};
};

/// What a command of a script asks the pedal to do.
struct DissanovaCommand
{
    enum class Kind : uint8_t
    {
        Frequency,   ///< glide the carrier to `value` Hz
        Family,      ///< the carrier family `value` (0 Odd, 1 Full, 2 Pulse, 3 Noise)
        Shape,       ///< glide the shape to `value` percent
        DcOffset,    ///< glide the offset to `value` (0 ring modulator, 1 gate)
        PreLowpass,  ///< the pre lowpass: cutoff `value` Hz, ripple `second` dB
        PostLowpass, ///< the post lowpass
        ResetPhase,  ///< the carrier phase to the start of the cycle
        Drift        ///< the drift: `value` depth in semitones, `second` rate in Hz
    };

    Kind kind{Kind::Frequency};
    float value{0.0f};
    float second{0.0f};
    float ticks{0.0f};
    float ms{0.0f};
    float glide{0.05f};
    float delayTicks{0.0f};
    float delayMs{0.0f};
    /// Issued by the hook of an external event (a played note, a move of X or Y): applied at the first block boundary
    /// after it arrives, without the lead of the clock.
    bool external{false};
};

namespace dissanova
{

using script::CommandSpec;
using script::EnumEntry;
using script::EnumSpec;
using script::GetterSpec;
using script::HookSpec;
using script::ValueKind;
using script::ValueSpec;

/// Ticks of the clock per quarter note: the clock the scripts see (OnTick, delayTicks, ticks, SetTimer ticks). 96 makes
/// every note value from 1/64 up a whole number of ticks.
inline constexpr uint32_t c_ticksPerQuarter{96};

/// The step lengths of the Step port, in ticks: 8/1, 4/1, 2/1, 1/1, 1/2, 1/4, 1/8, 1/16, 1/32, 1/64.
inline constexpr size_t c_stepCount{10};
inline constexpr std::array<uint32_t, c_stepCount> c_stepTicks{3072, 1536, 768, 384, 192, 96, 48, 24, 12, 6};
inline constexpr size_t c_defaultStep{7};

/// The ranges of the values at 48 kHz; the engine limits them again to the sample rate of the host (the carrier to a
/// quarter of it, the lowpass cutoff between 0.00125 and 0.45 of it).
inline constexpr double c_minFrequency{0.1};
inline constexpr double c_maxFrequency{12000.0};
inline constexpr double c_minCutoff{60.0};
inline constexpr double c_openCutoff{21600.0};
inline constexpr size_t c_familyCount{4};

inline constexpr ValueSpec c_delayMs{"delayMs", ValueKind::Number,
                                     0.0,       60000.0,
                                     0.0,       "start this many milliseconds after the event whose hook calls it"};
inline constexpr ValueSpec c_delayTicks{"delayTicks", ValueKind::Number,
                                        0.0,          1000000.0,
                                        0.0,          "start this many clock ticks after the event (added to delayMs)"};
inline constexpr ValueSpec c_ticks{
    "ticks",
    ValueKind::Number,
    0.0,
    1000000.0,
    0.0,
    "length of the step in clock ticks (added to ms); with ms also 0 the step is the present step length of the Step "
    "setting"};
inline constexpr ValueSpec c_ms{"ms", ValueKind::Number, 0.0, 600000.0, 0.0, "length of the step in milliseconds"};
inline constexpr ValueSpec c_glide{
    "glide",
    ValueKind::Number,
    0.0,
    1.0,
    0.05,
    "the move lasts this fraction of the step: 0 jumps at once, 0.5 moves during the first half and then holds, 1 "
    "arrives as the step ends"};

/// The fields of every command that moves a value: how long the step is, how much of it the move takes, and the delay.
inline constexpr std::array<ValueSpec, 5> c_moveFields{{c_ticks, c_ms, c_glide, c_delayTicks, c_delayMs}};

inline constexpr std::array<ValueSpec, 6> c_lowpassFields{{
    {"ripple", ValueKind::Number, 0.1, 3.0, 1.0,
     "ripple of the passband in dB (Chebyshev type 1): a larger ripple gives a steeper skirt and a bump near the "
     "cutoff"},
    c_ticks,
    c_ms,
    c_glide,
    c_delayTicks,
    c_delayMs,
}};

inline constexpr std::array<ValueSpec, 2> c_delayFields{{c_delayTicks, c_delayMs}};

inline constexpr std::array<ValueSpec, 1> c_frequencyArgs{{
    {"hz", ValueKind::Number, c_minFrequency, c_maxFrequency, 440.0,
     "frequency of the carrier in Hz, 0.1 Hz (a gate with a period of ten seconds) up to a quarter of the sample rate; "
     "below 20 Hz it is no tone but amplitude modulation or a stutter. In the Noise family it acts only on the tone "
     "part: where the noise has taken over (shape 100 %) the frequency does nothing"},
}};

inline constexpr std::array<ValueSpec, 1> c_familyArgs{{
    {"family", ValueKind::Integer, 0.0, static_cast<double>(c_familyCount - 1), 0.0,
     "the family of the carrier; in each one the shape moves along a row of three anchors", "Family"},
}};

inline constexpr std::array<ValueSpec, 1> c_shapeArgs{{
    {"percent", ValueKind::Number, 0.0, 100.0, 0.0,
     "position along the row of the family: 0, 50 and 100 are its three anchors, in between neighbours are mixed (Odd: "
     "sine, triangle, square; Full: sine, rounded saw, saw; Pulse: duty 50 %, 20 %, 5 %; Noise: sine, pink noise, "
     "white "
     "noise)"},
}};

inline constexpr std::array<ValueSpec, 1> c_offsetArgs{{
    {"offset", ValueKind::Number, 0.0, 1.0, 0.0,
     "from ring modulation (0: the carrier swings around zero) to a gate (1: it takes values from 0 to 1 and opens at "
     "unity gain); in between the dry input bleeds through in proportion"},
}};

inline constexpr std::array<ValueSpec, 1> c_lowpassArgs{{
    {"hz", ValueKind::Number, c_minCutoff, c_openCutoff, c_openCutoff,
     "cutoff in Hz of the edge of the ripple band (not the -3 dB point), 60 Hz up to 0.45 of the sample rate; a cutoff "
     "at the top means open, the filter is bypassed bit for bit"},
}};

inline constexpr std::array<ValueSpec, 1> c_driftArgs{{
    {"depth", ValueKind::Number, 0.0, 12.0, 0.0,
     "standard deviation of the drift in semitones, 0 switches it off; peaks reach about three times as much"},
}};
inline constexpr std::array<ValueSpec, 1> c_driftFields{{
    {"rate", ValueKind::Number, 0.05, 20.0, 1.0, "corner frequency of the drift in Hz"},
}};

/// The index of SetTimer in c_commands: the host answers it and the one after it itself.
inline constexpr size_t c_timerCommandBase{8};

inline constexpr std::array<CommandSpec, 10> c_commands{{
    {"SetFrequency",
     "Glides the frequency of the carrier to a value in Hz, linear in semitones. The glide starts at the sample of the "
     "event whose hook calls it (plus the delay, and the lead of the clock for clock events) from where the frequency "
     "is; a command during a glide continues from the present value. A new script starts at 440 Hz. The plugin has no "
     "other way to move the carrier: no script, no movement. In the Noise family the frequency acts only on the tone "
     "part.",
     c_frequencyArgs.data(), 1, c_moveFields.data(), 5},
    {"SetFamily",
     "Changes the family of the carrier (the Family constants) by a crossfade of 15 ms on one phase. It stays until "
     "the "
     "next call; a new script starts with Odd.",
     c_familyArgs.data(), 1, nullptr, 0},
    {"SetShape",
     "Moves the shape of the carrier along the row of its family, like SetFrequency with a glide. A new script starts "
     "at 0 (a sine in Odd, Full and Noise, duty 50 % in Pulse).",
     c_shapeArgs.data(), 1, c_moveFields.data(), 5},
    {"SetDCOffset",
     "Moves the carrier from bipolar (0, ring modulation) to unipolar (1, a gate of 0 to 1), like SetFrequency with a "
     "glide. A new script starts at 0.",
     c_offsetArgs.data(), 1, c_moveFields.data(), 5},
    {"SetPreLowpass",
     "Sets the lowpass (Chebyshev type 1, order 4, 24 dB per octave) that limits the input before it meets the "
     "carrier: "
     "the cutoff moves like SetFrequency with a glide, in semitones. It is the one place where aliasing is prevented: "
     "the products land in the audible band after the multiplier. A new script starts open with a ripple of 1 dB.",
     c_lowpassArgs.data(), 1, c_lowpassFields.data(), 6},
    {"SetPostLowpass",
     "Sets the lowpass after the multiplier, a tone control; like SetPreLowpass. A new script starts open with a "
     "ripple "
     "of 1 dB.",
     c_lowpassArgs.data(), 1, c_lowpassFields.data(), 6},
    {"ResetPhase",
     "Sets the phase of the carrier to the start of its cycle at the sample of the event whose hook calls it (plus the "
     "delay). Called from OnNewPitch it makes every note start with the same phase: repeatable attacks.",
     nullptr, 0, c_delayFields.data(), 2},
    {"SetDrift",
     "Sets the drift: a slow random wobble added to the frequency, independent of the notes. It stays until the next "
     "call; a script that does not call it gets none.",
     c_driftArgs.data(), 1, c_driftFields.data(), 1},
    script::c_timerCommands[0],
    script::c_timerCommands[1],
}};

inline constexpr std::array<const char*, 1> c_stepArguments{"step"};
inline constexpr std::array<const char*, 5> c_pitchArguments{"note", "hz", "pitch", "periodicity", "level"};
inline constexpr std::array<const char*, 1> c_pitchEndArguments{"note"};
inline constexpr std::array<const char*, 2> c_controlArguments{"x", "y"};

/// The order is the index that hookOf() gives: OnStart, OnStep, OnNewPitch, OnPitchEnd, OnControl, then the hooks of
/// the clock and the timers (scripting/Timers.h).
inline constexpr std::array<HookSpec, 9> c_hooks{{
    {"OnStart", "Runs once after the script is loaded.", nullptr, 0},
    {"OnStep",
     "A step of the clock, as long as the Step setting says (1/16 by default), at the tempo of the moment; step counts "
     "from 0 at the start of the clock.",
     c_stepArguments.data(), 1},
    {"OnNewPitch",
     "A note was played into the plugin (one voice, 80 Hz to 1 kHz): about 80 ms after its start, once its pitch has "
     "been steady for three readings, and again when the same note is struck anew. note is the nearest MIDI note "
     "(69 = A4), hz its frequency, pitch the MIDI note with fractions (cents), periodicity how clearly periodic the "
     "sound was, 0 to 1 (1 minus the YIN difference at the period; not a probability), level the RMS of the last "
     "25 ms, linear. The commands it calls are applied at the first block boundary after the note was reported, "
     "without the lead of the clock. Called only while the script defines it.",
     c_pitchArguments.data(), 5},
    {"OnPitchEnd",
     "The note that was playing has ended (silence or noise for three readings, 60 ms); note is the note that ended. "
     "Its commands are applied at the first block boundary, like those of OnNewPitch.",
     c_pitchEndArguments.data(), 1},
    {"OnControl",
     "X or Y was moved (0 to 100 each, both given), at most once per audio block and only on a change. Its commands "
     "are applied at the first block boundary, like those of OnNewPitch. GetX() and GetY() give the same values "
     "anywhere else. Called only while the script defines it.",
     c_controlArguments.data(), 2},
    script::c_coreHooks[0],
    script::c_coreHooks[1],
    script::c_coreHooks[2],
    script::c_coreHooks[3],
}};

inline constexpr std::array<EnumEntry, 9> c_tickEntries{{{"Whole", 384},
                                                         {"Half", 192},
                                                         {"Quarter", 96},
                                                         {"Eighth", 48},
                                                         {"EighthTriplet", 32},
                                                         {"Sixteenth", 24},
                                                         {"SixteenthTriplet", 16},
                                                         {"ThirtySecond", 12},
                                                         {"SixtyFourth", 6}}};

inline constexpr std::array<EnumEntry, c_familyCount> c_familyEntries{
    {{"Odd", 0}, {"Full", 1}, {"Pulse", 2}, {"Noise", 3}}};

inline constexpr std::array<EnumSpec, 2> c_enums{
    {{"Ticks", "Lengths of notes in ticks of the clock (96 per quarter note).", c_tickEntries.data(), 9},
     {"Family",
      "Families of the carrier, for SetFamily: Odd (sine, triangle, square), Full (sine, rounded saw, saw), Pulse "
      "(duty 50 %, 20 %, 5 %), Noise (sine, pink noise, white noise).",
      c_familyEntries.data(), c_familyCount}}};

/// The getters: X and Y, the two knobs without a meaning of their own, and the step rate.
inline constexpr std::array<GetterSpec, 3> c_getters{{
    {"GetX", "The X knob of the plugin, whose meaning the script decides.", 0.0, 100.0},
    {"GetY", "The Y knob of the plugin, whose meaning the script decides.", 0.0, 100.0},
    {"GetStepRate",
     "Steps per second at the present tempo and Step setting (7 at 105 bpm and 1/16): the rate of OnStep, to set a "
     "frequency that keeps time with the tempo.",
     0.0, 1000.0},
}};

inline const script::BindingSet& bindings()
{
    static const script::BindingSet set{"Dissanova",      c_commands.data(), c_commands.size(), c_hooks.data(),
                                        c_hooks.size(),   c_enums.data(),    c_enums.size(),    nullptr,
                                        c_getters.data(), c_getters.size()};
    return set;
}

/// The indices in c_hooks of OnStep, OnNewPitch, OnPitchEnd and OnControl.
inline constexpr size_t c_stepHook{1};
inline constexpr size_t c_pitchHook{2};
inline constexpr size_t c_pitchEndHook{3};
inline constexpr size_t c_controlHook{4};

/// The indices of the getters.
inline constexpr size_t c_getX{0};
inline constexpr size_t c_getY{1};
inline constexpr size_t c_getStepRate{2};

}

/**
 * @brief The Dissanova side of scripting: turns a checked call of a command into a DissanovaCommand and an event into
 * the call of OnStep, OnNewPitch, OnPitchEnd or OnControl.
 *
 * The hooks of external events (a played note, its end, a move of X or Y) mark their commands as external: the pedal
 * applies those at the first block boundary after they arrive, the commands of the clock's hooks one lead later.
 * dispatch() and makeCommand() are both in the worker thread, so a plain flag says which hook is running.
 */
class DissanovaBinder : public script::ScriptBinder<DissanovaEvent, DissanovaCommand>
{
  public:
    [[nodiscard]] const script::BindingSet& bindings() const noexcept override
    {
        return dissanova::bindings();
    }

    bool makeCommand(const script::CommandCall& call, DissanovaCommand& command, char* /*error*/,
                     const size_t /*errorSize*/) noexcept override
    {
        command = DissanovaCommand{};
        command.external = m_external;
        switch (call.command)
        {
            case 0:
                command.kind = DissanovaCommand::Kind::Frequency;
                break;
            case 1:
                command.kind = DissanovaCommand::Kind::Family;
                command.value = static_cast<float>(call.integer(0));
                return true;
            case 2:
                command.kind = DissanovaCommand::Kind::Shape;
                break;
            case 3:
                command.kind = DissanovaCommand::Kind::DcOffset;
                break;
            case 4:
            case 5:
                command.kind =
                    call.command == 4 ? DissanovaCommand::Kind::PreLowpass : DissanovaCommand::Kind::PostLowpass;
                command.value = call.real(0);
                command.second = call.real(1);
                command.ticks = call.real(2);
                command.ms = call.real(3);
                command.glide = call.real(4);
                command.delayTicks = call.real(5);
                command.delayMs = call.real(6);
                return true;
            case 6:
                command.kind = DissanovaCommand::Kind::ResetPhase;
                command.delayTicks = call.real(0);
                command.delayMs = call.real(1);
                return true;
            default:
                command.kind = DissanovaCommand::Kind::Drift;
                command.value = call.real(0);
                command.second = call.real(1);
                return true;
        }
        // SetFrequency, SetShape and SetDCOffset: one value, then ticks, ms, glide, delayTicks, delayMs
        command.value = call.real(0);
        command.ticks = call.real(1);
        command.ms = call.real(2);
        command.glide = call.real(3);
        command.delayTicks = call.real(4);
        command.delayMs = call.real(5);
        return true;
    }

    script::Status dispatch(script::Runtime& runtime, const DissanovaEvent& event) override
    {
        script::Status status = script::Status::Ok;
        if (event.kind == DissanovaEvent::Kind::Pitch)
        {
            const std::array<double, 5> arguments{
                static_cast<double>(event.note), static_cast<double>(event.hz), static_cast<double>(event.pitch),
                static_cast<double>(event.periodicity), static_cast<double>(event.level)};
            m_external = true;
            status = runtime.call("OnNewPitch", arguments.data(), arguments.size());
        }
        else if (event.kind == DissanovaEvent::Kind::PitchEnd)
        {
            const std::array<double, 1> arguments{static_cast<double>(event.note)};
            m_external = true;
            status = runtime.call("OnPitchEnd", arguments.data(), arguments.size());
        }
        else if (event.kind == DissanovaEvent::Kind::Control)
        {
            const std::array<double, 2> arguments{static_cast<double>(event.x), static_cast<double>(event.y)};
            m_external = true;
            status = runtime.call("OnControl", arguments.data(), arguments.size());
        }
        else
        {
            const std::array<double, 1> arguments{static_cast<double>(event.step)};
            status = runtime.call("OnStep", arguments.data(), arguments.size());
        }
        m_external = false;
        return status;
    }

  private:
    bool m_external{false};
};

}
