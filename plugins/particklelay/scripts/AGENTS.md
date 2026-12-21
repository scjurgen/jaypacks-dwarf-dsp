# Writing a Particklelay script (guide for an AI assistant)

Particklelay is a delay line of 16 seconds that 1 to 64 particles read. A particle is one read head with a distance
behind the newest sound, a read rate (1 = as played, 2 = an octave up, -1 = backwards), a life with a fade in and a fade
out, a level and a pan. It has no way to choose its next place: when a particle has finished, a Lua script is asked
where the next one goes. This file tells you how to work here. It holds no names, ranges or limits of the API: those are
in `API.md` and `constants.lua` next to it, generated from the plugin, and always right. Read them first.

## 1. What a script is, and what is in this folder

- A script is one Lua 5.4 text file. Its top-level code runs once when it is loaded. After that the plugin calls the
  hooks the script defines (global functions such as `assignNextTap`), and the script answers by calling commands
  (global functions such as `SetTap`). A hook that is not defined is not called.
- The hook `assignNextTap` is called for a tap that is waiting for a particle: at the start, after a script is loaded,
  and every time a particle has finished. The answer is one `SetTap(tap, { ... })` for that tap. The hook gets the last
  place of the tap, so a script can move on from it; the getters (`GetX`, `GetY`, `GetTaps`) read the two knobs and the
  number of taps.
- A tap that has not been answered is asked again after half a second. An answer for a tap that is playing, or above
  the Taps knob, is ignored.
- Files here: `API.md` (every command, hook, constant, library and limit), `constants.lua`, `examples/` (small scripts
  that run as they are), and the factory scripts (`dense-cloud.lua`, `occasional.lua`, ...). The factory scripts are
  read only.

## 2. Where a script goes

- On the Dwarf a script is a file `/data/jaypacks/scripts/particklelay/user-1.lua` up to `user-8.lua`. Reach it with
  `ssh root@192.168.51.1` and `scp`; the data partition survives a plugin update.
- Select it with the plugin's Script setting (User 1 to User 8). The factory scripts cannot be edited: to change one, or
  an example, copy it to a user slot.
- A script cannot read other files; `io`, `os`, `require` and `load` do not exist.

## 3. The loop to follow

1. Write the script to a user slot.
2. The plugin notices the saved file within a second and reloads it. Nothing is restarted; the particles that play
   finish, and the new script is asked for the next ones.
3. Read `/data/jaypacks/scripts/particklelay/user-1.log` (same name as the script, `.log`). It says whether the load
   worked, the message with the line of an error, the calls that were ignored, and every line the script wrote with
   `Log(...)`. The plugin's Script status output shows the same in a number (1 ok, 3 compile error, 4 runtime error,
   5 over the budget, 6 out of memory).
4. Fix what the log says and save again.

A script that fails to load (syntax error, error at the top level) is rejected and the previous script keeps sounding,
so a typo never silences the plugin; but the new script is not running either. Always read the log after a save. An
error in the hook ends only that call; that tap is asked again after half a second.

## 4. Rules in short

- The hook is a global function with a fixed name and argument list (`API.md`, Hooks). Write
  `function assignNextTap(tap, cycle, time, distance, rate, pan, x, y)`, not a local. Take only the arguments you need:
  `function assignNextTap(tap)` is fine.
- `SetTap` takes the tap number and, last, a table of named fields: `SetTap(tap, { distance = 0.5, rate = -1 })`. A field
  that is left out gets its default (`API.md`), except `panEnd`: left out it ends where `pan` starts.
- Units: times (`distance`, `life`, `wait`) are in seconds; `fadeIn` and `fadeOut` are a share of the life (0 to 1);
  `rate` is the read speed (a transposition: `2 ^ (semitones / 12)`); `pan` is -1 (left) to 1 (right); `level` is a
  factor. `x`, `y` and `GetX()`, `GetY()` give 0 to 100. `tap` and `cycle` count from 0; a Lua list starts at 1: use
  `notes[tap % #notes + 1]`.
- The distance is how far behind the newest sound the particle starts. With a rate other than 1 it moves: at a rate
  above 1 it comes closer by `rate - 1` seconds per second, at a rate below 1 (and a negative one) it moves away. The
  plugin keeps it inside the line (4 samples to 16 s) by shortening the life, or by limiting the rate: a request is never
  dropped, but a particle can live shorter than asked. For a particle at a rate above 1, start at a distance of at least
  `life * (rate - 1)`.
- `wait` delays the start of the particle (it counts from the answer), for a staggered start; use it on cycle 0.
- Randomness is `math.random`; it gives the same numbers on every run. Keep state in locals at the top of the script.
- Do work in the hook, not in loops that wait: the hook has a small budget of instructions and milliseconds. Many taps
  with very short lives ask very often (64 taps at 20 ms: over 3000 times a second); a burst the queues cannot hold is
  asked again, so the taps wait a little longer.
- A number field outside its range is clamped. An integer argument (the tap) outside its range, or not whole, makes the
  call ignored and is written to the log. A field name the command does not know is ignored and logged. A wrong type or
  a missing argument is an error in the hook.

## 5. Mistakes seen most

Each line is a message the plugin writes to the log, and the fix.

| Log says | Cause and fix |
| --- | --- |
| `SetTap: unknown field 'distence' is ignored` | The field is misspelt; take the name from `API.md`. |
| `SetTap: 'tap' = 64 is outside 0..63, call ignored` | An integer argument out of range; the call did nothing. |
| `SetTap expects 1 argument(s) and got 0` | A command called without its arguments. |
| `SetTap: the last argument must be a table of fields, not number` | Named fields go in braces: `{ rate = -1 }`. |
| `SetTap: 'distance' must be a number, not nil` | A variable that is nil, often a list index one past the end (lists start at 1). |
| attempt to call a nil value (global 'SetTapp') | A misspelt command or hook name. Names are case sensitive. |
| the script sounds like the previous one | It was rejected at load; the log has the reason. |
| silence | No `assignNextTap`, or the name is misspelt; or the Taps knob is at a value the script does not answer. |

Also: the fades are a share of the life (0 to 1), not seconds, and `wait` and `life` are seconds, not milliseconds.

## 6. The examples

| File | Shows | Uses |
| --- | --- | --- |
| `examples/01-fixed-echoes.lua` | one long particle per tap at a distance of its own | assignNextTap, SetTap |
| `examples/02-random-tap.lua` | a random distance, life and pan for every particle, a staggered start | assignNextTap, SetTap |
| `examples/03-reverse.lua` | reading the line backwards with a swell | assignNextTap, SetTap, GetTaps |
| `examples/04-scale-of-rates.lua` | the rate as a transposition: one note of a scale per tap | assignNextTap, SetTap |
| `examples/05-pan-sweep.lua` | a pan that crosses from one side to the other | assignNextTap, SetTap |
| `examples/06-spread-over-cycles.lua` | distances that spread further with each cycle | assignNextTap, SetTap |
| `examples/07-read-x-and-y.lua` | the knobs X and Y as the arguments of the hook | assignNextTap, SetTap |

Start from the example closest to the task and change it; each was run in the plugin.

## 7. A prompt to start an assistant

Paste this into an assistant started in this folder (or give it the files):

> Read `AGENTS.md`, `API.md`, `constants.lua` and the files in `examples/`. Write a Particklelay script for: (describe the
> sound you want). Use only commands, hooks and constants that exist in `API.md`. Save it as `user-1.lua`, copy it to
> `/data/jaypacks/scripts/particklelay/` on the Dwarf, wait two seconds, read `user-1.log` and fix every problem it names.
> Tell me what each knob does.
