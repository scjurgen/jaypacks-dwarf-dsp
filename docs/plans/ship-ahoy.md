# Plan: Ship Ahoy scripting

A finished plan moved out of `docs/roadmap.md`. Its sections keep their names; the state of every plan is in the index of `docs/roadmap.md`.

## Ship Ahoy scripting

Lua control of the Ship Ahoy filter frequency (plan of 2026-10-22): sequenced targets with
glide from a script (`OnTimer`, `SetTimer`, tempo clock of the scripting core), continuous OU modulation added to the
base trajectory, and monophonic YIN pitch detection that feeds an `OnNewPitch` hook and a five-note memory. One
filter, the host stays at 48 kHz, nothing of Ship Ahoy was in production (no golden master, no migration). Decisions
taken with the plan: the script owns the frequency while one is selected (until the script-driven rework below: then the knobs of the hopper were removed and the first factory script became the classic sound); global commands with a field table and numeric hooks; `SetCutoff` was refused inside `OnNewPitch` (allowed since the script-driven rework); a
clock lead like MIDI Script's (a setting at first, a derived value since the fixed-lead plan below); where YIN runs is decided by a benchmark on the Dwarf. Timing (step 2, the author's
model): steps per second = tempo / 60 x steps per beat x speed ratio, with the Tempo knob (BPM, no designation: mod-ui drives a designated port from the board's tempo, which overrode the
knob on the Dwarf) in free run or the board's tempo (port Board tempo) with Sync = Transport, one
global Step setting from 8/1 to 1/64 and a script's `SpeedRatio` (0.1 to 10); the knob generator hopped on the same steps (until the rework below).
A failing hook or a reload holds the frequency; `SetCutoff` glides default to 5 % of the step.

| Step | Content | Status |
|---|---|---|
| 1 | `dsp/Generators/CutoffTrajectory.h` (linear glide, retarget from the current value, exact endpoint) with tests; the knob generator of the pedal runs on it | done |
| 2 | Scripting on Ship Ahoy: `ShipAhoyEngine` (the DSP, hops and script mode) and `ShipAhoyPedal` (clock, steps, worker, ports), `ShipAhoyScript.h` (`OnStep`, `SetCutoff`, `SpeedRatio`), Tempo/Step/Sync/Script ports, 96 ticks per quarter and a tempo clock from 1 to 3000 BPM, factory scripts (sequence, random hold, alternating), tests, device test, perf on the Dwarf | done |
| 3 | Continuous modulation: additive OU (`setModDepth`, `setModRate`, ports Drift depth and Drift rate, charts in `documentation/ShipAhoy/`) | done |
| 4 | `dsp/Analysis/YinPitchDetector.h` (YIN port, optional decimation), `PitchNoteTracker.h`, `frequencyToNote()`, tests, `documentation/YinPitch/` with the benchmark on the Dwarf; decision D2: the detector runs on the audio thread, decimated by 4, hop 50 Hz | done |
| 5 | Played notes into scripts: the pedal runs the detector and the tracker while the script defines `OnNewPitch`/`OnPitchEnd`, `notes.lua`, factory scripts `follow`, `answer`, `echo`, preset "Follows playing", the Script port gets three entries (the user slots move from 4 to 7), device check with siggen as the player | done |
| 6 | Workflows and docs: editor `apis/shipahoy/api.json` regenerated (pitch hooks, `notes` library), editor tests, `API.md` checked in the built bundle, plugin page, README | done |

Measured in step 2: 957 unit and host tests (the plugin's steps land on the same samples for blocks of 1, 7, 16, 128,
256 and 4096, glides of 0.25, 0.5 and 1 of the step end on the target at the predicted sample, `SpeedRatio` 0.5, 2 and 10
change the step interval to 6000, 1500 and 300 samples at 240 BPM, 60 BPM at 1/8 steps at 2 Hz), clean under ASan and
UBSan, no warnings, GCC 9.4 build; the hop positions read from the audio match a reference engine driven on the clock
instants within 1e-4; a user script holding A5 matches the knobs at 880 Hz within 1e-3 through the binary; on the Dwarf a
user script written over ssh gives status 1, sounds like the knobs within 0.2 dB, a broken edit keeps it (status 3), a
removed file gives status 2. CPU on the Dwarf (points of mod-ui's DSP load, 3 cycles, rerun 2026-10-22 on the final code): 1.6, 4.2 and 1.8 for the defaults and
the presets Slow drift and Toggle trill, against 0.8, 3.0 and 1.0 measured the same day with the 0.1.0 code (the clock, the
step events and the script host cost about 0.5 to 0.7 points; the first version of `process()` copied the due events into
an array and measured 2.0, 4.3 and 1.9); Jays Twin, which did not change, read 1.7 to 2.2 that day after 0.5 to 0.7 in
its own table, so the device's baseline moves from day to day and only same-day figures compare. The plugin allocates
52 kB when created (script host, queues) instead of 0.6 kB and the binary is 367 kB (Lua) instead of 18 kB; nothing is
allocated while it runs.

Measured in step 3: 969 unit and host tests green (depth 0 gives the same output whatever the rate; depth 3 at 5 Hz over
60 s measures standard deviation 3.08 semitones; the autocorrelation at the lag 1 / (2 pi fc) is 0.400, 0.384 and 0.351 for
0.5, 2 and 8 Hz against 0.368; blocks of 1 to 4096 give the same output; the plugin matches the engine within 1e-3),
clean under ASan, no warnings, GCC 9.4 build. CPU on the Dwarf (3 cycles, 2026-10-22): 1.8, 4.7 and 2.0 for the defaults
and the presets Slow drift (now with drift 1.5 semitones at 0.5 Hz) and Toggle trill, against 1.6, 4.2 and 1.8 before the
step: the drift costs about 0.5 points while it runs and nothing at depth 0 (a first version that advanced it per sample
even at depth 0 read 2.6, 5.2 and 2.7). Device test (after a mod-ui restart: it had stopped sending output values, so every meter measurement failed): all checks
pass, including the new drift check (a 1.5 kHz sine on the slope of a lowpass: depth 6 at 5 Hz moves the level by 1 dB,
depth 12 at 20 Hz stays finite, depth 0 gives the fixed filter's level back exactly).

Measured in step 4: 1004 unit tests (the detector and the tracker as listed in `documentation/YinPitch/README.md`; the
tracker checked by mutation of six rules). A sine over 80 Hz to 1 kHz is read within 0.34 cent at full rate, 1.4 cent
decimated by 2 and 5.85 cent decimated by 4 (987 Hz; the plan's budget was 5 cent, it holds up to about 950 Hz); a step of
pitch is complete in the readings 40 ms after the step and a note 80 ms after it; a vibrato of +-30 cent reads as -29.0 to
+29.4 cent. Findings against the source: its cumulative sum started with a constant that made quiet noise look periodic
(fixed), the window of its gate and of its difference function differed (one window now, stamped with its centre), the lag of
the lowest frequency lay outside the range (fixed), and broadband noise of +-0.5 on a sine of amplitude 1 made 76 % of the
full rate readings wrong while decimation by 4 had none (the lowpass removes the noise). On the Dwarf the detector as
published costs 1.8 ms per block of 128 frames on average and 14 ms in the block with a reading (the period is 2.67 ms); with
linear indexing and early exit 144 us and 1.3 ms; decimated by 2 45 us and 0.5 ms; decimated by 4 19 us (0.7 % of the period)
and 0.14 ms (5 %) at a hop rate of 50 Hz, which meets the criteria (worst block at most 10 %, mean at most 1 point). Time
slicing was built, measured and removed (not needed).

Measured in step 5: 1015 unit and host tests green (a phrase of two notes, B3 and F4, reaches `OnNewPitch` as 59.0015 and
65.0377 and about 80 ms after the onsets (a first measurement through a timer: 92 and 72 ms with the 11 ms of timer and
latency in it), `OnPitchEnd` 60 to 70 ms after the sound stops, white noise of amplitude 0.5 and silence give no note,
`SetCutoff` inside the hooks is refused with a warning and the refusal ends with the hook, also after a hook that fails,
the detector runs only while a pitch hook is defined, the output is the same for blocks of 16, 128 and 512, `notes.lua`
is checked inside Lua, `follow`, `answer` and `echo` follow the notes as an oracle computed in the test says; the refusal
flag, its reset and the "listen only with a hook" switch were checked by mutation), clean under ASan, no warnings, GCC 9.4
build. Finding on the way: resetting the detector when a script was taken over, after the first block's samples had gone
in, made the reading instants depend on the block size (the first test of block independence failed); the reset is now
at the start of the block, before its samples. On the Dwarf (3 cycles, 2026-10-22): 1.6, 4.6 and 2.0 for the defaults and
the presets Slow drift and Toggle trill, 4.0 for the new preset "Follows playing" (white noise in, the detector's worst
case: no early exit); the same preset with the script `sequence`, which has no pitch hook, read 3.5 against 1.7 for the
defaults the same day (a script glides the filter 70 % of the time, the knob mode retunes only at hops), so the detector,
the tracker and the note memory cost about 1 point, consistent with the 0.7 of the benchmark. The plugin allocates 62 kB
(52 kB before: the detector's buffers) and nothing while it runs. Device test: all checks pass, including siggen playing
an A5 and then an A4 into a script that sends the filter to the note (within 0.03 dB of the knobs at the same
frequency). Deviations from the plan: the hook lives in `ShipAhoyScript.h`, not in a `scripting/PitchHook.h` (one plugin
uses it; extract when a second does), the end of a note is a separate hook `OnPitchEnd(note)` instead of `note = 0`, no
`scales.lua` copy (the scripts need only pitch classes), and no new chart: the detector and the tracker are charted in
`documentation/YinPitch/`, the wiring adds no algorithm.

Measured in step 6: `lua-editor/apis/shipahoy/api.json` was out of date (no pitch hooks, no library) and is regenerated:
eight hooks, the `notes` library with its twelve members, the four new scripts in `sources`. The bundle's `API.md`
already carried both pitch hooks, the five fields and the refusal rule, so no doc string changed and no C++ with it.
Editor tests: 274 (a new file test for the hooks and the library, a completion test, the factory scripts check
clean, the factory script count is 26). No code changed in step 6; the device test and perf were rerun as the closing
check of the rework. Settled by judgement, to be corrected after hands-on use and a live performance: the tracker
thresholds stay constants, the lowest note stays 80 Hz, no editor lint for commands inside the pitch hooks.

### Ship Ahoy: fixed clock lead

The Latency port is removed (plan of 2026-10-23). It was the round trip of the worker, which depends on the block size
only, not a taste setting. The lead of the clock is now `c_leadBlocks` (2) times the largest block the pedal has been
called with since the activation (`ShipAhoyPedal::noteBlock`; `setExpectedBlock` is a floor for tests and hosts that
know their block size). Finding on the way: the pitch hooks could not command the filter then, so the first idea of the
plan (commands answering played notes without the lead) had nothing to act on; it was done in the script-driven rework
below, where a command of `OnNewPitch`, `OnPitchEnd` or `OnControl` is applied at the first block boundary after it
arrives, without the lead.

| Step | Content | Status |
|---|---|---|
| 1 | Port removed; lead derived from the largest block; tests (lead follows the block, nothing late for blocks of 16 to 1024, late counted with a slow worker, steps at their samples for blocks of 1 to 4096 with a fixed lead); generic block-size test skips shipahoy; docs | done |
| 2 | Dwarf: build, device test (new check: nothing late, nothing dropped after a script ran), perf; the snapshot did not change | done |

Measured in step 2 (2026-10-23): 1017 unit and host tests green (ASan green for the Ship Ahoy tests), no warnings, GCC 9.4
build; on the Dwarf (128 frames, lead 256 samples = 5.3 ms) a script runs with `Late` 0 and `Dropped` 0; a lead of one
block was not measured (the factor 2 stays until a reason to try less). CPU (3 cycles): 2.0, 5.0, 2.1 and 4.5 for the
defaults and the presets Slow drift, Toggle trill and Follows playing, against 1.6, 4.6, 2.0 and 4.0 of the day before:
the change removed a port and one comparison per block, so the difference is the device's baseline moving (only same-day
figures compare), not measured against the old code. The first device run after a deploy once read 5.08 points added
against the limit of 5; two reruns read 3.1 and 3.3.

### Ship Ahoy: script driven

OpenSpec change `ship-ahoy-script-driven` (2026-10-23, `openspec/changes/ship-ahoy-script-driven/`). Ship Ahoy had
sixteen controls and a script selector with a "None" entry: a patch and a script both claimed to define the sound. Now
the script is the engine and the face has five knobs (Mix, Tempo, Script, X, Y, three over two); X and Y have no
meaning of their own, each script says in its header what they do (`-- X:`, `-- Y:`; the table in
`docs/plugins/shipahoy.md` is generated from them). Ports removed: Glide up/down, Random, Resonance, Frequency, Range,
Type, Drift depth/rate (Latency went before). The built-in hopper became the first factory script `hop.lua` (X glide,
Y resonance, defaults 5 and 85 reproduce the old default); random types, "Slow drift" and "Toggle trill" became scripts
(`slow-drift.lua` brown, `toggle-trill.lua` toggle; violet and gauss are not shipped). New script commands
`SetResonance`, `SetFilterType` (with the `FilterType` constants), `SetDrift`; no glide setter, because `SetCutoff` has
its own `glide` and a script knows the direction of its hop. Scripts read X and Y with `GetX()`, `GetY()` and are told
by `OnControl(x, y)`. The scripting core got value getters for this (`GetterSpec`, `ScriptHost::setValue`), usable by
every plugin (MorphExSynth later). Commands of the hooks of external events (`OnNewPitch`, `OnPitchEnd`, `OnControl`)
and of a script's load are applied at the first block boundary after they arrive, without the clock lead; the pitch
hooks no longer refuse commands. Version 0.3.0; saved pedalboards and presets of 0.2.x may load with defaults. The
engine lost the hop, the range, the random types and the knob mode; the hopper survives as the reference
implementation `tests/unit/ShipAhoyClockedEngine.h` for the charts of `documentation/ShipAhoy/` and the tests of the
algorithms. The move was checked once against the old engine path: 20 hops, the same frequencies within 0.2 %.

Measured (2026-10-23): 1026 unit and host tests green, ASan green for the Ship Ahoy and scripting tests, no warnings; the
device test passes (new checks: every factory script, X and Y, GetX and OnControl, commands of a hook applied at once, a
script that holds A5 against one that steps to it, nothing late and nothing dropped). CPU on the Dwarf (3 cycles): 1.7,
4.4, 2.0 and 4.0 points for the defaults and the presets Slow drift, Toggle trill and Follows playing, against 2.0, 5.0,
2.1 and 4.5 of 0.2.0 (the Lua hop replaced the C++ hop, and the engine lost its knob smoothers; the device baseline also
moves from day to day). Memory 71 kB against 62 kB: the first script now always runs, so its Lua state (about 9 kB) exists
from the creation of the plugin; nothing is allocated in `run()`, nothing is left after `cleanup()`.

| Step | Content | Status |
|---|---|---|
| 1 | Interface settled against the code (design.md), port list and presets in `shipahoy.json`, version 0.3.0 | done |
| 2 | Core: value getters in the scripting layer; Ship Ahoy: setters, `GetX`, `GetY`, `OnControl`, immediate external commands | done |
| 3 | `hop.lua`, `slow-drift.lua`, `toggle-trill.lua`; hopper, knob mode and old ports removed; engine and pedal tests, host tests | done |
| 4 | X and Y lines in the headers, generated table (`tools/script_headers.py`) and its test | done |
| 5 | Documentation, snapshot, README, charts | done |
| 6 | Device: build-dwarf (GCC 9.4), test-device, perf done; the author listens to the presets | open |
