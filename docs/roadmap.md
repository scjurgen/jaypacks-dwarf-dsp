# Roadmap

What is done, what is active and what comes next. The index lists every plan with its state; a finished plan lives
in `docs/plans/` (its steps, decisions and measured findings), an active plan is a section below. Sources are in
`docs/references.md`. One step is one reviewable commit; a plan numbers its steps from 1 ("Jays Twin step 1" names a
step of the plan Jays Twin). How a plugin is made from idea to device: `docs/plugin-playbook.md`.

## Status

| Plan | Plugins | State | File |
|---|---|---|---|
| First sixteen steps | shipahoy, eigenghost, probe, siggen, meter | done | `plans/bootstrap.md` |
| MIDI SysEx | probe, siggen | done except step 6 (the Mac end needs a USB MIDI interface on the Dwarf) | `plans/midi-sysex.md` |
| Jays Twin (seven sections: drive, spring reverb, cabinets, reverb quality, tank speedup, split) | jaystwin, jaystwinpreamp, jaysspringtank, jaystwincab | done; the author's listening to the split plugins and cabinet step 7 open | `plans/jays-twin.md` |
| Jays Bman (with the compressor) | jaysbman | done; listening with a bass open | `plans/jays-bman.md` |
| Eigenghost (refinements, stereo input, Strangers Ghost) | eigenghost, strangersghost | done; listening open | `plans/eigenghost.md` |
| Morphexsynth (five sections) | morphexsynth | done; sounds and program change have open items | `plans/morphexsynth.md` |
| Lua scripting | the scripting core, morphexsynth, midiscript | done (steps 1 to 10); candidates in `docs/outlook-lua.md` | `plans/lua-scripting.md` |
| Ship Ahoy scripting | shipahoy | done except step 6 | `plans/ship-ahoy.md` |
| Dissanova | dissanova | done; listening open | `plans/dissanova.md` |
| Krachpedal site | (the public download site) | done; third release live on 2026-12-21 (20 pedals in six sections); going live only on the author's word | `plans/krachpedal-site.md` |
| Chronochroma (with MIDI) | chronochroma | done; listening and the look in the web UI open | `plans/chronochroma.md` |
| Silence gate | every plugin with audio in and out | done; listening open | `plans/silence-gate.md` |
| Jays Basement, Khans Voice, Tetrachoir | jaysbasement, khansvoice, jaystetrachoir | done; step 7 open; MIDI out closed | `plans/pitch-shifters.md` |
| Jays Chorus | jayschorus | done; listening open | `plans/jays-chorus.md` |
| JP LR4 and the rotary speaker | jplr4, rotormotor, rotorhorn, rotordrum, rotary | done; steps 5 to 7 open (listening) | `plans/rotary.md` |
| Licence split | (all) | steps 2 and 3 open | `plans/licence-split.md` |
| Recorder | (documentation tool) | step 6 in progress | below |
| References | (all) | planned, not started | below |
| Jays Copycat | jayscopycat | done | below |

## Active plans

### Recorder

A measurement program in `documentation/Recorder/` (plan of 2026-12-04, `.claude/recorder.md`): siggen on the Dwarf
plays a log sweep, the Mac records the Dwarf's outputs through a Behringer UMC202HD and turns the recording into a
frequency response (sweep mode) or an impulse response (IR mode) by Farina's deconvolution, as csv or PNG in
`generated/`, optionally with one column per harmonic or the SNR. The device is controlled through mod-ui's websocket
over the USB network, as in the device tests. First use: how flat the chain siggen -> Dwarf -> FM3 (neutral patch) -> mixer -> UMC is (step 5: within
0.53 dB from 30 Hz to 12 kHz, -2.9 dB at 10 Hz, a flat H2 of -45 dB, SNR 84 dB; `documentation/Recorder/README.md`).

| Step | Content | Status |
|---|---|---|
| 1 | siggen 0.1.1: switching `on` from off to on restarts every waveform; port `sweepMode` (continuous as before, or one shot: one sweep, then silence until the next restart); unit and host tests, plugin page; Dwarf build, siggen -> meter device check, one shot silent after the sweep on the device | done |
| 2 | Recorder: device setup and control, capture (`sounddevice`), `--stereo`/`--mono`, `--samplerate`, `--sweeptime`, `--fmin`/`--fmax`, `--outfile` (32-bit float WAV), `--restore`, level warnings; tests without hardware (ctest `documentation.recorder`); first recordings on the hardware (48 kHz stereo, 96 kHz mono) | done |
| 3 | Sweep analysis (`sweep_analysis.py`, Farina 2000): deconvolution with band edges as a raised cosine over an octave (a hard edge cost 1.1 dB at 2 fmin), windows per IR, level per frequency; `--format` csv, level, spectrogram into `generated/<date-time>`; `--distortionmode` SNR or harmonics-N; 13 tests on synthetic recordings (flat within 0.01 dB from 1.5 fmin, filters 0.02 dB, harmonics 0.05 dB); first charts on the hardware | done |
| 4 | IR mode (`--mode ir`): the linear IR from up to 100 ms before the peak to the last valid lag (about 1.47 s after it), both channels on one time reference; csv (`time_s`, `amplitude`), chart (around the peak and in dB), `--outfile` adds `FILE-ir.wav`; 6 new tests (a FIR chain's IR within 0.02 dB, stereo delay kept); first IR on the hardware | done |
| 5 | Chain check (Dwarf output 1 through an FM3 with a neutral patch and a mixer into the UMC202HD, 48 and 96 kHz, two runs): level within -0.53 to 0 dB (input 1) and -0.28 to +0.01 dB (input 2) from 30 Hz to 12 kHz, H2 -45.1 and -48.1 dB flat over frequency, H3 to H5 -78 to -87 dB, SNR 84 dB (hum at 50 Hz, tones at 10 to 12.4 kHz), runs within 0.011 dB, 96 kHz within 0.04 dB; four charts checked in; the spectrogram's hop 2048 (512 made 549 kB PNGs) | done |
| 6 | `--name` (plan of 2026-12-04, `.claude/recorder-name-option.md`): output named after the recording in `generated/<slug>/` instead of the timestamp, a document `<slug>.md` with one section per output file (settings, levels, gain or IR peak, chart or csv link, WAV files; a rerun replaces its section); 3 new tests; charts 1200 px wide per panel (were 900); first use: an FM3 cabinet in the chain, frequency response and IR (results not committed) | in progress |

### References

Bring `docs/references.md` section 2 and the header briefs up to the rules of `CLAUDE.md` ("References"): durable sources,
archive links, traceable numbers, checked links. Planned, not started; the rules apply to new work already, this plan
retrofits the existing rows.

| Step | Content | Status |
|---|---|---|
| 1 | Audit: list every row of section 2 by durability (standard, paper, Wikipedia, university, manufacturer, personal site, blog) and every `dsp/` and `plugins/` header brief without a source; result as a table in this section | open |
| 2 | Link checker `tools/check_references.py` (standard library; HTTP status of every URL in `docs/references.md`, `documentation/*/README.md` and header briefs; non-200 listed, no network use in the unit tests, run by hand and named in the verification routine) | open |
| 3 | Archive snapshots (archive.org) for every non-durable row, the date of each check in the row; replace forum or blog sources by a paper or a wiki page where one exists | open |
| 4 | Keep the excerpts of datasheets and charts that targets were traced from in `documentation/<folder>/` where the licence allows (Jensen P10R for Jays Bman first; Jays Twin no longer uses a datasheet); the row says where it lives or why it does not | open |
| 5 | Header briefs without a source get one (from the audit), the table of section 2 is sorted by topic, the header sentence about the HTTP 200 check is replaced by the date column | open |

### Jays Copycat

A delay for solo performance that can hold material (plan of 2026-12-21, `.claude/jays-copycat.md`): one delay line in a
feedback loop with Hold, a Feed amount for the live input while held, an input diffuser, Repeats 1:1 (digital: a held
loop repeats bit for bit) or Analog (per pass a highpass, a lowpass and a soft saturation by an Age knob), and an
send and return (Loop FX: None, Serial, Parallel) for any external effect, such as the octave down of Jays Basement.
Mono in, stereo out with a decorrelated wet. Decided by the author (2026-12-21): transport is the Dwarf's, as note values at the board tempo and
as bars with the board's beats per bar (a new generator designation `beatsPerBar`, step 5); no pitch in the
plugin itself, a send and return instead (the author, 2026-12-21, after step 2); no wobble for now; a soft limiter as the level guard; 8 s loop; no MIDI; presets made up (step 3).

| Step | Content | Status |
|---|---|---|
| 1 | DSP with unit tests: `dsp/Delays/HoldLoop.h` (loop, Hold state, Feed and feedback ramps, level guard) and `dsp/Filters/TapeRepeat.h` (the analog return: highpass, lowpass, saturation by Age) | done |
| 2 | Pitch in the loop: `dsp/Spectral/PitchStage.h` (one vocoder voice per sample, the stage's delay at any shift taken out of the line, gain per pass measured). Unused by any plugin after the Loop FX decision; kept on purpose (the author, 2026-12-21) as a block for other projects | done |
| 3 | The pedal `plugins/jayscopycat/JaysCopycatPedal.h`, JSON, host tests, silence tail, stereo wet, presets, Send and Return ports and Loop FX; a test on the Dwarf of a cable from Send back to Return | done |
| 4 | `documentation/JaysCopycat/`: explore program, charts, README | done |
| 5 | Generator designation `beatsPerBar` (measured on the Dwarf), Time in bars | done |
| 6 | Face, snapshot, plugin page, README, Mac build for listening | done |
| 7 | Dwarf: build, device test, `perf`, sanitizer build; the author's listening (2026-12-21: very good, works as expected) | done |

Measured in step 1 (`tests/unit/Delays/HoldLoop_test.cpp`, `tests/unit/Filters/TapeRepeat_test.cpp`, 20 tests, also green
under `mac-asan`): the old pedal's hold logic (a release before any hold, a second hold, a feedback change during a
hold) cannot leave a wrong value because Hold is a state and the settings are never overwritten (tests of each case);
held material of 480 samples repeats bit for bit after 1000 passes (15955 samples of settling: the gains snap to
exactly 1 and 0 after the 20 ms smoothers have run about 16 time constants); held material that peaks at 0.83 is not
worn down while the Feed ramps to 0, because the guard follows the settings (hold on and feed 0 clamps to [-1, 1]
instead of limiting): with a limiter that stayed on until the ramp ended the test fails (checked by mutation). Hold
moves the feedback gain by at most 8.3e-4 per sample (a jump of 0.8) and the feed gain by 1.0e-3 (a jump of 1.0).
A train of impulses at Feed 0.5 for 200 passes stays below 0.924 (guard knee from 0.5 towards 1). Age 0.7 at 9 kHz
costs -7.83 dB per pass, so the eighth repeat is at -62.7 dB; small signals through the stage match its transfer
function within 0.02 dB at every Age, and n stages in a row match it to the n-th power within 0.05 dB per pass. At Age 1 a
small 700 Hz sine passes at 0.923 (the linear response) and a 0.9 peak at 0.50: the saturation takes peaks, not small
signals. Age maps the highpass from 20 to 150 Hz, the lowpass from 16 to 2 kHz (logarithmic) and the drive from 1e-3 to
3; these are choices for the sound, for the author's listening.

Measured in step 2 (`tests/unit/Spectral/PitchStage_test.cpp`, 9 tests, also green under `mac-asan`; bursts of a sine through
`HoldLoop` and `PitchStage` in a loop of 24000 samples, 10 frames unless noted): the stage is a pure delay of
128 x frames samples at 0 semitones (cross-correlation of noise: 1024 and 1280). **Shifted, the delay is not constant**:
each pass came 650 samples (13.5 ms) late at -12 and 237 samples (4.9 ms) early at +7. Over 14 shifts from -12 to +12 and
8 and 10 frames the extra delay is 0.43 to 0.58 times (latency) (1/r - 1) with r = 2^(semitones / 12) for shifts of 3
semitones or more (below that it is a few tens of samples and the measurement scatters), so the stage's delay is modelled as
(latency / 2) (1 + 1/r): 1920 samples at -12, 960 at +12 for 10 frames, and the line of a loop is shortened by it.
With that the spacing of the repeats is the loop time within 48 samples (1.0 ms) for every shift tested, 8 and 10
frames, measured on the second and third repeat; without it three tests fail (checked by mutation). The loop time
moves with the shift while it glides. Every pass shifts again: 1600 Hz at -12 gives 800.0, 400.0, 199.9 and 100.1 Hz
on passes 1 to 4 (at most 1.73 cents off, the search grid 0.87 cents), the burst's energy falls 0.10, 0.17 and 0.24 dB
per pass 2 to 4 relative to pass 1. Gain of one pass for sines at 220, 440 and 1000 Hz: -0.01 dB at 0 st, -0.17 to
-0.16 dB at -12 st, -0.05 to -0.04 dB at +7 st, so a held loop with the stage fades slowly by itself (about 1 dB in 6
passes at -12) and does not grow; a loop with the stage and 100 % feedback is not 1:1, which is for Repeats 1:1 with
Pitch off. The stage returns 0 while inactive and starts from silence when made active (test). Finding for the other
plugins: Jays Basement and Khans Voice say that Delay is the whole delay of a voice, with the latency taken out; at a
shifted pitch the delay of a voice moves by the same (latency / 2) (1/r - 1), measured here only in a loop, not in
those plugins. Left as it is until the author decides.

Measured in step 3 (`tests/unit/Plugins/JaysCopycatPedal_test.cpp`, 24 tests (three of them from step 5), `tests/host/JaysCopycat_test.cpp`, 8 tests, the
12 generic host tests and the silence gate test of the new plugin; the whole suite 1916 of 1916, the new tests also
green under `mac-asan`; mutation checks: an analog stage that does nothing fails 2 tests, Parallel treated like Serial
fails 2): a held 1:1 loop is bit exact after 40 passes through the pedal and through the built LV2 binary; Serial with
an external effect of one sample puts the repeats Time + 1 samples apart; an unpatched Return empties a Serial loop; Parallel
keeps the loop length and a runaway stays below 2.0 (the guard). Choices of the pedal, for the author's listening:
Diffusion crossfades the input between the plain and the diffused signal (four allpass sections of 100 to 1000 samples,
gain 0.6), so at 0 the first repeat comes at Time and not 20 ms later; the wet is decorrelated by two allpass chains of
three sections each (60 to 400 and 80 to 520 samples, gain 0.5), Width crossfades them in, and the power stays. The
silence gate is transparent (-89 dBFS at the defaults, bit exact at the lowest and highest settings).
**On the Dwarf** (jackd at 128 frames, `jp.py build-dwarf jayscopycat`: GCC 9.4, exports and symbols ok): mod-ui and JACK accept
a cable from Send to the Return of the same plugin; with Serial the loop is one JACK period (128 frames) longer than Time
(4928 samples at 4800), and through Jays Basement at 0 semitones it is 15840 samples at a Time of 14400 (128 for the period,
1280 for the shifter). Details in `docs/device.md`. The pedal does not compensate it.

Measured in step 4 (`documentation/JaysCopycat/`, 7 charts, numbers from its `summary.txt`): one Analog pass through the pedal
follows the transfer function of its filters to within 0.19 dB (Age 50) and 0.20 dB (Age 100) from 25 Hz to 12.5 kHz;
a held loop at Feedback 100 loses 8.2, 9.3, 11.3 and 17.0 dB in 16 passes at Age 25, 50, 75 and 100 and is bit exact at 1:1;
layering a tone at Feed 100 is held at 0.81, 0.87 and 0.92 where the sum would be 3, 6 and 12; a frozen loop of noise
that entered at a peak of 0.83 (the guard took it to 0.698) stays at 0.698 with a sample difference of 0 for 300 passes;
the first repeat arrives at Time to the sample from 20 ms to 8 s; Serial repeats fall by exactly g per pass and Parallel
grows by |1 + g e^-jw| per pass until the guard takes over. Two findings for the author, nothing changed: the stereo wet
dips by up to 3.6 dB at Width 50 (the crossfade between the mono wet and the decorrelated one is not power preserving),
and in Parallel the wet is the unguarded sum of the repeat and the Return, so a runaway reaches an amplitude of about 2.0
(+6 dBFS) at the output while the loop itself is bounded below 1. Age 0 is not flat at the band edges (-3 dB at 20 Hz,
-2 dB at 20 kHz per pass).


Measured in step 5: with the new designation `beatsPerBar` mod-ui lists the port with `time#beatsPerBar` and fills it from
`transport-bpb`; Jays Copycat at Sync Bars, Bars 1/2, Feedback 100 repeated every half bar of the board's meter to the
sample: 3 beats at 120 bpm 36000 samples, 3 at 90 bpm 48000, 4 at 120 bpm 48000, 7 at 120 bpm 84000 (2026-12-21,
`docs/device.md`). A bar count that does not fit in 8 s falls back to the longest one that does (`barSamples()`); Beats
per bar is clamped to 1 to 16. Three pedal tests, one host test and two generator tests cover it.

Measured in step 7 (2026-12-21): device test `tools/jp.py test-device jayscopycat` all green (levels within 0.001 dB of the
Mac, a held 1:1 loop bit for bit over 18 passes, an Analog one -12.3 dB after 18 passes at Age 100, Sync Bars to the
sample at 3 beats 120 and 90 bpm and 7 beats 120 bpm, Parallel unpatched exactly Time, Serial through a cable +128
samples, three knobs and Hold addressed, no xruns, journal clean). Findings: bypassed, only Out L carries the input
(the host copies input i to output i, Out R gets the Return); the jump test needed a factor of 1.5 instead of 1.3
(Feedback 1.35, Diffusion 1.32: the amplitude of a loop itself moves). Performance (`plugins/jayscopycat/performance.json`):
5.1 points at the defaults, 5.6 to 5.7 with Repeats Analog, 5.0 with Loop FX Serial or Parallel unpatched, 0.7 with a
silent input; 1568 kB allocated, 42 kB binary, no xruns. The sanitizer build (`mac-asan`) passes for the pedal tests.

## Next

- Jays SpringTank: the kick from outside through a CV input port (`cv-ports-in`, `docs/plugin-json.md`; the
  Dwarf's CV jacks are not used yet) rather than a second audio input (the author, 2026-12-16).
- `jp.py`: warn when a bundle in `build-dwarf/bundles/` is older than the generator or its
  templates (siggen and meter went to the device with the modgui from before the drag-handle
  fix until Jays Twin step 3).
- Eigenghost: the author's listening test in Reaper (the bundle is installed on the Mac) and on
  the Dwarf (the test board is loaded, knob 1 wet, knob 2 decay, footswitch B bypass).
- A look at the new pedal faces in the device web UI (step 13: absolute positions, faces
  190 to 280 px wide); readability of labels at mod-ui's 100 % zoom (pedals at half size).
- Publishing on krachpedale.de: `HOMEPAGE` and possibly `URI_BASE` (a URI change breaks
  saved pedalboards; decide before a release).
- `lua-editor/`: a desktop editor for the plugins' Lua scripts (PySide6, ssh to the Dwarf; `lua-editor/README.md`,
  `PLAN.md`). The tree has `repo/` (the plugins' `scripts/`, editable) and `device/` (ssh, connected on first use);
  push to a user slot, pull, remove from device, push on save, an Activity list and explained errors, auto indent, F1 opens
  the plugin's API as an HTML page in the browser (tested on the Dwarf at the file level; the author's try-out of the whole loop is open). The page also shows each plugin's examples and complete factory scripts, with "Used in" links, and Help > Copy API brief for an LLM builds one Markdown text (guide, API, examples). Open: packaging (PLAN.md
  milestone 8) and the DoD items (references).
- More plugins; each gets its page with techniques, a performance measurement and, when it
  has a pedal face, a snapshot.
- Effect coverage (`docs/effects-coverage.md`): the classic effects against the plugins. Uncovered, for the author to pick from: a slicer (asked for by the author, 2026-12-21), a flanger, an envelope filter, drive pedals, a stand-alone compressor, gate and EQ.
- Morphexsynth round robin: instead of the same start phase for every note (step 2 above), the start phase of the oscillators
  could be spread in a controlled range, for example +-30 degrees, taking the voices in turn (or the notes of one pitch in
  turn), so that repeated notes of one pitch differ slightly and add up less coherently, the way a sampler's round robin does;
  the range would be a setting (0 degrees is the behaviour of step 2).
- Lua scripting examples and AI guide: done for the three scripted plugins (`plugins/<name>/scripts/examples/`, seven each,
  and `AGENTS.md`, shipped in the bundles; checked by `lua-editor/tests/test_examples.py` and by a unit test per plugin).
  Open: one example per plugin tried and listened to on the Dwarf, and the practical test of the guide (an assistant
  given `AGENTS.md`, `API.md` and the examples writes a small script per plugin, `<name>.log` clean).
- Lua scripting: the plan (steps 1 to 10) is done. Candidates for later (`docs/outlook-lua.md`): a Script Shaper (a distortion curve that a script samples into a table at load; Lua computing arrays at load could also give custom wavetables), scripted macros on the existing effects, the morph position as a target of the routing slots (Y, Z, velocity), `OnTick` without a wake-up per tick when no key is held.
- A cross-built benchmark that times `run()` per plugin on the device (cycles per sample), to
  separate the DSP's cost from mod-ui's DSP load figure (`docs/device.md`).
- L2: the host tests against the Dwarf binary in the container.
- REAPER: scripted renders of test projects (ReaScript), if listening tests need repeating.
- Look up which versions mod-ui calls "stable" before a release.
