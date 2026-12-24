# Plugin playbook: from idea to device

How a plugin is made here, as phases with an exit check each. It is distilled from the plans in `docs/plans/` (the
step tables and findings of 16 plan files, about 35 sections, from shipahoy to the rotary speaker) and from the rules
that the author's sessions follow (`docs/working-with-claude-code.md`). The commands are in
`docs/working-with-claude-code.md`, `docs/testing.md` and `docs/plugin-json.md`; this page says what to do in which
order and why, and does not repeat them. The Definition of Done is in `CLAUDE.md` and wins over this page.

The phases are target neutral. This repository builds for one target, the MOD Dwarf (an arm64 Linux box that runs
LV2 plugins in mod-host, with a web UI); section 4 names what changes for other targets (a desktop plugin format, a
standalone app, an embedded board, the web). Those other targets are listed from general knowledge and are
not tried here.

```mermaid
flowchart LR
    scope["0 Scope"] --> research["1 Research and targets"] --> plan["2 Plan"] --> dsp["3 DSP blocks and tests"]
    dsp --> explore["4 Explore and charts"] --> pedal["5 Pedal"] --> host["6 Blueprint and host tests"]
    host --> listen["7 Listening build"] --> target["8 Target build, test, perf"] --> docs["9 Docs, snapshot, release"]
    docs --> done["10 Definition of done"] --> loop["11 Listening feedback"]
    loop -. "numbered follow-up step" .-> pedal
```

Phases overlap in practice (Jays Basement built the plugin before the shifter was optimised "so that it can be heard"),
but each has its own exit check, and a step is not reported done before its check passed.

## 1. The phases

### 0. Scope

- Say what the plugin is for (the author's own pedalboard, a special purpose) and what it deliberately does differently
  from the classic form. `docs/effects-coverage.md` holds that comparison per effect; add or change the plugin's row there.
- Decide the shape of the work (section 2): a new plugin around library blocks, a circuit model with measured targets,
  a structure experiment, a scripted engine, a MIDI behaviour, a modular set with control voltages, a shared-core
  refactor, an optimisation, an adapter change that touches every plugin, a measurement tool, a release.
- Exit: one paragraph of purpose and deviation, the shape, and the author's answer to every real decision (a choice of
  behaviour, a protocol, what to leave out), with a recommendation offered as the first option.

### 1. Research and targets (no plugin code)

- Find the sources and rank them: standards, papers and books first, then Wikipedia and university pages, then
  manufacturer pages and personal sites, forums last or never (`docs/references.md`, rules in `CLAUDE.md`). Archive
  links next to anything that can die, links checked when added.
- Turn the sources into numbers a test can check: component values, a datasheet curve traced to a csv, a measured
  response, a decay time, a pitch error. A number nobody can trace is a bug.
- When the numbers are not on paper, measure them: a diagnosis script (Jays Twin overdrive step 1: operating points,
  gains and where each stage distorts, before any plugin code), a recording of the real device (cabinet targets,
  `documentation/Recorder/`), or a loudness fit against recordings (Chronochroma step 7, BS.1770).
- When the platform is the unknown, probe it with a throwaway plugin before designing (Lua scripting step 1: worker,
  queues, cost of Lua, MIDI out and tempo on the Dwarf; the `probe` plugin settled the readback question).
- Mark an unverified fact "to verify" or "assumed" and verify it later; correct a wrong statement in place.
- Exit: a sources table with rows in `docs/references.md`, the targets the later tests will use, and the decisions
  written with the author's name and date.

### 2. Plan

- A plan is a file `.claude/<slug>.md` (gitignored) presented for approval before any edit; when it is accepted it gets a
  section of its own in `docs/roadmap.md` and a row in the status index. A finished plan moves to `docs/plans/<slug>.md`.
- Steps are numbered from 1 in each plan, one reviewable commit each. Typical order: research (no code), blocks with
  tests, explore and charts, pedal, face and docs, device, definition of done, listening.
- The plan lists every document and picture it touches, file by file, found by searching `README.md` and `docs/` for a
  comparable plugin, and has a step that checks them before the work is reported done.
- Exit: approved plan, risks named, verification per step stated.

### 3. DSP blocks in isolation, with unit tests

- Header-only blocks in the matching category of `dsp/`, real-time safe from the start: no allocation, locks, I/O or
  exceptions in the processing; tables and buffers built outside `run()`.
- A block comes from the reference library (AbacDsp) as a port, or is written new. Where a block is general, implement
  and document it in the library first, then port it back (spring reverb steps 1 to 3, `TunedComb`). A port replaces the
  newer-standard parts (C++20 to C++17), keeps its tests, gets a provenance row, and is compiled with the target's
  compiler early (GCC 9.4 rejects code that Apple clang accepts).
- Tests judge what comes out, against theory computed by the same code or against exact values, with the analysis
  blocks of `dsp/Analysis/`. A tolerance is backed by a measured value. A failing test is first suspected to be a wrong
  expectation, then reasoned through; fix the wrong side and say which it was.
- Exit: unit tests green, also under the sanitizer build, header compiles with the target compiler, theory documented in
  the header brief (`docs/DOCSTYLE.md`).

### 4. Explore program and charts

- A folder in `documentation/<Name>/` with an explore program, charts, checked-in PNGs and a README that checks the code
  against theory and shows what it does at the extremes. Numbers quoted in docs come from the program's `summary.txt`;
  look at the rendered PNG before describing it.
- Cost on the build machine per sample, aliasing, subnormals and a long-tail check belong here (a 40 s reverb tail has no
  subnormal sample; a drive's aliasing decided the oversampling question with a measurement).
- Exit: charts regenerated by `dev-scripts/dev-docs-plots.sh <folder>`, rows in `documentation/README.md` and
  `DSP_MODULES_USED.md`.

### 5. The pedal

- `plugins/<name>/<Name>Pedal.h`: one setter per control (port units, smoothing inside, per sample), `reset()`, rest
  state exact, `process()` for the port layout, `midi()` and worker callbacks where needed.
- Ranges and curves: a value widened to a finer range keeps its ends and centre (7 bit, `mpeValueFrom7Bit()`);
  levels calibrated by a measurement (loudness or level at a reference), not by taste alone; randomness only through
  `dsp/Numbers/Random.h`.
- Output must not depend on the host's block size (the generic host test runs several block sizes); changes of structure crossfade instead of
  clicking (a size change fades over 50 ms, a quality switch clears the wet path).
- Exit: pedal unit tests (a chain of blocks against the pedal, presets, jumps without clicks).

### 6. Blueprint, generator and host tests

- JSON blueprint (`docs/plugin-json.md`), name in `JP_PLUGINS`; the generic host tests then run by themselves: every
  control changes the audio or an output, block size and in-place independence, finite output for any value, no
  allocation in `run()`, nothing left after `cleanup()` (the memory probe).
- `tests/host/<Name>_test.cpp` drives the built binary through a minimal LV2 host. Expected values come from a C++
  helper built with the tests (`<name>_expected`), so the theory exists once.
- Exit: `dev-scripts/dev-test.sh` green, `dev-scripts/dev-warnings.sh` 0 warnings in own code, clang-format clean.

### 7. Listening build

- `tools/jp.py build-mac <name> --install`, then the author listens (on the Dwarf, not only in a desktop host). Build
  this early: sound is judged by ear, and most changes of constants come from listening.
- Exit: the author's verdict, written down with its date.

### 8. Target build, device test and performance

- `tools/jp.py build-dwarf <name>` (cross build, export and symbol checks, modgui check), `deploy`, then a device
  test in `tools/device_tests/test_<name>.py` on the shared `devicetest.py`: a graph of siggen, the plugin and the meter,
  expected values from the C++ helper, xruns judged by `devicetest.judge_xruns()`.
- Measure CPU and memory with `tools/jp.py perf <name>`. Performance is statistics only: report a high or regressed
  number, optimise only when the author says so, and then keep the optimisation bit-identical and prove it by comparing
  a recorded output before and after (Eigenghost step 16, the spring tank speedup).
- Exit: device test green (the full run before a commit; while developing `test-device --quick <name>` or single
  steps), `performance.json` and tables updated.

### 9. Documentation, snapshot and release

- `docs/plugins/<name>.md` (how it works, controls, presets, limits, performance), README section, the face snapshot
  (`tools/jp.py snapshot`), the index in `docs/README.md`, `docs/effects-coverage.md`, the directory map in
  `docs/architecture.md` for a new plugin. A blueprint change regenerates the snapshots and searches the docs for every
  statement it touches.
- A public pedal refreshes the download site in the sibling repository; going live only on the author's word.
- Exit: no stale statement, every new source cited, ASCII check, no machine-specific facts in committed files.

### 10. Definition of done

Go through `CLAUDE.md` "Definition of done" item by item in the report and say which items ran and which do not apply.
The report names what was built, the measured numbers, deviations from the plan with reasons, findings for later steps
and what is not committed. Commit only on the author's word.

### 11. Listening feedback

The author's listening produces most later steps. Treat each remark as a numbered follow-up step of the plan:
1. Restate the observation in measurable terms (Reverb 2 much too strong; the combs much quieter than the other modules;
   Cutoff felt slow in the web UI).
2. Find the cause by measuring, not guessing (a delay of the readback was measured on the device before code changed).
3. Fix it, with a test that failed before, and rerun the checks of the earlier phases that the change touches.
4. Bump the version when the sound changes; adjust presets that depended on it; regenerate docs and snapshots.

## 2. Plan shapes seen in this repository

| Shape | Example plans | What is different |
|---|---|---|
| Plugin around library blocks | Jays Chorus, JP LR4, Jays Basement | Short: blocks, plugin, device. Build early so it can be heard |
| Circuit model with measured targets | Jays Twin overdrive, cabinets, Jays Bman | Phase 1 is large and has its own scripts; the fit is checked against the target and the code against the fit |
| Structure experiment | Jays Twin spring reverb, Eigenghost | Compare structures on theory first (echo period, T60, density), choose, then implement; the answer can be "not this structure" |
| Scripted engine | Lua scripting, Ship Ahoy, Dissanova | A core (runtime, sandbox, worker) plus bindings per plugin; the timing depends on the block size and is stated; an API description and examples ship in the bundle |
| MIDI behaviour | Chronochroma MIDI, MIDI Script, Morphexsynth | Adapter support first, timing tests with a rig that cuts blocks at events, CC maps documented, a chord and a controller mode |
| Modular set with control voltages | Rotary speaker | New port kinds in generator, adapter, host and memory probe first; the modular plugins and the combined one are tested against each other |
| Shared-core refactor | Strangers Ghost step 1 | The old output stays bit identical before and after, at several sample rates |
| Optimisation | Eigenghost step 16, tank speedup | A benchmark on the target separates arithmetic from memory; bit-identical or documented as not |
| Cost switch | Jays Twin reverb quality | A cheaper mode (half rate) with its own filters, trim and tests; the switch clears state |
| Adapter change for all plugins | Silence gate | Rule in one place, then every affected plugin re-tested, a hold time per plugin, device runs for all |
| Measurement tooling | Recorder, MIDI SysEx, test plugins | The tool is verified on synthetic signals first; the real chain is checked once with known results |
| Release | Krachpedal site | Deterministic zips, a manifest, a check mode, staging before live |

## 3. Traps found along the way

- **Exact checks wait for the smoother.** A 20 ms smoother snaps to its target after about 0.34 s; exact checks wait 1 s
  (shipahoy step 10).
- **A reverb tank has no click measure in the sample step.** Measure the energy above a cutoff against a deliberate hard
  change; the bound of a crossfade between two signals is the sum of their steps.
- **Do not trust one measurement of a granular or spread signal.** A pitch is the spectral centroid, not the highest bin or
  the zero crossings.
- **Targets in the wrong unit.** Level against a threshold at the current frequency; a peak against a cutoff (the knob sets
  the resonance peak, the pole is computed from it).
- **State at the start.** Smoothers start at the host's values (`reset()` in `activate()` after the first port values);
  denormals under silence (flush to zero in `run()`); a trigger press must open the silence gate of a plugin.
- **A trigger port can lose presses to the host's reset after the run**; read it again at the end of `run()`.
- **Chains that look equal are not.** The three Twin plugins chained at neutral settings must equal the one plugin
  sample for sample; test it, do not argue it.
- **The readback of the device can go silent** after many runs; a reboot recovers it. Check the readback with the
  test-plugin check before blaming the plugin. A check that finds nothing is confirmed once to find something.
- **Xruns during graph changes are not xruns of the plugin.** Nor are those of a recording: allow for
  a counted few, report each with its cause (`devicetest.judge_xruns()`).
- **Scale 7 bit values so that 127 gives 100 % and 64 the centre.**
- **A cross build rejects what the desktop compiler accepts** (GCC 9.4 against Apple clang); compile ports with it early.
- **A shared block changes several plugins.** Rerun the performance and the device tests of all of them.

## 4. Target profiles

The phases hold for every target; these rows change. Only the first column is proven in this repository.

| Question | MOD Dwarf (this repository) | Other targets, to try |
|---|---|---|
| Plugin format and ABI | LV2 bundle, TTL generated from the JSON blueprint, `lv2_descriptor` only, GLIBC 2.27 | Desktop: VST3, AU, CLAP, LV2 through a framework (JUCE, iPlug2, DPF, or the format SDK). Standalone: a program on an audio library (miniaudio, PortAudio, RtAudio). Embedded: a firmware on the board's library (Daisy, Bela, a Raspberry Pi with JACK). Web: WebAssembly in an AudioWorklet. A DSP language such as Faust can generate C++ for several of them |
| Toolchain | C++17, GCC 9.4 in a docker image for the device; clang on the Mac for development | Whatever the target's SDK needs; compile every block with it early, as the first step of a port |
| Develop and listen | Mac build installed into the desktop LV2 folder, a host such as REAPER; the author listens on the Dwarf | Run the same pedal class in a desktop host or a small standalone harness; keep the DSP free of format code |
| Test host | Own minimal LV2 host (`Lv2Host.h`) that loads the binary like mod-host; generic tests for every bundle | A format validator (for LV2 the lint and validate tools, for VST3 and AU their validators), or a harness that loads the plugin binary and drives the ports |
| On the target | Deploy over ssh, test graph through mod-ui's HTTP and websocket, siggen and meter plugins as source and measure | Any test source and recorder you can wire in; measure the audio, not only the parameters |
| CPU and memory | Points of mod-ui's DSP load, per settings, statistics only; a cross-built benchmark in us per 128 frames | Callback time as a share of the buffer period (cycle counters on an MCU), peak memory, xruns; compare within one run |
| Real-time rules | No allocation, locks, I/O or exceptions in `run()`; memory probe proves it | The same rules; on a web target also no allocation in the audio thread of the worklet, on an MCU a fixed memory map |
| Control surface | Face generated for mod-ui (knobs, footswitches), hardware map, MIDI, CV jacks | The framework's parameters, MIDI mappings, a plain control file for a standalone program |
| Release | Zip bundles and a manifest on a static site, installed from the Dwarf's web UI | The format's installer or package, a store, a firmware image |

Steps that do not depend on the target (research, plan, blocks, charts, pedal class, unit tests, listening, the report)
stay as written. Replace section 8 and the format-specific parts of sections 6 and 9 by the answers in the right-hand
column, and write the new target's profile into this table once it has been used.

## 5. Keeping this page current

When a plan introduces a phase, a plan shape or a trap that this page lacks, add it here in the same step. When a
command changes, change it in the document that owns it (`docs/working-with-claude-code.md`, `docs/testing.md`) and
leave this page to point at it. A generic version of this workflow, without the names of this repository, exists as the user-level
skill `audio-plugin-workflow` (outside the repository); when this page gains a phase or a trap, carry it over there.
