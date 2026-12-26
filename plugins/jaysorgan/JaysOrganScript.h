#pragma once

#include <array>
#include <cstddef>
#include <cstdint>
#include <cstdio>

#include "plugins/jaysorgan/JaysOrganEngine.h"
#include "scripting/Binding.h"
#include "scripting/ScriptHost.h"
#include "scripting/Timers.h"

namespace jp
{

/// What the pedal tells the hooks of a script besides clock and timers.
struct JaysOrganEvent
{
    enum class Kind : uint8_t
    {
        Control, ///< OnControl(knob, value)
        NoteOn,  ///< OnNoteOn(area, note, keys)
        NoteOff  ///< OnNoteOff(area, note, keys)
    };

    Kind kind{Kind::Control};
    int area{0};
    int number{0}; ///< knob (1 to 5) or note
    int keys{0};
    float value{0.0f};
};

/// What a command of a script asks the pedal to do.
struct JaysOrganCommand
{
    enum class Kind : uint8_t
    {
        Drawbars,   ///< positions
        Harmonics,  ///< distances in semitones
        Pressure,   ///< positions that pressure adds
        Slide,      ///< positions that Y adds
        Percussion, ///< value: on, harmonic, level, time, every key, mutes the last drawbar
        Click,      ///< value: level, length, brightness
        Splits,     ///< value: pedal, lower
        Link        ///< value: on
    };

    Kind kind{Kind::Drawbars};
    OrganArea area{OrganArea::Upper};
    std::array<float, JaysOrganEngine::c_drawbars> value{};
    std::array<bool, JaysOrganEngine::c_drawbars> isGiven{};
};

namespace jays_organ
{

using script::CommandSpec;
using script::EnumEntry;
using script::EnumSpec;
using script::GetterSpec;
using script::HookSpec;
using script::ValueKind;
using script::ValueSpec;

inline constexpr uint32_t c_ticksPerQuarter{96};
inline constexpr size_t c_knobs{5};

inline constexpr std::array<ValueSpec, 1> c_areaArgs{{
    {"area", ValueKind::Integer, 0.0, 2.0, 0.0, "the area of the keyboard", "Area"},
}};

inline constexpr std::array<ValueSpec, 8> c_positionFields{{
    {"d1", ValueKind::Number, -8.0, 8.0, 0.0,
     "position of drawbar 1 (16'), 0 off to 8 full, 3 dB per step; below 0 it is off too and pressure or slide must "
     "lift it to 0 before it sounds"},
    {"d2", ValueKind::Number, -8.0, 8.0, 0.0, "drawbar 2 (5 1/3')"},
    {"d3", ValueKind::Number, -8.0, 8.0, 0.0, "drawbar 3 (8')"},
    {"d4", ValueKind::Number, -8.0, 8.0, 0.0, "drawbar 4 (4')"},
    {"d5", ValueKind::Number, -8.0, 8.0, 0.0, "drawbar 5 (2 2/3')"},
    {"d6", ValueKind::Number, -8.0, 8.0, 0.0, "drawbar 6 (2')"},
    {"d7", ValueKind::Number, -8.0, 8.0, 0.0, "drawbar 7 (1 3/5')"},
    {"d8", ValueKind::Number, -8.0, 8.0, 0.0, "drawbar 8 (1')"},
}};

inline constexpr std::array<ValueSpec, 8> c_harmonicFields{{
    {"d1", ValueKind::Integer, -48.0, 48.0, -12.0, "semitones from the key to the tone of drawbar 1"},
    {"d2", ValueKind::Integer, -48.0, 48.0, 7.0, "drawbar 2"},
    {"d3", ValueKind::Integer, -48.0, 48.0, 0.0, "drawbar 3"},
    {"d4", ValueKind::Integer, -48.0, 48.0, 12.0, "drawbar 4"},
    {"d5", ValueKind::Integer, -48.0, 48.0, 19.0, "drawbar 5"},
    {"d6", ValueKind::Integer, -48.0, 48.0, 24.0, "drawbar 6"},
    {"d7", ValueKind::Integer, -48.0, 48.0, 28.0, "drawbar 7"},
    {"d8", ValueKind::Integer, -48.0, 48.0, 36.0, "drawbar 8"},
}};

inline constexpr std::array<ValueSpec, 8> c_amountFields{{
    {"d1", ValueKind::Number, -16.0, 16.0, 0.0, "positions added to drawbar 1 at full travel, negative takes away"},
    {"d2", ValueKind::Number, -16.0, 16.0, 0.0, "drawbar 2"},
    {"d3", ValueKind::Number, -16.0, 16.0, 0.0, "drawbar 3"},
    {"d4", ValueKind::Number, -16.0, 16.0, 0.0, "drawbar 4"},
    {"d5", ValueKind::Number, -16.0, 16.0, 0.0, "drawbar 5"},
    {"d6", ValueKind::Number, -16.0, 16.0, 0.0, "drawbar 6"},
    {"d7", ValueKind::Number, -16.0, 16.0, 0.0, "drawbar 7"},
    {"d8", ValueKind::Number, -16.0, 16.0, 0.0, "drawbar 8"},
}};

inline constexpr std::array<ValueSpec, 6> c_percussionFields{{
    {"on", ValueKind::Flag, 0.0, 1.0, 0.0, "percussion on or off"},
    {"harmonic", ValueKind::Integer, -48.0, 48.0, 12.0, "semitones from the key: 12 the 2nd, 19 the 3rd harmonic"},
    {"level", ValueKind::Number, -40.0, 12.0, 5.5, "dB against a full drawbar"},
    {"ms", ValueKind::Number, 20.0, 2000.0, 100.0,
     "decay: the time to 1/e, -60 dB after 3 times as long; 100 is fast, 310 slow"},
    {"everyKey", ValueKind::Flag, 0.0, 1.0, 0.0,
     "true: every key starts it; false: only a key struck while no other key of the upper area sounds"},
    {"mutesD8", ValueKind::Flag, 0.0, 1.0, 0.0,
     "true: while the percussion is on, drawbar 8 of the upper area (1') is silent, as on the Hammond; the lower area "
     "keeps its own"},
}};

inline constexpr std::array<ValueSpec, 3> c_clickFields{{
    {"level", ValueKind::Number, 0.0, 1000.0, 100.0, "percent, 100 as recorded from an organ, 0 none"},
    {"ms", ValueKind::Number, 1.0, 50.0, 8.0, "length"},
    {"brightness", ValueKind::Number, 200.0, 16000.0, 3200.0, "corner of the lowpass in Hz"},
}};

inline constexpr std::array<ValueSpec, 2> c_splitArgs{{
    {"pedal", ValueKind::Integer, 0.0, 128.0, 36.0, "notes below this one play the pedal (0: no pedal)"},
    {"lower", ValueKind::Integer, 0.0, 128.0, 60.0, "notes from pedal up to below this one play the lower area"},
}};

inline constexpr std::array<ValueSpec, 1> c_linkArgs{{
    {"on", ValueKind::Flag, 0.0, 1.0, 0.0, "true: the lower area takes over what the upper gets"},
}};

/// The index of SetTimer in c_commands: the host answers it and the one after it itself.
inline constexpr size_t c_timerCommandBase{8};

inline constexpr std::array<CommandSpec, 10> c_commands{{
    {"SetDrawbars",
     "Moves the drawbars of an area. A field left out keeps its value, the default below is not applied. They glide, "
     "20 ms over the full range, so "
     "repeated calls give a smooth movement.",
     c_areaArgs.data(), 1, c_positionFields.data(), 8},
    {"SetHarmonics",
     "Gives drawbars of an area another distance from the key; a field left out keeps its value (the default below is "
     "that "
     "of a new script). A changed drawbar fades out "
     "and in again, so this is not for continuous movement.",
     c_areaArgs.data(), 1, c_harmonicFields.data(), 8},
    {"SetPressure",
     "How far the pressure on a key moves each drawbar for that key: poly pressure, channel pressure, with MPE the "
     "pressure of the finger. A field left out keeps its value.",
     c_areaArgs.data(), 1, c_amountFields.data(), 8},
    {"SetSlide",
     "How far Y moves each drawbar: CC 74 or the mod wheel, with MPE the Y of the finger, for its own key. A field "
     "left out keeps its value.",
     c_areaArgs.data(), 1, c_amountFields.data(), 8},
    {"SetPercussion",
     "Sets the percussion of the upper area, from the next key on. A field left out keeps its value (the default below "
     "is that of a new script).",
     nullptr, 0, c_percussionFields.data(), 6},
    {"SetClick", "Sets the key click. A field left out keeps its value (the default below is that of a new script).",
     nullptr, 0, c_clickFields.data(), 3},
    {"SetSplits", "Divides the keyboard into pedal, lower and upper area. Keys that are down keep their area.",
     c_splitArgs.data(), 2, nullptr, 0},
    {"LinkManuals",
     "Links the lower area to the upper: it takes over the drawbars, harmonics, pressure and slide of the upper area "
     "now "
     "and with every later change. Commands to the lower area still work and hold until the next change of the upper.",
     c_linkArgs.data(), 1, nullptr, 0},
    script::c_timerCommands[0],
    script::c_timerCommands[1],
}};

inline constexpr std::array<const char*, 2> c_controlArguments{"knob", "value"};
inline constexpr std::array<const char*, 3> c_noteArguments{"area", "note", "keys"};

/// The first four in the order of c_...Hook below, then those of clock and timers, which the core calls.
inline constexpr std::array<HookSpec, 6> c_hooks{{
    {"OnStart", "Runs once after the script is loaded.", nullptr, 0},
    {"OnControl",
     "A User knob was moved: knob 1 to 5, value 0 to 100, at most once per knob and audio block. Not called at the "
     "start: read the knobs with GetUser1() to GetUser5() in OnStart.",
     c_controlArguments.data(), 2},
    {"OnNoteOn", "A key was struck; keys is the number of keys of its area that sound, this one included.",
     c_noteArguments.data(), 3},
    {"OnNoteOff",
     "A key was released; keys is the number of keys of its area that still sound (the sustain pedal holds them).",
     c_noteArguments.data(), 3},
    {"OnTick", "A tick of the clock, 96 per quarter note at the tempo of the board; tick counts from 0.",
     script::c_tickArguments.data(), 1},
    script::c_coreHooks[3],
}};

inline constexpr size_t c_controlHook{1};
inline constexpr size_t c_noteOnHook{2};
inline constexpr size_t c_noteOffHook{3};

inline constexpr std::array<EnumEntry, 3> c_areaEntries{{{"Upper", 0}, {"Lower", 1}, {"Pedal", 2}}};
static_assert(c_areaEntries[0].value == static_cast<int>(OrganArea::Upper) &&
              c_areaEntries[1].value == static_cast<int>(OrganArea::Lower) &&
              c_areaEntries[2].value == static_cast<int>(OrganArea::Pedal));

inline constexpr std::array<EnumEntry, 6> c_tickEntries{
    {{"Whole", 384}, {"Half", 192}, {"Quarter", 96}, {"Eighth", 48}, {"EighthTriplet", 32}, {"Sixteenth", 24}}};

inline constexpr std::array<EnumSpec, 2> c_enums{
    {{"Area", "The areas of the keyboard.", c_areaEntries.data(), 3},
     {"Ticks", "Lengths of notes in ticks of the clock (96 per quarter note).", c_tickEntries.data(), 6}}};

inline constexpr std::array<GetterSpec, c_knobs> c_getters{{
    {"GetUser1", "Knob 1, Colour on the face; the script decides what it does.", 0.0, 100.0},
    {"GetUser2", "Knob 2, Shape on the face; the script decides what it does.", 0.0, 100.0},
    {"GetUser3", "Knob 3, Percussion on the face; the script decides what it does.", 0.0, 100.0},
    {"GetUser4", "Knob 4, Click on the face; the script decides what it does.", 0.0, 100.0},
    {"GetUser5", "Knob 5, Bass on the face; the script decides what it does.", 0.0, 100.0},
}};

inline const script::BindingSet& bindings()
{
    static const script::BindingSet set{"Jays Organ",     c_commands.data(), c_commands.size(), c_hooks.data(),
                                        c_hooks.size(),   c_enums.data(),    c_enums.size(),    nullptr,
                                        c_getters.data(), c_getters.size()};
    return set;
}

}

/// The Jays Organ side of scripting: a checked call into a JaysOrganCommand, an event into the call of its hook.
class JaysOrganBinder : public script::ScriptBinder<JaysOrganEvent, JaysOrganCommand>
{
  public:
    [[nodiscard]] const script::BindingSet& bindings() const noexcept override
    {
        return jays_organ::bindings();
    }

    bool makeCommand(const script::CommandCall& call, JaysOrganCommand& command, char* /*error*/,
                     const size_t /*errorSize*/) noexcept override
    {
        command = JaysOrganCommand{};
        command.kind = static_cast<JaysOrganCommand::Kind>(call.command);
        const bool hasArea = command.kind <= JaysOrganCommand::Kind::Slide;
        const size_t first = hasArea ? 1 : 0;
        if (hasArea)
        {
            command.area = static_cast<OrganArea>(call.integer(0));
        }
        for (size_t i = 0; first + i < call.valueCount && i < command.value.size(); ++i)
        {
            command.value[i] = call.real(first + i);
            command.isGiven[i] = call.given[first + i];
        }
        return true;
    }

    script::Status dispatch(script::Runtime& runtime, const JaysOrganEvent& event) override
    {
        if (event.kind == JaysOrganEvent::Kind::Control)
        {
            const std::array<double, 2> arguments{static_cast<double>(event.number), static_cast<double>(event.value)};
            return runtime.call("OnControl", arguments.data(), arguments.size());
        }
        const std::array<double, 3> arguments{static_cast<double>(event.area), static_cast<double>(event.number),
                                              static_cast<double>(event.keys)};
        return runtime.call(event.kind == JaysOrganEvent::Kind::NoteOn ? "OnNoteOn" : "OnNoteOff", arguments.data(),
                            arguments.size());
    }
};

}
