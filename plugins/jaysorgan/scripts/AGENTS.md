# Writing a Jays Organ script (guide for an AI assistant)

Jays Organ is a tonewheel organ: 91 wheels that always turn, eight drawbars for each of three keyboard areas (upper,
lower, pedal), key click and percussion. A Lua script is the preset: it sets the drawbars and says what the five
knobs do. This file tells you how to work here. It holds no ranges or limits of the API: those are in `API.md` and
`constants.lua` next to it, generated from the plugin, and always right. Read them first.

## 1. What a script is, and what is in this folder

- A script is one Lua 5.4 text file. Its top-level code runs once when it is loaded, then `OnStart`. After that the plugin
  calls the hooks the script defines (global functions such as `OnControl`), and the script answers by calling commands
  (global functions such as `SetDrawbars`). A hook that is not defined is not called.
- Notes do not go through the script: the organ plays by itself. Pressure and Y do not either: `SetPressure` and `SetSlide`
  say once how far they move each drawbar, and the plugin does it for every key.
- Every new script starts from the plugin's own registration, not from what the last script left.
- Files here: `API.md` (every command, hook, constant, library and limit), `constants.lua` (the named constants, already
  global in every script), `examples/` (small scripts that run as they are), and the factory scripts (`jazz.lua`,
  `morph-ab.lua`, ..., plus the library `organ.lua`). The factory scripts are read only.

## 2. Where a script goes

- On the Dwarf a script is a file `/data/jaypacks/scripts/jaysorgan/user-1.lua` up to `user-8.lua`. Reach it with
  `ssh root@192.168.51.1` and `scp`; the data partition survives a plugin update.
- Select it with the plugin's Script setting (User 1 to User 8). The factory scripts cannot be edited: to change one, or
  an example, copy it to a user slot.
- A script may `import "organ"` (a factory library, see `API.md`); it cannot read other files, and `io`, `os`, `require`
  and `load` do not exist.

## 3. The loop to follow

1. Write the script to a user slot.
2. The plugin notices the saved file within a second and reloads it, under held keys too. Nothing is restarted.
3. Read `/data/jaypacks/scripts/jaysorgan/user-1.log` (same name as the script, `.log`). It says whether the load worked,
   the message with the line of an error, the calls that were ignored, and every line the script wrote with `Log(...)`.
   The plugin's Script status output shows the same in a number (1 ok, 3 compile error, 4 runtime error, 5 over the
   budget, 6 out of memory).
4. Fix what the log says and save again.

A script that fails to load is rejected and the previous one keeps sounding, so always read the log after a save. An
error in a hook ends only that call; the next event runs again.

## 4. Rules in short

- Hooks are global functions with fixed names and argument lists (`API.md`, Hooks). Write `function OnControl(knob, value)`,
  not a local.
- Commands take positional arguments and, last, an optional table of named fields:
  `SetDrawbars(Area.Upper, {d1 = 8, d3 = 8})`. A drawbar that is left out stays where it is.
- `OnControl` is not called at the start. Read the knobs in `OnStart` with `GetUser1()` to `GetUser5()`; they give 0 to 100.
- Give every knob a meaning in which the middle (50) is the sound you want: the knobs keep their position when another script
  is selected.
- The knobs are called Colour, Shape, Percussion, Click and Bass (`GetUser1()` to `GetUser5()`, knob 1 to 5 in `OnControl`). A
  script may use them for anything, but keep to the names if you can; `organ.lua` has `Organ.percussion`, `Organ.click` and
  `Organ.bass` for the last three.
- Say at the top what the script is and what each knob does, one line for each of the five: `-- Colour: ...`,
  `-- Shape: ...`, `-- Percussion: ...`, `-- Click: ...`, `-- Bass: ...`.
- Move positions, not distances: `SetDrawbars` glides, `SetHarmonics` fades the drawbar out and in again.
- For movement call `SetDrawbars` from `OnTimer` (every 20 to 30 ms is enough) or `OnTick` (96 ticks per quarter note).
- A drawbar with a position below 0 is silent and waits: pressure or Y has to lift it to 0 first.
- `LinkManuals(true)` lets the lower area follow the upper one.
- Randomness is `math.random`; it gives the same numbers on every run. Keep state in locals at the top of the script.
- A number field outside its range is clamped. An integer (an area, a distance, a timer id) outside its range, or not
  whole, makes the call ignored and is written to the log. A wrong type or a missing argument is an error.

## 5. Mistakes seen most

Each line is a message the plugin writes to the log, and the fix.

| Log says | Cause and fix |
| --- | --- |
| `SetDrawbars: unknown field 'd9' is ignored` | There are eight drawbars, `d1` to `d8`. |
| `SetHarmonics: 'd4' = 12.5 is not a whole number, call ignored` | Distances are whole semitones. |
| `SetDrawbars expects 1 argument(s) and got 0` | The area is missing: `SetDrawbars(Area.Upper, {...})`. |
| `SetDrawbars: the last argument must be a table of fields, not number` | Positions go in braces with names. |
| `SetDrawbars: 'd1' must be a number, not nil` | A calculation gave nil, often a misspelt local. |
| attempt to call a nil value (global 'SetDrawbar') | A misspelt command. Names are case sensitive. |
| the script sounds like the previous one | It was rejected at load; the log has the reason. |
| a knob works only after it was moved | `OnStart` does not read it. |

## 6. The examples

| File | Shows | Uses |
| --- | --- | --- |
| `examples/01-smallest.lua` | the smallest script: one registration | SetDrawbars |
| `examples/02-knobs.lua` | knobs, at the start and when they move | OnStart, OnControl, GetUser1, GetUser4, SetDrawbars, SetClick |
| `examples/03-registration-text.lua` | registrations as nine digits for the three areas | import "organ" |
| `examples/04-morph.lua` | one knob between two sounds | OnStart, OnControl, GetUser1, LinkManuals, SetDrawbars, import "organ" |
| `examples/05-clock-steps.lua` | drawbars in time with the board's tempo | OnTick, SetDrawbars |
| `examples/06-first-key.lua` | the sound depends on how many keys are down | OnNoteOn, OnNoteOff, SetDrawbars |
| `examples/07-touch.lua` | pressure and Y for every key | SetDrawbars, SetPressure, SetSlide |

Start from the example closest to the task and change it; each was run in the plugin.

## 7. A prompt to start an assistant

Paste this into an assistant started in this folder (or give it the files):

> Read `AGENTS.md`, `API.md`, `constants.lua` and the files in `examples/`. Write a Jays Organ script for: (describe the
> sound you want). Use only commands, hooks and constants that exist in `API.md`. Save it as `user-1.lua`, copy it to
> `/data/jaypacks/scripts/jaysorgan/` on the Dwarf, wait two seconds, read `user-1.log` and fix every problem it names.
> Tell me what each knob does.
