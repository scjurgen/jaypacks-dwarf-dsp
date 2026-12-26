# Testing

Test layers, as far as they exist here:

| Layer | Where | What | Run |
|---|---|---|---|
| L0 | `tests/unit/*_test.cpp` | DSP blocks, analysis blocks, pedals, the LV2 adapter's services, the scripting core (GoogleTest, one `unit_tests` executable) | `dev-scripts/dev-test.sh` |
| L1 | `tests/host/*_test.cpp` | The built `.so` through a minimal LV2 host (`Lv2Host.h`): generic tests for every bundle, integration tests per plugin, the test plugins wired together | `dev-scripts/dev-test.sh` |
| Python | `generator/test_jpgen.py`, `generator/test_graphics.py`, `tools/test_*.py`, `tests/host/modgui_check.py`, `documentation/Recorder/test_*.py` | Generator and face layout; images (sizes, no clipping, fixed lighting, contrast of hand, value arc, rim edge, footswitch symbols and text for every `COLORS` entry); device client parsing; modgui of every bundle; the recorder without hardware | `dev-scripts/dev-test.sh` (ctest `generator.*`, `tools.unittest`, `host.modgui`, `documentation.recorder`) |
| L2 | (not done) | The L1 harness inside the arm64 container against the Dwarf binary | `docs/plans/bootstrap.md`, optional |
| L3 | `tools/device_tests/` | On the Dwarf: test plugins measure in the graph, read over the mod-ui websocket | `tools/jp.py test-device` (three levels) |

The whole Mac suite: `dev-scripts/dev-test.sh` (191 tests at step 10), the same under
ASan/UBSan with the `mac-asan` preset, and `dev-scripts/dev-warnings.sh` for 0 warnings. A
filter: `dev-scripts/dev-test.sh "MeterPedal|host\\.Probe"`.

## L0: unit tests

- Every `tests/unit/*_test.cpp` is picked up by a glob; test names are `<Suite>.<Test>`.
- `tests/unit/TestHelpers.h` has `c_pi`, `toDb()`, `toneAmplitude()` (Hann single-bin DFT),
  a steady-state sine gain measurement, and on a radix-2 FFT: `highBandEnergyDb()` (clicks:
  energy above a cutoff) and `spectralCentroid()` (the pitch of a granular shifter, whose
  carrier is spread over the grain rate); theory functions live with the blocks (e.g.
  `onePoleLowpassResponse()`, `poleMixingResponse()`).
- Test against theory or exact values, with tolerances that say what they allow; prefer the
  analysis blocks of `dsp/Analysis/` for measurements (`ToneFit`, `TransferBand`,
  `ZeroCrossingFrequency`, `SignalStats`).
- Every ported algorithm brings its unit tests (CLAUDE.md).

## L1: host tests

`Lv2Host.h` reads the bundle's TTL like a host (the Turtle subset the generator writes),
loads the binary with `dlopen`, connects every port and runs `process()` /
`processChannels()` in host blocks; `output(symbol)` reads control outputs. It provides `urid:map` and the
worker like mod-host (a job is worked after the `run()` that scheduled it, its answer reaches `work_response()` at
the start of the next one; `startWorkerThread()` works the jobs on a thread of their own, `refuseJobs()` makes the
host refuse them), feeds a MIDI input (`sendMidi()`, and `sendSysex()` for events of any bytes) and collects the
events of a MIDI output (`takeMidiOut()`, system exclusive messages longer than 3 bytes with `takeSysexOut()`), which
it checks in every block: a sequence of the right type, events of 1 to 3 bytes or complete system exclusive messages
(F0 ... F7), frames in order and inside the block. It finds every
`jaypacks-*.lv2` in `<build>/lv2/`. CV ports are buffers like audio ports there: the CV inputs are further inputs after
the audio inputs (the generic tests feed them the same noise), the CV outputs further outputs. ctest lists the host tests when it runs
(`DISCOVERY_MODE PRE_TEST`), so a newly added bundle gets its generic tests without a change
to `host_tests` itself.

**Generic tests** (`GenericPlugin_test.cpp`) run for every bundle without plugin code:

| Test | Requirement |
|---|---|
| `ManifestTtlAndBinaryAgree` | URI, binary name, port indices 0..n-1, defaults in range, one plugin per binary |
| `ControlOutputsStayInTheirRange` | Every control output finite and inside its port range, before and during processing |
| `SilenceAndNoiseGiveFiniteOutputAtEverySampleRate` | 44.1, 48, 96 kHz: finite output, peak below 100 |
| `EveryControlAtItsMinimumAndMaximumStaysFinite` | Each control alone and all together at the extremes |
| `EveryControlReachesThePlugin` | The extreme farther from the default changes the audio or a control output (a plugin with a MIDI input gets a note on channel 1, a pitch bend and a note on channel 3 first) |
| `OutOfRangeAndNanControlsAreHarmless` | -1e9, 1e9, NaN on every control |
| `OutputDoesNotDependOnTheBlockSize` | Blocks of 1, 7, 16, 128, 4096 give identical audio and control outputs (skipped for shipahoy and particklelay: a script answer is applied at a block boundary) |
| `MidiEventsActAtTheirSampleWhateverTheBlockSize` | Plugins with a MIDI input: channel voice messages of every kind on all channels at random sample positions give identical audio and control outputs for blocks of 1, 7, 16, 128, 4096 (skipped without MIDI input) |
| `InPlaceProcessingEqualsSeparateBuffers` | Shared input/output buffer (skipped without audio input) |
| `ActivateClearsTheState` | Silence in, silence out after `activate()` (skipped without audio input) |
| `CpuTimePerBlockIsSmall` | Below 10 % of the real-time budget on the Mac (prints the figure; skipped in sanitizer builds, which run many times slower) |

So a new control must change something audible or reportable, and a new plugin must be
deterministic for a fixed seed. A plugin with a MIDI input is driven in the host by
`Instance::sendMidi(sample, status, data1, data2, size)` (queued for the next `process()`,
delivered in the block that contains the sample, at its frame; the host provides `urid:map`).
The adapter's handling of events (cuts at the frames, events outside the block, short and
long messages, a missing `urid:map`) is tested without a binary in
`tests/unit/Lv2/Lv2AdapterMidi_test.cpp` with a recording pedal, its MIDI output (frames and order, offsets from
the start of a call, raising and clamping, a full buffer, bad sizes, no connected port, a plugin without audio ports)
and its worker (the required feature, the extension data, scheduling and refusal, `work()` and the answer) in
`tests/unit/Lv2/Lv2AdapterServices_test.cpp`; the probe plugin shows both through a binary
(`tests/host/Probe_test.cpp`, also on a worker thread; run under ThreadSanitizer once). The generic tests do not
play notes yet: an instrument's "every control reaches the plugin" check needs a held note,
which the first MIDI instrument adds.

**Per-plugin tests** go into `tests/host/<Name>_test.cpp`. They judge only what comes out
of the binary (audio and control outputs) and use the same analysis blocks as the meter.
Patterns used in `ShipAhoy_test.cpp`:

- set ports, then `reactivate()`, so smoothers start at the values;
- measure a filter as a transfer function from noise (`TransferBand`, 16384-sample blocks)
  against the theory;
- read hidden state from the audio (hop positions from the amplitude of a probe tone) and
  compare with a plain pedal object running alongside with the same seed;
- print the measured numbers (`std::cout << "[ tag      ] ..."`), so a run documents itself.

Patterns added in `Eigenghost_test.cpp` (a reverb, stereo out; the harness returns the
first output):

- the TTL defaults against the pedal's `c_default*` constants;
- decay time from the energy decay curve of an impulse response (Schroeder backward
  integration, least squares between -5 and -35 dB);
- clicks as energy above 5 kHz on a 237 Hz sine (`highBandEnergyDb()`), with a deliberate
  step as the control that shows the check can fail; for a ringing tank the largest sample
  step is no measure, but for dry/wet gain jumps it is (as for shipahoy's mix);
- intervals in the tail as tone levels (`toneAmplitude()`) with and without pitch shifting.

`TestPlugins_test.cpp` wires siggen, shipahoy and meter like the device board and uses the
meter's measure protocol; a device test can be developed there first.

**Silence gate** (`SilenceGate_test.cpp`, `SilenceGateRig.h`): every gateable plugin is built a second time from its
generated port table (`<build>/gen/<plugin>/ports.h`) with a hold time the test sets, tag 0 with hold 0 as the
reference. The shipped bundle against the reference through burst, silence (3 to 30 s) and burst, at the defaults, all
controls at their lowest, all at their highest and a worst case; the difference must stay 50 dB below the output peak
(or under 4 times the -80 dBFS threshold). `AHoldThatIsTooShortIsAudible` shows the test has teeth (Jays Bman at 0.1 s,
Chronochroma at 0.1 s). `DISABLED_ReportHoldSweep` (run with `--gtest_also_run_disabled_tests`) prints the difference
against the hold for choosing a hold time. Plugins with a free-running modulation have it pinned to 0 for the test.
Unit tests: `tests/unit/Analysis/SilenceGate_test.cpp` (the detector), `tests/unit/Lv2/Lv2AdapterSilence_test.cpp` (the
adapter with a doubling pedal: hold, bypass copy, sample-exact wake, in place, output keeps it open, the pedal's
`silenceTail()` wins), the `silenceTail()` tests of Jays Bman, Eigenghost, Chronochroma and Jays Copycat (Strangers Ghost shares Eigenghost's), and
`MorphexsynthEffects.TheSilenceGateIsTransparentAfterALongSilence`.

## L3: device tests

See `docs/test-plugins.md` for the plugins, the readback path and the protocol, and
`docs/device.md` for access. `tools/jp.py test-device shipahoy` deploys siggen, meter and
shipahoy and runs `tools/device_tests/test_shipahoy.py`: 284 checks at step 10. The
expected filter responses come from the C++ program `shipahoy_expected` of the test build,
so the theory exists once. `tools/jp.py test-device eigenghost` does the same for the
reverb with two meters (left against the input, right against left); its expected wet
levels come from `eigenghost_expected`, which runs the pedal itself. `test_strangersghost.py` checks the aux input of the
second reverb (never dry, the level at each entry point against `strangersghost_expected`).

### Three levels

| Level | Command | What it checks | When |
|---|---|---|---|
| quick | `tools/jp.py test-device --quick [name...]` | smoke test of the named plugins, or of all | while developing; all of them after a change to shared code |
| plugin | `tools/jp.py test-device <name>` | the plugin's own test | before a commit of a change to that plugin |
| full | `tools/jp.py test-device --all` | every device test | now and then: before a release, after a change to `dsp/`, `lv2/` or `generator/`, after a MOD OS update |

`--quick` installs siggen, meter and the plugins and runs `tools/device_tests/smoke.py`, 6 to 10 s per plugin (all 30
in 254 s on 2026-12-23). Per plugin: it loads; white noise on every audio input (a held note for an instrument) gives
at least one output that is not silent; no non-finite or denormal samples at the defaults and with every control at its
maximum; bypassed, the first output is the input bit for bit; no xruns while it processes; no problem lines in the jack2
journal. A plugin without audio outputs is only loaded and checked for xruns and the journal. It does not say whether a
plugin sounds right: no comparison with the Mac, no knob jumps, no addressing.

`--all` builds (with `--build`) and installs once, runs every `test_*.py`, `test_plugins_check.py` first, goes on after
a failure and ends with a table of results and times; each test's output is also in `build-dwarf/scratch/all_<name>.log`.

**The status page.** Every level writes `build-dwarf/scratch/test_status.html` (`tools/test_status.py`;
`--open` opens it in the default browser). It is a local file that reads its data again every 2 s; Bootstrap comes
from jsDelivr, so without a network it is unstyled. It shows whether the Dwarf may be touched, the finish time, the
tests with their steps, checks, failed lines and tracebacks, and the CPU readings. The finish time is worked out again
at every step: the rest of the running step, the test's remaining steps and the later tests, each with the median of
its last three measured durations (a test that never ran: the median of the others, marked "guess"). Durations and
readings are kept in `build-dwarf/scratch/test_history.json`, local to the machine (the CPU baselines are not, see
below). Ctrl-C or a kill writes STOPPED,
and so does the page when the run has been silent for 20 s. The scripts print what the page reads: `<prefix>: <step>
...` when a step starts, every check as it happens, and CPU through `Check.cpu()`.

A performance run (`tools/jp.py perf`, `--open`) writes the same page, one entry per plugin with the steps `start`,
one per measurement cycle and `wrap up`. It has no checks. `tools/device_tests/perf.py` knows what it will wait for,
so the finish time is there before anything was measured (marked "guess"); measured durations replace the plan. Its
output is in `build-dwarf/scratch/perf.log`.

**CPU readings** never fail a test. Their baselines are in `tools/device_tests/cpu_baselines.json`, one figure in
points per reading, and part of the repository: the Dwarf's hardware does not change. They are measured the same way
as the readings (unlike the figures of `tools/jp.py perf`). A run never changes one, it only adds the baseline of a
reading that has none (seen in `git diff`); after a MOD OS update or a change to a plugin that moves its figure, edit
the number. **After an optimisation session, reset the baselines of the plugins involved** (every reading of theirs,
graph readings included) to a reading taken after it, and drop the older readings of those keys from the history file.
A reading more than 30 % and more than 1 point above its baseline is marked on the page; "highest seen" is over the
readings kept on this machine.

**Which part of a device test to run.** While developing, a test with steps runs only the named ones:
the tests on the `twinsplit.py` bench and `test_morphexsynth.py` take `--steps`. A partial run on the bench adds the
plugin without the CPU comparison. `test_morphexsynth.py` runs only the steps named with `--steps` (comma separated; `tools/jp.py test-device morphexsynth
--steps zone,envelope`), in the order of the full run. The steps are `cpu`, `silence`, `tones`, `zone`, `envelope`,
`steal`, `extremes`, `patches`, `scripts` and `morph`; the xrun and journal checks and the board for playing are always part of
the run, and a partial run says so at its end. The synth under test also plays on the audio outputs, so that a dropout can
be heard (`--mute` stops that; `extremes` gets loud; a gap where a step replaces the instance is no dropout).

| What changed | Steps |
|---|---|
| A sound (a Lua script) | none: the script's log and listening |
| MIDI handling | `zone`, and the step with the check of the new behaviour (CC 2 is in `tones`) |
| The voice pool, voice stealing | `steal` and `tones` |
| Voice or oscillator code | `tones`, and `morph` if the wavetable morph changed (only `tones` compares the sound with the Mac's) |
| The Attack and Release knobs, factory patches | `envelope` (it tests the two knobs on Warm Bass, not a sound of your own) |
| Script handling | `scripts` |

`tools/jp.py test-device dissanova` runs `tools/device_tests/test_dissanova.py` (162 checks): the lines of a sine times a
carrier of every family, the knobs of the first script, the played-note scripts and the gate are compared with the Mac's
`dissanova_expected` (the engine measured with the meter's blocks: the RMS and the level of the fitted sine at each line),
the CPU is reported and not judged. A carrier that follows a detected pitch is measured with the meter's bands (2.9 Hz wide),
not with a fitted sine, whose 0.5 Hz resolution over a 2 s window would miss a line a few tenths of a hertz off.

`tools/jp.py test-device jayscomp` runs `tools/device_tests/test_jayscomp.py` (about 3.5 minutes, on the `twinsplit.py`
bench with siggen on both inputs): bypass and Blend 0 give the input bit for bit; In, Side Chain, Out and both CV outputs
are recorded with `jack_capture` and the pedal on the Mac (`jayscomp_expected`) makes the outputs again from the
recorded inputs; a second siggen on Side Chain ducks the input; the reported gain reduction against the CV; what the CVs
do in bypass; another siggen's level mapped to the Envelope CV; knob jumps, extremes, addressing. One xrun per
recording is allowed for, as `jack_capture` causes them with or without the plugin (`docs/device.md`).

`tools/jp.py test-device jaysvca` and `test-device jayswah` (about 3 minutes each; they also deploy lab) run on
the `cvbench.py` bench: a lab with its Voltages script gives the control voltage, steady or as a ramp, `jack_capture`
records inputs, CV and outputs, and the pedal on the Mac (`jaysvca_expected`, `jayswah_expected`) makes the outputs again. jaysvca: bypass
and no cable exact, render, -3 dB per volt at the defaults, jumps, extremes, addressing (steps `exact`, `render`,
`duck`, `jumps`, `extremes`, `addressing`). jayswah: bypass exact, render of every filter type, a controller assigned to
Sweep by MIDI learn and played with `modui.midi_send`, jumps, extremes, addressing (steps
`exact`, `render`, `cc`, `jumps`, `extremes`, `addressing`). `tools/jp.py test-device lab` runs `test_lab.py` (about 3 minutes): the thru bit
for bit, the CV outputs sample by sample, CV and MIDI from one lab instance to the next, a CV output into an audio input, the tones, a user script
written over ssh, CPU per script (steps `exact`, `cv`, `cvin`, `midi`, `envelope`, `tones`, `user`, `extremes`, `load`,
`addressing`). A filter's float smoothers stop just short of their targets from whichever side they
came, so device and Mac agree only to about -65 dB at low cutoffs: the wah's limit is -55 dB. A frequency knob that
jumps across the test tone makes the output louder than at any steady setting: jump ranges stay to one side of it.

`tools/jp.py test-device jaysorgan` runs `tools/device_tests/test_jaysorgan.py`: level and pitch of the organ against the same
pedal on the Mac (`jaysorgan_expected`), with notes in the three areas and with the factory scripts at rest, the percussion's
peak, pressure, Y and slides with MPE, user scripts with reload and a broken file, every control and script at its extremes
(steps `cpu`, `silence`, `tones`, `percussion`, `mpe`, `scripts`, `extremes`).

`tools/jp.py test-device particklelay` runs `tools/device_tests/test_particklelay.py` (142 checks, about 4 minutes, on the
`twinsplit.py` bench with Out L and Out R each on a meter): Wet 0 gives the input bit for bit; every factory script plays;
identical particles of a user script add coherently, so the level follows 10 log10 of the taps (0.01 dB from the
expectation at 1, 4, 16 and 64 taps) and a particle panned left leaves Out R silent; a noise burst comes back after a particle
of 5 s to the sample after five seconds of silent input (a recording from Out L, so the silence gate holds); a user script,
a broken file (status 3, the old script keeps playing) and a removed file (status 2); Dry, Wet, Low pass and High pass
jumping every 50 ms; every control at its ends; the CPU at 16 and 64 taps and with Chaos reported, not judged. Steps: `exact`,
`scripts`, `taps`, `arrival`, `user`, `jumps`, `extremes`, `load`, `addressing`.

The three plugins of the Jays Twin split share their device test's steps in `tools/device_tests/twinsplit.py` (a
bench of siggen, the plugin and one meter per output; bypass and exact settings, band gains and sine levels against the
plugin's `<name>_expected`, knob jumps, extremes, addressing; `--steps` and `--mute` as above). `test_jaystwincab.py`
ends with the step `stereo`: Jays TwinPreamp into two Jays SpringTanks into Jays TwinCab, against
`jaystwincab_expected --chain`, with the CPU of the whole graph; it needs the other two installed (their own device
tests deploy them) and leaves the stereo graph loaded for playing, the Dwarf's input 1 into TwinPreamp. SpringTank's
bench has one input and two outputs: Out on `meter` and the left audio output, Wet on `meterR` and the right one;
its exact settings are checked on Out only.

The voice pitch shifters (`test_jaysbasement.py`, `test_khansvoice.py`, `test_jaystetrachoir.py`) run on the same
bench with the steps of `tools/device_tests/voiceshift.py` (bypass; each voice's pitch and level by the meter's tone
fit; levels against `<name>_expected`; knob jumps, extremes, addressing). Jays Tetrachoir's pitch step checks the
intervals of the scale, and its `hold` step a note outside it.

`test_jayschorus.py` runs on the same bench (exact at Depth 0, levels against `jayschorus_expected` at Speed 10, where
the level window holds whole periods of the LFO); its step `mono` unplugs the right input to tell the Input settings
apart.

`test_jayscopycat.py` runs on the same bench (Return unpatched; levels against `jayscopycat_expected`, steps `exact`,
`levels`, `hold`, `switches`, `bars`, `loopfx`, `jumps`, `extremes`, `addressing`). `switches` leaves noise playing and
expects the repeats to stay bit for bit with Echo In off (Feedback 100) and, on a held loop, with Feed In off. `hold`
and `bars` record the left output and Send with `jack_capture` (`rotor.py`): a held 1:1 loop of noise must repeat bit
for bit over 18 passes, an Analog one lose more than 6 dB, and the period of the repeats at Sync Bars is the half bar of
the board's beats per bar (`transport-bpb`, `transport-bpm`) to the sample; `loopfx` finds the period with Parallel and
the Return unpatched equal to Time, and with a cable from Send to Return in Serial the extra latency (one JACK period).
Bypass is checked on the left output only (Out R carries the Return). The jumps allow a step of 1.5 times the largest
steady one instead of 1.3, because a loop moves the amplitude itself between the steady states at the ends of Feedback
and Diffusion.

`test_jplr4.py` runs on the same bench (levels against `jplr4_expected`; its step `sum` wires High into the low meter as
well, so that the flat sum, the inversion and the delays show on the device).

The rotor plugins share `tools/device_tests/rotor.py`, which records JACK ports, audio and CV alike, on the device with
`jack_capture`. `test_rotorhorn.py` and `test_rotordrum.py` rebuild the outputs on the Mac from the recorded input and
phase CV (`rotor_expected`, the pedal itself; step `render`, with `rotormotor` at fast on the CV input), then check the
unplugged CV input, Level off, knob jumps, extremes and addressing; the render cases include the horn's Angle Filter and
Reflections and the drum's Doppler (the expected program takes them as `angleFilter=`, `reflections=`, `doppler=`).
`test_rotormotor.py` measures the recorded CV outputs: rates, the ramp from slow to fast (step `ramp`, and again with
Ramp Curve 1, step `curve`), the aligned stop, extremes, addressing.

`test_rotary.py` (the combined plugin) runs on the twin bench too, but cannot rebuild the outputs on the Mac, as the
rotors start when Speed changes: its step `turning` records the output with `jack_capture` and counts the turns of the
level swing (a 4 kHz tone for the horn, 100 Hz for the drum) at Fast, and checks that it stands still at Stop. The
sample-exact check against the modular chain is the unit test `RotaryPedal_test.cpp`. The jumps leave out the
crossover (its coefficients jump) and the rotor settings.

`tools/device_tests/midi_check.py` checks the MIDI path with the probe plugin (below,
`docs/test-plugins.md`: MIDI on the device); `tools/device_tests/sysex_check.py` measures how SysEx travels through it
(needs the MIDI interface on the Mac and `python-rtmidi`; its test message has Python tests in
`tools/test_sysex_test_message.py`, tied to the C++ ones by the same golden bytes). `tools/jp.py test-device siggen` runs
`tools/device_tests/test_siggen.py` (siggen 0.2.0's SysEx status and restart command, read by the probe; the probe has
to be installed: `tools/jp.py deploy probe`).

`tools/jp.py perf` measures the CPU of every plugin on the device (`docs/device.md`) and takes
the memory from the memory probes (below); `tools/performance.py memory` refreshes only the
memory; `tools/test_performance.py` checks that the tables in the docs match the JSON files.

### Long run

`tools/jp.py soak` measures the CPU of every plugin and counts xruns by their cause, about 6 h, unattended
(`tools/device_tests/soak.py`). It runs as a process of its own under `caffeinate`, so the Mac does not sleep and the
run goes on when the terminal or session that started it ends. A new run builds and installs every plugin first.

- `tools/jp.py soak` starts a run, or resumes the unfinished one; `--open` shows its status page.
- `tools/jp.py soak --stop` interrupts: the unit that is running is dropped, the graph is emptied, the process ends.
- `tools/jp.py soak --status` shows the units finished and left, the xruns counted and the finish time.
- `tools/jp.py soak --new` drops an unfinished run and starts over.

| Units | What happens | All |
|---|---|---|
| background, start | siggen and meter only, nothing touched, 6 times 5 min | 30 min |
| causes | one action 100 times with nothing else changing: a plugin added and removed, a cable plugged and unplugged, a `jack_capture` recording, a control change | 25 min |
| performance | `perf.py` per plugin: writes `performance.json` and the tables | 2 h |
| still | each plugin alone for 5 min at its most expensive setting, outputs connected, nothing changes | 2.8 h |
| background, end | as at the start, to show a drift | 30 min |

A finished unit has its result on disk and is never run again. The report `report.md`, rewritten after every unit,
and the results, the log and the status page are in `build-dwarf/scratch/soak/<date-time>/`. A device that stops
answering is rebooted once and the unit repeated. Close the Dwarf's web page before the run (it changes the CPU
figure) and keep other deploys and device tests off the Dwarf while it runs: nothing locks the device. For a trial,
`tools/device_tests/soak.py new --plugins <names> --seconds 20 --units 1 --repeats 3 --cycles 1` makes a short run
that writes no `performance.json`; `tools/jp.py soak` then runs it (the plugins must be installed).

## Memory

Every plugin has a memory probe, `build-tests/memprobe/jaypacks-<name>-memprobe`: its own
`lv2/PluginEntry.cpp` and generated `ports.h` (the code of the `.so`) linked with
`tests/host/MemoryProbe.cpp`, which replaces the global `operator new` and `operator delete`
in that executable and counts what passes through them. It instantiates the plugin at
48 kHz, activates it, runs 2 s of noise in blocks of 128 (defaults, every control at its
minimum, at its maximum, defaults), cleans up, and prints the bytes live after
`instantiate()` and `activate()` (the plugin's memory; a plugin with a MIDI input gets `urid:map`
and a note on and a note off in every block, one with a transport input a rolling position, and one with samples is
given its bundle folder), the peak, the allocations during
`run()` and what `cleanup()` left. A plugin with a MIDI output gets a buffer for it, a plugin with a worker
the host's worker (jobs in fixed storage, worked after the `run()` that scheduled them, their allocations counted
apart as `workerAllocations`, since allocating there is allowed). ctest runs every probe as `host.memory.<name>` with
`--check`, which fails on any allocation in `run()` or anything left after `cleanup()` (a
scratch plugin that allocates in `process()` made it fail: 748 allocations, one per block).
The figure is the requested bytes (the allocator adds its own overhead); `malloc` called
directly is not counted (the plugins do not call it). The device runs the same code at the
same rate, so the figure holds for the Dwarf, where it cannot be measured
(`docs/device.md`).

## Thresholds in use

| Check | Threshold | Why |
|---|---|---|
| Filter shape, Mac (step 8) | 0.2 dB, coherence > 0.98, where theory > -40 dB | measured 0.077 dB |
| Filter shape, device | 0.3 dB, coherence > 0.98 | measured 0.10 to 0.15 dB with 8 s windows |
| Zipper (mix jumps) | largest sample step within 1.1 times max(dry, wet) | measured equal to dry |
| Exact equality (mix -100, bypass) | difference at the -240 dB floor, after 1 s settle | the 20 ms smoothers snap after about 0.34 s |
| CPU on the device | none: reported; marked on the status page above 1.3 times and 1 point over the baseline | the figure moves from day to day (the author's rule: statistics only) |
| xruns on the device (`devicetest.judge_xruns()`) | none while nothing changes; one per recording, one per test for plugins added or removed and MIDI sent by the test | reported with their time and cause; rates in `docs/device.md` |
| CPU on the Mac | below 10 % of real time per plugin | shipahoy 0.1 %, meter 0.17 % |

## Adding tests

- A DSP block: `tests/unit/<Category>/<Block>_test.cpp`, the category as in `dsp/`.
- A plugin: nothing to register for the generic tests; plugin behaviour in
  `tests/host/<Name>_test.cpp`; a device test as `tools/device_tests/test_<name>.py` built on
  `devicetest.py`, run with `tools/jp.py test-device <name>`.
- Python (standard library `unittest`): `tools/test_*.py` are picked up by ctest
  `tools.unittest`; the generator tests are registered per file in `plugins/CMakeLists.txt`
  (`generator.unittest` runs `test_jpgen.py`, `generator.graphics` runs `test_graphics.py`),
  so a new generator test file needs an `add_test` there. `documentation.recorder` runs
  `documentation/Recorder/test_*.py` with the venv's Python (numpy), like `generator.graphics`.
