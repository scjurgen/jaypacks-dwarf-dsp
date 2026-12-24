# lab: a scripted test and utility plugin for audio, CV and MIDI

`plugins/lab/` (`jp::LabPedal`), bundle `jaypacks-lab.lv2`, URI
`https://github.com/scjurgen/jaypacks-dwarf-dsp/plugins/lab`, display name "JP Lab". Two audio inputs and outputs, two
CV inputs, four CV outputs, MIDI in and out. A Lua script wires them up: it makes, changes and measures audio, control
voltages and MIDI. Device tests use it as their voltage source and as a reader of CV and MIDI, so a Dwarf needs no
third party plugin for them.

![lab pedal face in mod-ui](images/lab.png)

**Status:** 0.1.0 alpha. Mac tests pass, device test passes (`tools/jp.py test-device lab`), performance measured on
the Dwarf.

## How it works

```mermaid
flowchart LR
    file["script (.lua)"] -- "once, in the worker thread" --> description["nodes and wires"] --> compile["compile"]
    compile -- "handed to the audio thread" --> graph["graph, every sample"]
    in([audio, CV, MIDI, X, Y]) --> graph --> out([audio, CV, MIDI, Read 1 to 8])
    hooks["hooks: MIDI, OnTick, OnTimer"] -- "Set(), MIDI" --> graph
```

- **The script builds, C++ runs.** Every node command in the script's top level makes a node, `Connect` wires them.
  The graph is compiled in the worker thread (`dsp/Graph/`, [1]) and taken over at the start of a block; the old one is
  freed by the worker. Lua never computes samples.
- **Mistakes keep the old graph.** A script with a Lua error, an unknown name, two wires into one input or a cycle is
  rejected: the previous one keeps running, Script status shows 3 (graph) or 4 (Lua), the log file says why.
- **Timing.** The graph runs sample by sample; MIDI reaches it at its exact sample and leaves it at its exact sample. A
  wire into a node parameter acts every 32 samples (counted from activation or the last Restart), so the output does
  not depend on the block size. What a hook sends leaves Latency ms after the event that caused it; `Set()` from a hook
  acts at the next block.
- **Repeatable.** A new value of Restart starts timelines, oscillators, noise and readings again. Noise and
  `math.random` give the same numbers on every machine.
- **Swaps** happen at a block boundary, without a crossfade: a crossfade would raise a steady voltage.

Voltages are in volts (ports -10 to 10 V), audio is full scale ±1. Charts of the graph's sources, shapers and the
controller scale are in `documentation/Lab/`.

## Controls

| Control | Range | Default | Notes |
|---|---|---|---|
| Script | Thru, Voltages, Tones, MIDI to CV, CV to MIDI, Envelope, User 1 to 8 | Thru | On the pedal face |
| X, Y | 0 to 100 | 50 | On the pedal face; the graph inputs `x` and `y`, and `GetX()`, `GetY()` |
| Restart | 0 to 16777215 | 0 | A new value starts the graph again |
| Tempo | 20 to 300 bpm | 120 | Filled by the host with the board's tempo; for `OnTick` and timers |
| Latency | 0 to 50 ms | 12 | For MIDI that hooks send; a block longer than this makes messages late |

Outputs: Script status (1 ok, 2 file missing, 3 compile or graph error, 4 runtime error, 5 over the budget, 6 out of
memory), Restart id (the Restart value the graph was last started with), Read 1 to Read 8 (what the script's `Read`
measures). No presets.

## The plugin's scripts

| Script | What it does | Reads |
|---|---|---|
| Thru | audio to audio, CV In 1 and 2 to CV 1 and 2, X and Y as 0 to 10 V on CV 3 and 4, MIDI passed on | level of In 1 and In 2, CV In 1 and 2 |
| Voltages | X and Y as 0 to 10 V on CV 1 and 2, a 4 s ramp 0 to 10 V on CV 3, a 0.5 Hz sine 0 to 10 V on CV 4 | the four outputs |
| Tones | a sine on Out 1 (X: 50 Hz to 5 kHz), noise on Out 2 (Y: -60 to 0 dB), X in volts on CV 1 | level of both |
| MIDI to CV | newest note: pitch (1 V per octave, 0 V at middle C), gate, velocity on CV 1 to 3; mod wheel on CV 4 | the four outputs |
| CV to MIDI | CV In 1 as controller 1; CV In 1 as pitch and CV In 2 as gate as notes on channel 2 | - |
| Envelope | the level of In 1 on CV 1 (Y: voltage of a full scale signal) and a gate on CV 2; X: release | level and gate |

All but Tones pass the audio through.

## Own scripts

On the Dwarf a script is `/data/jaypacks/scripts/lab/user-1.lua` to `user-8.lua` (on a Mac
`~/Library/Application Support/jaypacks/scripts/lab/`), reloaded when the file changes; `user-1.log` beside it says
what happened. The bundle's `scripts/` folder has `API.md` (every node, command, hook and limit, generated from the
plugin), `constants.lua`, `AGENTS.md` (a guide for an AI assistant) and `examples/`. The user's loop is that of
`docs/scripting.md`.

```lua
-- the level of In 1 ducks: CV 1 goes up to 10 V with the playing
Envelope("level", { attack = 5, release = 200 })
ScaleOffset("volts", { scale = 20 })
Clamp("limit", { min = 0, max = 10 })
Connect("in1", "level")
Connect("level", "volts")
Connect("volts", "limit")
Connect("limit", "cv1")
Connect("in1", "out1")
```

## In the graph on the Dwarf

- **A CV output can feed an audio input** (1 V is full scale).
- **Bypass:** mod-host does not run a bypassed plugin. The audio passes through, and the CV outputs keep what they
  last held (measured with steady voltages).
- **An unconnected CV input** reads 0 V.

## Performance on the Dwarf

<!-- perf:begin -->
| Settings | CPU (points of mod-ui's DSP load) | Range over the cycles |
|---|---|---|
| defaults | 4.2 | 4.0 to 4.3 |
| Voltages | 5.2 | 5.1 to 5.4 |
| Tones | 6.0 | 5.9 to 6.3 |
| MIDI to CV | 3.2 | 3.1 to 3.3 |
| CV to MIDI | 2.8 | 2.6 to 2.8 |
| Envelope | 4.8 | 4.8 to 5.0 |
| silent input, defaults | 3.2 | 3.2 to 3.3 |

Memory: the plugin allocates 64 kB when it is created (at 48 kHz, peak 64 kB, nothing while it runs; counted by its memory probe on 2026-12-24); the binary is 527 kB. Xruns while processing: 0.

Measured 2026-12-24 with tools/jp.py perf: plugin 0.1.0, commit f7c248c+changes, MOD OS v1.13.5.3315, jackd 48000 Hz, 128 frames; input siggen white noise at -12 dBFS; median of 3 cycles of 6 s with and without the plugin.
<!-- perf:end -->

## Tests

`tests/unit/Graph/` (compiler and every node against exact values), `tests/unit/Plugins/LabScript_test.cpp` (the
command table against the node types), `tests/unit/Plugins/LabPedal_test.cpp` (every script and example, block size,
rejected scripts, hooks), `tests/host/Lab_test.cpp` (through the binary: ports, shipped files, CV, tempo) and the
generic host tests. On the device `tools/jp.py test-device lab`: bit exact thru, the ramp and the sine of the CV
outputs sample by sample, CV and MIDI from instance to instance, a user script over ssh, CPU per script.

## Sources

1. AbacDsp, `src/includes/Graph/` (commit a2f275e): the graph core this one is a smaller C++17 rewrite of,
   https://github.com/scjurgen/AbacDsp.

Full source list: `docs/references.md`, section 2.
