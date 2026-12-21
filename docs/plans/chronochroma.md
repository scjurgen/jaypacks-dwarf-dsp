# Plan: Chronochroma and Chronochroma MIDI

A finished plan moved out of `docs/roadmap.md`. Its sections keep their names; the state of every plan is in the index of `docs/roadmap.md`.

## Chronochroma

A tempo delay with a colour module per tap (plan of 2026-11-24): mono in, stereo out, one line written per sample and
four taps whose times are note values (23 values from 1/32 T to 4/1, dotted and triplets) at the board tempo (40 to
300 bpm, `designation: beatsPerMinute`). Each tap has a level, a pan and a module: Off, Filter (the LP24 of the pole-mixing
multimode, Amount as resonance), Ring (sine to square morph, Amount as shape), Comb or Comb Odd (`TunedComb`, positive or
negative mode, Amount as decay), with the module pitch from two drop-downs (note C to B, octave 1 to 9) and a Color mix. A
feedback tap with its own note value reads the line (not the processed taps) and feeds it back with a level in % (100 % is
the original; the line write is clamped to [-1, 1]); Input level and a constant-power Mix. Time changes crossfade. 37 ports
(5 global, 8 per tap), sparse defaults (taps 1/8, 1/4, 1/4 D, Off; no module). More taps come from a second instance.

| Step | Content | Status |
|---|---|---|
| 1 | This section; DSP blocks with unit tests: `Numbers/NoteValue.h`, `Delays/MultiTapDelay.h`, `Filters/TunedComb.h` (moved to AbacDsp with the negative mode, ported back) | done |
| 2 | `documentation/Chronochroma/`: explore program, charts, README; rows in `documentation/README.md` and `DSP_MODULES_USED.md` (the stereo spread of the defaults moves to step 3, with the pedal) | done |
| 3 | The pedal, the blueprint, CMake, host tests (with the exemptions of the tap controls in the generic test and a Chronochroma test that switches them on), factory presets; the stereo spread of the defaults and the Filter make-up in `documentation/Chronochroma/` | done (presets proposed, for the author to adjust) |
| 4 | Face (generated), snapshot, plugin page, README section | done |
| 5 | Dwarf: build-dwarf, device test, perf, sanitizer build | done |
| 6 | Definition of done (done, 2026-11-24), the author's listening test on the Dwarf (the presets, the defaults, the Comb Amount curve, the Filter make-up) and a look at the face in the web UI | open: the listening test and the look |
| 7 | Module levels by Amount after the listening test (the combs were much quieter than the other modules): level curves for Comb, Comb Odd and Filter fitted to BS.1770 loudness on two guitar recordings, a soft limiter after the combs | done |

Measured in step 1: `NoteValue` (4 tests) orders the 23 values by length, each length follows from its label, a value at a
tempo rounds to the nearest sample (1/4 at 120 bpm is 24000 samples at 48 kHz, 4/1 at 40 bpm 1152000, a line of 24 s);
`pitchToMidiNote()` follows scientific pitch notation (C4 = 60, so C1 is 32.70 Hz, B9 15804 Hz). `MultiTapDelay` (7 tests)
reads an impulse after exactly its delay on every head, a head that feeds the write makes a loop of exactly its delay, a
time change crossfades linearly over 1440 samples (30 ms at 48 kHz), and a request during a fade is held (only the last one is
applied after it). On a sine the largest step during a fade is 0.03114 against 0.03102 when steady (bound 0.03241), a
jump makes 0.58118. `TunedComb` (11 tests; analysis in AbacDsp `documentation/Filters/TunedComb/`): the fundamental lies
within 0.1 cent of the pitch from C1 to C8 in both modes, the T60 within 0.74 % of the set one, the longest T60 at C8 is
1.10 s (Comb Odd 0.55 s); in Comb Odd the second harmonic lies 31.6 dB below the fundamental. The sanitizer build runs
the 22 new tests clean. The plan's check for no allocation by counting `operator new` in the unit tests is not possible
(`tests/unit/Generators/DissanovaCarrier_test.cpp` already replaces it in the same executable); the host memory probe
checks the pedal's `run()` in step 3.

Measured in step 2 (`documentation/Chronochroma/`, built from the blocks as the plan describes the chain): a tempo change
from 120 to 126 bpm steps by 0.0147 at most with the crossfade against 0.513 with a jump; the linear fade dips by -2.98 dB
at its middle on material that differs between the two positions (64 noise signals, theory -3.01 dB) and on a sine by
|cos(phase / 2)| of the two reads (-2.68 dB in the example, a cancellation at a phase of pi). Comb and Comb Odd at 110 Hz
match their closed form within 0.0023 dB. The LP24 with its peak on the note is 12.5 dB down at the note without
resonance, and resonance lowers the passband by 5.7 dB (Amount 50 %) to 7.2 dB (95 %), as in Ship Ahoy. The ring carrier
holds an RMS of 0.7071 across the morph (fundamental -0.90 dB, third harmonic -10.44 dB at 100 %). Feedback loses
20 log10(f) per pass exactly; at 100 % with input the line reaches the clamp within a few passes and clips hard. Decided by the
author (2026-11-24): the linear time fade stays; the Filter gets a level make-up (step 3).

Measured in step 3: `plugins/chronochroma/ChronochromaPedal.h` (37 ports, `chronochroma.json`) passes the generic host
tests and the memory probe (no allocation in `run()`), with the module controls of every tap and the controls of tap 4
(Off by default) exempted there and checked in `tests/host/Chronochroma_test.cpp` (7 tests) with their tap and module on;
`tests/unit/Plugins/ChronochromaPedal_test.cpp` (10 tests in step 3, 13 since step 7). Mix 0 is the input bit for bit; Input 0 is silent and Feedback
0 ends after the longest tap; every tap lands on its exact sample at 40, 120 and 300 bpm; at 100 % a repeat stays equal for
40 passes and the clamp holds the output of a centred tap at 0.707107; the pan is constant power per tap; Note and Octave
give the ring carrier its frequency (within 0.1 %, also through the binary), the comb its pitch (capped at C8); Color 0 is
the plain tap for every module; a module change makes no step beyond the steady one (crossfade 10 ms). The Filter
make-up (1 + r a) / (1 + r g) is +5.67, +6.98, +7.24 dB at Amount 50, 85, 95 % and holds 20 Hz within 0.04 dB of the
plain tap; the resonance peak rises by the same (+30.6 dB at 95 %). Comb Amount is the T60 from 0.1 s to 10 s on a log
scale (1 s at 50 %). Defaults: levels 80, 65, 50, 50 %, pans -50, +50, -25, +25 %. Five factory presets (Dotted
ladder, Ring cascade, Comb chord, Triplet wash, Odd bells) set every control but the tempo and play noise at 0.8 to
3 dB below its level on the left output.

Step 4: the generated face (four knobs: Input, Fb Time, Feedback, Mix; colour Delay) in `docs/plugins/images/chronochroma.png`,
the page `docs/plugins/chronochroma.md`, the README section and the layout rows. Memory probe: 5018 kB per instance at
48 kHz (the line 4500 kB), nothing in `run()`; the Mac binary is 75 kB. `build-mac` reports no snapshot of chronochroma
out of date.

Step 5: `tools/jp.py build-dwarf chronochroma` passes (GCC 9.4 without warnings, exports and symbol versions, modgui).
`tools/jp.py test-device chronochroma` passes every check: Mix 0 and bypass exact, tap 1/4 on its exact sample at the
board tempo (120 and 90 bpm through mod-ui's `transport-bpm`; difference to the input -150.5 dB), the five module levels
against `chronochroma_expected` within 0.19 dB, no bad samples at the extremes, addressing, no xruns. `tools/jp.py perf`:
3.1 points at the defaults, 3.9 to 7.8 with the presets (Ring cascade the highest: four carriers), 5018 kB, binary 58 kB,
measured at 256 frames (the earlier plugins at 128). The sanitizer build passes the whole suite (1214 tests).

Step 7 (after the author's listening test: the combs sounded much quieter than the other modules): neither AbacDsp nor
this project had a loudness meter (AbacDsp's `LevelMeter` is peak and RMS), so `documentation/Chronochroma/` measures
ITU-R BS.1770-4 integrated loudness (calibration -3.004 LUFS against the standard's -3.01). Pink noise averages away
what a comb does (it rings on the notes it is tuned to and attenuates the rest), so the levels are measured on two guitar
recordings added to `documentation/Chronochroma/samples/` (C major scale, palm-muted A minor pentatonic; the author's,
MIT), with the module note in key. Without curves the in-key Comb fell from -2.9 LU to -14.2 LU over Amount and the
in-key Filter climbed to +14.0 LU at 100 %. Decided with the author: Comb `3 + 11 max(0, (a - 0.3) / 0.7)^1.5` dB, Comb
Odd 2 dB more, both followed by a soft limiter (unchanged up to 0.5, tanh knee towards 1); Filter `-13 max(0,
(a - 0.3) / 0.7)^2` dB on top of the make-up. With them a tap in key lies at -0.2 to +0.5 LU (Comb), +0.1 to +2.9 LU
(Comb Odd) and -1.1 to +0.9 LU (Filter, from 40 % up) against the plain tap. Unit tests for the curves, the limiter and
the comb tap against the bare comb (13 pedal tests); device test and perf rerun (all checks pass).

## Chronochroma MIDI

Consecutive tap times and MIDI control for Chronochroma (plan of 2026-11-27, decisions by the author).

Rhythm: a tap's time counts from the tap before it (T1 from the input, T2 at T1 + T2, and so on), so the taps are
always in order. Fb Time stays absolute (from the input). "Off" leaves the tap Time lists: a tap is silent only through
a level of zero (Level 0, or no note for it in a MIDI chord), and its time still counts, so silencing a tap never moves
the taps after it. The tap Time lists end at 1/1 (17 values, 1/32 T to 1/1): 4 x 1/1 at 40 bpm is 24 s, so the line
stays 24 s (4.5 MB). Fb Time keeps its 23 values up to 4/1. A change of an earlier tap moves every later head, each with
the existing 30 ms crossfade.

MIDI notes (a MIDI input, any channel): a note sets the module pitch (Note and Octave from the note number, C4 = 60; notes
below C1 raised by octaves to octave 1) and the Level (the velocity of the note-on, linear 0..127 to 0..100 %) of one
tap; notes never change a time. Held notes are kept by (channel, note), so an MPE controller can hold the same note on
several channels, each with the timestamp (sample count) of its note-on, in a fixed array (no allocation in `run()`). A
chord lasts from the first note-on until every note is released; each note-on takes the next position in the chord
(1 to 4) in timestamp order, a note-on while notes of the chord are still held joins the chord at the next free
position, and a fifth note is ignored, also its note-off. Nothing changes at a note-on: at the note-off of a note, its
tap gets that note's pitch and level in that moment (arpeggio C3, C4, G3, G4: releasing C4 sets tap 2). At the first
note-off of a chord, the taps without a note in it get level 0. The pitch keeps the existing 20 ms glide.

MIDI CC (any channel; the value acts until the knob moves, since the adapter calls a setter only when the port value
changes; the web UI keeps showing the knob, an LV2 plugin cannot write its input ports):

| Tap | Color (0..100 %) | Amount (0..100 %) | Time (17 equal bins) | Pan (-100..100 %, 64 = centre) |
|---|---|---|---|---|
| 1 | CC 16 | CC 17 | CC 18 | CC 19 |
| 2 | CC 20 | CC 21 | CC 22 | CC 23 |
| 3 | CC 24 | CC 25 | CC 26 | CC 27 |
| 4 | CC 28 | CC 29 | CC 30 | CC 31 |

CC 120 (All Sound Off, any channel): a short fade out (a few ms, no click), then the line, the feedback path and the
module states (filters, combs, ring phase) are cleared and the held-note collection is emptied; the tap settings stay.
CC 123 (All Notes Off) is ignored.

Presets in consecutive times: defaults 1/8, 1/8, 1/8 (T4: Level 0, 1/8); Dotted ladder 1/8 D, 1/8 D, 1/4 D, 1/2 D; Ring
cascade 1/16 four times; Comb chord 1/8 four times; Triplet wash 1/8 T, 1/8 T, 1/4 T, 1/2 T; Odd bells 1/8, 1/16 T,
1/8 D (was 5/24 of a whole note after T2, not a note value), T4 Level 0. The Time indices shift, so saved pedalboards
change their tap times (the plugin is alpha); version 0.2.

| Step | Content | Status |
|---|---|---|
| 1 | This section | done |
| 2 | Pedal: consecutive times, shorter tap Time lists, `midi()` with the chord collection, the CC map and All Sound Off; unit tests (the chain on its exact samples at 40, 120 and 300 bpm, a level of 0 keeps the later taps in place, order by timestamp, assignment at note-off, MPE duplicates, unused taps silenced at the first note-off, fifth note ignored, CC scaling, a knob overriding a MIDI value, All Sound Off silent and click-free) | done (the blueprint follows in step 3; until then three host tests of chronochroma fail: TTL defaults, board tempo, generic controls) |
| 3 | Blueprint: `"midi-in": true`, the new Time lists, converted presets, version 0.2; host tests (generic tests, memory probe, block-size independence with MIDI events) | done (with the docs of step 5: they go with the blueprint) |
| 4 | `documentation/Chronochroma/`: tap chart and explore summary for consecutive times, README | done (also an All Sound Off chart) |
| 5 | Face (MIDI socket), snapshot, plugin page (MIDI section with the CC table; a mod-ui MIDI learn on CC 16 to 31 acts twice), README section | done in step 3; the look at the face in the web UI goes with step 6 |
| 6 | Dwarf: build-dwarf, device test extended with notes and CCs through the ALSA sequencer (`docs/device.md`), perf, sanitizer build | done (the look at the face in the web UI is the author's, with step 7) |
| 7 | Definition of done, the author's listening test on the Dwarf | open |

Step 2: `plugins/chronochroma/ChronochromaPedal.h` sums the tap times in beats and rounds once, so every tap lands on
the exact sample of its total (checked at 40, 120 and 300 bpm with 1/8 D, 1/16 T, 1/4 T, 1/1); four times 1/1 at
40 bpm is 1152000 samples, the line's length (the same as 4/1, the longest Fb Time). Time values are now indices into
the note values (0 is 1/32 T, 16 is 1/1, no Off); defaults 1/8 four times, levels 80, 65, 50, 0 %. The chord order is
the order of arrival: the adapter calls `midi()` at each event's frame in time order, so a position counter is the
timestamp order and no clock is stored. All Sound Off fades the wet sum in 5 ms (240 samples) and then calls
`MultiTapDelay::clear()`, new: constant time (a read further back than the samples written since returns 0), since
`reset()` fills the 4.6 MB line and must stay out of `run()`; through a ringing comb with feedback 80 % the output is
exactly 0 from the end of the fade, the largest step in the fade is 0.054 against 0.075 before it, and the pedal then
plays as a new one (within 1e-6). 11 new pedal tests (24 in all, two of the old ones moved to the new times) and one
new `MultiTapDelay` test; the sanitizer build runs them clean; `ChronochromaExpected.cpp` and the explore program solo tap 1 with the other levels at
0 (their old Time 0 was Off).

Step 3: `chronochroma.json` 0.2.0 with a MIDI input, tap Time lists of 17 values (no Off, default 1/8 each), T4 Level 0
and the presets in consecutive times: every preset keeps its old tap positions except Odd bells T3 (17/12 beats instead of
3/2), and Odd bells T4 (Off before) is at Level 0. The description in the TTL has a MIDI paragraph. Played with noise the
presets come out 0.8 to 2.9 dB below the input level (left output), as before. `tests/host/Chronochroma_test.cpp` (10
tests): the solo tap moved to the new times (the other taps 1/32 T at Level 0), tap 4 switched on by its Level, and three
new tests through the binary: a released note tunes the Ring (440 Hz before the note-off, 329.6 Hz after it), CC 19 holds
the pan until the port value changes (the same value again does not take over, -99 does), All Sound Off leaves exactly 0
after its fade. The generic tests now run the MIDI block-size test on chronochroma; tap 4 stays exempt in the control test
(at Level 100 it arrives at 1 s, after the test's second). Memory probe: 5018 kB, nothing in `run()` with a note-on and a
note-off per block. Snapshot regenerated (the MIDI socket on the input side); the plugin page (MIDI section with the CC
table, controls, presets, tests, sources) and the README section are current. The whole suite passes (1232 tests).
`build-mac` also reports the snapshots of jaystwin, midiscript, morphexsynth and shipahoy out of date: that comes from the
uncommitted generator colour "Amp" in the working tree, not from this plan.

Step 4: `documentation/Chronochroma/ChronochromaExplore.cpp` runs the tap charts through the pedal: the defaults at 60,
120 and 180 bpm (`cc_taps.png`, the same arrivals as before: 1/8 three times is 1/8, 1/4, 1/4 D), a chain 1/4, 1/8 T
(Level 0), 1/16, 1/8 D with tap 3 at 0.7917 s and the same with T1 1/8, every later tap 0.25 s earlier (`cc_chain.png`),
and 444 arrivals on their exact sample (four equal values of each of the 17 tap times and 20 random chains at 40, 120
and 300 bpm; 0 off). The feedback head's 69 arrivals stay on the line itself. New `cc_soundoff.png`: a Comb on A3 at
Amount 100 % with feedback 80 %, CC 120 at 1.5 s; the last non-zero sample is 4.96 ms after the CC, the largest step in
the fade 0.0095 against 0.0127 before it. The other charts and numbers are unchanged. README of the folder, the rows in
`documentation/README.md` and `DSP_MODULES_USED.md`, and the chart list of the plugin page updated.

Step 6: `tools/jp.py build-dwarf chronochroma` passes (GCC 9.4 without warnings, exports and symbol versions, modgui).
`tools/device_tests/test_chronochroma.py` uses the new Time indices (taps silenced by Level 0) and has MIDI checks
through mod-ui's input: a constant input through tap 1 on Ring at Amount 0 makes the left output the carrier, so a
note-on alone leaves 440 Hz, the note-off of E4 gives 329.628 Hz, velocity 64 against 127 -5.952 dB (theory -5.952), the
second note of a chord of two lands on tap 2 (G4, 391.995 Hz), CC 17 turns the crest factor from 3.01 to 1.48 dB (Mac
1.50), CC 19 puts tap 1 off the left output (-151 dB) until the port moves, CC 120 leaves exact silence after
feedback repeats. All checks pass, no xruns. The first run read no meter result at all (mod-ui's readback had gone
silent, `docs/working-with-claude-code.md`); after a reboot of the device the run passed. Found on the device: a
bypass clears the repeats too, since mod-host sends CC 120 to a bypassed plugin's MIDI input (`docs/device.md`; for the
author to decide whether that is wanted). `tools/jp.py perf`: perf.py measured every plugin with a MIDI input as an
instrument (idle, then note scenarios); an effect without scenarios now gets its defaults and presets. 3.5 points at the
defaults, 4.5 to 8.6 with the presets (Ring cascade the highest), 0.4 to 0.8 points above 0.1.0 on 2026-11-24 (cause
not determined: the added branch in the line's read, the MIDI sequence walk, or the device after its reboot; reported
only), 5018 kB, binary 66 kB. The sanitizer build passes the whole suite (1232 tests).
