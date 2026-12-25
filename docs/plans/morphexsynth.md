# Plan: Morphexsynth

A finished plan moved out of `docs/roadmap.md`. Its sections keep their names; the state of every plan is in the index of `docs/roadmap.md`.

## Morphexsynth

An MPE subtractive synth after AbacDsp's `examples/morphexsynth` (plan of 2026-10-16,
`.claude/done/done-morphexsynth-port.md`): three wavetable oscillators through the existing pole-mixing
filter, three envelopes, an LFO, distortion, a 10-slot MPE routing matrix and a phaser, chorus and
reverb bus (the reverb on `jp::FdnTank`), 12 voices, no audio input. Until Lua exists the sounds
are the ten factory patches compiled in as C++ settings (a Patch menu); the Lua part is last, as
its own mini-plan, and replaces the compiled-in patches by scripts that produce the same
settings.

| Step | Content | Status |
|---|---|---|
| 1 | MIDI input in the LV2 chain: `midi-in` in the JSON, atom port and `urid:map` in the generator and adapter (blocks cut at the event frames), `Lv2Host.h` with MIDI, probe counters, vendored atom and midi headers; the Dwarf's MIDI path measured, `midi_check.py` | done |
| 2 | MPE and voice management blocks (`dsp/Synthesizer/`, `dsp/SynthHandling/`, `dsp/Parameters/FixedSmoothing.h`): curves, routing slots, zone, voice allocator, sustain pedal, modulation targets, with unit tests | done |
| 3 | Wavetable oscillator (`dsp/Wavetables/`), tables built outside `run()` and shared by the voices; charts in `documentation/Wavetables/` | done |
| 4 | LFO and brown noise, envelopes, distortion tables and interpolation kernels | done |
| 5 | The voice (`dsp/Synthesizer/MorphexsynthVoice.h`), and a cross-built benchmark on the Dwarf that fixes the voice count; the filter is the band-pass feedback variant of AbacDsp (below) | done |
| 6 | Effects bus (`dsp/Synthesizer/MorphexsynthEffects.h`): phaser (`dsp/Filters/Phaser24.h`), chorus (`dsp/Delays/ModulationDelay.h`), reverb on `jp::FdnTank` | done |
| 7 | The plugin (`plugins/morphexsynth/`): pedal, the ten factory patches as C++ tables, JSON, unit and host tests with MIDI (the author listens on the Dwarf, not in Reaper: 2026-10-17) | done |
| 8 | Dwarf build, `perf`, device test (`test_morphexsynth.py`, `morphexsynth_expected`), snapshot, plugin page `docs/plugins/morphexsynth.md`; the author's listening test on the Dwarf open | done |
| 9 to 12 | The Lua part became its own plan, `docs/plans/lua-scripting.md` | see there |

Measured in step 1 (Dwarf, 2026-10-16, probe plugin): mod-ui lists the plugin's MIDI input and
mod-host makes the JACK port `effect_<N>:midiIn`; with the board's MIDI input connected to it,
messages played through the ALSA sequencer arrive complete: 16 note ons on 16 channels (16 of 16,
mask 0xFFFF), an MPE-style burst of note on, pitch bend, channel pressure and CC74 on channels 2
to 16 (60 of 60, mask 0xFFFE, last message intact), 500 messages 1 ms apart (500 of 500), program
change and timing clock (both). A separate JACK client lost about half of its events on the way
through the merger, and events written straight into the plugin's port never arrived without the
board connection; details in `docs/device.md`, "MIDI". On the Mac the adapter's event handling
has 7 unit tests with a recording pedal, the probe 5 host tests, and every MIDI plugin gets a
generic test that random channel messages at random samples give the same audio for blocks of 1
to 4096 (passes for the probe; ASan and UBSan clean).

Measured in step 2: 58 new unit tests (484 in all), clean under ASan and UBSan, headers and tests compile with
the device GCC 9.4 (`-Wall -Wextra -Wpedantic -Wshadow -Wconversion`, no warnings). The curve tables of the
source (5 x 16384 floats, 320 kB, shared by the voices) are gone: curves are computed per controller
message. Two things differ from AbacDsp on purpose (provenance table): `ValueConnector` ignores an enumerator
that is not listed (the source wrote it into its first slot when it lay below the largest listed one; a mutation
of the table default makes the new test fail), and a 14-bit bipolar value reaches exactly -1 and +1.
For step 7: 7-bit controllers (CC74, mod wheel, channel pressure) go through `mpeValueFrom7Bit()`, not a
shift by 7; the engine's 16 sustain slots and 12 voices are `SustainPedalHandler<16>` and `VoiceAllocator<12>`.

Measured in step 3: 26 tests of the bank and the oscillator (510 in all), clean under ASan and UBSan. The
bank builds all eleven waveforms in 2.6 ms on the Mac (the Dwarf figure comes with the step 5 benchmark) and
takes 131200 bytes per waveform (1.44 MB for all; the five waveforms of the synth: 656 kB, against about 14 MB
that AbacDsp's per-oscillator copies would be for 36 oscillators). The oscillator's pitch is exact to 1e-4 cent
from 20 Hz to 12 kHz; the non-harmonic power of a saw, square and shark fin from 55 Hz to 11 kHz is at most -67 dB
re total (-60.9 dB for a saw from 40 Hz to 12 kHz), against -6 dB at 8 kHz with one table for all pitches; a
level kept while the pitch rises stays clean up to the designed factor 1.67 (-60 dB crossed at 1.69). A mutation
(always the first level) fails the aliasing test. Fixed against AbacDsp (provenance table): a pulse-width ramp that
lasted 480 blocks, a block fast path without a wrap check (replaced by a per-sample wrap), and per-oscillator table copies.
The tables are 128 kB per waveform that every voice's three oscillators read at different pitches: whether
that costs cache misses on the A35 is measured in step 5.

Measured in step 4: 52 new unit tests (562 in all), clean under ASan and UBSan, no warnings with the device GCC 9.4.
The LFO runs at the rate it is stepped at (the voice steps it, and the envelopes, at a 16th of the sample
rate); its sine is exact to the tick (zero crossings within 1e-4 relative from 0.05 to 40 Hz at a 3 kHz tick).
AbacDsp's README counts 30 distortion presets, the table has 31. All ten factory patches use only the filter
type "LP4", which is the "4 pole lp" entry of shipahoy's table ("lp 24 dB"): decision 2 holds without
a new filter family; the script's other type names (LP2, BP4, HP2, HP4, Notch ...) are mapped to the same
table in the Lua part. No charts in this step.

Measured in step 5 (the A/B runs compiled AbacDsp's voice alongside as one-off programs, not kept):
- Dwarf, 128 frames, voices all sounding, a patch with three oscillators, pulse width, resonance, filter
  envelope and LFO, notes 36 to 91: 1 voice 61 us (2.3 % of the 2667 us period), 4 voices 259 us, 8 voices 614 us,
  12 voices 926 us (34.7 %, 99th percentile 1272 us, worst 1473 us = 55 %; 1031 us with the first filter); a patch
  without moving filter and LFO costs 807 us for 12. Parts: a saw oscillator 4 us per 128 frames (9 us with pulse
  width), the filter 12 to 14 us, the LFO 1 us for 8 ticks. Set-up: the five waveforms of the bank 62 ms (the mac builds all eleven in
  2.6 ms), the shaper tables 2.4 ms, 12 voices 2.9 ms; one voice is 2808 bytes, the bank 656000. With the effects
  bus (Eigenghost's tank costs 151 to 159 us) 12 voices fit; the figure that counts is mod-ui's, measured in
  step 8. Zero-level oscillators are still computed (3 per voice): skipping them is the first saving to take if
  needed.
- Against AbacDsp's voice at resonance 0 the level of a saw through the filter is within 5 % (0.1753, 0.1600,
  0.1113, 0.0490 against 0.1663, 0.1526, 0.1071, 0.0473 for cutoffs 127, 84, 60 and 46); pitch is exact (largest
  error 5e-5 cent from note 24 to 96).
- **Decision on the filter (author, 2026-10-17): the variant with band-pass feedback.** The first voice used
  shipahoy's `PoleMixingFilter` (loop fed back from stage 4), whose resonance differs from AbacDsp's: the pass band
  fell by 5 to 8 dB (AbacDsp 0.5 to 3), a saw at 98 Hz with the filter open and dial 0.35 was 0.079 RMS against
  AbacDsp's 0.166, and a bass patch lost its bottom. `PoleMixingBandpassFilter` (`dsp/Filters/`, with
  `PoleMixingCorrections.h`) is the filter of AbacDsp's voice (`Filter1Pole4StageSmooth`: band-pass tap, saturated
  loop, fitted cutoff warp and critical resonance) on shipahoy's preset table: sample-exact against it (20
  combinations of preset and resonance, a moving cutoff, largest difference 0). In the voice, a saw at 98 Hz,
  level 0.5, gives the RMS of AbacDsp's to three digits at all cutoffs tried (0.166, 0.153, 0.107, 0.047 at 0
  resonance; 0.166, 0.150, 0.104, 0.076 at dial 0.35), and "Warm Bass" 0.1555 against 0.1544 at the start. The
  threshold table and the cutoff warp of the first version are gone. Peak heights on white noise (A/B program)
  still differ by a few dB at low resonance since the noise realisations differ, the filters do not. The loop input
  is saturated even at resonance 0 (a triangle of peak 0.87 leaves at 0.66), as in AbacDsp.
- Quirks of AbacDsp found by the A/B and kept or fixed (provenance table): the first note of a voice started
  soft (fixed), the velocity factor starts at 0.1 and not at the 0.47 of its range 0.15 (kept), the shaper gain
  is 2 until a Distortion slot moves it (kept), the envelope dimensions use half of the 14-bit range (kept).

Measured in step 6: the phaser and the modulated delay are sample-exact against AbacDsp (one-off comparison with the
source compiled alongside: phaser at four sample rates and three ramp lengths with a moving cutoff, the delay at three
speeds and four depths with a depth change; largest difference 0). 30 new unit tests (640 in all), clean under
ASan and UBSan, no warnings with GCC 9.4. On the Dwarf the bus (block 16, order-32 tank, everything on; the order was set to 16 on 2026-10-17, see step 8) costs 267 to
290 us per 128 frames (10 %: phaser 4 stages 34 us, two chorus lines 43 us, the rest the tank), so 12 voices and the
bus come to about 1.2 ms (46 % of 2667 us); the phaser and the chorus are skipped while their mix is 0 (since 2026-12-25, below).
Findings: the chorus delay moves in steps once per 16 samples (the sweep phase is held between ticks), up to 0.31
samples at 1 Hz and a depth of 300 samples; a per-sample phase would make it smooth and is the first change to
try if the chorus is heard to zipper. The first chorus depth set (and a depth of 0) only arrives after one full sweep
period (1.67 s at the default rate), a quirk of AbacDsp kept for the sake of the comparison. The phaser's
feedback is negative, so resonance takes away the low end (-5 dB at 20 Hz for 0.2).
The tank replaces AbacDsp's glide of the read heads with the crossfade of `FdnTank`; wet and dry gains are smoothed by a
one-pole of 3 ms instead of a linear ramp of 10 ms.

Measured in step 7: 38 new tests (678 in all; 26 specific to the plugin and 12 generic ones for the new bundle): 19 on the pedal (notes, the zone, bend per channel by a spectral peak
within 8 cent, the value before the note on, sustain, 12 voices and the steal, blocks cut at 1 to 24000 samples give
the same output bit for bit, the ports), 7 on the bundle (MIDI through the `.so`, every patch different and bounded,
the bend of one channel, 12 voices for 10 s of audio in 0.2 s on the Mac, a steal on Airy Pad, which let a click through,
see "Morphexsynth voice stealing", the zone ports), and the generic tests now play notes for a plugin with a
MIDI input (a synth is silent without them). The memory probe: 3.95 MB allocated in `setSampleRate()`, nothing in
`run()`, nothing leaked (the preset table of the distortion is no longer a function-local static, which the probe
counted as a leak). Clean under ASan and UBSan, no warnings, GCC 9.4 syntax check clean.
Decisions and deviations of the plugin: the face has six knobs (Vol, Cutoff, Resonance, Reverb, Chorus, Phaser); Cutoff
and Resonance are offsets of the patch's values (the patches carry their own cutoff, so a dial value would override
them), Reverb is an offset in dB of the patch's mix (the lowest value switches it off), Chorus and Phaser scale the
patch's mixes (percent); Bend range and Glide (0: as the patch), the patch and the MPE zone are in the settings
(`hasUI` 0). The sound is made in blocks of 16 samples, so a MIDI event acts up to 15 samples (0.3 ms) late. A bend, CC74 or
pressure value that arrives before the note on of its channel is kept and applied to the next note (AbacDsp lets the
first note ignore it). The default patch is "Retro Poly". Changing the patch releases all notes and applies the patch
completely (all ten routing slots are written).

Measured in step 8 (the author set the tank to 16 lines on 2026-10-17; the numbers of step 6 are for 32): on the Dwarf an idle
plugin costs 7.0 points of mod-ui's DSP load (10.8 with 32 lines), one note 10.9, four 18.3, twelve notes 39 to 43 depending
on the patch (Cutting Lead 39.3, Retro Poly 40.6, Airy Pad 40.0, Warm Bass 41.6, Section Brass 42.7; with 32 lines 43 to 46); the
plugin allocates 2345 kB (3854 kB with 32 lines), nothing while it runs; no xruns while processing. The device test
(`tools/jp.py test-device morphexsynth`, 122 checks, no xrun in the whole run) compares the pedal on the device with the
same pedal on the Mac through the meter: the level of both channels within 0.06 dB for six patches, a single note, the
bend of a member channel (+2 semitones and, with Bend range 12, an octave) and two notes a tritone apart, the
zero-crossing frequency of single notes within 0.1 %; the zone ports, the sustain pedal, every control at its extremes
and all ten patches in turn with notes held give no non-finite and no denormal sample; 12 notes for 10 s stay alive.
Findings: (1) the pedal face had no jack for the MIDI input (the modgui template drew audio jacks only), so mod-ui
offered nothing to connect a controller to; the template, the screenshot and `modgui_check.py` now have it, and the same for the MIDI output jack (added later: the port was in the TTL but mod-ui drew no socket to cable from). (2) a USB
controller (the LinnStrument) shifts the JACK port numbers and made the test sender believe it was connected to
the merger (`docs/device.md`, MIDI). (3) Anything played on a connected controller reaches the plugin during a test.
(4) The levels of a chord of notes with a simple ratio (a fifth) depend on their relative phase over a 1 s window, the
zero crossings of detuned oscillators or noise are not a pitch: the test compares those by level or not at all.

The patches are documented in `docs/plugins/morphexsynth-patches.md` (settings, routing, measured effect of Y, Z and velocity;
the author will research how Y and Z should share the parameters, as only Cutting Lead sends both to one; velocity changes the level
by 2 dB only).

Changes after the author's first listening test on the Dwarf (2026-10-17): the default bend range is 12 semitones (was
the patch's own), Vol defaults to -6 dB and Reverb to -10 dB (the patches were too loud: 12 notes peaked at +2.6 dBFS),
the Chorus and Phaser knobs scale mixes that now follow by a one-pole of 10 ms (a step in the mix was audible as zipper
noise; a test checks it, and fails without the smoothing), poly pressure (0xA0) is Z as well as channel pressure, a new
Pressure setting (default 200 %) scales the slots that read Z (full channel pressure changed the level of Cutting
Lead by 0.5 dB and of Section Brass by 2.5 dB: the patches use Z for small steps of the cutoff), and the cutoff and
resonance of a voice are smoothed over 16 control ticks (5.3 ms) instead of AbacDsp's 128 (43 ms): the cutoff's target is
set at every tick, so the ramp of 128 steps restarted each time was a one-pole approach with a time constant of 43 ms
(90 % after 100 ms), which delayed the filter envelope and every slide of Y and Z (a jump of Y reached 90 % of its
effect after 51 ms, now within 30 ms, tested). The filter movement of the patches is therefore faster than in AbacDsp, and
the A/B against its voice (step 5) no longer holds for moving cutoffs, only for static ones. The author then heard
the pressure of a LinnStrument on Cutting Lead (Y and Z both on the cutoff) as a nervous jumping whose level fell with
harder pressure: `applyCtrl()` set a target to the slot of the dimension that arrived, so Y and Z overwrote each other
at every message of either (the source's documentation says the slots add); the voice now sums the slots of a target
from the last value of each source (reset at a note start), which a test checks and which fails with the old logic
(the level of both together was 0.089 against 0.094 for one of them alone). The steady level of Cutting Lead does not fall
with pressure (-20.6 dB rms at 0 to -20.3 dB at full pressure, 200 %). The Resonance range is -50 to +100 % (the patches
have 0.05 to 0.72, so -100 % reached below zero for all of them).

Deviations and findings for later steps:

- The MIDI check extends the `probe` plugin (counters and a MIDI input) instead of adding a new
  test plugin. `tests/host/MemoryProbe.cpp` now gives a MIDI plugin `urid:map` and two events per
  block.
- The generic tests do not play notes: an instrument's "every control reaches the plugin" and
  finite-output tests need a held note, which step 7 adds with the first instrument.
- mod-host sends all-notes-off and all-sound-off on all channels when a plugin is bypassed (read
  in its source): the instrument must handle CC 123 and 120.
- The names `CtrlCurve`, `CtrlDimension`, `CtrlTarget`, `CtrlValueType` and `MpeCtrl` are AbacDsp's, because the
  scripts' constants use the same numbers; `ctrlType` became `type`.
- Device tests inject MIDI with about 1 ms timing (ALSA sequencer, no sample accuracy): fine for
  pitch, level and routing, not for sample-exact checks (those are done on the Mac).

## Morphexsynth attack and release

Two controls on the pedal face that offset the amplitude envelope of the loaded patch or script (plan of 2026-10-18,
`.claude/done/done-morphexsynth-attack-release.md`). Decisions of the author: milliseconds as offsets (a 0 ms attack can be
lengthened), amplitude envelope only, Chorus and Phaser leave the face (still settings) because the face holds at most
six knobs.

| Step | Content | Status |
|---|---|---|
| 1 | Ports `attack` (-500 to 2000 ms) and `release` (-1000 to 3000 ms), `Engine::applyEnvelope()` (a script's `SetAmpEnvelope` is offset too, at least 1 ms remain), unit and host tests, device check, plugin page, snapshot | done |

Measured in step 1 (Mac, Dwarf 2026-10-18): 909 tests, clean under ASan and UBSan, 0 warnings. Warm Bass (attack 2 ms): the
level of the first 40 ms falls from 0.0669 to 0.0081 with +300 ms; Airy Pad (attack 800 ms) rises from 0.0024 to 0.0182
with -700 ms; the tail 60 to 100 ms after a note off (release 120 ms) is 0.0066, with +2000 ms 0.0376 and with -110 ms 0.000008;
both offsets at 0 are bit identical to a pedal that never had them. The generic host test cannot show Release (its notes are
never released), so it is exempt there and `Morphexsynth_test.cpp` checks it through the bundle. Device test
(`test_morphexsynth.py`, 162 checks): a Warm Bass note released 1.5 s ago is silent (-240 dB) with the patch's release and
sounds at -48 dB with +3000 ms; every new control at both extremes gives no non-finite or denormal sample. `perf` is
unchanged (12 notes of Section Brass 48.1 points against 47.5). One of three device runs had an xrun in the step 'wavetable
morph' (the known sporadic xruns of the Dwarf; the two other runs had none while processing).

## Morphexsynth expressive patches

Every factory patch answers pitch bend, pressure and velocity (plan of 2026-10-18,
`.claude/done/done-morphexsynth-patch-expressiveness.md`; the author's observation was that pressure was weak, not all patches
bent and the velocity did nothing audible).

| Step | Content | Status |
|---|---|---|
| 1 | Voice default velocity range 0.15 (12 dB from velocity 30 to 127, was 2 dB); in the ten scripts and in the oracle table: a pitch bend slot in the four patches that had none, a Z slot in the six that had none, a velocity slot in nine (bipolar around 64: the sound at velocity 64 is as before); tests `MorphexsynthPedal.EveryPatch*` (pressure, velocity, bend per patch), a voice test of the default, a device check of a soft and a hard note; the patches page rewritten | done |
| 2 | A voice that is silent starts its oscillators and its LFO at phase 0 (`MorphexsynthVoice::triggerVoice()`); a voice that still sounds keeps its phases (since 0.1.5 the pedal silences a stolen voice first, so its notes start at phase 0 too) | done |

Measured in step 1 (Mac, Dwarf 2026-10-18): 913 tests, clean under ASan and UBSan, 0 warnings; device test 174 checks passed
(velocity 40 and 127 of Warm Bass within 0.01 dB of the Mac); `perf` unchanged (12 notes of Section Brass 47.8 points against
48.1; 49.2 after step 2, within the 47.5 to 49.2 that the runs of the day gave for the same per-sample code: step 2 adds a few
operations per note start only); device test with step 2: 174 checks passed, no xrun while processing. Per patch (the tables are on `docs/plugins/morphexsynth-patches.md`): pressure 0 to 127 raises the energy above 1 or
3 kHz by 7 to 52 dB (before: 0 in six patches), velocity 127 against 40 gives 10 to 18 dB of level and a brighter sound,
the full bend moves the spectral centroid by x1.4 to x2.0 up and x0.5 to x0.74 down in all ten patches. Findings on the way:
the bright patches (Cutting Lead, Grand Stage) have their cutoff open already, so their pressure shows above 3 kHz only (the
tests take the better of the bands above 1 and 3 kHz); Crystal Bells sends Z to the resonance, because the filter envelope has
opened the cutoff on the strike; the new velocity slots opened the cutoff at the tests' velocity 100 and broke the pressure
tests until the slots became bipolar (a patch at velocity 64 sounds as before).

Found on the author's report (2026-10-18): the same note played again while it still sounds had a level that depended on the
voice it landed in, because an idle voice kept the oscillator and LFO phases where it stopped and two notes of one pitch added
or cancelled at random (Retro Poly, second note after 150 ms, over the voice histories 0 to 10 used voices: a spread of 3.1 dB at
the default release and 5.7 dB with Release +2000 ms). Measured after step 2: 0.05 dB and 0.27 dB. Tests: the pedal test of
that scenario (it fails without the reset), a voice test that a fresh and a used silent voice agree from 20 ms on (a lead of 4
samples, about 4 degrees at middle C, remains), a voice test that a retriggered sounding voice equals an undisturbed one (it
fails when a sounding voice is reset). Not examined: in the first 16 samples a fresh voice ramps up from silence while a voice
that played before starts higher (a difference of 0.24 of an amplitude of 0.33 in the first block, gone after 20 ms).

## Morphexsynth sounds

More sounds for Morphexsynth, made as scripts in the user slots on the Dwarf and judged by the author's ear.

| Step | Content | Status |
|---|---|---|
| 1 | Playing MPE from the Mac over the DIN cable: `tools/midi_play.py` (Standard MIDI Files, loop, releases the notes on every way out) and `tools/mpe_phrases.py` (test phrases for velocity, X, Y, Z and a chord), with tool tests; on the Dwarf the chord and bend phrases arrived complete at a probe (1496 and 730 messages) | done |
| 2 | Sounds in the user slots, the author listening; whether some of them ship with the bundle is decided then | open |
| 3 | morphexsynth 0.1.2: CC 2 bends a note up to 2 semitones, CC 11 presses like channel pressure (the last message wins); 7-bit sources reach 100 % at 127 with 64 in the centre (`mpeValueFrom7Bit()`, before a shift by 7, 99.2 %); unit, host and device tests | done |
| 4 | A note start no longer undoes what velocity and note number route to pitch bend, the tuning of oscillators 2 and 3 and distortion (they were reset after the routing); the note number reaches 100 % at 127 like the other sources; a test runs every target with both sources | done |

Open: the routing target `LfoLevel` does nothing.

## Morphexsynth program change

Switching sounds from the keyboard while playing (plan of 2026-12-14, `.claude/done/done-morphexsynth-program-change.md`).

| Step | Content | Status |
|---|---|---|
| 1 | Program change 0 to 7 selects User 1 to 8 (`c_requestedControl`); the Script setting follows through the host's change request (`ControlRequest` in `lv2/PedalServices.h`, any pedal can use it for one control) | done |
| 2 | Chorus and Phaser default to 0 % | done |
| 3 | Cutoff and Resonance felt slow in the web UI. Measured on the Dwarf: mod-ui passes each step of a drag on within 30 ms, with and without hardware knob assignments, and nothing queues up before the synth; by the code a dial change reaches the filter at once (3 ms smoothing). Nothing changed: the author looks for the patch and settings where it happens | open |

## Morphexsynth voice stealing

A steal clicked (the author's recording of 2026-12-25, a step of 0.045 in the output): a voice that was triggered while it
sounded cleared its filter and took the gain of the new velocity at once. The host test had let it through, with a limit of
three times the usual step. Plan `.claude/done/done-morphexsynth-voice-steal-fade.md`, morphexsynth 0.1.5.

| Step | Content | Status |
|---|---|---|
| 1 | The stolen voice renders its next 256 samples with a fade into a ring buffer that plays like one more voice (`StealFade`, the author's technique), then starts the new note from zero (`MorphexsynthVoice::silence()`) | done |
| 2 | A voice in its release is stolen before a held one (`VoiceAllocator`) | done |
| 3 | Length of the fade: 128, 256 and 512 samples compared on a low bass note (`documentation/VoiceSteal/`) | done, 256 |

Measured on the Mac with 12 held notes and 8 more, six patches: the sharpest corner of the output at a steal (its third
difference) was 11 to 35000 times that of the 100 ms before, now 0.6 to 1.1 times. Notes that steal nothing give the same
samples as before in all ten patches.

Cost on the Dwarf: the fade is rendered in the block in which the note arrives. Time of that block (2667 us) with 12
notes sounding, medians over Retro Poly, Section Brass and Warm Bass in two to three rounds, us:

| Fade | no steal | 1 | 6 | 12 |
|---|---|---|---|---|
| none (before) | 695 to 810 | 833 to 892 | 861 to 1000 | 897 to 1027 |
| 128 samples | 720 to 1053 | 912 to 1005 | 1273 to 1438 | 1688 to 2005 |
| 256 samples (chosen) | 697 to 833 | 930 to 1153 | 1570 to 2044 | 2396 to 2878 |
| 512 samples | 753 to 916 | 1118 to 1192 | 2375 to 2787 | 3776 to 3989 |

At 256 samples one steal costs about 250 us and each of 12 in one block about 150 us. A chord of 12 notes that arrives
in one block and steals every voice takes the whole block or a little more, so an xrun is possible there. The device test
plays chords of 1, 6 and 12 notes that steal and had no xrun (its notes come through the MIDI sequencer, so they need not
all fall into one block). Held notes cost the same as before (`docs/plugins/morphexsynth.md`).

## Morphexsynth CPU

Plans of 2026-12-25: calculations whose inputs have not changed are left out, with the same samples (steps 1 to 3,
`.claude/done/done-morphexsynth-same-samples-speedup.md`), and a lighter phaser and chorus (steps 4 to 6,
`.claude/done/done-morphexsynth-lighter-phaser-chorus.md`). A third one makes the wavetable oscillators faster (steps 7 to 9,
`.claude/done/done-morphexsynth-faster-wavetables.md`). A profile of 12 held notes of Section Brass on the Dwarf put 13 to 15 % of the
time into the search for the wavetable level alone.

| Step | Content | Status |
|---|---|---|
| 1 | `WaveTableOscillator` searches the levels only when the pitch leaves the range in which they hold | done |
| 2 | `ValueConnector` calls its formula, `PoleMixingBandpassFilter` its fits and the voice its cutoff only when a value changed | done |
| 3 | Old and new code compared: Morphexsynth (ten patches, 1 and 12 notes, both channels, with bends, pressure, controllers, glide, knobs and patch changes), Dissanova (nine scripts) and Jays Wah (five types) give the same samples bit for bit on the Mac and on the Dwarf | done |
| 4 | Phaser without its `atan`, feedback limited to 0.95 (it would oscillate from 1.03 on), which changes the sound slightly. With the Phaser knob at 100 % the difference is -26 dB re the signal at most with 12 loud notes (Cutting Lead, +0.14 dB), -46 dB with one | done |
| 5 | The chorus calculates the cosine of its sweep once per 16 samples (same samples), since then as the polynomial `remezFullCosP6` (the read position moves by at most 0.21 samples at full depth) | done |
| 6 | Phaser and chorus are skipped while their mix is 0, the default of the Phaser and Chorus settings (same samples) | done |
| 7 | `WaveTableOscillator` decides about pulse width, noise and morph before the loop and not per sample | done |
| 8 | Its samples are read four at a time with NEON, the morph and the noise included; the phase is a 64 bit integer, so that the output does not depend on how the blocks are cut (difference to before: -119 dB or lower) | done |
| 9 | A wavetable level has 256 to 2048 samples, at least 16 per harmonic, instead of 2048 (difference -81 dB or lower; also in Dissanova and Chronochroma). Images of a saw above 160 Hz at -65 to -87 dB instead of below -80 dB. 32 per harmonic would be 12 dB cleaner and take 768 us instead of 706 | done |

Steps 7 to 9 on the idle Dwarf, 12 notes, mean of the ten patches, us per 128 frames, three rounds in changing order: 928
before, 805 with NEON, 706 with the smaller tables as well. With one note 167 before and 154 after.

Steps 4 to 6 on the idle Dwarf, mean of the ten patches, us per 128 frames, old and new in turn, three rounds:

| Phaser and Chorus | Notes | Old | New |
|---|---|---|---|
| 0 % (default) | 1 | 302 | 164 (-46 %) |
| 0 % (default) | 12 | 1042 | 868 (-17 %) |
| 100 % | 1 | 304 | 216 (-29 %) |
| 100 % | 12 | 1031 | 945 (-8 %) |

Steps 1 and 2: time in `process()` with 12 held notes, us per 128 frames (2667 us), old and new in one session on the idle Dwarf:

| Patch | Old | New |
|---|---|---|
| 4 Ever Mini | 1564 | 1146 (-27 %) |
| Airy Pad | 1132 | 1022 (-10 %) |
| Crystal Bells | 1098 | 934 (-15 %) |
| Cutting Lead | 1242 | 877 (-29 %) |
| Grand Stage | 1208 | 1179 (-2 %) |
| Harp Pluck | 1147 | 1125 (-2 %) |
| Kick Punch | 1066 | 955 (-10 %) |
| Retro Poly | 1223 | 925 (-24 %) |
| Section Brass | 1255 | 951 (-24 %) |
| Warm Bass | 1121 | 1079 (-4 %) |

In mod-ui's DSP load (`tools/jp.py perf`, points; Phaser and Chorus at 0 %, the default):

| Settings | Before | Steps 1 and 2 | Steps 4 to 6 | Steps 7 to 9 |
|---|---|---|---|---|
| 1 note, Retro Poly | 14.3 | 13.6 | 8.8 | 8.7 |
| 12 notes, Retro Poly | 46.9 | 37.7 | 33.2 | 28.2 |
| 12 notes, Cutting Lead | 45.2 | 36.5 | 30.9 | 27.1 |
| 12 notes, Airy Pad | 42.5 | 41.0 | 36.3 | 28.8 |
| 12 notes, Section Brass | 49.4 | 39.7 | 34.1 | 28.5 |
| 12 notes, Warm Bass | 45.4 | 43.4 | 38.4 | 32.0 |

The device test passes on every version (185 checks).

Tried and left out: skipping oscillators at level zero (no gain with the factory patches) and an integer oscillator phase
(another 5 to 9 %, but other samples).
