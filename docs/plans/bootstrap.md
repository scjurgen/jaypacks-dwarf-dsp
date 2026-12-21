# Plan: the first sixteen steps (shipahoy, eigenghost, the test plugins)

The step list this project was created with (2026-10-14), moved out of `docs/roadmap.md`. One step was one reviewable commit. Later plans number their steps from 1 and have their own file in `docs/plans/`.

## Status of the steps

| Step | Content | Status |
|---|---|---|
| 1 | Skeleton, licence, CMake, dev-scripts, references, roadmap | done |
| 2 | DSP for shipahoy plus unit tests | done |
| 3 | The shipahoy pedal | done |
| 4 | Algorithm documentation (charts and analysis) | done |
| 5 | LV2 adapter, generator, Mac build, host tests | done |
| 6 | Graphics and modgui | done |
| 7 | Docker, Dwarf build, deploy | done |
| 8 | Mac integration test for shipahoy (knobs and switches) | done |
| 9 | Test plugins (signal generator, meter; own mini-plan first) | done |
| 10 | Device integration test for shipahoy | done |
| 11 | Documentation completed | done |
| 12 | Refinement: docs state current facts (decision log removed, private and local references moved to the gitignored `local-info/`), `dsp/` and `tests/unit/` in AbacDsp categories, performance on the Dwarf per plugin (`tools/jp.py perf`), techniques per plugin, snapshot of shipahoy, REAPER, GenAI and Lua outlook docs, `dev-scripts/README.md` | done |
| 13 | modgui redesign: milky casing, generated knob and footswitch, sans-serif text (Inter), knob layouts for 1 to 6 controls, casing width by control count, brand "Krachpedal", colours at saturation 1 and lightness 0.4, contrast checks; design tool `documentation/Graphics/` | done |
| 14 | Eigenghost DSP: FDN tank (order 16, 0.5 s lines, crossfaded size changes), 6-stage Schroeder diffuser, block pitch shifter, one-pole highpass, Walsh-Hadamard, primes and bulge, with unit tests | done |
| 15 | Eigenghost pedal (mono in, stereo out), JSON, host tests, charts in `documentation/Eigenghost/` | done |
| 16 | Eigenghost: Dwarf build, tank optimisation, performance, device test, plugin page, snapshot (listening in Reaper by the author open) | done |

## Target layout

```
jaypacks-dwarf-dsp/
  CLAUDE.md                 project rules for LLM sessions, points to the
                            reference docs (read first)
  README.md                 entry point: what, quick start, layout, the loop
  LICENSE                   MIT (code), exclusions noted at the end
  ARTWORK-LICENSE.txt       reserved terms for the pedal artwork
  BRANDING.md               reserved brand identifiers
  CMakeLists.txt            one project: dsp tests, host tests, plugins, docs
  CMakePresets.json         mac-debug, mac-release, mac-asan
  .clang-format             Allman, 4 spaces, 120 columns
  .gitignore                build-*/, scratch/, explore/, __pycache__/, .venv/,
                            documentation/**/generated/
  dsp/                      header-only DSP blocks, C++17, namespace jp
  plugins/<name>/           <name>.json (description) + <Name>Pedal.h
  lv2/Lv2Adapter.h          the one LV2 wrapper
  third_party/lv2/          vendored LV2 headers (ISC), from tests/lv2
  generator/                jpgen.py (JSON -> ports.h, TTL, modgui, presets),
                            graphics.py and style.py (face, knob filmstrip,
                            footswitch, screenshot, thumbnail),
                            templates/, assets/ (jack images, Inter font)
  tests/unit/               GoogleTest DSP + pedal tests (FetchContent, pinned)
  tests/host/               Mac host harness: dlopen the .so, generic property
                            tests + per-plugin integration tests
  tools/jp.py               generate, build-mac, build-dwarf, deploy, test-device
  tools/modui.py            device client (from dwarf_poc.py)
  tools/device_tests/       on-device tests per plugin
  docker/Dockerfile         moddwarf-new image
  dev-scripts/              dev-configure/build/test/warnings/explore/docs-plots
  docs/                     prose: references, roadmap, architecture,
                            building, testing, device, caveats, plugins/
  documentation/            algorithm charts and analysis (AbacDsp style)
```

## Steps

### Step 1: clone, skeleton, references

| File | Change |
|---|---|
| (clone) | `git clone https://github.com/scjurgen/jaypacks-dwarf-dsp` |
| `CLAUDE.md` | Project rules: C++17, ASCII, style sources, generated files location, commit rules (pointer to the global ones), "update docs with every change". Section "Read first": `docs/references.md`, `docs/roadmap.md`. Rule: before analysing old code, look up the section map in `docs/references.md`; when porting, add a provenance row. |
| `docs/references.md` | AbacDsp at `17dfc3b` (where to look, candidates for later ports), external references (mod-ui, mod-host, LV2, pole mixing), provenance table of ported files. |
| `docs/decisions.md` | Dated decision log (removed on 2026-10-15: the docs describe the current state). |
| `docs/roadmap.md` | The step list of this plan with status per step, open questions, ideas for later (layout redesign, more plugins, PoleMixingFilter port). |
| `README.md` | Purpose, status, layout table, planned workflow (filled in per step). |
| `LICENSE` | MIT, "Copyright (c) 2026 Jürgen Schwietering", with a note on the exclusions (artwork, brand). |
| `.gitignore`, `.clang-format` | As above; `.clang-format` copied unchanged. |
| `CMakeLists.txt`, `CMakePresets.json` | C++17 REQUIRED, extensions off, `-Wall -Wextra`, options `JP_BUILD_TESTS`, `JP_BUILD_PLUGINS`, `JP_BUILD_DOCS`; empty subdirs wired. |
| `dev-scripts/*.sh` | Adapted copies of the abacdsp scripts (paths, `build-tests/`, logs in `build-tests/scratch/`). |
| `docs/README.md` | Docs index. |

The plan itself became the starting content of `docs/roadmap.md`.

### Step 2: DSP for shipahoy plus unit tests

Only what shipahoy needs, ported from `src/dsp`, cleaned up, C++17, `jp::` namespace.
Every ported file gets a provenance row in `docs/references.md`.

| File | Change |
|---|---|
| `dsp/Filters/OnePoleLowpass.h` | `Lowpass6db` with sample-rate parameter (old: fixed 48 kHz), coefficient computed once and shared by the 4 stages. Keeps the state clamp at +-1 (it is part of the sound; documented). |
| `dsp/Filters/PoleMixingFilter.h` | `Multimode4PoleMixer` + the Oberheim table (`MulitmodeFilterSettings` renamed). Drop the commented-out old class, `<iostream>`, `<sstream>`. Lookup by name for the enumeration mapping. |
| `dsp/Numbers/Random.h` | Per-instance xoshiro256** with seed. Fixes: functions were non-inline in a header (ODR), one global state shared by all instances (non-deterministic, two shipahoy instances interfere), `getRandDouble` produced only values below 2^-32, `getRandDistFloat` used the same bits twice (f1 == f2). |
| `dsp/Generators/OrnsteinUhlenbeck.h` | Port of AbacDsp `OrnsteinUhlenbeckProcess` (dx = theta(mu - x)dt + sigma sqrt(dt) dW, theta and mu derived from sigma). Change: the Gaussian comes from `dsp/Numbers/Random.h` (seeded xoshiro + Box-Muller) instead of `std::mt19937` + `std::normal_distribution`, whose output differs between libc++ (Mac) and libstdc++ (Dwarf); this keeps Mac and device output identical and avoids `std::random_device` in the constructor. `dt` is a parameter (shipahoy steps it once per hop, not per sample). |
| `dsp/Parameters/ParameterSmoothing.h` | One-pole per-sample smoother (time constant in ms, sample rate aware), like `GainPedal`. The old `Smoother` with `std::function` is not ported. |
| `dsp/Numbers/PanLaw.h` | `getPanFactorNormalized` (mix as constant-power dry/wet). |
| `tests/unit/CMakeLists.txt` | GoogleTest via FetchContent (tag v1.15.2), every `*_test.cpp` registered by glob, ctest. |
| `tests/unit/Filters/OnePoleLowpass_test.cpp` | -3 dB at cutoff for 44.1/48/96 kHz, DC gain 1, stability. |
| `tests/unit/Filters/PoleMixingFilter_test.cpp` | Per table entry: response class checks (LP: gain at 0.1 fc vs 10 fc, HP inverse, BP peak, notch dip), resonance does not blow up across the cutoff range, finite output for extreme settings, out-of-range index ignored. |
| `tests/unit/Generators/OrnsteinUhlenbeck_test.cpp` | The five AbacDsp tests (zero sigma constant, higher sigma larger spread, reset reproduces, 3-sigma confinement, mean reversion) plus: same seed gives the same sequence. |
| `tests/unit/Numbers/Random_test.cpp` | Range [0,1), mean/variance, determinism per seed, two instances independent. |
| `tests/unit/Parameters/ParameterSmoothing_test.cpp` | Time constant, no overshoot, max step per sample. |
| `tests/unit/Numbers/PanLaw_test.cpp` | -1: dry only, +1: wet only, 0: constant power. |
| `docs/DOCSTYLE.md` | Adapted from AbacDsp `docs/DOCSTYLE.md` (class briefs: contract and reasoning, not callers); applied to the new headers. |

Not ported: `SlowFastLFO.h` / `SpeedyLFO.h`. The old `src/pedals/ShipAhoyPedal.h` holds an
`m_lfo` member but never steps it, so it has no effect on the sound; the
"LFO" of shipahoy is the sample-and-hold timer. Recorded in
`docs/references.md` as available for later.

### Step 3: the shipahoy pedal

| File | Change |
|---|---|
| `plugins/shipahoy/shipahoy.json` | From `bundle/ahoi.json`, renamed to `shipahoy`: ASCII description that names the Zappa reference (no trademark signs), new fields (`uri` derived, `smoothing` as `{"type": "onepole", "ms": 20}` or `"none"`), version 0.1.0. Presets: "Ship Ahoy" (speed about 7 Hz, white random, strong resonance, short glide, a resonant lowpass type) plus a few others ("slow drift" with brown/OU, "toggle trill"). Whether the plugin defaults should equal the "Ship Ahoy" preset is decided at this step (old defaults: 2.5 Hz, Q 50). |
| `plugins/shipahoy/ShipAhoyPedal.h` | From the old `src/pedals/ShipAhoyPedal.h` (same class name, kept on purpose); fixes listed below, each covered by a test. |
| `tests/unit/Plugins/ShipAhoyPedal_test.cpp` | Mix extremes, S&H period = 1/speed, frequency stays inside [f/2^(r/2), f*2^(r/2)], octRange 0 freezes the cutoff, glide times, every filterType and randomtype value runs finite, identical output for any block partition, deterministic per seed. |

Bugs to fix in the pedal (behaviour changes marked *, both agreed):
1. *Filter type list does not match the table: the 16 menu entries are mapped
   to table index 0..15, so e.g. "bp 6dB" plays "1 pole hp" and "hp 6 dB"
   plays "3 pole hp". Fix: explicit name -> table entry mapping.
2. Hard-coded 48000 in `setSpeed` and the filter; `setSamplerate` is empty.
3. *`brown` is identical to `violet` (both r1*r2*r3). Fix: brown is an
   Ornstein-Uhlenbeck random walk (`dsp/Generators/OrnsteinUhlenbeck.h`), stepped once
   per hop and mapped around the centre of the range (0.5) with a clamp to
   [0, 1]; the scaling is chosen so the walk uses most of the octave range
   without sticking at the edges (checked by a test on the distribution).
4. `blockFill<blockSize>` ignores `blockSize` and always processes 16 frames
   (W11): pedal gets `process(in, out, n)` for any `n`.
5. Mix is smoothed per sample inside the pedal (dry/wet gains), not by the
   wrapper per 16-sample tick.
6. Coefficients: 4 `exp` calls per sample while gliding; compute once.
7. Dead code removed: `m_lfo`, `setSpeedSlow/Fast` (`setSpeedFast` called
   `setSpeedSlow`), `setToggleSlowFast`, `setTransition*`, `calcSmoothingSteps`.

### Step 4: algorithm documentation (charts and analysis)

Mirrors AbacDsp `documentation/`. Explore programs are C++17, built behind
`JP_BUILD_DOCS`; one shared venv (`documentation/.venv`, since step 6 the
repository venv `.venv`; gitignored) instead
of one per folder; data in gitignored `generated/`; PNGs checked in at a
lower dpi than AbacDsp (theirs are 100-700 KB each).

| File | Change |
|---|---|
| `documentation/README.md` | Folder table (kind: documentation / exploration / generation, what it covers), how to regenerate, link to AbacDsp's tree for algorithms not ported. |
| `documentation/DSP_MODULES_USED.md` | Header -> explore program table (AbacDsp idea). |
| `documentation/requirements.txt` | numpy, matplotlib pinned (AbacDsp versions). Moved to `requirements.txt` at the root in step 6, with Pillow. |
| `documentation/Plot/PyConPlot.py`, `README.md`, examples | Copied unchanged from AbacDsp. |
| `documentation/OrnsteinUhlenbeck/` | Transformed from AbacDsp: timeline, autocorrelation vs exp(-theta tau), distribution vs Gaussian; C++17 (no `std::numbers`), our class; README notes the RNG change and the per-hop `dt`. Extra plot: the shipahoy mapping to [0, 1] and how often the clamp is hit. |
| `documentation/Filters/PoleMixing/` | Method from AbacDsp, code rewritten for our filter: exact magnitude/phase from the five weights for all 16 shipahoy menu entries, measured response (steady-state sine probe) against it, `Lowpass6db` stage response at 44.1/48/96 kHz, resonance up to self-oscillation (bisection helper idea), cutoff accuracy, behaviour while the cutoff glides, the +-1 state clamp at high input levels. Plus a before/after chart of the menu mapping fix. Not taken: corrections fit and generated header (we do not port that filter). |
| `documentation/ShipAhoy/` | README opens with the background (Zappa, "Ship Ahoy", VCF in sample-and-hold mode, about 7 Hz hops, high Q). Charts: the "Ship Ahoy" preset itself (cutoff steps at 7 Hz over a few seconds, spectrogram-style band energies of noise and of a sawtooth through it, the resonance peak riding on each step), hop trajectories per random type (cutoff over time, distribution of hop values), glide shapes for the two smoothing controls, mix law. |
| `dev-scripts/dev-docs-plots.sh [folder]` | Builds explore programs, runs them, renders the PNGs (AbacDsp has no wrapper for this). |

### Step 5: LV2 adapter, generator (no graphics yet), Mac build

| File | Change |
|---|---|
| `lv2/Lv2Adapter.h` | Template over the pedal and the generated ports table: `new`/`delete` (W1), any `n_samples` (W2), `activate` resets DSP state (W6), no file I/O or allocation in `run` (W7), no false `extensionData` (W3), only required features declared (W4). Discrete controls applied when changed, continuous ones passed to the pedal every block (pedal smooths). |
| `generator/jpgen.py` | Stdlib Python, `pathlib`/`subprocess`, no bare `except`. Validates the JSON (types, ranges, default inside range, unique symbols, enumeration values) and writes into `build-*/gen/<name>/`: `ports.h` (constexpr table + setter dispatch), `<name>.ttl`, `manifest.ttl`, presets, `modgui.ttl`. |
| `generator/templates/*` | TTL/manifest/preset templates (from `build-bundle/templates/generic`) with the new URI, brand and binary name. |
| `plugins/CMakeLists.txt` | Per plugin: run the generator (re-run when JSON, templates or generator change, fixes B10), build `jaypacks-<name>.so`, assemble `build-*/lv2/jaypacks-<name>.lv2`. |
| `third_party/lv2/` | Vendored LV2 headers incl. the `lv2.h` redirect fix from step 2 of the old cleanup, plus the LV2 licence file. |
| `tests/host/` | Minimal host (dlopen + `lv2_descriptor`, URID map stub), port table read from the generated TTL. Generic tests for every plugin: finite output on silence/noise, all controls at min/default/max, block sizes 1, 7, 16, 128, 4096 give identical output, 44.1/48/96 kHz, activate clears state, CPU time per block. |
| `tools/jp.py` | `generate`, `build-mac [--install]` (copies to `~/Library/Audio/Plug-Ins/LV2` for Reaper). |

### Step 6: graphics and modgui

| File | Change |
|---|---|
| `generator/graphics.py` | Port of `createBox.py` + `createPreviewImage.py` as functions: face, screenshot, thumbnail, from the JSON colour, name and UI controls. One layout function computes the knob positions; for now it reproduces today's positions (layout redesign comes later). Done: positions from the old stylesheet. |
| `generator/templates/modgui/*` | Icon template html/css from `templates/generic/modgui`. Done, plus `generator/templates/modgui.ttl`; written by `jpgen.py --modgui`. |
| `gui/modgui/`, `generator/assets/` | Shared knob strips, plugs, footswitch, dropdown arrows (only the files that are referenced). Done: knob strip, footswitch, two jack images (no dropdowns: the template has no enumeration list). Step 13: knob strip and footswitch generated, `gui/modgui/` removed. |
| `tests/host/modgui_check.py` | Every UI symbol exists as a control port, all referenced images exist and have the expected size. Done (ctest `host.modgui`), also no unused files in `modgui/`. |
| `dev-scripts/dev-venv.sh`, `requirements.txt` | Added: the repository venv for charts and images. |

### Step 7: docker, Dwarf build, deploy

| File | Change |
|---|---|
| `docker/Dockerfile` | From the old one (`moddwarf-new`); image name default `dwarf-new` (exists locally), override `JP_DWARF_IMAGE`. Done (comments only changed). |
| `tools/jp.py` | `build-dwarf` (container with repo mounted, same CMake project, toolchain from `local.env moddwarf-new`, incremental `build-dwarf/`), `deploy [--unload]` (tar.gz in Python, `/sdk/install`, `lv2info` check), symbol/GLIBC check of the `.so` (exports only `lv2_descriptor`, needs at most GLIBC_2.27). Done, plus GLIBCXX/CXXABI limits, the Mac/Dwarf identity check of the generated files and the modgui check. |
| `tools/modui.py` | Device client from `dwarf_poc.py`: http, websocket (`param_set` out; `stats`, output-port values and `hw_map` in), ssh, pedalboard build and restore, addressing. `DWARF_HOST` default 192.168.51.1. No `jack_capture` in the test path. Done without output-port readback and `hw_map` parsing; `status` added. Readback (`OutputReader`, `receive()` with arrival times) added in step 9; `hw_map` parsing (`parse_hw_map()`) added in step 10. |

### Step 8: Mac integration test for shipahoy (knobs and switches)

| File | Change |
|---|---|
| `tests/host/shipahoy_integration_test.cpp` | Through the real `.so`: mix -100 equals the input, +100 is filtered only, mix sweep has no steps (max sample delta), each filterType has the expected spectral shape (band energies at fixed probe frequencies on noise input), each randomtype runs and differs (brown: OU distribution), speed knob sets the hop rate, octRange 0 holds the cutoff, enumeration values out of range are clamped. Uses the same `dsp/Analysis/` code as the meter plugin in step 9, so Mac and device measure the same way (the analysis blocks are therefore written in this step). |
| `dsp/Analysis/*.h` + `tests/unit/*_test.cpp` | Level, band energy (Goertzel), frequency (zero crossings), zipper metrics, with unit tests. |
| (optional, L2) | Run the host harness inside the arm64 container against the Dwarf binary (catches `-ffast-math` differences). Only if loading the `.so` in the container works (glibc 2.31 vs 2.27, to verify). |

### Step 9: test plugins (own mini-plan first)

Principle: the plugins measure in place and report processed values; the Mac
only steers and reads numbers.

- Steering: mod-ui websocket `param_set` (verified for input ports), the same
  path the web UI uses; everything is also visible and adjustable in the UI.
- Readback: LV2 control output ports. mod-ui forwards output-port values over
  the websocket after the client echoes `data_ready`; the exact message and
  the update rate are verified on the device first (a tiny `jp-probe` plugin
  with a counter output), before the real plugins are built.
- Measurement protocol, so readings are stable despite the update rate: a
  `measure` trigger input starts a window of N seconds (input port
  `window`); outputs hold the results of the last finished window plus a
  `sequence` counter output that increments per result, so the Mac knows a
  value is fresh. A `reset` input clears accumulators.
- Outputs: peak, RMS, DC, crest factor, NaN/Inf and denormal counts,
  frequency, band energies at up to 8 probe frequencies (frequencies as input
  ports), max sample to sample delta, residual energy after removing the test
  tone (zipper). No FFT output arrays at first; if a spectrum is needed, a
  fixed set of band outputs (e.g. 1/3 octave, 31 ports) is the in-plugin
  route.
- Fallback only if output ports turn out unusable: the plugin writes results
  from a non-RT worker thread to a small file in `/tmp`, read over ssh.

| File | Change |
|---|---|
| `plugins/jp-probe/` | Minimal plugin to verify output-port readback (built as `plugins/probe/`, kept as a smoke test by the author's choice). |
| `plugins/siggen/` | `jp-siggen`: silence, sine, square, saw, white/pink noise (seeded), impulse train, log sweep, step; frequency, level, on/off; sample player for WAVs in its bundle. Also reports its own level and sequence, so the chain can be checked end to end. |
| `plugins/meter/` | `jp-meter`: stereo in (signal, optional reference), outputs as listed above. |
| `documentation/Analysis/` | Accuracy charts for the analysis blocks (frequency estimator error, Goertzel band leakage, level ballistics); `documentation/Filters/PinkFilter/` if pink noise is ported from AbacDsp. |

### Step 10: device integration test for shipahoy

| File | Change |
|---|---|
| `tools/device_tests/test_shipahoy.py` | On the Dwarf: deploy siggen, shipahoy, meter; board `siggen -> shipahoy -> meter` (plus `siggen -> meter` reference input); knobs and enumerations via websocket `param_set`; bypass (`:bypass`) on/off; checks on the meter readings: mix -100 equals reference, filter types by band energies, mix sweep zipper metric, no NaN/Inf; knob1 -> mix and footswitch -> bypass addressing checked via `hw_map`; xruns unchanged, CPU ceiling, jack2 journal clean; the test graph stays loaded, `--restore` reloads the previous board. |
| `tools/jp.py` | `test-device <plugin>` (done, with `--build`, `--no-deploy`, `--restore`). |

### Step 11: documentation (written along the way, completed here)

| File | Content |
|---|---|
| `README.md` | Overview, quick start, the development loop, layout, links. |
| `docs/architecture.md` | JSON -> generator -> adapter -> pedal, naming and URIs, versioning, where generated files go. |
| `docs/plugin-json.md` | Reference of every JSON field, how to add a plugin. |
| `docs/building.md` | Prerequisites (cmake, ninja, Python 3, Pillow, docker), generate, Mac build + Reaper, docker image build (about 15 min), Dwarf build, deploy, regenerating the charts. |
| `docs/testing.md` | Test pyramid L0-L3, commands, how to add tests, thresholds. |
| `docs/device.md` | Device facts and control (facts verified before the project marked as such). |
| `docs/caveats-and-limits.md` | C++17 / GCC 9.4, `-ffast-math` and denormals, CPU budget (2.67 ms per 128 frames), RT rules, plugin-in-use on reinstall, no SFTP (`scp -O`), device clock, modgui images made on the Mac (step 13: no macOS font any more), modgui only in the web UI. |
| `docs/plugins/shipahoy.md` | Background: the name and Frank Zappa's "Ship Ahoy", what a sample-and-hold VCF does, why about 7 Hz and a high Q give that sound; historical details (song release, the filter unit used) only with a cited source, otherwise left out (the old JSON's "Oberheim VCF-200 / Matrix" claim is checked before it is repeated). Technical: signal flow, pole mixing math, table, S&H, glide and the OU walk, parameters with ranges, CPU, links to the charts in `documentation/ShipAhoy/`. Musical: getting the "Ship Ahoy" sound step by step (speed about 7 Hz, resonance high, range 2-4 octaves, centre frequency by ear, glide short), then variations (slow sweeps, toggle trills, brown drift, rhythmic hops synced by ear), filter type guide, resonance warning (level jumps at high Q), guitar/bass/synth tips. |
| `docs/test-plugins.md`, `docs/plugins/siggen.md`, `docs/plugins/meter.md` | Measurement protocol, port reference, how to write a device test. |
| `docs/references.md`, `docs/roadmap.md` | Final consistency pass (they are maintained in every step anyway). |

### Steps 14 to 16: Eigenghost (own mini-plan)

A reverb after AbacDsp's `examples/minireverb`: mono in, stereo out; a 6-stage Schroeder
pre-diffuser feeds a 16-line block FDN (`FdnTank`, lines of at most 0.5 s) with pitch
shifters in lines 6 and 7, a lowpass (damping) in lines 0 and 1 and a low cut in lines 2
and 3; size changes crossfade in 50 ms. Face: Decay, Dry, Wet, Size; the rest in the
settings panel (pitch 1 and 2, pitch amount, reverse, diffusion, diffuser size, spread,
bulge, damping, low cut, width).

- Step 14: the DSP blocks and their unit tests (done).
- Step 15: `plugins/eigenghost/` (JSON, `EigenghostPedal.h` with a FIFO to the 16-sample
  core, smoothing, dry/wet in dB, M/S width), pedal unit tests, `tests/host/Eigenghost_test.cpp`,
  charts in `documentation/Eigenghost/` (done).
- Step 16: `tools/jp.py build-dwarf`, the tank optimisation, `perf`, the device test,
  `docs/plugins/eigenghost.md`, snapshot, README (done); Reaper listening by the author.

Deviations from the original plan:

- Step 1 already contains `tests/unit/CMakeLists.txt` (planned for step 2)
  with one toolchain test, so the dev-scripts can be verified from the start.
- Step 2: the Ornstein-Uhlenbeck port uses the exact transition instead of
  the Euler step; the test helper `tests/unit/TestHelpers.h`
  (sine gain via a windowed single-bin DFT) was added; the headers were also
  compiled with the device GCC 9.4 in the `dwarf-new` image (no warnings with
  `-Wpedantic`).
- Step 3: the JSON keeps the old key names (so the old generator logic ports
  with few changes) but has no `transform` and no `smoothing` field (the plan
  had proposed a `smoothing` field). Defaults equal the "Ship
  Ahoy" preset. Beyond the seven listed fixes: resonance as a fraction
  of the self-oscillation threshold with a cutoff clamp, phase
  accumulator timing and glides that start where the cutoff is, toggle
  and gauss fixed. Added to `dsp/`: `poleMixingOscillationThreshold()`
  (exact) and `poleMixingTuningForPeak()` (closed form, per sample),
  `OrnsteinUhlenbeck::setValue()`. The JSON was checked against the pedal
  constants (defaults, menu labels) by a one-off script; step 5 makes this a
  test.
- Step 3, after review: the frequency knob sets the resonance peak, tuned in
  closed form (following the author's pointer to the AbacDsp
  corrections); the polynomial threshold fit was removed, the clamp moved
  from fs / 8 to fs / 6. `PoleMixingFilter::setPole()` added.
- Step 4: each folder has a `plots.sh` with only its render commands, and
  `dev-scripts/dev-docs-plots.sh` builds, creates the venv and runs them (AbacDsp
  has a self-contained `generate.sh` per folder). `PyConPlot.py` is copied
  unchanged, so the PNG size is kept down by smaller figures, not by a lower
  dpi (about 50 to 450 KB each). Charts not made: the float dead band of the
  one-pole smoother (covered by its unit test); the "before/after" of the menu
  mapping shows 4 of the 12 wrong entries. Added beyond the plan: Euler
  against the exact OU step, the threshold and peak tuning chart with
  AbacDsp's measured correction, glides against jumps, THD of the clamp, and a
  `summary.txt` per folder with the numbers the READMEs quote.

Findings that later steps must handle:

- Step 3 (handled): the old Regen range could never reach
  self-oscillation (r * a up to 3.4, threshold 4.05 at 100 Hz, 4.58 at 1 kHz).
- Step 5: the adapter calls `reset()` in `activate()` after the first port
  values are set, so smoothers start at the host values instead of gliding
  from the constructor defaults; setters receive port values unchanged;
a host test compares the JSON defaults, ranges and menu labels with
  `ShipAhoyPedal::c_default*` and `c_filterTypeLabels`; the generator emits the
  `presets` block as LV2 presets.
- Step 5: the seed per instance is the adapter's choice (constructor
  argument); the same seed gives the same hops on Mac and Dwarf up to the
  rounding of the Gaussian values.
- Step 5: with a silent input the filter states decay into denormal floats.
  The adapter should set flush-to-zero for the duration of `run()` (FPCR.FZ on
  aarch64, the Dwarf and Apple Silicon alike) instead of relying on the host.
- Step 4 charts: the threshold over the cutoff, the untuned resonance peak
  (1.07 kHz at 1 kHz, 3.7 kHz at 3 kHz, 9.8 kHz at 6 kHz, fs = 48 kHz) against
  the tuned one and AbacDsp's `warpCutoffForSampleRate` fit, the peak
  offset below the threshold (1 to 2 % at 95 %, 4 to 5.5 % at 85 %); shipahoy hop targets per
  random type (histograms, brown timeline); the before/after of the filter
  type mapping. Also: one-pole -3 dB drift (+1.3 % at fs/16, +5.6 % at fs/8, +34 % at
  fs/4), the self-oscillation threshold over the cutoff, the allpass error
  (about 1.2 dB per order at fc = 1 kHz), and the float dead band of one-pole
  smoothing are all worth a chart.
- Step 5: no `modgui.ttl` yet (moved to step 6). The `ports.h` template
  is `generator/templates/ports.h.in`, so editor formatters leave it alone. The
  deprecated `lv2plug.in/ns/lv2core/lv2.h` redirect is not vendored (nothing
  includes that path). Added: generator unit tests (`generator/test_jpgen.py`,
  run by ctest), `lv2/FlushDenormals.h` with tests, a generic test that every
  control reaches the plugin, and `docs/plugin-json.md` (planned for step 11,
  written now because the format is fixed here). `dev-scripts/dev-build.sh`
  and `dev-test.sh` now build everything (unit tests, plugins, host tests).
  The plugin also compiles with the device GCC 9.4 and flags (only
  `lv2_descriptor` exported, GLIBC 2.27 at most); the real Dwarf build is
  step 7.
- Step 6: the modgui text files come from `jpgen.py --modgui` (no separate
  template copy), the images from `generator/graphics.py`, both behind the
  CMake option `JP_GRAPHICS`. The charts' venv moved to the repository
  venv `.venv` with Pillow (`dev-scripts/dev-venv.sh`, `requirements.txt` at
  the root). Instead of reproducing the old label and screenshot positions,
  one layout function computes the knob positions of the old stylesheet and
  labels and screenshot follow it; the old ones did not match mod-ui.
  Shared images: only the knob strip and the footswitch (`gui/modgui/`) and
  the two jack images for the screenshot (`generator/assets/`). Added:
  `generator/test_graphics.py` (ctest `generator.graphics`). Step 13 replaced the
  layout, the shared images and the face.
- Step 7: the device bundle is assembled from the Mac build's generated files
  and the Dwarf `.so`, with an identity check of `ports.h` and the TTL;
  `tools/modui.py` has only the calls used on the device so far, the
  output-port readback moves to step 9. Added: `modui.py status`
  (read-only) and `tools/test_jp.py` (ctest `tools.unittest`). Not done: the
  optional L2 (host harness inside the container).
- Step 8: the integration tests are `tests/host/ShipAhoy_test.cpp` (the
  `<Name>_test.cpp` rule of the host tests) and judge the audio with the
  analysis blocks; the filter shapes are measured as H1 transfer functions
  against the theory instead of band energies, hop positions are read from
  the audio and compared with a pedal running alongside. The analysis
  blocks are `SignalStats`, `ToneFit`, `GoertzelBand`/`TransferBand` and
  `ZeroCrossingFrequency` with unit tests in
  `tests/unit/Analysis/SignalAnalysis_test.cpp`; `Lv2Host.h` can change controls
  between blocks. Not done: the optional L2 (no Dwarf binary in the
  container yet).
- Step 9 (own mini-plan):
  the plugins are named `probe`, `siggen` and `meter` (bundles
  `jaypacks-<name>.lv2`, display names "JP Probe", "JP Signal Gen", "JP Meter")
  instead of `jp-probe` etc., following the naming rule. The meter
  protocol uses a `measure` counter and a `resultId` output instead of a
  trigger port, a `reset` input and a `sequence` output. Bands are
  `TransferBand`s against a reference (level, gain, coherence) instead of
  band energies alone. siggen has no pink noise and no WAV player (left out
  with the author's approval of the mini-plan). Added beyond the plan: control
  outputs and source plugins in the generator, adapter and host tests,
  `SignalStats` non-finite detection by bit pattern and the GCC 9 constructor
  fix, `tools/device_tests/` with `probe_readback.py` and
  `test_plugins_check.py`, `tests/host/TestPlugins_test.cpp` (the device
  checks on the Mac), `documentation/Analysis/` charts. The author allowed
  free device use and keeping test graphs loaded.
- Step 10: the filter types are checked as gains against the transfer
  function at the eight meter bands (as in steps 8 and 9) instead of band
  energies; the expected values come from a small C++ program
  (`tests/host/ShipAhoyExpected.cpp`, target `shipahoy_expected`) so the
  theory exists only once. The zipper check jumps the mix between -100
  and 100 every 50 ms instead of sweeping it. The CPU ceiling is the increase
  of mod-ui's mean CPU figure when shipahoy joins the graph (5 percentage
  points). The shared parts of the device tests moved into
  `tools/device_tests/devicetest.py`; `test_plugins_check.py` uses it too.
  `jp.py test-device` has `--build`, `--no-deploy` and `--restore`. Added
  `modui.parse_hw_map()`.
- Step 11: written as planned: `architecture.md`, `building.md`,
  `testing.md`, `device.md`, `caveats-and-limits.md`, `plugins/shipahoy.md`,
  plus `docs/README.md` as the index of all docs and, at the author's request,
  `docs/working-with-claude-code.md` (how an LLM session continues the work,
  linked from `CLAUDE.md`). "How to add a plugin" went into
  `docs/plugin-json.md`. The shipahoy background cites its sources: the old
  JSON's "Oberheim Matrix" cannot be the 1976 unit (the Matrix came out in
  1985), the exact filter unit is not confirmed, so none is named. While
  checking facts, a note on the Dwarf compiler flags was corrected (the Dwarf flags include
  `-fno-finite-math-only`), and the notch positions of the notch and phaser
  types were computed for the filter type table. At the author's request the
  README got a Goals section (organic design for highly creative use, heavy
  LLM assistance, after AbacDsp's README, plus trust through measurement).

Findings that later steps must handle (continued):

- Step 6 checks (steps 8 and 10): the look of the installed bundle in the web UI
  (step 13 replaced the inline knob layout by absolute positions and the
  hand-drawn filmstrip by a generated one).
- Step 7 results: `tools/jp.py build-dwarf` builds shipahoy without
  warnings (needs GLIBC 2.27, GLIBCXX 3.4, CXXABI 1.3.9); deployed
  2026-10-15 with the author's go-ahead (`/root/.lv2/jaypacks-shipahoy.lv2`,
  next to the old `krachpedal-*` bundles). mod-ui reads all ports with units,
  ranges, logarithmic and enumeration properties, the three presets and the
  modgui (panel `2-knobs`, Mix and Speed). It shows version 0.1.0 as "1.0"
  with stability "testing" (odd minor version; the old gain plugin showed
  "experimental"); which versions mod-ui calls stable is to be looked up
  before the first release. Not yet done on the device: loading the plugin
  into a pedalboard (step 10).
- Step 5 check for the author: `tools/jp.py build-mac shipahoy --install`
  installed `~/Library/Audio/Plug-Ins/LV2/jaypacks-shipahoy.lv2`; loading it
  in Reaper is not scripted.
- L2 (optional, not done in step 7): GCC 9 needs `-lstdc++fs` for
  `std::filesystem` if the host tests are built in docker.
- Step 8 results (Mac, fs = 48 kHz, through the `.so`; printed by the
  tests): every filter type within 0.08 dB of its transfer function (probes
  63 Hz to 16 kHz where the theory is above -40 dB); at 99 % resonance an
  impulse rings 0.26 to 0.3 % below the frequency knob (299.2, 997.3 and
  3987.9 Hz for 300, 1000 and 4000 Hz); a jump of the mix between dry and
  wet adds nothing to the largest sample step (0.01440 against 0.01440 dry);
  with range 0 a sine stays a sine to numerical precision, with range 3 the
  residual is -10.7 dB; hop positions read from the audio match the pedal's
  targets within 2e-6 for all five random types; brown over 959 hops: mean
  0.464, deviation 0.186, lag-one correlation 0.889; speed 1, 7 and 16 Hz
  measured as 1.0001, 7.001 and 16.000 hops per second.
- Step 8 findings for the meter (step 9): a Hann block of 4096 samples is
  too short for probes at 63 and 125 Hz on steep responses (leakage lowers
  the coherence below 0.99); 16384 samples (2.9 Hz bins) work. A 1 kHz sine
  of 0.25 at 85 % resonance and a 1 kHz frequency drives the stages into
  their +-1 clamp (the resonance peak lies 5 % below the knob), so level
  tests near the peak need small signals.
- Step 9 (resolved): `GenericPlugin.ActivateClearsTheState` expected silence
  out for silence in, which a signal generator does not do; plugins without an
  audio input now skip it (and the in-place test), no JSON flag needed.
- Step 9 results: readback through mod-ui works (`output_set`, six decimals,
  about every 12.5 ms, 23 ms from `param_set` to the changed output).
  On the device siggen -> meter measured a 1 kHz sine at -20 dBFS as peak
  -20.002 dB, RMS -23.0103 dB, 1000.0 Hz, tone residual -153.6 dB, and white
  noise flat in all eight bands with coherence 1, no xruns
  (`docs/test-plugins.md`). On the Mac the meter measures shipahoy's 15
  filter shapes within 0.066 dB of the transfer functions
  (`TestPlugins_test.cpp`).
- Step 10 notes from step 9: set a plugin's ports, wait a little (filters,
  20 ms smoothing), then send a new `measure` value; use windows of 2 s and up
  for band results (16384-sample blocks; a window shorter than one block has
  no band result); read the results about 0.3 s after `resultId` changes. The
  mod-ui CPU figure varied between 10 and 16 % for the test graphs, so a CPU
  ceiling for shipahoy needs a baseline from the same run. The `probe` plugin
  stays as a smoke test of the readback path (the author's choice).
- Step 10 results (2026-10-15, `tools/jp.py test-device shipahoy --build`,
  284 checks, all passed; then three runs with `--no-deploy`, see the next
  item for the two that failed one check each): mix -100 and
  bypass on give exactly the reference (difference at the -240 dB floor);
  the 15 filter types match their transfer functions within 0.126 dB at the
  bands where the theory is above -40 dB (coherence at least 0.98, "notch
  octaves" at 500 Hz 0.994); 41 mix jumps in a 2 s window leave the largest
  sample step at -42.83 dB against -42.81 dB dry and -43.28 dB wet; hops with
  every random type, every control at its minimum and at its maximum, and
  silence at resonance 100 give no non-finite and no denormal samples (peak
  +3.8 dBFS with every control at its maximum); shipahoy adds 2.0 to 2.5
  points to mod-ui's CPU figure (10.6 to 12.6 %); knob 1 -> mix and footswitch
  B -> bypass show up as `hw_map`; no xruns; the jack2 journal had no new
  lines (the cursor query was checked on older entries).
- Step 10 findings: (1) the exact check "mix -100 equals the reference"
  failed once with a difference of -135 dB: the test waited 0.3 s after the
  change, and the 20 ms mix smoother snaps to its target only after about
  0.34 s (`OnePoleSmoother` snaps below a distance of 1e-7); exact checks now
  wait 1 s. (2) One xrun appeared once at the moment shipahoy was added to the
  running graph; 40 add/connect/remove cycles of probe and shipahoy gave
  none, so xruns are now judged only while the graph processes and graph
  changes are reported. The last run passed all checks: worst filter
  deviation 0.102 dB, shipahoy adds 2.2 points of CPU.
- Still open: a look at the faces in the web UI (step 13); the test board
  with shipahoy stays loaded for that. The hardware knob and footswitch were
  addressed but not turned or pressed by hand.
- Old project: its generator wrote `lv2core#logarithmic` instead of
  `pprops:logarithmic`. mod-ui on the Dwarf showed those ports as
  logarithmic anyway (it matches the name; checked 2026-10-15); other hosts
  were not checked.
- Step 4 finding, decided after step 5: "1 pole phaser" was the 1-pole
  highpass under another name and is removed from the menu and the table.
  "2 pole phaser" stays, although it equals "notch" (same weights and
  resonance shaping, see `documentation/Filters/PoleMixing/README.md`).
- Step 11 (shipahoy page): measured on the Mac with a decaying 110 Hz
  sawtooth at the defaults: output level +2.5 dB rms (resonance 85 %), +7 to
  +8 dB at 100 %, peak below 0.9 for a 0.5 input; 18 to 24 ns per sample on an
  Apple M-series core. The frequency knob is the resonance peak; without
  resonance a lowpass sounds darker than the knob value.
- Step 14 (own mini-plan; Eigenghost, a reverb after AbacDsp's minireverb): the decisions
  were order 16, lines of at most 0.5 s, minireverb's block FDN with a crossfade on size
  changes (not `FdnTankGlide`), damping on 2 lines, a 6-stage pre-diffuser, the four face
  knobs Decay, Dry, Wet, Size. Measured: the tank is lossless at infinite decay (0.02 dB over
  10 s); T60 0.515, 2.02 and 5.02 s for 0.5, 2 and 5 s; a size change by fade leaves
  -109 dB of energy above 5 kHz on a 237 Hz sine, a hard change -46 dB (steady -132 dB);
  left/right correlation of a noise tail 0.20; the 6-stage diffuser is flat within 1e-6 dB
  and reproduces AbacDsp's impulse response within 1e-6; the pitch shifter lands within
  +0.9 .. +6.0 cents (spectral centroid, 237 Hz, -12 .. +12 semitones) and the grain
  handoff leaves -96 dB (unity) and -93 dB (+7) above 5 kHz. The headers compile with the
  device GCC 9.4 (`-Wall -Wextra -Wpedantic -Wshadow`, no warnings). Deviations: the
  Walsh-Hadamard stays unnormalised as in AbacDsp (the 1 / sqrt(N) is in the line gains);
  the pitch tolerance is 8 cents, not 5, and the pitch is measured as the spectral centroid
  (zero crossings miss periods where two grains cancel, the highest bin is a random point
  in the carrier's spread); no allocation check in the unit tests (the generic host test
  does it for the plugin in step 15). Fixed while porting: the wrap of a new read position
  in `ParallelPlainDelay` (two blocks too long when set while running), the 0.001 start
  rate of the pitch shifter, the collapsed diffuser lengths before `setBulge()`, the
  allpass's initial full-buffer delay, the inverted polarity of AbacDsp's block highpass
  (replaced by `OnePoleHighpass`).
- Step 15: `plugins/eigenghost/` (JSON with 4 face knobs and 11 settings, `EigenghostPedal.h`
  with a 16-sample FIFO to the diffuser and tank, the engine built in `setSampleRate()`),
  12 pedal unit tests, 6 host tests, `documentation/Eigenghost/` (8 charts). Measured: all
  generic host tests pass (7.8 us per 128 frames on the Mac, 0.3 % of real time); the decay
  knob gives 0.499, 0.986, 2.86 and 8.99 s for 0.5, 1, 3 and 10 s (the 20 kHz damping
  lowpass still takes treble, so long decays read low broadband; octave bands up to 2 kHz
  stay within 3 %); wet level for noise +0.7, +4.8, +7.8 dB at 0.5, 3, 10 s (input into the
  lines x 1 / sqrt(16), not minireverb's 1 / N); left/right correlation 0.13 at width 100 %;
  a fifth-up pitch line lifts the fifth in the tail by 43 dB; an octave-up shimmer at decay
  30 s settles (-0.5 dB rms between 20 and 40 s, peak 4.6); dry/wet jumps stay as smooth as
  the steady outputs; decay jumps leave -97 dB and size sweeps -103 dB above 5 kHz; echo
  density 0.9 at 163 ms (diffusion 60 %) against 408 ms without diffusion. Changed
  while doing it: `FdnTank` ramps gain changes per sample (stepped per block, decay jumps
  measured -57 dB above 5 kHz), `SchroederDiffuser::setSizes()`, the generator unit `m`.
  Findings: (1) the damping lowpass in 2 of 16 lines can add at most about 0.6 dB of loss
  per pass, so at decay 3 s the high bands bottom out near 2.1 s whatever the cutoff
  (`documentation/Eigenghost/`); a stronger damping needs more damped lines. (2) At
  diffusion 0 the six allpasses are pure delays: a pre-delay of about 2.7 x the diffuser
  size (41 ms at 15 ms); documented in the plugin description. (3) The step 14 tank test's
  hard-change control read lengths from a tank that had not processed a block yet
  (constructor defaults); fixed, the conclusion held.
- Step 16: the first device run cost 14.8 points in the integration test and 8.8 with
  `tools/jp.py perf`; at the author's request the tank was optimised first, all changes
  bit-identical (a recorded 4 s output with size and decay changes compared with `cmp`):
  the Hadamard mix and tap sums on whole rows, two alternating output buffers instead of
  copies, prefetching in the block delay, a local copy of the input block (aliasing), a block
  loop in the allpass, cheaper reads in the pitch shifter. A throwaway benchmark on the device
  (us per 128 frames): delay 56 -> 28, tank 101 -> 76, diffuser 23 -> 15, pitch line 20 ->
  18, whole pedal 213 -> 151 to 159. `perf` now measures 4.7 points at the defaults (4.5 to
  4.7 for the presets), the integration test 9.6 to 9.8 points (graph with siggen and two meters).
  Device test (`tools/jp.py test-device eigenghost`): all checks passed; wet -60, bypass and
  width 0 exact (-240 dB); wet levels of noise within 0.012 dB of the Mac (0.670, 4.790,
  7.762 dB at 0.5, 3, 10 s); the fifth rises 77 dB with the pitch lines; dry/wet jumps
  -27.8 dB against a bound of -25.4 dB; no non-finite or denormal samples for decay jumps,
  size sweeps, the control extremes and silence after noise; addressing confirmed; no
  xruns while processing, no journal lines. The dry/wet bound was first the larger steady
  step (+10 %) and failed once at -26.6 dB: a crossfade of two sines of different phase can
  be louder than either, so the bound is now their sum (Mac host test likewise). The
  generic CPU check now skips in sanitizer builds. Snapshot, page `docs/plugins/eigenghost.md`,
  Mac bundle installed. Finding: the `perf` memory figure misses allocated but untouched
  pages (eigenghost allocates about 1.6 MB, reported 4 kB).

## Risks and unknowns

- GoogleTest via FetchContent needs network at the first configure; the
  charts and the modgui images need numpy, matplotlib and Pillow in `.venv`
  (`dev-scripts/dev-venv.sh`, pip, network once).
- No `lilv`/`sord_validate`/`lv2lint` installed; TTL checks are our own
  structural checks. `brew install lilv` would add `lv2info`/`lv2ls` on the
  Mac; I would ask before installing anything.
- Output-port readback through mod-ui was the main unknown of step 9; the
  probe plugin resolved it: values arrive with a script as the only
  client, so the file fallback is not needed. Not checked: whether an open
  browser tab on the same board changes the update rate.
- Fix 1 and 3 change how existing ahoi settings sound (only matters for
  saved presets; there are none for the new URI).
- The OU port drops `std::normal_distribution`, so its sequences differ from
  AbacDsp for the same seed; the statistical tests still apply.
- AbacDsp has uncommitted changes; a file ported from its working tree may
  differ from `17dfc3b`. The provenance row then says so.
- Reaper loading the Mac bundle is checked by the author (Reaper is not scripted here).
- The new URI is not on the device yet, so old `krachpedal-ahoi` and new
  `jaypacks-shipahoy` coexist; nothing old is removed.
- L2 (harness in docker) depends on the container being able to load the
  cross-built `.so`.

## Verification per step

- Every step: `dev-scripts/dev-test.sh` (unit + host tests) green,
  `dev-scripts/dev-warnings.sh` reports 0 warnings, `clang-format --dry-run`
  clean, ASCII check on all tracked files, references/roadmap
  updated.
- Step 4: `dev-scripts/dev-docs-plots.sh` regenerates every PNG; the author reviews
  the charts.
- Step 5/6: `tools/jp.py build-mac shipahoy --install`, bundle checked by the author in
  Reaper.
- Step 7: `tools/jp.py build-dwarf shipahoy` with 0 warnings, symbol/GLIBC check,
  `deploy` returns ok and `lv2info` finds the plugin (after the author's go-ahead for
  device changes).
- Step 8: shipahoy host integration tests green on the Mac.
- Step 9: probe readback confirmed on the device; siggen -> meter chain
  reports the expected values for known signals (done 2026-10-15).
- Step 10: `tools/jp.py test-device shipahoy` passes (and with `--restore` reloads the previous board); done 2026-10-15.
