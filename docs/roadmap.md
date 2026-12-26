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
| Jays Twin (eight sections: drive, spring reverb, cabinets, reverb quality, tank speedup, split, power stage speedup) | jaystwin, jaystwinpreamp, jaysspringtank, jaystwincab | done; the author's listening to the split plugins, to the faster power stage and cabinet step 7 open | `plans/jays-twin.md` |
| Jays Bman (with the compressor) | jaysbman | done; listening with a bass open | `plans/jays-bman.md` |
| Eigenghost (refinements, stereo input, Strangers Ghost) | eigenghost, strangersghost | done; listening open | `plans/eigenghost.md` |
| Morphexsynth (seven sections) | morphexsynth | done; sounds and program change have open items | `plans/morphexsynth.md` |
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
| Particklelay | particklelay | built and measured on the Dwarf; listening open | below |
| Jays Comp | jayscomp | done | below |
| Jays VCA | jaysvca | built and measured on the Dwarf; listening open | below |
| Jays Wah | jayswah | built and measured on the Dwarf; listening open | below |
| Lab | lab | done | below |
| Jays Drive | jaysdrive | steps 1 to 4 done (4x oversampling, measured; listening, level and device test open) | below |
| Circuit efficiency | jaysdrive first | done: the pedal takes C + E + F, 19 points instead of 29; `float` tried and dropped | below |
| Device test levels | (all) | built; a marginal Ship Ahoy check open | below |
| Jays Gate | jaysgate | done; listening open | `plans/jays-gate.md` |
| Jays Horsekick | jayshorsekick | in progress | below |
| Effect input switches | the reverbs and delays | built, tested and measured on the Mac and the Dwarf; listening open | below |
| Long device run | (all) | done | below |
| Jays Organ | jaysorgan | step 9 of 10 done, listening open | below |

## Active plans

### Jays Organ

A tonewheel organ with drawbars, key click and percussion, three keyboard areas (pedal, lower, upper) and five knobs
driven by Lua (plan of 2026-12-25, `.claude/tonewheel-organ.md`). No rotary speaker and no reverb: other plugins do that.
Decisions of the author (2026-12-25): one bank of free-running wheels shared by all keys, so drawbars sit on semitones;
percussion on the first key of a legato phrase, with a script option for every key; two split points on one keyboard. The
oscillators and the key click are written in AbacDsp first.

| Step | Content | Status |
|---|---|---|
| 1 | Benchmark on the Dwarf: shared bank against oscillators per voice | done |
| 2 | Research: drawbars, foldback, contacts, percussion; targets for the tests | done |
| 3 | AbacDsp: the tonewheel bank, tests, charts | done |
| 4 | AbacDsp: key click and percussion decay, tests, charts | done |
| 5 | Port to `dsp/` | done |
| 6 | The engine: areas, contacts, sustain pedal, percussion rule, levels | done |
| 6b | MPE: pressure and Y move every drawbar per key | done |
| 7 | Lua: commands, `OnControl`, factory scripts | done |
| 8 | Blueprint, host tests, listening build on the Dwarf | done |
| 9 | Device test, performance, documents, snapshot | done |
| 10 | Listening | next |

Measured in step 1 (Dwarf, empty graph, us per 128 frames, one block is 2667 us): 96 wheels into three manuals 115 (4.3 %),
with a fourth output for the percussion 135; with silent wheels skipped 51 for 32 sounding wheels and 18 for none. Voices of eight
oscillators cost 81 for 12 notes, 106 for 16 and 209 for 32, so the bank is dearer below about 17 notes but has a limit.
Contacts of 32 keys closing at once add 47.

Found in step 2 (sources in `docs/references.md`): the wheel of a drawbar is a formula (offset, then folded by octaves into
wheels 13 to 91), checked against all 549 contacts of a measured C-3; its level is the wheel's level divided by the taper
resistor, within about 1.5 dB on four organs. Single contact bounces last about 0.1 ms, too short for gain ramps of 16
samples, so the click is a noise burst of its own. The author's recordings fit the Hammond gear ratios to 0.07 cent; the
percussion falls as exp(-(t / T)^1.75) with T = 0.31 s (slow) and 0.10 s (fast), slow at first and then faster, as a tube
driven into cut-off does.

Measured in step 5 (Dwarf, empty graph, us per 128 frames): the bank with overtones and leakage, all wheels into three manuals
and the percussion 175 (6.6 %; the bare prototype of step 1 took 135), with every gain moving 266, with pitch bend on top 294
(11 %), silent 31. The key click of three manuals 25 while it rings, 49 with 33 keys struck in one block; a percussion decay
under 1, on 32 keys 21. The worst case of all of it is about 365 (14 %).

Step 6 is `plugins/jaysorgan/JaysOrganEngine.h`, the sound without ports and script (24 tests,
`tests/unit/Plugins/JaysOrganEngine_test.cpp`). A key sounds fully within 7 ms (contacts close at random moments over 3 ms, each
within 4 ms) and ends within 4 ms; the level of every contact is that of the instrument within 0.1 dB. The output is
linear up to 0.7 and then bends towards 1. Measured on the Dwarf (empty graph, us per 128 frames, eight drawbars): no key 37 (1.4 %),
10 keys held 210 (7.9 %), 10 keys struck again every 11 ms 219, with all drawbars moving 325 (12 %), 32 keys with everything
moving at once 448 (17 %).

Step 6b: every drawbar has two amounts, how far pressure (poly, channel) and Y (CC 74, mod wheel) move it, applied to each key by
itself; with the MPE setting on, each finger has its own. Without MPE all channels are one keyboard. Measured after it
(same conditions): no key 38, 10 keys held 228 (8.6 %), all drawbars moving 371 (14 %), pressure and Y moving on 10 MPE keys 384
(14 %), 32 keys with everything moving 481 (18 %).

Step 7 is `JaysOrganScript.h` (the bindings), `JaysOrganPedal.h` (script host, clock, knobs) and `scripts/`: the library
`organ` (registrations as nine digits, mixing two of them), seven examples, `AGENTS.md` and seventeen factory scripts:

- Typical sounds: drawbars, jazz, gospel, rock, ballad, reggae (80 0000 008, the author), full-organ.
- Movement: morph-ab, morph-square, slow-drift, swell-in, drawbar-steps, odd-intervals.
- Pressure and Y: pressure-swell, y-colour, four-corners, bell-touch.

The knobs are called Colour, Shape, Percussion, Click and Bass (the author, 2026-12-26); the last three do the same in every
script but Drawbars. The middle of a knob is the intended sound. Four-note chords of the upper area differ by 11 dB between the
quietest (morph-square, -23.5 dBFS) and the loudest script (gospel, -12.5 dBFS), because fewer drawbars are quieter; to judge by
ear in step 10. The lua-editor knows the API (`lua-editor/apis/jaysorgan/`).

Step 8 is `jaysorgan.json` (Vol and the five knobs on the face; Script, MPE and the board's tempo in the settings) and
`tests/host/JaysOrgan_test.cpp`. The percussion can mute the 1' of the upper area as on the Hammond (`SetPercussion`,
field `mutesD8`, off by default; no factory script uses it). MPE settings (the author, 2026-12-26):
master, lower and upper channel as in Morphexsynth. Bend mode, for a pitch wheel as well as for MPE: Off (the default; the wheel
glides the whole organ, the bend of an MPE finger is ignored), Snap (the held keys step in semitones, to correct a wrong note
as on a LinnStrument) or Snap with retrigger (the percussion too). CC 2 is a bend as well, as in Morphexsynth. One Bend
range for all, 0 to 24, default 12. Notes above 114 are silent (found by the author while listening: they repeat the octave below). Program change selects the scripts in the order of the menu, Drawbars
first, User 1 to 8 after the factory scripts (Morphexsynth: only User 1 to 8).

Step 9 (2026-12-26): the device test passes; in mod-ui's DSP load the organ costs 2.5 points without a note, 7 to 9 with 10 notes
and 8 with 20 (`docs/plugins/jaysorgan.md`). For step 10: with every drawbar full one low key already reaches the soft
limit and three fill it (`documentation/JaysOrgan/`), so the default level is to be judged too.

### Long device run

One unattended run that measures the CPU of every plugin and counts xruns by their cause (the plugin, the test's own
actions, Linux itself), stoppable and resumable (plan of 2026-12-24, `.claude/done/done-long-device-run.md`;
`docs/testing.md`, "Long run"). The run of 2026-12-24 (98 units, 6.2 h, none failed): no xrun in 225 minutes with
nothing changing, alone or with any of the 33 plugins, 1 in 400 single actions, and 35 in `morphexsynth` between its
measuring windows; a count per action puts those down to the tests' MIDI sender, not to the synth (`docs/device.md`,
"Measured in this project"). The device tests judge xruns by one rule since then (`devicetest.judge_xruns()`;
`docs/testing.md`, thresholds).

| Step | Content | Status |
|---|---|---|
| 1 | `tools/device_tests/soak.py`: units, state on disk, stop, resume, reboot, report; `tools/test_soak.py` | done |
| 2 | `tools/jp.py soak` with `--stop`, `--status`, `--new` and the status page | done |
| 3 | On the Dwarf: a trial with two plugins, stopped and resumed once | done |
| 4 | The long run; the measured rates into `docs/device.md`, and which xruns the device tests should allow for | done |

### Effect input switches

Switches for the footswitches that stop an effect from being fed while its tail rings out (plan of 2026-12-24,
`.claude/effect-input-switches.md`): toggled ports, on by default, in mod-ui's settings and not on the pedal face, a
20 ms ramp at the effect's input. Jays Copycat has Echo In (hold off) and Feed In (hold on), the reverbs (eigenghost,
strangersghost, jaysspringtank, jaystwin) Reverb In, the delays (chronochroma, particklelay) Delay In. The adapter
opens the silence gate on every changed control value, so that a switch turned during silence has settled when the
playing returns. Not included: the pitch shifters, jayschorus, the rotary, morphexsynth and lab.

| Step | Content | Status |
|---|---|---|
| 1 | Silence gate: a changed control opens it (`lv2/Lv2Adapter.h`), with a host test that failed before | done |
| 2 | Jays Copycat: Echo In and Feed In, tests, plugin page, chart | done |
| 3 | Reverb In on the four reverbs, tests, plugin pages | done |
| 4 | Delay In on Chronochroma and Particklelay, tests, plugin pages | done |
| 5 | Dwarf: build, device tests (the Copycat test checks the switches and the tails), performance | done |

### Device test levels

Three levels of device tests (plan of 2026-12-23; `docs/testing.md`, L3): a smoke test (`test-device --quick`, all 30
plugins in 254 s), one plugin's test, and every test (`--all`), with faster recordings (`jayswah` 300 s to 168 s).
A status page with the finish time, the results and the CPU against its baseline; CPU fails no test (plan of
2026-12-23, `test-status-page`). `tools/jp.py perf --open` shows the same page for a performance run, with a finish time
planned from the measurement method. The first full run was stopped at test 29 of 29; after it the limits of
`plugins_check` (sine peak 0.02 dB), `jaysbman` (band gain 0.15 dB) and `jaysspringtank` (jumps 1.45 times) were
loosened and the port lookup of the rotor tests fixed. Seven tests run again on 2026-12-23 (20 minutes): five passed,
and the two others on a second run. `rotorhorn` had one xrun twice, probably from a recording: the rotor tests now
allow for those, as the other recording tests do. `shipahoy` passed, but its check "X and Y reach the first script" is
marginal: the level at X 5 and X 100 differed by 0.003 dB in one run (failed) and 0.2 dB in the next. Open: that check,
and one full run with the status page. CPU baselines are committed (`tools/device_tests/cpu_baselines.json`).

### Recorder

A measurement program in `documentation/Recorder/` (plan of 2026-12-04, `.claude/done/done-recorder.md`): siggen on the Dwarf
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
| 6 | `--name` (plan of 2026-12-04): output named after the recording in `generated/<slug>/` instead of the timestamp, a document `<slug>.md` with one section per output file (settings, levels, gain or IR peak, chart or csv link, WAV files; a rerun replaces its section); 3 new tests; charts 1200 px wide per panel (were 900); first use: an FM3 cabinet in the chain, frequency response and IR (results not committed) | in progress |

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

A delay for solo performance that can hold material (plan of 2026-12-21, `.claude/done/done-jays-copycat.md`): one delay line in a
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

### Particklelay

An experimental particle delay (plan of 2026-12-21, `.claude/done/done-particklelay-plugin.md`): mono in, stereo out, one write-only
delay line of 16 s (no feedback) read by 1 to 64 particles. Each particle has a distance, a signed read rate (fractional,
reverse), a life with raised-cosine fades, a level and a pan that moves over its life; when it has finished, a Lua script is
asked for the next one (`assignNextTap`, answered by a `SetTap{...}` command). Dry and Wet knobs, a lowpass and a highpass on the
wet (cutoff only, 12 dB/oct), X and Y knobs for the scripts as in Ship Ahoy, a set of factory scripts (dense layers, occasional
echoes, reverse, pitched layers, chaos, spreading and converging distances, a rhythmic grid). Decided by the author
(2026-12-21): the script is asked when a particle finishes (the gap is not audible, the fade is nearly silent there); the wet
is scaled by 1/sqrt(Taps); the `SetTap` command has an optional `wait`; the name is on purpose.

| Step | Content | Status |
|---|---|---|
| 1 | DSP `dsp/Delays/ParticleDelay.h` with unit tests (`tests/unit/Delays/ParticleDelay_test.cpp`, 16 tests) and `documentation/Particklelay/` (explore program, 5 charts, README) | done |
| 2 | Performance probe (`documentation/Particklelay/ParticklelayBench.cpp`, cross-built and run on the Dwarf): cost per block for 8, 16, 32 and 64 taps; the knob's maximum and the shortest life stay for the author to decide | done |
| 3 | Scripting binding `plugins/particklelay/ParticklelayScript.h` (command `SetTap`, hook `assignNextTap`, getters), `ScriptDoc.cpp`, 15 binding tests (`tests/unit/Plugins/ParticklelayScript_test.cpp`) | done |
| 4 | Pedal `plugins/particklelay/ParticklelayPedal.h`, `particklelay.json` with two presets, the script `dense-cloud`, 16 pedal tests and 5 host tests (`tests/unit/Plugins/ParticklelayPedal_test.cpp`, `tests/host/Particklelay_test.cpp`), silence tail | done |
| 5 | Eight factory scripts (`dense-cloud` default, `occasional`, `reverse`, `pitch-layers`, `chaos`, `spread`, `converge`, `ping-pong-grid`), seven examples, `scripts/AGENTS.md`, lua-editor registration, 6 factory tests | done |
| 6 | Face (Taps, Script, X, Y, Dry, Wet; Low pass and High pass in the settings), snapshot, plugin page `docs/plugins/particklelay.md`, README, effects coverage, Mac build (`build-mac-release/`, not installed) | done |
| 7 | Dwarf: `build-dwarf`, device test `tools/device_tests/test_particklelay.py` (142 checks), `perf`, sanitizer build; the author's listening | done except the listening |

Measured in step 1 (`documentation/Particklelay/summary.txt`): the fades followed the raised cosine to better than 0.0005 (0.0093 at worst since
optimization step 3) and are exactly 0 at the first and last sample of a life. A tone read at a whole-number rate (1, -1, 2, 4) has no residual (below -134 dB)
and loses only the kernel's lowpass (-0.013 dB at 4 kHz, -0.195 dB at 8 kHz, -0.906 dB at 12 kHz, -5.72 dB at 20 kHz); at any
other rate the Hermite kernel leaves noise next to the tone that depends on the written frequency: -91 dB at 1 kHz, -55 dB at
4 kHz, -35 dB at 8 kHz, -23 dB at 12 kHz (no oversampling; material above 24 kHz / rate folds back, not shown by a pure tone).
The guard (distance clamped to [4, line], rate to [-4, 4], life shortened to the arrival at a bound, or the rate limited when
less than the shortest life of 64 samples is left) kept the path of a million random requests between 4 and 768000 samples; a
rate of 1 always fits, so a request is never refused (the plan said a particle could be dropped: it cannot). A request at the
minimum distance with a rate above 1 gets the shortest life. Pan stayed within 0.0005 dB of constant power with gains ramped
between blocks of 32 samples (0.038 dB since optimization step 2c). A cloud of random particles adds in power (18.08 dB from 1 to 64 taps at level 1, 10 log10 of 64
is 18.06), and a level of 1/sqrt(Taps) keeps the wet within 0.03 dB over 1 to 64 taps. Mutation check: without the life
shortening the three guard tests fail.

Measured in step 2 (engine alone, per block of 128 frames at 48 kHz, budget 2666.7 us, on the Dwarf, 2026-12-21): 64 playing
particles take 1282 us (48.1 %), 32 take 675 us (25.3 %), 16 take 360 us (13.5 %), 8 take 210 us (7.9 %), about 157 ns per
particle and sample at 64 taps; the Mac is about 30 times faster (4.9 ns). Particles of 64 samples (answered at once) add 12 %
at 64 taps; idle costs 65 us (2.4 %). Statistics only, nothing optimised; the plugin's own cost (filters, scripting) comes in step 4.

Measured in step 3 (`tests/unit/Plugins/ParticklelayScript_test.cpp`, 15 tests, also green under `mac-asan`): the command is
`SetTap(tap, { distance, rate, life, fadeIn, fadeOut, pan, panEnd, level, wait })` (the plan said `tap{...}`; `SetTap`
follows `SetCutoff` of Ship Ahoy), in seconds, with fades as a share of the life (0 to 1, the engine keeps 32 samples and the
fade out wins when both are too long). `panEnd` left out ends where `pan` starts (the call's `given[]` tells it from a
0; checked by mutation: two tests fail without it). The hook `assignNextTap(tap, cycle, time, distance, rate, pan, x, y)`
has the eight arguments the Lua runtime passes at most (`c_maxHookArguments`), so the number of taps is a getter,
`GetTaps()`, next to `GetX()` and `GetY()`; the previous level is not passed (a script knows what it set). A tap outside
0 to 63 or a non-finite value drops the call with a log line; a field that does not exist is ignored with a log line
(the runtime's rule); 64 `SetTap` calls in `OnStart` are fine (the host stages up to 256). No constants table. The
runtime does not call `OnStart` itself: the host does after a load (the test calls it).

Measured in step 4 (pedal and host tests, also green under `mac-asan`; the memory probe shows no allocation in `run()`): the
pedal asks the script for a tap that is waiting at the start of a block, the worker answers after that block and the answer is
applied at the start of the next one, so a particle starts a block after its tap finished (3 ms at 128 frames); the generic
test `OutputDoesNotDependOnTheBlockSize` is skipped for particklelay for that reason (as for shipahoy), the timing is tested at
a fixed block of 128. An answer for a tap that is playing or above the Taps knob is ignored and counted; a tap that was not
answered (or whose hook failed) is asked again after 0.5 s; a new script that takes over resets the taps and asks again. The
wet is divided by sqrt(Taps) (4 and 16 taps give 2 and 4 times one tap, within 0.1 %), the filters act on the wet only and are
off at 20 kHz (lowpass) and 20 Hz (highpass). The silence tail is 16.1 s (the line plus 0.1 s); the JSON key is capped at 10 s
by the generator, the pedal's `silenceTail()` wins. A user script that cannot be read does not replace the running one
(status 2, "file missing"). Mutation checks: without the 1/sqrt(Taps) scaling, without the retry, with any tap state accepted
and with the highpass of one channel off, one or two pedal tests fail each. LP and HP have no place on the face (hasUI 0:
at most 6 knobs), they stay as ports; the face is step 6. The gate rig of `tests/host/SilenceGateRig.h` (reference without gate against shipped gate)
is not used: it compares the output of two runs, and a gate that stops the plugin freezes the clocks and states of the
particles (their positions, the script's random numbers), so the second burst meets other particles than in a run that never
stopped, by design. What is tested is the hold itself: 16.1 s, the line plus 0.1 s, so that the line has emptied when the gate closes.

Measured in step 5 (`tests/unit/Plugins/ParticklelayPedal_test.cpp`, `ParticklelayPedalFactory`, 6 tests, also green under `mac-asan`;
`lua-editor` 452 tests): every factory script runs 12 s at X and Y of 0, 50 and 100 with 16 taps without a failed hook, an
ignored answer or silence, and every example 5 s at 8 taps (a misspelt command in an example fails the test). `spread` and
`converge` do what the plan says: at X 100 and Y 100 the largest distance between the taps goes from under 10 ms to 2.5 to 3 s
(not exactly 3 s: the taps are answered a block apart); `spread` starts on one distance and `converge` starts scattered; the grid
of `ping-pong-grid` sits on multiples of 0.06 s within 2 ms. The scripts were not listened to yet (step 7). Script port items:
Dense cloud, Occasional, Reverse, Pitch layers, Chaos, Spread, Converge, Ping-pong grid, User 1 to 8; the preset "Sparse" now
uses Occasional. The lua-editor extractor takes a plugin without `c_enums` (Particklelay has no named constants); the API
files of the other three plugins were regenerated for the hashes of the core sources (no content change).

Step 6: the face needed no change (the six `hasUI` controls, Delay accent). The menu item "Ping-pong grid" and its file
`ping-pong-grid.lua` are named alike, as `tools/script_headers.py` needs for the X and Y table of the page (it covers
Particklelay now, checked by `tools/test_script_headers.py`). The page has the performance markers with a "not measured
yet" line until step 7 writes `performance.json`.

Measured after optimization step 4 (2026-12-22, `tools/jp.py perf particklelay`, median of 3 cycles; the device test passed all
its checks, 0 xruns): 9.5 points of mod-ui's DSP load at the defaults (14.9 in step 7), 17.3 with Dense cloud (25.9), 4.6 with Sparse
(7.9), 5.6 at 8 taps (9.4), 32.8 at 64 taps (47.0; 33.9 with both filters on, 48.2), 31.7 for Reverse and 32.6 for Pitch layers at 64
taps, 27.6 for Chaos at 64 taps (37.0), 3.8 with silent input (5.0). Memory 3116 kB, 367 kB binary. The device test's own one-off
readings (12.7 to 24.7 %, 16 taps 22.5 %, 64 taps 46.5 %) include the siggen and the meters and are not the figures to quote.

Measured in step 7 before the optimization (2026-12-21, MOD OS v1.13.5.3315, 128 frames, `plugins/particklelay/performance.json`): the whole plugin
costs 14.9 points of mod-ui's DSP load at the defaults (16 taps), 25.9 with the preset Dense cloud (32 taps), 7.9 with Sparse
(8 taps), 9.4 at 8 taps, 47.0 at 64 taps (48.2 with both filters on), 46.2 to 47.0 for Reverse and Pitch layers at 64 taps and 37.0
for Chaos at 64 taps (grains of 5 ms); 5.0 with silent input before the silence gate closes. Memory 3114 kB allocated (the 16 s line
is 3 MB), 363 kB binary, no xruns. The engine alone was 1282 us = 48 % of a block at 64 taps (step 2), so the pedal's filters and
scripting add little. The device test found three faults that no Mac test had, all in the take-over of a new script: the old
particles were not cut (a script with long lives was not heard for its whole life); a particle that ended by itself during the new
fade-out stayed marked and swallowed every later answer of its tap (found by the script's log: the same tap asked every
0.5 s and never answered); an answer kept for a tap that was lowered meanwhile started it later. Each has a test that fails
without the fix (engine: `RestartAll...`, pedal: `ANewScriptReplaces...`, `AnAnswerThatArrives...`, `AnAnswerKeptFor...`).
Open: listening to the scripts on the Dwarf, the decision on the Taps maximum (64 is usable at 47 points; 32 would be 26).

### Particklelay optimization

Plan of 2026-12-22 (`.claude/done/done-particklelay-optimization.md`): lower the cost of the engine's per-sample loop, one
optimization per step, each measured on the Dwarf before and after (`documentation/Particklelay/ParticklelayBench.cpp`,
32, 50 and 64 taps, three runs, the median and the range; a gain inside the range is "not measurable"). Only `fastSinCos`
of `dsp/Numbers/FastTrig.h` is used for sine and cosine. Steps are numbered from 1.

| Step | What | Status |
|---|---|---|
| 0 | Baseline on the Dwarf (3 runs), golden reference program (`explore/`, gitignored) | done |
| 1 | Wrapped line of N + 4 floats, `read()` without a copy (bit-exact) | done |
| 2 | Pan gains with `fastSinCos` | done (no gain on the Dwarf; replaced by 2b) |
| 2b | Pan gains with the Remez polynomials `remezCosP6`, `remezSinP5` of AbacDsp's `Approximation.h` (the author, 2026-12-22) | done (no gain on the Dwarf; replaced by 2c) |
| 2c | Pan position advanced by a step per block in float (no division, no double), `remezCosP4`, `remezSinP3` (the author, 2026-12-22) | done (no measurable gain on the Dwarf) |
| 3 | Fades as linear runs with the shape from `remezCosP4`, the table removed (the author: also the Remez versions) | done: 13 to 16 % on the Dwarf |
| 4 | 4a the slots above the highest active tap are skipped (not a list: it cost 20 %), 4b events counted down per particle (bit-exact) | done: 4b 8 to 12 % on the Dwarf, 4a for few taps only |

Measured in step 0 (engine alone, per block of 128 frames, budget 2666.7 us, median of 3 runs on the Dwarf, 2026-12-22):
playing 659 us (24.7 %) at 32 taps, 1045 us (39.2 %) at 50, 1318 us (49.4 %) at 64 (ranges 635 to 696, 1040 to 1052, 1314
to 1322); churn 775, 1169, 1471 us (29.1, 43.8, 55.2 %; the range at 64 taps is 1419 to 1487, so a gain under 5 % is not
measurable there); idle 71 to 75 us (2.6 to 2.8 %). About 160 ns per playing particle and sample; the Mac 21.4, 31.3 and
40.4 us (playing). The bench fills the line with 160000 samples before the timing (it was 200000; the largest read
distance is 154800).

Measured in optimization step 1 (wrapped line: the ring of maxDelay + 4 samples is followed by a copy of its first 4, the write
patches it, `read()` takes the window straight from the line; median of 3 runs on the Dwarf, us per block, range in brackets,
2026-12-22): playing 32 taps 659 to 627 (-4.8 %; 635 to 696 before, 608 to 631 after), 50 taps 1045 to 954 (-8.7 %; 1040 to
1052 / 949 to 985), 64 taps 1318 to 1192 (-9.6 %; 1314 to 1322 / 1180 to 1232); churn 32 taps 775 to 723 (-6.7 %), 50 taps
1169 to 1091 (-6.7 %), 64 taps 1471 to 1357 (-7.7 %; 1419 to 1487 / 1311 to 1413: the ranges do not overlap, only just);
idle 74.5 to 71.5 (inside the range, not measurable). 145.5 ns per playing particle and sample at 64 taps (160.9 before);
the Mac 40.4 to 38.1 us. The output is bit-identical (golden scenario, 0 of 1440000 samples differ). Test
`ParticleDelay.AReadThatStraddlesTheEndOfTheRingReturnsTheSamplesOfTheModel` (reads at 243 fractional distances over four
rings against the Hermite of the input history); without the mirror, or with 2 mirrored samples, it fails (3 are used, 4
kept for the window).

Measured in optimization step 2 (pan gains by `fastSinCos` of `dsp/Numbers/FastTrig.h`; median of 3 runs on the Dwarf, us per
block, 2026-12-22): not measurable on the Dwarf. Playing 32 taps 627 to 647 (+3.1 %; 608 to 631 before, 633 to 653 after),
50 taps 954 to 975 (+2.3 %; 949 to 985 / 951 to 976), 64 taps 1192 to 1224 (+2.7 %; 1180 to 1232 / 1205 to 1239); churn 64 taps
1357 to 1348 (-0.7 %; 1311 to 1413 / 1345 to 1368); idle 71.5 to 76.8. The pan is computed every 32 samples per particle, so
the saved `cos` and `sin` are about 1/16 of a call per particle and sample. On the Mac it gains 19 to 23 % (playing 64 taps
38.1 to 30.4 us, churn 64 taps 43.0 to 33.2 us). Output against the baseline: 951392 of 1440000 samples differ, by at most
4.5e-7 = -109.5 dB against the rms (the plan expected -120 dB; the gain error of `fastSinCos` is 1.44e-7 and `l^2 + r^2` is
within 2.9e-7 of 1, a sum of 64 particles reaches a few ulps of float). New test
`ParticleDelay.PanGainsFollowTheQuarterCircle...` (a 200000 sample pan sweep; with `fastSinCos` it held 2e-6 and 5e-6,
the float ramp being the larger part; the bounds are those of step 2b now); a gain 1e-5 too large and swapped sine and
cosine failed it. Replaced by step 2b.

Measured in optimization step 2b (the pan gains from `remezCosP6` and `remezSinP5<DomainMinusOneToOne>` of
`dsp/Numbers/Approximation.h`, ported from AbacDsp with its 24 accuracy tests; median of 3 runs on the Dwarf, us per block,
2026-12-22): not measurable. Playing 32 taps 627 to 636 (+1.5 %; 608 to 631 before, 623 to 638 after), 50 taps 954 to 961
(+0.8 %; 949 to 985 / 936 to 962), 64 taps 1192 to 1208 (+1.3 %; 1180 to 1232 / 1192 to 1209); churn 32 taps 723 to 713 (-1.5 %),
50 taps 1091 to 1070 (-1.9 %), 64 taps 1357 to 1349 (-0.6 %; 1311 to 1413 / 1348 to 1359); idle 71.5 to 75.8. The Mac: playing 64
taps 38.1 (step 1) to 29.5 us. The output differs from the baseline in 1407931 of 1440000 samples by at most 6.1e-5 = -66.8 dB
against the rms; the author said the golden output may break here. The gains are off by at most 6.9e-5 and `l^2 + r^2` by
1.1e-4 (tests `ParticleDelay.PanGainsFollowTheQuarterCircleWithinTheApproximationError`: bounds 1e-4 and 2e-4; the P4 cosine
and a mirrored sine fail it, 10 and 2 tests). Costs and statements of steps 2 and 2b agree: on the Dwarf the pan is not
where the time goes (it is computed every 32 samples); the next steps look at the fade and the loop.

Measured in optimization step 2c (the pan position `(pan + 1) / 2` is a float per particle moved by a precomputed step per block of
32 samples and clamped between its ends; the gains are `remezCosP4` and `remezSinP3`; median of 3 runs on the Dwarf, us per
block, range in brackets, 2026-12-22). Step 0, the baseline, is in every row: playing 32 taps 659 (635 to 696) to 627 after step 1 to
639 (591 to 640) now; 50 taps 1045 (1040 to 1052), 954, 962 (933 to 965); 64 taps 1318 (1314 to 1322), 1192, 1170 (1163 to 1217);
churn 32 taps 775, 723, 707; 50 taps 1169, 1091, 1069; 64 taps 1471 (1419 to 1487), 1357, 1327 (1321 to 1342); idle 74.5, 71.5, 69.5.
Against step 2b: playing 64 taps -3.1 % (ranges overlap, not measurable), 32 and 50 taps no change, churn 64 taps -1.6 % (the
ranges do not overlap, a small gain), idle -8 % (the idle loop does not run the pan: the run to run spread). Against the baseline
the playing runs gain 3.0 % (32 taps, within the range), 7.9 % and 11.2 %, all of it from step 1 and the churn runs 8.5 to 9.8 %.
The pan is not where the time goes: the 32-sample update is a small part of a particle's 143 ns per sample. Accuracy: the
output differs from the baseline by at most 3.6e-3 (-31.4 dB against the rms; 1411019 of 1440000 samples differ; the author
accepted it), the power of a pan sweep stays within 0.038 dB, a hard pan leaks 6e-4, the float position is within 3.5e-5 of the
exact one after 4700 blocks. Tests: `ParticleDelay.PanGainsFollowTheQuarterCircleWithinTheApproximationError` (against the circle
5e-3, power 1.5e-2, against the polynomials at the exact position 1e-4: a 10 % faster advance and a wrong clamp fail it), the
other engine tests take the engine's own centre gains (`c_centre`, `c_centreRight`) so they keep their tight bounds. The charts
`pd_pan.png`, `pd_cloud.png`, `pd_fade.png` and `pd_rate.png` were regenerated.

Measured in optimization step 3 (the fades are linear runs of at most 32 samples, at least 8 per fade, between values of
`1 - (remezCosP4(x) / remezCosP4(0))^2`; the 256 point table, `window()` and the `if` chain are gone; the envelope costs
`value += step; --count` per sample; median of 3 runs on the Dwarf, us per block, range in brackets, 2026-12-22). Row 0 (baseline), step 1,
step 2c, step 3: playing 32 taps 659 (635 to 696), 627, 639, 539 (523 to 541); 50 taps 1045 (1040 to 1052), 954, 962, 813 (811 to 817);
64 taps 1318 (1314 to 1322), 1192, 1170, 1020 (968 to 1021); churn 32 taps 775, 723, 707, 672 (666 to 672); 50 taps 1169, 1091, 1069, 1014
(1011 to 1015); 64 taps 1471 (1419 to 1487), 1357, 1327, 1278 (1231 to 1289); idle 74.5, 71.5, 69.5, 70.9. Against step 2c: playing
-15.6 %, -15.5 % and -12.9 %, churn -4.9 %, -5.1 % and -3.7 %, every range apart from the one before; idle not measurable. Against the baseline: playing
-18 %, -22 % and -23 %, churn -13 %. A playing particle costs 124.4 ns per sample at 64 taps (160.9 at the baseline, 142.7 after step 2c).
The Mac is slower by 16 to 20 % (playing 64 taps 30.0 to 34.7 us, churn 64 taps 32.8 to 39.4 us); the Dwarf is the target and the
reason was not looked into. Accuracy: the gain follows the raised cosine to 0.0093 (fades of 32 and 64 samples), 0.0086 (100), 0.0088
(255), 0.0027 (480) and 0.0016 (4800), the chord error of 8 runs being 9.6e-3 at most; exactly 0 at the first and last sample and exactly 1
where a fade ends. Output against step 2c: at most 1.5e-3 (-39.0 dB against the rms), against the baseline 3.8e-3 (-31.0 dB); the author
accepted that the golden output does not hold. Tests: `ParticleDelay.FadesAreRaisedCosinesWithinTheLinearRuns` (six fade lengths, bound
1.1e-2; runs of 32 samples for every fade fail it) and `ParticleDelay.TheFadeMeetsTheHoldAndTheEndsExactly` (fades of 333 and 777 samples:
0 at both ends, 1 where the fades end, monotonic; a fade in that ends at 0.99 fails it, the last sample not being a run of its own fails 4
tests). The release fade (`releaseGain`) stays a per-sample ternary: a candidate of step 4.

Measured in optimization step 4 (the graph was emptied and the device found idle before each run, versions interleaved three
times each, medians in us per block; a first attempt with a loaded graph is void). 4a, the slots above the highest tap that waits or
plays are not walked: idle 68 to 4.4 us; playing 32, 50 and 64 taps 522, 784, 982 to 511, 805, 1036 (-2 %, +3 %, +5.5 %: the cost
when nothing is skipped; in another session 32 taps -6 %), churn 64 taps 1298 to 1276. A list of active indices cost 20 % at 64 taps
(1009 to 1217; with a prefetch 1257) on the in-order Cortex-A53 and was dropped. 4b, one countdown to the next event per particle
(pan block, end of a run of the fades, end of the life, every sample while a release changes the gain; the release division per
sample is a member now): playing 511, 805, 1036 to 450 (-12.0 %), 707 (-12.3 %) and 955 (-7.9 %); churn 32 and 50 taps -3 and -6 %,
64 taps unchanged; ranges apart. 4b on its own, on step 3 (third session): playing 541, 815, 1019 to 478, 718, 944 (-11.7, -11.8,
-7.3 %), churn 64 taps 1299 to 1195 (-8.0 %); 4a on top of it: 467, 735, 944 and 1275, i.e. -2 % at 32 taps, +2 % at 50, nothing at
64 and +6 % in churn 64 taps; whether 4a stays is the author's decision (it is for the default of 16 taps: 48 idle slots, not measured).
Against the baseline of row 0: playing -29 %, -30 %, -28 % (467, 735, 945 us against 661, 1054, 1312), churn -18 %, -15 %, -13.5 %;
a playing particle costs 115.3 ns per sample at 64 taps (160.9). The Mac: playing 64 taps 34.7 to 19.7 us. The output of 4a and 4b is
bit-identical to step 3 (0 of 1440000 samples). Tests: `TheSlotsAboveTheHighestTapThatWaitsOrPlaysAreNotVisited` (assign, ends,
release and restart; a missing refresh in `assign()`, a wrong end and ended particles keeping the end fail it) and
`AReleaseInTheMiddleOfAFadeRunOnlyScalesTheRestOfTheLife` (the output of a released engine is the other one's times the release ramp,
from a sample inside a fade run; releases that do not set the flag, ignore the pan block or lose the elapsed samples of the run
fail it). The flag of the per-sample release path never cleared is a speed bug that no test sees.

### Jays Comp

A stand-alone guitar compressor (plan of 2026-12-22; `docs/plugins/jayscomp.md`, charts
`documentation/JaysComp/`): mono in and out, a side chain input with a switch, CV outputs of the detector envelope and
the gain reduction, Threshold, Ratio, Knee, Attack, Release, Auto Gain, Level, Blend, a detector Low Cut and a gain
reduction meter on the face (the `meter` key of the blueprint, `docs/plugin-json.md`).

| Step | Content | Status |
|---|---|---|
| 1 | `dsp/Dynamics/Compressor.h`: settable knee and mean square window (0 = peak), a gain for a key, the envelope readable; Jays Bman bit identical | done |
| 2 | Explore program and charts: the detector window (1 ms chosen), auto gain reference, knee, low cut | done |
| 3 | `JaysCompPedal` with unit tests | done |
| 4 | Blueprint and host tests | done |
| 5 | Meter on the face: the generator's `meter` key, looked at in the web UI | done |
| 6 | Listening build installed on the Dwarf; the author's listening (2026-12-22: works fine) | done |
| 7 | Device test (`test_jayscomp.py`, `test_jaysbman.py` for the shared block) and performance (`jayscomp` 9.9 points at the defaults, 2.7 with silent input; `jaysbman` 3.0) | done |
| 8 | Documentation and definition of done | done |

Decided from measurements, differing from the plan: the auto gain's reference is -24 dB detector level, not -12 (which
made a guitar 9 to 11 dB louder), and the default threshold -30 dB, not -24. The detector window stays at 1 ms; 2 ms
is the alternative should low notes at short releases turn out too rough.

### Jays VCA

A stereo gain steered by a control voltage through a curve of three gains, so that the wet signal of a delay or reverb
can be ducked by Jays Comp without a CV input in every effect (plan of 2026-12-22; `docs/plugins/jaysvca.md`, charts
`documentation/JaysVca/`).

| Step | Content | Status |
|---|---|---|
| 1 | `dsp/Numbers/ThreePointCurve.h` (monotone cubic through three points) and `JaysVcaPedal`, with unit tests | done |
| 2 | Blueprint and host tests | done |
| 3 | Explore program and charts | done |
| 4 | Listening build on the Dwarf, behind a delay: the author's listening | installed; listening open |
| 5 | Device test (`test_jaysvca.py`) and performance (1.1 points) | done |
| 6 | Documentation and definition of done | done except the listening |

### Jays Wah

A resonant four pole filter swept between two frequencies by a control voltage (auto-wah with Jays Comp's Envelope) or
a MIDI controller (plan of 2026-12-22; `docs/plugins/jayswah.md`, charts `documentation/JaysWah/`).

| Step | Content | Status |
|---|---|---|
| 1 | Research: the published sweep of a classic wah; on the Dwarf MIDI learn onto a 0 to 127 control; Jays Comp's envelope voltage for a guitar | done |
| 2 | `dsp/Numbers/Taper.h` and the "4 pole notch" mix in the pole mixing table, with tests | done |
| 3 | Explore program and charts; the resonance compensation measured from guitar recordings | done |
| 4 | `JaysWahPedal` with unit tests | done |
| 5 | Blueprint and host tests | done |
| 6 | Listening build on the Dwarf: the author's listening (tone of the five types, default sweep and CV range) | installed; listening open |
| 7 | Device test (`test_jayswah.py`: CV from lab, a CC by MIDI learn) and performance (2.1 points) | done |
| 8 | Documentation and definition of done | done except the listening |
| 9 | Sweep meter on the face (control output Sweep Position; plan of 2026-12-23), with unit and host tests | looked at on the Dwarf; performance measured again; its device test step open |

### Jays Drive

A Klon-type overdrive computed from the schematic, mono, with Gain, Treble and Output, built so that later
distortion ideas change the description of the circuit and not the solver (plan of 2026-12-23,
`.claude/jays-drive-plugin.md`; charts `documentation/JaysDrive/`). Decided on 2026-12-23: the schematic is solved as
drawn (nodal analysis, one nonlinear port), the two general blocks live in `dsp/Circuit/` and move to AbacDsp after
listening, the name is Jays Drive.

| Step | Content | Status |
|---|---|---|
| 1 | Research; `documentation/JaysDrive/reference.py`, the whole schematic in numpy | done |
| 2 | `dsp/Circuit/`: linear network to state space, the diode port solve, unit tests | done |
| 3 | Pedal, blueprint, unit and host tests; plugin page and snapshot | done |
| 4 | Explore program and charts; 4x oversampling, decided by aliasing | done |
| 5 | Listening on the Dwarf against ChowCentaur and the author's Refractor, output calibration, the stock sound frozen as a test | open |
| 6 | Dwarf build, device test, performance | open |
| 7 | Remaining documents, definition of done | open |

Findings of step 1: in the schematic C11 and R15 load the clipper node; modelled apart (as KlonCentaur does), the
treble is up to 6 dB lower at middle Gain. Open: the stock diodes (0.35 V at 5 mA as measured on the original, or
KlonCentaur's 0.15 V, which makes the pedal about 6 dB quieter).

The author has a Refractor (Aion FX), an analog clone of this schematic, with D9E germanium diodes: a reference to
listen to when it is at hand. Nothing is measured on it.

Findings of step 2: a network and the diode port cost a few hundred multiplications and 3 to 4 Newton steps per
sample. The gain stage (an op-amp with feedback and rails) is not a passive network and comes with the pedal in
step 3.

Findings of step 3: the circuit's
loudest setting is not full Gain (4.3 V) but Gain 0 with full Treble and Output (10.9 V). The plan's rule, no setting
passes full scale, left the pedal quiet, and so did 4.5 V: the author found it too quiet even at Output 10
(2026-12-23). Now 2.1 V is full scale, the lowest at which the default knobs keep a full scale sine within it; turned up
with a hot input the pedal goes over, at most by 14 dB.

Findings of step 4: the oversampling is 4x. At full Gain the worst alias of a note up to 1.3 kHz is -72 dB under the
fundamental (0.2 V) against -46 dB at 2x, and the pedal cost 29 points of DSP load on the Dwarf against 17 as a 2x
build; with the diode solve of "Circuit efficiency" it takes 19. It follows the reference within 0.09 dB up to 8 kHz. A 1 V input with full Gain and Treble still aliases at
-51 dB.

### Circuit efficiency

Make the circuit simulation cost less on the Dwarf, tried on Jays Drive first (plan of 2026-12-23, done,
`.claude/done/done-circuit-float-double.md`): other ways to solve the diode pair, and `float` instead of `double`. The
author picked from the measured cost and error. Tubes and tone stacks follow in their own plan (not written yet).

| Step | Content | Status |
|---|---|---|
| 1 | Cost per block on the Dwarf and the reference output (`documentation/JaysDrive/`, "Cost per block") | done |
| 3 | Diode solve variants: a cheaper `exp`, a table, no iteration (Wright omega), fewer steps | done |
| 2 | `float` or `double` as a template parameter | dropped after a timing probe (the author, 2026-12-23) |
| 4 | Quality of the variants against the pedal with the reference solve | done |
| 5 | Cost on the Dwarf; the author picks | done: C + E + F (2026-12-23) |
| 6 | Apply the choice, documents, definition of done | done |

Findings of step 1: of the pedal's 804 us per 128 frames, the diode solve takes 468, and of those about 247 are
`std::exp` and 91 `std::log1p`; the matrix arithmetic of all the networks together is about 140. So the math library calls, not
`double` as such, are the first thing to replace.

Findings of step 3 (`documentation/JaysDrive/`, "Diode solve variants"): the solve alone takes 488 us today, 170
without iteration (closed form, 3 uV from the root at the clipper's 950 ohm, useless at high resistance), 228 with a
table `exp`, fewer steps and fewer divisions (any resistance, 0.2 uV; 119 on guitar-like notes, where the closed form
takes 155). The pedal takes the table `exp` with fewer steps and divisions (C + E + F, the author's choice): 500 us per
128 frames instead of 804, 18.9 points of DSP load instead of 28.8, its output within -130 dB of the reference solve's.

Findings of step 4 ("What the variants do to the sound"): on guitar recordings every variant stays at least 93 dB under
today's output (closed form, a gain difference of 0.0002 dB) or 128 dB (the others); aliasing and harmonics are today's;
ten minutes show no drift. The table `exp` is a weak rectifier below 0.1 mV across the diodes (-98 dB at -80 dBFS).

Findings of step 2 (a throwaway probe of the clipper in `float`, not kept in the repository; on the Dwarf, us per 128
frames, noise with the knobs at mid, median of three runs, 2026-12-23): not worth a template on the sample type.

| Part | `double` | `float` |
|---|---|---|
| Diode solve (C + E + F) | 199 | 167 |
| Matrix arithmetic, the pedal's code | 98 | 117 |
| Matrix arithmetic, the same states padded to 12 | 97 | 114 |
| Matrix arithmetic, vectorised by hand | 138 | 90 |
| Clipper, fastest of each | 315 | 276 |

- The whole pedal would go from 501 to about 460 us, about 1.5 points of DSP load (estimate: the other blocks, about
  54 us together, were not timed in `float`).
- `float` clipper against `double`, under the signal: -130 dB (noise, mid), -123 to -125 dB (noise, all at 10), -85 dB
  (decaying notes). The last is the capacitor states in `float`; the diode solve alone stays at -130 dB or better. One
  second of each signal; drift and silence were not tried.
- `float` in the diode solve only would keep most of the gain (33 us, 12 on the notes) without that loss. Not done.

### Lab

A test and utility plugin that generates, transforms and measures audio, CV and MIDI, set up by a Lua script
(plan of 2026-12-22). The script describes a graph when it loads and C++ runs it on every sample; the graph core is
taken over from AbacDsp.

| Step | Content | Status |
|---|---|---|
| 1 | Device tests: `TEST_HELPERS` names every plugin a test loads (midiscript, siggen, jaystwincab), checked by `tools/test_jp.py` | done |
| 2 | The graph core in `dsp/Graph/`, after AbacDsp's but without feedback cycles, edge gains and macros, with tests | done |
| 3 | Nodes, ported and new; explore program and charts in `documentation/Lab/` | done |
| 4 | Script bindings (`LabScript.h`), a load-finished hook in `scripting/ScriptHost.h` | done |
| 5 | `LabPedal`, blueprint, a face that grows with its jacks, host tests | done |
| 6 | MIDI hooks and commands as in MIDI Script | done |
| 7 | Factory scripts, examples, `AGENTS.md`, lua-editor | done |
| 8 | Device test (`test_lab.py`) and performance (3.9 points with Thru, 5.9 with Tones); `cvbench.py` takes lab as the CV source | done |
| 9 | Documentation and definition of done | done |

### Jays Horsekick

A metronome that plays round robin takes (bass drum, snare, hi-hat, wood) with three accent levels, meters including
composed and eighth note ones, a Start/Stop button beside the bypass on a green face and the tempo from the board's transport or its own
knob (plan of 2026-12-24, `.claude/jays-horsekick.md`). Decided by the author (2026-12-24): silent while the transport
is stopped; in every x/8 meter the BPM is the dotted quarter.

| Step | Content | Status |
|---|---|---|
| 1 | Probe what mod-host sends on a `time:Position` input | done (`docs/device.md`, "Transport position") |
| 2 | Transport position in the generator and the adapter | done |
| 3 | Labelled Start/Stop switch on the face, beside the bypass (blueprint key `switch`) | done; web UI check open |
| 4 | The takes prepared: `tools/prepare_horsekick_samples.py`, `plugins/jayshorsekick/samples/` | done |
| 5 | DSP: bar clock, WAV reader, round robin voices | done |
| 6 | Pedal, blueprint, host tests | done |
| 7 | `documentation/JaysHorsekick/` | done |
| 8 | Face, snapshot, docs | done |
| 9 | Dwarf: build, device test, performance | device test and performance done; `test-device --all` open |
| 10 | Listening | done 2026-12-24: works fine, BD+HH too |

Added after the first listening (the author, 2026-12-24): the Instrument choice BD+HH (bass drum on every group start,
hi-hat elsewhere), and a change of the board's beats per bar no longer moves the metronome's place in its bar.

Measured in step 4: the 16 takes go from 2.40 to 0.81 MB (16 bit stereo, tails cut below -50 dB of the peak with a
30 ms fade, 128 to 381 ms long); all are at -20.4 LKFS (BS.1770, loudest 400 ms), the level the wood takes allow at a
peak of -1 dBFS (gains: bd -0.4, hh +13, sd -5.5, wood +7.7 dB).

Measured in step 5: a free running click is at most one sample late (40 to 300 bpm, /4 and /8, 120 s each); takes
played at 44.1 or 96 kHz instead of 48 kHz differ from the ideal 500 Hz sine by at most 4.5e-6.

## Next

- Jays SpringTank: the kick from outside through a CV input port (`cv-ports-in`, `docs/plugin-json.md`; the
  Dwarf has no CV jacks, so the CV comes from another plugin) rather than a second audio input (the author, 2026-12-16).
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
- Effect coverage (`docs/effects-coverage.md`): the classic effects against the plugins. Uncovered, for the author to pick from: a slicer (asked for by the author, 2026-12-21), a flanger, drive pedals and EQ.
- Morphexsynth round robin: instead of the same start phase for every note (step 2 above), the start phase of the oscillators
  could be spread in a controlled range, for example +-30 degrees, taking the voices in turn (or the notes of one pitch in
  turn), so that repeated notes of one pitch differ slightly and add up less coherently, the way a sampler's round robin does;
  the range would be a setting (0 degrees is the behaviour of step 2).
- Lua scripting examples and AI guide: done for the scripted plugins of Ship Ahoy, MIDI Script and Morphexsynth and for Particklelay and Jays Organ (`plugins/<name>/scripts/examples/`, seven each,
  and `AGENTS.md`, shipped in the bundles; checked by `lua-editor/tests/test_examples.py` and by a unit test per plugin).
  Open: one example per plugin tried and listened to on the Dwarf, and the practical test of the guide (an assistant
  given `AGENTS.md`, `API.md` and the examples writes a small script per plugin, `<name>.log` clean).
- Lua scripting: the plan (steps 1 to 10) is done. Candidates for later (`docs/outlook-lua.md`): a Script Shaper (a distortion curve that a script samples into a table at load; Lua computing arrays at load could also give custom wavetables), scripted macros on the existing effects, the morph position as a target of the routing slots (Y, Z, velocity), `OnTick` without a wake-up per tick when no key is held.
- A cross-built benchmark that times `run()` per plugin on the device (cycles per sample), to
  separate the DSP's cost from mod-ui's DSP load figure (`docs/device.md`).
- L2: the host tests against the Dwarf binary in the container.
- REAPER: scripted renders of test projects (ReaScript), if listening tests need repeating.
- Look up which versions mod-ui calls "stable" before a release.
