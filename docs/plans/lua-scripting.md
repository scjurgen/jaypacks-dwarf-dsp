# Plan: Lua scripting

A finished plan moved out of `docs/roadmap.md`. Its sections keep their names; the state of every plan is in the index of `docs/roadmap.md`.

## Lua scripting

A scripting core shared by plugins, Lua 5.4 scripts as files on the device that users and LLM sessions write and
hot-reload without recompiling, Morphexsynth as the first user and a MIDI effect written in Lua as the second (plan of
2026-10-17, `.claude/done/done-morphexsynth-lua.md`; facts in `docs/outlook-lua.md` and `docs/device.md`). Decisions: scripts are
files (ssh, `scp -O`), the plain Lua C API (no sol2), handlers run in the worker thread, the factory patches become
scripts (the compiled tables stay as test oracle), only Morphexsynth specifics stay in the plugin, the core is in
`scripting/`, the wavetable morph comes last.

| Step | Content | Status |
|---|---|---|
| 1 | Probe on the Dwarf (throwaway plugin): worker, script directory, queue limits, Lua cost, MIDI out, tempo | done |
| 2 | Worker (`work:interface`) and MIDI output in the adapter and generator (`lv2/PedalServices.h`), host harness, probe plugin extended, device check | done |
| 3 | The scripting core (`scripting/`, `third_party/lua/`): runtime with memory limit, sandbox and watchdog, binding table, queues, script host with hot reload, log and status, generated API description (`docs/scripting.md`) | done |
| 4 | Morphexsynth bindings (`plugins/morphexsynth/MorphexScript.h`): the `Set*` commands, constants, hooks, the filter type names | done |
| 5 | The pedal runs scripts; the ten factory patches as scripts, golden test against the compiled tables | done |
| 6 | Dwarf: perf, device test, the user's loop over ssh, documentation | done |
| 7 | Core extensions for timed MIDI: sample time, timed events, clock, timers, stuck-note guard | done |
| 8 | MIDI Script plugin (MIDI in, MIDI out, logic in Lua): bindings, pedal, six scripts and three libraries, unit and host tests, plugin page | done |
| 9 | MIDI Script on the Dwarf: device test (`test_midiscript.py`, 72 checks), perf, latency measured, the user's loop over ssh, documentation | done |
| 10 | Three-slot wavetable morph: `SetWaveMorph`, oscillator and voice, tests, device check and CPU | done |

Measured in step 1 (Dwarf, 2026-10-17, details in `docs/device.md`): mod-host provides the LV2 worker; it wakes within
58 us (idle) and a response reaches the plugin at the next `run()`, one period (2.69 ms mean, 2.97 ms at most under 12
notes of Morphexsynth); the worker is `SCHED_OTHER` at nice -19 and the audio thread `SCHED_FIFO` 75. The worker's rings
are small: jobs of 8 kB are refused and only about 79 responses per period arrive, so bulk data uses the plugin's own
queues. The plugin process can read and write below `/data`, stat takes 30 to 57 us, reading 1.25 kB 77 to 160 us;
mod-ui has no route to upload scripts (fixed user-file types), they come by ssh. Lua 5.4: a new state 0.3 to 0.5 ms,
compiling a 1.25 kB patch script 0.6 to 0.9 ms, a note handler call 1.5 to 1.8 us, 31 million VM instructions per second
(15 million with the watchdog's count hook, so AbacDsp's 2,000,000 instructions are 87 ms), a string-growth bomb stops
at a 1 MB limit after 4 ms. MIDI out reaches another plugin (67 of 67 messages, all 16 channels) and the Dwarf's MIDI
output with the written frame offsets; the board tempo arrives in a control port with the designation
`time:beatsPerMinute` and as `time:Position` atoms on every block while the transport rolls. Not tested: saving state
through the pedalboard, a string parameter's limit, a file picker for a custom type, persistence of `/data` over an OS
update. Consequences for the plan: own queues instead of worker payloads, a watchdog budget of about 100,000
instructions per handler instead of 2,000,000, a command reaches the audio thread one period after the event.

Measured in step 2: the adapter takes the JSON keys `midi-out` and `worker` (the generator writes the output atom port,
`work:schedule` as required feature and `work:interface` as extension data; a plugin with `midi-out` may have no audio
ports and then has `process(n)`). A pedal gets a `MidiOutput&` (messages of 1 to 3 bytes, since MIDI SysEx step 1 also
complete system exclusive messages, at a frame counted from the
start of its `process()` or `midi()` call; the sequence is emptied at every `run()`, frames are raised to the previous
one and lowered to the block, what does not fit is dropped and counted) and a `WorkScheduler&`, and implements `work()`
(host worker thread) and `workResponse()` (audio thread, a later `run()`). 16 new unit tests of the adapter's services
with recording pedals, 10 generator tests, 6 host tests on the probe plugin (MIDI out at every sample for blocks of 1
to 2000, the worker round trip inline and on a thread, a refused job); the host harness works the jobs like mod-host
and checks every MIDI output sequence it reads; the memory probe gives a worker plugin the host's worker and counts
its allocations apart (`workerAllocations`, 0 for the probe, and nothing in `run()`). 706 tests pass, also under ASan
and UBSan; the worker-thread tests pass under ThreadSanitizer (a one-off build, not a preset); no warnings with Apple
clang and none with the device GCC 9.4 (`-Wall -Wextra -Wpedantic -Wshadow -Wconversion`, apart from the vendored atom
macros). On the Dwarf `midi_check.py` passes with two probes in a chain: 16 note ons on 16 channels, 500 messages and
200 note ons one millisecond apart arrive in the second probe, and the first probe's worker works and answers every
note on (16 of 16, 200 of 200); the Morphexsynth device test passes unchanged (no xrun while processing). The probe
costs 8.7 points of mod-ui's DSP load (8.4 before; the figure is mostly mod-ui's readback of its outputs) and 10 kB.
One expectation of mine was wrong: the outputs are written at the end of `run()` and the worker works after it, so
they show the jobs of a block one block later. `worker.h` is vendored from the lv2-1.18.2 archive, the other vendored
headers match it byte for byte.

Measured in step 3: Lua 5.4.8 as released (C, a fixed string-hash seed through a force-included header), `scripting/`
with 59 unit tests (runtime 26, commands and documents 10, queue 3, host 19, independence 1), all passing, also under ASan and UBSan; the queue and host tests under ThreadSanitizer, which flags the queue
when its release store is weakened to relaxed (checked and restored). The device GCC 9.4 compiles the core without
warnings (`-Wall -Wextra -Wpedantic -Wshadow -Wconversion -Wdouble-promotion`). On the Dwarf (a throwaway cross-built
benchmark, not kept): creating a state with the bindings 0.36 ms, loading a 1 kB patch with `OnStart` 0.61 ms, a hook
that calls a command with a table 9.8 us; an endless loop is stopped after 88 ms at the load budget of 2,000,000
instructions (also inside a pcall loop), a tail-call loop after 241 ms for the same count, a hook after 4.6 ms at
100,000 instructions (about 15 million instructions per second with the hook), a 8 MB `string.rep` after 0.12 ms and a
table-growth loop after 6.2 ms at the memory limit. Deviations from the plan: the memory is limited by an allocator
that refuses past the limit, not a fixed arena (the scripts run in the worker thread, so no allocation rule applies);
`BindingTable.h` is `Binding.h`; the host depends on `lv2/PedalServices.h` for the wake-up job. Found by the tests
and fixed: an endless loop in a `__gc` finalizer cannot be stopped because Lua switches hooks off while it runs, so
`setmetatable` refuses such a metatable; the pattern matcher is C code that no instruction count interrupts, so
subject and pattern lengths are bounded; deep recursion ends at the memory limit before Lua's stack limit. Not
done: the tests of "no allocation outside the arena" (not applicable), the cross-build of `jp_scripting` through
CMake (step 4 links it into a plugin; the strict compile of every file was done directly).

Measured in step 4: `plugins/morphexsynth/MorphexScript.h` has the 12 commands of AbacDsp's morphexsynth scripts with
their ranges and defaults (read from `MorphexsynthScriptEngine.h`) plus `SetVolume`, the six tables of constants with
AbacDsp's numbers (a test lists all 43 from its `constants.lua`), the hooks `OnStart`, `OnNoteOn`, `OnNoteOff`, `OnCC`,
`OnProgramChange`, `OnPitchBend` (channels from 0, the bend centred on 0, as there), `MorphCommand` (a plain 230-byte value:
the part and its new settings), `MorphEvent`, `applyCommand()` (a command into a `MorphPatch`) and `sameSettings()`
(patch equality without the name, which a test shows sees a change in every field). 13 unit tests, also under ASan and
UBSan, no warnings with the device GCC 9.4. The script of "Cutting Lead" as AbacDsp has it (with `SetVolume(-4)` for
the level that was a field of its file) ends in exactly the compiled `c_factoryPatches[3]`; the other nine follow in
step 5. Deviations: `SetVolume` is new (the patch level lives in the script, not in a file field); the filter type
is looked up in our table of mixes: AbacDsp's short names LP1 to LP4, HP1 to HP4, BP2, BP4, AP1 to AP4 and Notch are
aliases of rows of it, every row can also be named exactly, any other name (e.g. AbacDsp's "HP2 + Notch A") is rejected
with a line in the log and the API description lists the names; `SetCtrlSlot` depth is limited to -100 to 100 (AbacDsp
has no limit); hooks for aftertouch and poly pressure are not offered (decision 3).

Measured in step 5 (Mac; the device is step 6): `plugins/morphexsynth/` runs scripts. The ten factory patches are the files
`scripts/<name>.lua` (extracted from AbacDsp's JSON, `SetVolume` added), run once in `setSampleRate()` and kept as `MorphPatch` values: the
Patch port copies one at once in the audio thread. A user script (Script port 1 to 8, `user-<n>.lua` in
`$JP_SCRIPT_DIR/morphexsynth`, `~/Library/Application Support/jaypacks/scripts/morphexsynth` or
`/data/jaypacks/scripts/morphexsynth`) lives in a `ScriptHost`: loaded in the worker (or at once in `reset()`, which is
not real-time), reloaded when the file changes (checked twice a second), its hooks fed with the MIDI the zone lets through and only for the
hooks it defines. What the top level and `OnStart` call is taken over as one patch from a blank one (the host's
`readyGeneration()` says it is all queued), so a script's sound does not depend on what played before; later commands are
applied one by one. **Golden test:** all ten scripts give exactly the compiled patches (a mutation of one value fails
it); the compiled table moved to `tests/unit/Plugins/MorphexsynthFactoryPatches.h` as the oracle and left the plugin.
A user script that is a copy of a factory script sounds bit for bit like the factory patch (24000 samples, two
notes). 22 new pedal and host tests (take-over, release of the notes, a broken script keeps the sound, hot reload by
the next check, hooks acting after the worker ran and waking it only when defined, zone gating, `SetMpeZone` from a
script, the Patch port waiting, twelve held notes under a reload, the bundle's contents, the worker thread); the host
got `deselect()`, `wantsHook()`, `readyGeneration()`, `peekCommand()`, serialised `work()` and folder creation for the
log; 802 tests pass, also under ASan and UBSan, the script, queue and worker-thread tests under ThreadSanitizer.
Adapter: `setBundlePath(const char*)` (optional on a pedal) gives the bundle folder before `setSampleRate()`. The plugin
costs 508 kB of binary (Lua inside). Changes to the plugin: version 0.1.1, JSON `worker`, port `Script` and output
`Script status`; the bundle has `scripts/` with the ten factory scripts, `API.md` and `constants.lua` (written by
`plugins/morphexsynth/ScriptDoc.cpp` from the binding table, built with the Mac bundle; `jp.py build-dwarf` builds that
target too and assembles the device bundle from it). Deviations: factory patches are values, not live scripts (instant
and independent of the worker thread; a hook in a factory script would not run: copy it to a user slot); the
first note after a reload can sound with the previous hook settings for 3 to 5 ms (the hook runs in the worker).

Measured in step 6 (Dwarf, 2026-10-17): the Morphexsynth device test passes all 143 checks (the 122 of before and the
script checks): level and frequency against the Mac within the old tolerances (Retro Poly A3 -26.024 dB on the device
against -26.023 dB on the Mac), the bundle on the device has the ten factory scripts, `API.md` and `constants.lua`, the
status output is 1 with the Patch menu and with a user script, a user script written over ssh to `user-8.lua`
sounds as it says (-6 dB script 4.7 dB under the factory Retro Poly, and +12.000 dB after the file is edited to +6 dB and
reloaded within 1.2 s), a file with a syntax error gives status 3 and the log `state: compile error ... user-8:2:`
while the sound stays, a fixed file loads again, a hook (`OnNoteOn` turning the patch down by 34 dB) acts (-58.7 dB), a
removed file gives status 2, Script = 0 brings the Patch menu back at the same level (within 0.3 dB). The test
saves and restores a `user-8.lua` that was there. No xruns while processing; the first run had one, at the moment a USB
MIDI device was removed from the Dwarf (`remove_hw_port` in the same second). `perf`: idle 7.1 points of mod-ui's DSP load
(7.0 before), one note 10.9, four 17.9, twelve 38.5 to 42.0 depending on the patch (39.6 for Retro Poly, 40.6 before); the plugin
allocates 2467 kB (2345 kB before: the script host, ten patch values, the Lua state of the factory run is freed) and the binary is
496 kB with Lua. The expected-values program of the device test had been silent without the factory script folder (the
device test found it: -234 dB expected against the sound it heard); it now sets the folder. `tools/jp.py push-script
<plugin> <name> <file>` copies a script to `/data/jaypacks/scripts/<plugin>/<name>.lua` (ASCII only, names checked) and
`script-log` prints the log the plugin wrote next to it. The user's loop is described in `docs/scripting.md` and
tried by the test with ssh only. Not tested: `/data` over a MOD OS update or a reboot (the data partition is separate).

Measured in step 7 (Mac, units only; no plugin uses the pieces yet): 45 new unit tests (847 in all), clean under ASan and
UBSan and, for the host and the chain test, under ThreadSanitizer; the new headers compile with the device GCC 9.4
(`-Wall -Wextra -Wpedantic -Wshadow -Wconversion -Werror`). The chain test (a simulated plugin with the clock, the host
with its worker and the scheduler) shows an arpeggio from `OnTick` on exactly the samples start + 6000 i (note on) and
+3000 (note off) for blocks of 16, 64, 128, 513, 1024 and 4096 with a lookahead of two blocks plus 256 samples, no late
message; a repeating timer set in `OnTransportStart` fires on start + 480 k for blocks of 32 to 4096. Checked by
mutation: commands scheduled at "now" instead of the event's time fail the exact-sample tests, no panic on a new
generation fails the reload test, and not dropping the commands of a script that failed leaves two notes hanging (the
chain test found that one; the rule is in `docs/scripting.md`). Found on the way: `repeat` is a Lua keyword, so a field
of that name is a syntax error in a script; `checkBindings()` now rejects such names in every plugin's tables. Not
measured: the real round trip on the Dwarf (step 9 with the MIDI Script plugin; the probe gave one block plus up to 1.3
ms jitter); the constant latency of the plugin is chosen there.

Measured in step 8 (Mac only): `plugins/midiscript/` is a MIDI processor (MIDI in and out, no audio ports, worker, 6 control
inputs, 4 control outputs), 889 tests in all (42 new in the unit tests and the host tests), clean under ASan, UBSan and (the
worker thread test) TSan, and the device GCC 9.4 builds the bundle (`jp.py build-dwarf midiscript`) without a warning.
The pedal drives the core as `docs/scripting.md` describes it; every shipped script is checked against an exact list of
messages with their samples (the arpeggio lands on 2 L + 6000 i for blocks of 16 to 1024 frames, the passthrough returns
every message of a 16-channel stream byte for byte one latency later, the quantiser moves all 128 notes, the note offs
follow), and mutations (no latency, commands at "now", no panic on a new script, a failed script still applied) fail the
tests. For this plugin the generator got a `designation` key (`time:beatsPerMinute`, `time:speed`), the host harness runs a
plugin without audio output and compares the MIDI output across block sizes for every plugin that has one (the
generic test uses blocks up to 256 for midiscript: its default latency of 12 ms covers two blocks of 256 frames, a block
of 4096 makes messages late, as documented), and `scripting/ScriptDirectory.h` took over the user folder from Morphexsynth.
The Dwarf is step 9 below.

Measured in step 9 (Dwarf, 2026-10-18, MOD OS 1.13.5.3315, 128 frames at 48 kHz): `tools/jp.py test-device midiscript` (72
checks) cables the board's MIDI input to midiscript and its MIDI output to the probe, plays MIDI like a USB controller and
reads the probe's counters over the websocket while the sender runs, so every message has the time at which the host
reported it. Passthrough: 16 note ons and offs on 16 channels, a burst of 500 messages 1 ms apart and 200 note pairs all
arrive, nothing late, nothing dropped. **The round trip of the worker:** with 200 note ons and 200 offs 4 ms apart the
messages that came late were 400 of 400 at a latency of 0 ms, 13 to 19 at 2 ms and none at 4, 6, 8 and 12 ms, so the
default of 12 ms has three times the margin (one block is 2.7 ms). The arpeggiator on the board's tempo (`transport-bpm`
120, 90 and 60 over the websocket; mod-host fills the port with the designation `time:beatsPerMinute`): the pitches go
60, 64, 67 round and round without a miss, the mean time between steps is 125.2, 166.2 and 249.9 ms against 125, 166.7 and
250 (the host reports in steps of about 12 ms, which averages out over 25 to 48 steps), every note on has its note off,
late 0, dropped 0, sounding 0 afterwards. Sync = Transport: no message while the transport is stopped, 49 in 2.5 s of
rolling (`transport-rolling 1`; the port with the designation `time:speed` follows it), none in the 2 s after it
stopped. User scripts written over ssh: loaded, an edited file reloaded within 1.2 s with its three sounding notes ended
(3 note offs), a broken file gives status 3 and the log names `user-8:<line>:` while the previous script keeps playing, a
panic sends the note offs and All Notes Off on 16 channels (19 messages for 3 notes), a hook that fails gives status 4,
ends the note that was on and the call says nothing, a removed file gives status 2. `perf` (probe-less graph, 3 cycles):
idle 0.6 points of mod-ui's DSP load, the arpeggiator with 3 or 8 keys held 3.4 and 3.3 (a script with `OnTick` wakes the
worker for every tick: 48 a second at 120 BPM), Chord Player 0.9, Scale Quantiser 0.5, Octave Doubler 0.9; the plugin
allocates 50 kB, the binary is 363 kB, no xruns in the windows. Xruns: a steady arpeggio of 90 s gave none three times
(arpeggio, passthrough and an empty graph alike), but 2 of 5 full runs of the device test had one xrun at a time when the
sender and a steady arpeggio ran, and 3 runs had none; they were not tied to a step the log could name, so they are
not attributed to the plugin yet (the test names the step of any xrun). While finding the test's own mistakes the core got
`ScriptHost::hookFailures()`: a failed hook is now a panic and the script goes on, a file that does not load changes
nothing (the first version silenced the script whenever `state()` was not Ok, which also silenced it while a broken
file was waiting to be fixed; the device test found it).

Measured in step 10 (Mac, then the Dwarf 2026-10-18): `WaveTableOscillator` has three slots (`setWaveset()`, slot 0 is
`setWave()`) and a position `setMorph()` in 0 to 1 that moves in 10 ms per sample; `MorphexsynthVoice::setWaveMorph()`,
`WaveMorphPatch` (second, third, position; a field of `MorphPatch` of its own, so `SetOscillator` does not undo it) and the
command `SetWaveMorph` (`API.md` follows from the binding table). 905 tests (14 new: 10 oscillator, 1 voice, 2 script, 2
pedal), clean under ASan and UBSan; mutations (no finish of a move at the note start, the two weights swapped, noise by
weight ignored) fail the tests. Position 0 is bit identical to an oscillator that never morphs (also in the voice and in
the pedal, with the factory patches: the compiled-patch oracle is unchanged), a slot position reads that slot alone through the
same loop, the linear mix of two slots is exact to 2e-6, the inharmonic power of morphs of saw, square and shark fin from 55
Hz to 11 kHz is at most -64.3 dB (plain: -67.2 dB), the pitch is unchanged to 0.02 cent, a sweep has no step larger than that
of the plain waves. A note starts in the configured position: the move that `loadPatch` begins while the voices are silent
is finished at the trigger (without that a note started 10 ms into a move; found by the pedal test). Device test
(`test_morphexsynth.py`, 151 checks): the level of morph 0 equals the plain saw (-24.74 dB) and morph 1 to a triangle equals the
plain triangle (-24.16 dB); 8 notes of 3 oscillators cost 41.7 points of DSP load plain, 42.2 with the morph on a slot, 46.3
with all 24 oscillators crossfading. Morphexsynth `perf` before and after: A/B with the morph paths compiled out gave the same
figures (12 notes of Retro Poly 44.5 and 44.5 points, Section Brass 47.5 and 47.5), so the morph costs nothing while it is not
used; the figures of this day are about 4 points above those of 2026-10-17 (idle 7.2 against 7.0, 12 notes of Retro Poly 44.9
against 40.6) with the same code in the unmorphed path, so the device itself has drifted. The chord phase of the CPU step of
the device test (12 notes of Retro Poly with the meter in the graph, 63 % DSP load) gave xruns in two runs (outside the window
that the test judges, which showed none in this run); the test names the step of any xrun.
