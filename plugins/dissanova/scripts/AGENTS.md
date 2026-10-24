# Writing a Dissanova script (guide for an AI assistant)

Dissanova is a ring modulator: it multiplies what you play by a carrier, and the sound is the sum and the difference of
the two frequencies. It has no way to move the carrier on its own: a Lua script decides where the carrier goes, what
shape it has and when. This file tells you how to work here. It holds no names, ranges or limits of the API: those are
in `API.md` and `constants.lua` next to it, generated from the plugin, and always right. Read them first.

## 1. What a script is, and what is in this folder

- A script is one Lua 5.4 text file. Its top-level code runs once when it is loaded. After that the plugin calls the
  hooks the script defines (global functions such as `OnStep`), and the script answers by calling commands (global
  functions such as `SetFrequency`). A hook that is not defined is not called.
- Commands do not return anything to hear; they tell the plugin what to do and when (the event's time plus an optional
  delay). The getters (`GetX`, `GetY`) read the two knobs of the plugin.
- Files here: `API.md` (every command, hook, constant, library and limit), `constants.lua` (the named constants, already
  global in every script), the factory scripts (`classic.lua` and the others, which are the examples: each has its header
  with what X and Y do) and the library `notes.lua`. The factory scripts are read only.

## 2. The carrier in five lines

- The frequency is in Hz (`SetFrequency`), so a script that thinks in notes converts them (`Notes.hz(note)` after
  `import "notes"`). It runs from 0.1 Hz to a quarter of the sample rate: below 20 Hz it is no tone but amplitude
  modulation or a stutter.
- There are four families (`Family` constants): Odd (sine, triangle, square), Full (sine, rounded saw, saw), Pulse (duty
  50 %, 20 %, 5 %) and Noise (sine, pink noise, white noise). In each, `SetShape(percent)` moves along the row of its three
  anchors at 0, 50 and 100 %. In the Noise family the frequency acts only on the tone part: where the noise has taken
  over (shape 100 %) it does nothing.
- `SetDCOffset(0 to 1)` takes the carrier from ring modulation (0) to a gate of 0 and 1 (1): with a low frequency and a
  square shape that is a stutter, with a sine a tremolo.
- `SetPreLowpass` and `SetPostLowpass` set a lowpass before the product (it limits what can alias) and after it (a tone
  control); open by default. The cutoff is the edge of the ripple band.
- `ResetPhase()` starts the carrier at the beginning of its cycle: from `OnNewPitch` it makes every note start with the
  same phase. Chords come from several instances of the plugin, each following the played note at its own ratio.

## 3. Where a script goes

- On the Dwarf a script is a file `/data/jaypacks/scripts/dissanova/user-1.lua` up to `user-8.lua`. Reach it with
  `ssh root@192.168.51.1` and `scp`; the data partition survives a plugin update.
- Select it with the plugin's Script setting (User 1 to User 8). The factory scripts cannot be edited: to change one,
  copy it to a user slot.
- A script may `import "notes"` (a factory library, see `API.md`); it cannot read other files, and `io`, `os`, `require`
  and `load` do not exist.

## 4. The loop to follow

1. Write the script to a user slot.
2. The plugin notices the saved file within a second and reloads it. Nothing is restarted.
3. Read `/data/jaypacks/scripts/dissanova/user-1.log` (same name as the script, `.log`). It says whether the load worked,
   the message with the line of an error, the calls that were ignored or clamped, and every line the script wrote with
   `Log(...)`. The plugin's Script status output shows the same in a number (1 ok, 3 compile error, 4 runtime error, 5
   over the budget, 6 out of memory).
4. Fix what the log says and save again.

A script that fails to load (syntax error, error at the top level or in `OnStart`) is rejected and the previous script
keeps sounding, so a typo never silences the plugin; but the new script is not running either. Always read the log after
a save. An error in a hook ends only that call; the next event runs again.

## 5. Rules in short

- Hooks are global functions with fixed names and argument lists (`API.md`, Hooks). Write `function OnStep(step)`, not
  a local.
- Commands take positional arguments and, last, an optional table of named fields:
  `SetFrequency(440, { glide = 0.5 })`. A field is written by name; there is no other order.
- Every command that moves a value (`SetFrequency`, `SetShape`, `SetDCOffset`, the lowpasses) has the field `glide`: a
  fraction of the step (0 to 1) over which it moves. 0 jumps at once; the default is 0.05. A command during a glide
  continues from where the value is, so nothing jumps.
- Units: frequencies in Hz, shapes in percent (0 to 100), the offset 0 to 1; the clock has 96 ticks per quarter note; time
  fields are in milliseconds (`ms`, `delayMs`) or ticks (`ticks`, `delayTicks`). `GetX()` and `GetY()` give 0 to 100.
- By convention Y is the shape unless the header of the script says otherwise, and every script says in its header what X
  and Y do (`-- X:` and `-- Y:` lines).
- `step` and `tick` count from 0; a Lua list starts at 1: use `notes[step % #notes + 1]`.
- `import "name"` runs a library once, then its global table is there (`import "notes"` gives `Notes`).
- Randomness is `math.random`; it gives the same numbers on every run. Keep state in locals at the top of the script.
- Do work in the hook, not in loops that wait: a hook has a small budget of instructions and milliseconds.
- A number outside its range is clamped and the log says so. An integer argument (a family, a timer id) outside its range,
  or not whole, makes the call ignored and is written to the log. A field name the command does not know is ignored and
  logged. A wrong type or a missing argument is an error in the hook.

## 6. Mistakes seen most

Each line is a message the plugin writes to the log, and the fix.

| Log says | Cause and fix |
| --- | --- |
| `SetFrequency: 'hz' = 1e+06 is outside 0.1..12000, clamped to 12000` | The value was too high; the carrier uses the limit. |
| `SetShape: unknown field 'glid' is ignored` | The field is misspelt; take the name from `API.md`. |
| `SetFamily: 'family' = 4 is outside 0..3, call ignored` | An integer argument out of range; use the `Family` constants. |
| `SetTimer: 'id' = 1.5 is not a whole number, call ignored` | An integer argument must be whole: use `math.floor`. |
| `SetFrequency expects 1 argument(s) and got 0` | A command called without its arguments. |
| `SetFrequency: the last argument must be a table of fields, not number` | Named fields go in braces: `{ glide = 0.5 }`. |
| `SetFrequency: 'hz' must be a number, not nil` | A variable that is nil, often a list index one past the end (lists start at 1). |
| attempt to call a nil value (global 'SetFreqency') | A misspelt command or hook name. Names are case sensitive. |
| the script sounds like the previous one | It was rejected at load; the log has the reason. |
| nothing moves | No hook that calls a command is defined, or the hook name is misspelt (`OnStep`, not `onStep`). |
| a note changes the carrier but the sound is a tone, not a ring | The shape is at 0 (a sine) and the input is a single tone: the sum and the difference are two tones. Try shape 100 or a played chord. |

Also: `glide` is a fraction of the step (0 to 1), while `GetX()` is a percent (0 to 100): divide by 100.

## 7. A prompt to start an assistant

Paste this into an assistant started in this folder (or give it the files):

> Read `AGENTS.md`, `API.md`, `constants.lua` and the factory scripts in this folder. Write a Dissanova script for:
> (describe the sound you want). Use only commands, hooks and constants that exist in `API.md`. Save it as `user-1.lua`,
> copy it to `/data/jaypacks/scripts/dissanova/` on the Dwarf, wait two seconds, read `user-1.log` and fix every problem
> it names. Tell me what each knob does.
