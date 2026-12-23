# Writing a Lab script (guide for an AI assistant)

Lab is a test and utility plugin: two audio inputs and outputs, two CV inputs, four CV outputs, MIDI in and out. A Lua
script says how they are connected. This file tells you how to work here. It holds no names, ranges or limits of the
API: those are in `API.md` and `constants.lua` next to it, generated from the plugin, and always right. Read them first.

## 1. What a script is, and what is in this folder

- A script is one Lua 5.4 text file. Its top-level code runs once when it is loaded and **builds a graph**: each node
  command makes a node with a name, `Connect` wires them. The graph then runs on every sample. Lua itself never computes
  samples, so there is no per-sample hook.
- After loading, the plugin calls the hooks the script defines (MIDI, `OnTick`, `OnTimer`). From a hook a script sends
  MIDI and changes node parameters with `Set`. It cannot add nodes or wires.
- Graph inputs: `in1`, `in2` (audio), `cvin1`, `cvin2` (volts), `x`, `y` (the knobs, 0 to 100). Graph outputs: `out1`,
  `out2`, `cv1` to `cv4`. Audio is full scale +-1, a CV is in volts.
- Files here: `API.md`, `constants.lua`, `examples/` (small scripts that run as they are) and the factory scripts
  (`thru.lua`, `voltages.lua`, `tones.lua`, `midi-to-cv.lua`, `cv-to-midi.lua`, `envelope.lua`), which are read only.

## 2. Where a script goes

- On the Dwarf a script is a file `/data/jaypacks/scripts/lab/user-1.lua` up to `user-8.lua`. Reach it with
  `ssh root@192.168.51.1` and `scp -O`; the data partition survives a plugin update.
- Select it with the plugin's Script setting (User 1 to User 8). To change a factory script or an example, copy it to a
  user slot.

## 3. The loop to follow

1. Write the script to a user slot.
2. The plugin checks the file twice a second and reloads it after a save.
3. Read `/data/jaypacks/scripts/lab/user-1.log`: it says whether the load worked, the message of an error (also of the
   graph: an unknown name, two wires into one input, a cycle), the calls that were ignored and what the script wrote with
   `Log(...)`. The output Script status shows the same as a number (1 ok, 3 compile or graph error, 4 runtime error,
   5 over the budget, 6 out of memory).
4. Fix what the log says and save again.

A script that fails to load leaves the previous one running, so always read the log after a save.

## 4. Rules in short

- A node has a name without a dot; a wire goes from a graph input or a node output to a graph output, a node input or a
  node parameter: `Connect("in1", "level")`, `Connect("keys.gate", "cv2")`, `Connect("rate", "osc.freq")`.
- A name alone means the first output (as a source) or the first input (as a destination).
- One wire into each input, output and parameter: to add two signals use `Add`, to scale one `ScaleOffset` or `Map`.
- An input without a wire is silent. A cycle of wires is an error.
- A wire into a parameter acts every 32 samples; `Set` from a hook acts at the next audio block.
- `Point` belongs to a `Timeline` that was made before it, and only at load.
- `Read(slot, source, ...)` puts a measurement on one of the eight outputs Read 1 to Read 8, which a test reads over the
  web interface; each slot once.
- MIDI that comes in goes out only if a hook sends it (`Pass()`). The nodes `NoteCv` and `CcCv` see every message,
  whatever the hooks do.
- Randomness is `math.random`; it gives the same numbers on every run.

## 5. Mistakes seen most

| Log says | Cause and fix |
| --- | --- |
| nothing called 'a' can be a source | A wire from a node that was not made, or a misspelt name. |
| two wires into cv1 | Use `Add` (or another node) to combine signals first. |
| the wires make a cycle through | A node feeds itself through other nodes: break the loop. |
| no node named a yet | `Point` or `Set` before the node command. |
| builds the graph: only while the script loads | A node command or `Connect` inside a hook. |
| attempt to call a nil value (global 'sine') | A misspelt command or hook name. Names are case sensitive. |
| the script sounds like the previous one | It was rejected at load; the log has the reason. |

## 6. The examples

| File | Shows | Uses |
| --- | --- | --- |
| `examples/01-knob-to-voltage.lua` | a knob as a smoothed voltage | Map, Slew, Connect, Read |
| `examples/02-ramp-and-hold.lua` | a sweep that runs once after a restart | Timeline, Point, Connect, Read |
| `examples/03-tremolo.lua` | an oscillator changing the level of the audio | Lfo, ScaleOffset, Multiply, Connect |
| `examples/04-duck-voltage.lua` | the input level as a control voltage | Envelope, ScaleOffset, Clamp, Connect |
| `examples/05-controller-to-voltage.lua` | a MIDI controller on a CV output | CcCv, Connect, Read, OnCC, Pass |
| `examples/06-gate-to-notes.lua` | notes played by voltages | Lfo, Timeline, Point, CvNote, Connect |
| `examples/07-steps-from-the-clock.lua` | a step sequence set from the clock | Constant, Connect, OnTick, Set |

## 7. A prompt to start an assistant

Paste this into an assistant started in this folder (or give it the files):

> Read `AGENTS.md`, `API.md`, `constants.lua` and the files in `examples/`. Write a Lab script for: (describe the
> signals to make, change or measure). Use only commands, hooks and constants that exist in `API.md`. Save it as
> `user-1.lua`, copy it to `/data/jaypacks/scripts/lab/` on the Dwarf, wait two seconds, read `user-1.log` and fix
> every problem it names. Say which outputs carry what.
