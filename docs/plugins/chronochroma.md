# chronochroma: tempo delay with a colour module per tap

`plugins/chronochroma/` (`jp::ChronochromaPedal`), bundle `jaypacks-chronochroma.lv2`, URI
`https://github.com/scjurgen/jaypacks-dwarf-dsp/plugins/chronochroma`. Mono in, stereo out.
A delay with four taps whose times are note values at the board tempo, each counted from the
tap before it; each tap has a level, a pan and a colour module tuned to a note: a resonant
24 dB lowpass, a ring modulator that morphs from sine to square, a comb that rings at the note,
or an odd-harmonic comb. Over MIDI, the notes of a chord tune the taps and set their levels, and
control changes set each tap's Color, Amount, Time and Pan.

![chronochroma pedal face in mod-ui](images/chronochroma.png)

## Background

A multi-tap delay repeats the input at several times; tied to the tempo, the repeats become a
rhythm. Chronochroma gives every repeat its own colour: the taps are rhythm, the modules are
pitch and timbre, so one note played into it comes back as a little phrase. The feedback reads
the line itself, not the coloured taps, so a repeat is coloured once per tap and the colours do
not pile up in the loop. Four taps fit the Dwarf's settings page; more taps come from a second
instance on the board.

AbacDsp's `examples/spectraltap` (a Lua-scripted multitap delay with up to 24 taps and eight
voice types) is a relative; Chronochroma keeps to four taps with fixed controls, crossfades its
time changes and uses a comb written for it (`TunedComb`, now in AbacDsp).

## How it works

```mermaid
flowchart TB
    in([in]) --> il["Input level, Delay In"] --> sum((+)) --> clamp["clamp to [-1, 1]"] --> line["delay line"]
    line --> fb["feedback head (Fb Time)"] --> fbl["Feedback"] --> sum
    midi([MIDI in]) -. "notes: pitch, level; CC 16 to 31" .-> tap
    line --> tap["tap 1 .. 4 (Time after the tap before)"] --> mod["module: Off, Filter, Ring, Comb, Comb Odd"] --> color["Color"] --> lvl["Level"] --> pan["Pan"] --> wet((wet L, R))
    in --> mix["Mix (constant power)"]
    wet --> mix --> out([out L, out R])
```

- **The line.** One ring buffer for the longest note value at the slowest tempo (4/1 at
  40 bpm: 24 s, 4.6 MB at 48 kHz), which is also four taps of 1/1, the longest tap time. The write is Input x in + Feedback x the feedback head,
  clamped hard to [-1, 1]: at 100 % with the input still coming in, the line clips instead of
  growing without bound. At 100 % a repeat returns unchanged (it holds for 40 passes and more,
  bit for bit); with Input 0 % the line holds what is in it.
- **Delay In.** A switch for the footswitches, on by default. Off stops the input from being written (ramped in
  20 ms): nothing new enters the line, the feedback and the taps go on reading what is there, so the repeats ring out
  by Feedback (at 100 % they stay), and the dry signal stays.
- **Taps.** Each tap's Time counts from the tap before it (tap 1 from the input), so the taps
  always come in order: T1 1/4 and T2 1/8 put tap 2 an eighth after tap 1, at 3/8. The tap
  times are the first 17 values below (1/32 T to 1/1). Level 0 silences a tap and keeps its
  time, so the taps after it stay where they are; a tap whose level has faded to 0 (20 ms time
  constant) costs nothing. The taps read the line, which holds the repeats, so every tap repeats
  at the feedback time as well.
- **Times.** Note values at the tempo; a tap's total is summed in beats and rounded to whole
  samples once, so it lands on its exact sample (1/4 at 120 bpm is 24000 samples at 48 kHz).
  Fb Time counts from the input and has all 23 values. The tempo port carries `designation: beatsPerMinute`: mod-ui fills it with
  the board tempo (`docs/device.md`, "Tempo"); without a host tempo it is the Tempo control
  (40 to 300 bpm). A change of a time or of the tempo crossfades every head that moves (a tap's
  change moves the taps after it too) linearly from the old to the new position in 30 ms (a request during a fade waits; the newest wins). Nothing bends
  in pitch; the fade dips by 3 dB in its middle on material that differs between the two
  positions (`documentation/Chronochroma/`, "Tempo change").
- **Modules.** The pitch comes from Note and Octave (scientific pitch notation: C4 is middle C,
  A4 = 440 Hz; C1 32.7 Hz to B9 15804 Hz) and glides in 20 ms when it changes. A module change
  crossfades from the old module to the new one in 10 ms; the new one starts from silence.
  - *Filter*: the 4 pole lowpass of the pole-mixing filter (Ship Ahoy's "lp 24 dB") with its
    resonance peak on the note (clamped to 10 Hz .. 8 kHz at 48 kHz). Amount is the resonance in
    % of the self-oscillation threshold. Without resonance the filter is 12.5 dB down at the note
    (it marks the peak, not the cutoff); resonance would lower the passband by 6 to 7 dB, which a
    make-up gain restores. Above 30 % a level curve lowers the Filter again
    (`-13 max(0, (a - 0.3) / 0.7)^2` dB, a = Amount 0 .. 1), so that a note in key stays about as
    loud as the plain tap; the resonance peak sits at +6.9, +12.7, +19.4 dB at Amount 50, 85,
    95 %.
  - *Ring*: the tap times a carrier at the note that morphs from sine (Amount 0 %) to square
    (100 %), band-limited from the wavetable bank, at the RMS of a sine of peak 1: a sine input
    gives its sum and difference lines at -6 dB, the square adds the lines at 3, 5, 7 times the
    carrier.
  - *Comb*: a feedback comb tuned to the note (within 0.1 cent from C1 to C8), ringing at the
    note and its harmonics; Amount is the ring time (T60) from 0.1 s to 10 s on a log scale
    (1 s at 50 %), up to the longest the comb reaches (1.1 s at C8). Pitches above C8 play C8.
    A comb passes only what lands on its harmonics, and a long ring passes less of a short note,
    so its level rises with Amount: `3 + 11 max(0, (a - 0.3) / 0.7)^1.5` dB (3 dB up to 30 %,
    14 dB at 100 %), followed by a soft limiter (unchanged up to -6 dBFS, never reaching full
    scale) for the notes that ring on its peaks.
  - *Comb Odd*: the same comb with negative feedback over half the loop: the same pitch with
    the odd harmonics only, hollow like a clarinet (a stopped pipe); the even harmonics fall
    into dips (31.6 dB below the fundamental at 220 Hz with a ring time of 0.3 s). Its longest ring time is half the
    Comb's. Its level curve is the Comb's plus 2 dB.
- **Color** mixes the module's output against the plain tap (0 %: the plain tap exactly).
- **Level and pan.** Level is linear; the pan is constant power (cos and sin of
  (pan + 1) pi / 4), so a tap keeps its power wherever it sits.
- **Mix** is constant power between the input and the wet sum; at 0 % the output is the input
  bit for bit.
- **Smoothing.** Input, Delay In, Feedback, Mix and every tap's Level, pan gains and Color per sample
  (20 ms); the pitch and Amount every 16 samples (20 ms), the module coefficients follow only
  while they move. The 16-sample grid is the pedal's own sample count, so the output does not
  depend on the host's block size.
- **Memory.** 5018 kB per instance at 48 kHz (memory probe; the line is 4500 kB of it, the
  four taps with their combs and filters and the wavetable bank the rest), allocated when the
  plugin is created or the sample rate changes; nothing while it runs.

Note values, ordered by length (beats in brackets): 1/32 T (1/12), 1/32 (1/8), 1/16 T (1/6),
1/32 D (3/16), 1/16 (1/4), 1/8 T (1/3), 1/16 D (3/8), 1/8 (1/2), 1/4 T (2/3), 1/8 D (3/4),
1/4 (1), 1/2 T (4/3), 1/4 D (3/2), 1/2 (2), 1/1 T (8/3), 1/2 D (3), 1/1 (4), 2/1 T (16/3),
1/1 D (6), 2/1 (8), 4/1 T (32/3), 2/1 D (12), 4/1 (16). "D" is dotted (3/2 of the straight
value), "T" a triplet (2/3 of it). The order is by length, so turning the control never goes
back in time. The tap times end at 1/1; Fb Time has the whole list.

The charts in `documentation/Chronochroma/` show the tap arrivals at three tempos, a chain of
consecutive times with a silent tap and with a shorter first tap, a tempo change, Comb and
Comb Odd against their closed form, the Filter at four Amounts with and without its gain, the
ring carrier and product across the morph, the feedback decay per percent with the clamp, the
stereo spread of the defaults, the loudness of each module against Amount on two guitar
recordings with and without the level curves, and All Sound Off on a ringing comb.

**Module levels.** The curves are fitted to ITU-R BS.1770-4 loudness of a tap with the module
note in key, on a C major scale and a palm-muted A minor pentatonic (the recordings are in
`documentation/Chronochroma/samples/`). With them a tap in key is about as loud as the plain
tap: the Comb within -0.2 to +0.5 LU at every Amount, Comb Odd +0.1 to +2.9 LU, the Filter
-1.1 to +0.9 LU from 40 % up (averages of the two recordings). Out of key the Comb stays 3 to
16 LU lower; that selectivity is the point of a comb.

## Techniques

| Technique | Where | Charts and theory |
|---|---|---|
| One line with several heads in whole samples, time changes by a linear crossfade with held requests | `dsp/Delays/MultiTapDelay.h` | `documentation/Chronochroma/` (tempo change) |
| Note values at a tempo, pitch from pitch class and octave | `dsp/Numbers/NoteValue.h`, `dsp/Numbers/Convert.h` | https://en.wikipedia.org/wiki/Tuplet, https://en.wikipedia.org/wiki/Scientific_pitch_notation |
| Feedback comb tuned by a first-order allpass with the damping's phase delay compensated, damping relative to the pitch, T60 at the pitch, negative mode | `dsp/Filters/TunedComb.h` (from AbacDsp) | AbacDsp `documentation/Filters/TunedComb/`, https://ccrma.stanford.edu/~jos/pasp/Feedback_Comb_Filters.html |
| Pole-mixing lowpass tuned to its resonance peak, resonance relative to the self-oscillation threshold, passband make-up from the closed form at DC | `dsp/Filters/PoleMixingFilter.h`, `plugins/chronochroma/ChronochromaPedal.h` | `documentation/Chronochroma/` (Filter), `documentation/Filters/PoleMixing/` |
| Ring carrier morphing two band-limited wavetables at a constant RMS | `dsp/Wavetables/BankCarrierSource.h`, `dsp/Wavetables/WaveTableBank.h` | `documentation/Chronochroma/` (Ring), `documentation/Dissanova/` |
| Constant-power pan and mix | `dsp/Numbers/PanLaw.h` | `documentation/Chronochroma/` (stereo spread) |
| Module changes by crossfade, coefficients updated every 16 samples while pitch or Amount move | `plugins/chronochroma/ChronochromaPedal.h` | |
| Consecutive tap times summed in beats and rounded once | `plugins/chronochroma/ChronochromaPedal.h` | `tests/unit/Plugins/ChronochromaPedal_test.cpp` |
| Chord notes kept by channel and number in arrival order, a tap tuned at its note's release; CC map; All Sound Off with a fade and a line emptied in constant time | `plugins/chronochroma/ChronochromaPedal.h`, `dsp/Delays/MultiTapDelay.h` (`clear()`) | https://midi.org/summary-of-midi-1-0-messages, https://en.wikipedia.org/wiki/MIDI#MIDI_Polyphonic_Expression |

Common to every plugin (the LV2 adapter, `lv2/Lv2Adapter.h`): any host block size,
flush-to-zero for denormal floats while `run()` executes (`lv2/FlushDenormals.h`), NaN
control values ignored, no allocation, locks or I/O in `run()`.

## Controls

On the pedal face: Input, Fb Time, Feedback, Mix. The others are in mod-ui's settings and can
be addressed on the Dwarf.

| Control | Range | Default | Notes |
|---|---|---|---|
| Input | 0 to 100 % | 100 | Level into the line |
| Fb Time | 1/32 T to 4/1 | 1/4 | Time of the feedback head, from the input |
| Feedback | 0 to 100 % | 35 | 100 %: a repeat returns unchanged |
| Mix | 0 to 100 % | 50 | Constant power; 0: the input exactly |
| Delay In | off, on | on | Off: nothing new enters the line, the repeats ring out; for a footswitch |
| Tempo | 40 to 300 bpm | 120 | Filled by mod-ui with the board tempo |
| T1 .. T4 Time | 1/32 T to 1/1 | 1/8 each (taps at 1/8, 1/4, 1/4 D, 1/2) | After the tap before (T1: after the input); MIDI CC |
| T1 .. T4 Level | 0 to 100 % | 80, 65, 50, 0 | Linear; 0 silences the tap and keeps its time; MIDI note velocity |
| T1 .. T4 Pan | -100 to 100 % | -50, +50, -25, +25 | Constant power; MIDI CC |
| T1 .. T4 Module | Off, Filter, Ring, Comb, Comb Odd | Off | |
| T1 .. T4 Note | C to B | A | Pitch of the module, with the octave; MIDI note |
| T1 .. T4 Octave | 1 to 9 | 4 | |
| T1 .. T4 Color | 0 to 100 % | 100 | Module output against the plain tap; MIDI CC |
| T1 .. T4 Amount | 0 to 100 % | 50 | Filter: resonance; Ring: sine to square; Comb, Comb Odd: ring time 0.1 to 10 s; MIDI CC |

Presets (they set every control but the tempo and Delay In, so nothing is left over from the one before; a
proposal, to be tuned by ear):

- **Dotted ladder:** times 1/8 D, 1/8 D, 1/4 D, 1/2 D (taps at 1/8 D, 1/4 D, 1/2 D, 1/1 D),
  the two late ones through the Filter at A4 and C4 (Amount 30 and 20 %), feedback 1/4 D at 45 %.
- **Ring cascade:** four taps 1/16 apart (at 1/16, 1/8, 1/8 D, 1/4), all Ring at A4, E5, A5,
  E6, the carrier going from sine to square from tap to tap; feedback 1/2 at 20 %.
- **Comb chord:** four taps 1/8 apart (at 1/8, 1/4, 1/4 D, 1/2) through Combs at A3, C#4, E4
  (an A major triad) and a Comb Odd at A2; feedback 1/2 at 30 %.
- **Triplet wash:** times 1/8 T, 1/8 T, 1/4 T, 1/2 T (taps at 1/8 T, 1/4 T, 1/2 T, 1/1 T), the
  two late ones through the Filter at E4 and A3, feedback 1/2 T at 60 %.
- **Odd bells:** three Comb Odd taps, times 1/8, 1/16 T, 1/8 D (at 1/8, 1/4 T and 17/12 beats,
  a 1/32 T before 1/4 D) at E5, B5, G#5 with a long ring (Amount 70 %, Color 80 %), tap 4
  silent; feedback 1/4 at 25 %.

Played with noise, every preset comes out within 0.8 to 3 dB of the input level (left output,
`tests/host/Chronochroma_test.cpp`).

## MIDI

The plugin has a MIDI input (connect a controller or "All MIDI In" to it in mod-ui). Notes and
control changes act on any channel; the knobs in mod-ui keep showing their own values (an LV2
plugin cannot move its controls), and a value set over MIDI holds until its knob is moved.

- **Notes tune the taps.** A chord lasts from its first note until all its notes are released;
  its notes take taps 1 to 4 in the order they are played (a fifth is ignored). Nothing
  happens when a note starts: when it is released, its tap gets the note's pitch (Note and
  Octave; notes below C1 are raised by octaves) and its velocity as Level (127 is 100 %). So an
  arpeggio C3, C4, G3, G4 released note by note retunes taps 1 to 4 one by one, in the order of
  release. At the first release of a chord, the taps without a note in it go silent (Level 0);
  their time still counts, so the rhythm stays. A note played while notes of the chord are
  still held joins the chord. Notes never change a time.
- **MPE.** Notes are told apart by channel and number, so an MPE controller can hold the same
  note twice (on two channels) as two voices.
- **Control changes** (0 to 127 over the control's range; Time in 17 equal steps, Pan with 64 in
  the centre):

| Tap | Color | Amount | Time | Pan |
|---|---|---|---|---|
| 1 | CC 16 | CC 17 | CC 18 | CC 19 |
| 2 | CC 20 | CC 21 | CC 22 | CC 23 |
| 3 | CC 24 | CC 25 | CC 26 | CC 27 |
| 4 | CC 28 | CC 29 | CC 30 | CC 31 |

- **CC 120 (All Sound Off)** fades the repeats out in 5 ms, then empties the line with the
  feedback in it and resets the modules; the settings stay. CC 123 (All Notes Off) does nothing:
  the taps keep their notes.
- **Bypass clears the repeats.** mod-host sends All Sound Off to the MIDI input of a bypassed
  plugin (`docs/device.md`, "MIDI"), so switching Chronochroma to bypass and back starts with an
  empty line; the tails do not come back.
- A MIDI learn in mod-ui on one of CC 16 to 31 makes that CC act twice: through the knob and
  through the MIDI input.

## Using it

Suggestions, not measurements:

- Start with one module at a time: put a Comb on tap 3 (at 1/4 D with the defaults) and pick
  its note from the key of the song; the repeats then sound a chord tone each time.
- With a keyboard: give the taps their modules, then play the chord of the song and release
  it; the taps take its notes. Release the notes one by one to choose which tap gets which.
- Comb Odd at a low note (A2, E2) under a guitar adds a hollow, woody undertone; at high notes
  (octave 5 and up) it rings like small bells.
- Ring at Amount 0 % on a tap tuned a fifth or an octave above the played notes stays musical;
  toward square it turns metallic. Color below 100 % blends the ring back with the plain repeat.
- Delay In on a footswitch: play a phrase into the taps, switch off and play over the repeats without adding to
  them; with Feedback at 100 % the phrase stays until Feedback comes down.
- Feedback near 100 % with a short Fb Time builds up quickly and reaches the clamp: hold the
  input back (Input) or keep Feedback below 90 % for long tails.

**Ducking:** with Mix 100 %, send both outputs through [Jays VCA](jaysvca.md), steered by Jays Comp's Reduction CV, and the effect steps back while you play.

## Silence gate

Silent input and outputs (at or below -80 dBFS) for the longest delay of a tap or of the feedback head at the set tempo plus 0.1 s (8.1 s for four taps of 1/1 at 120 bpm) stop the processing; the input is passed on to the left output, the right gets 0, and the first louder input sample starts it again at that sample. The repeats keep the gate open by themselves while they are audible; at feedback 100 % the line holds its level and the gate stays open (`documentation/SilenceGate/`). MIDI is handled while the gate is closed. Put abGate first in the chain.

## Performance on the Dwarf

<!-- perf:begin -->
| Settings | CPU (points of mod-ui's DSP load) | Range over the cycles |
|---|---|---|
| defaults | 4.8 | 4.5 to 4.8 |
| preset Dotted ladder | 6.6 | 6.4 to 6.8 |
| preset Ring cascade | 11.6 | 11.6 to 11.8 |
| preset Comb chord | 6.3 | 6.3 to 6.5 |
| preset Triplet wash | 6.3 | 6.2 to 6.4 |
| preset Odd bells | 5.8 | 5.5 to 6.1 |
| silent input, defaults | 1.6 | 1.4 to 1.8 |

Memory: the plugin allocates 5018 kB when it is created (at 48 kHz, peak 5018 kB, nothing while it runs; counted by its memory probe on 2026-12-17); the binary is 70 kB. Xruns while processing: 0.

Measured 2026-12-17 with tools/jp.py perf: plugin 0.2.0, commit 0c48994+changes, MOD OS v1.13.5.3315, jackd 48000 Hz, 128 frames; input siggen white noise at -12 dBFS; median of 3 cycles of 6 s with and without the plugin.
<!-- perf:end -->

## Tests

`tests/unit/Plugins/ChronochromaPedal_test.cpp` (pedal: Mix 0 bit for bit, silence with
Input 0 and after the longest tap with Feedback 0, tap arrivals at 40, 120 and 300 bpm, the
consecutive chain on its exact samples, four taps of 1/1 filling the line, a silent tap
keeping the taps after it in place, feedback hold and clamp, pan law, ring and comb pitch, the
Filter passband on its level curve, the shape of the level curves, the soft limiter, the comb
tap against the bare comb times its level, Color 0, module crossfade; MIDI: taps tuned at the
release in the order played, unused taps silenced at the first release, a note joining the
chord, the fifth note ignored, MPE notes on several channels, notes below C1, the CC scaling on
every channel, a knob taking over from MIDI, All Sound Off silent and without a click), the unit tests of the blocks (`tests/unit/Numbers/NoteValue_test.cpp`,
`tests/unit/Delays/MultiTapDelay_test.cpp`, `tests/unit/Filters/TunedComb_test.cpp`) and
`tests/host/Chronochroma_test.cpp` (through the binary: TTL against the pedal, Mix 0, every
control that the generic tests exempt acting with its tap and module on, every module, the
board tempo, a note entry, the presets, a released note tuning the ring through the MIDI input,
a control change holding until its knob moves, All Sound Off). The generic host tests and the memory probe run on
the bundle as on every plugin. On the device, `tools/jp.py test-device chronochroma`
(`tools/device_tests/test_chronochroma.py`, expected levels from `chronochroma_expected`): Mix 0
and bypass exact; tap 1/4 on its exact sample at the board tempo set through mod-ui (120 and
90 bpm, two sines whose periods divide the delay leave a difference of -150.5 dB, and a tempo
the tap did not follow leaves -3 dB); the level of noise through each module at A4 against the
Mac within 0.19 dB (Off -0.001, Filter -13.68, Ring -3.00, Comb -14.69, Comb Odd -16.08 dB);
module changes every 100 ms, every control at its extremes, every module at Amount 100 % with
feedback 100 % and silence after noise without a non-finite or denormal sample; addressing of
knob 1, knob 2 and footswitch B; no xruns while processing. MIDI through mod-ui's input (ALSA
sequencer), a constant input through tap 1 on Ring at Amount 0 so that the left output is the
carrier: a note-on alone leaves 440 Hz, its note-off tunes the tap (329.628 Hz for E4) and its
velocity sets the level (64 against 127: -5.952 dB, theory -5.952), a chord of two puts its
second note on tap 2 (391.995 Hz for G4), CC 17 turns the carrier from sine to square (crest
3.01 to 1.48 dB, Mac 1.50), CC 19 moves tap 1 off the left output (-151 dB) until the port
changes, CC 120 leaves exact silence after feedback repeats, and so does a bypass.

## Sources

1. J. O. Smith, "Feedback Comb Filters", "First-Order Allpass Interpolation" and "The
   Karplus-Strong Algorithm", Physical Audio Signal Processing,
   https://ccrma.stanford.edu/~jos/pasp/.
2. Wikipedia, "Dotted note", "Tuplet", "Scientific pitch notation".
3. AbacDsp, `src/includes/Filters/TunedComb.h` and `examples/spectraltap`,
   https://github.com/scjurgen/AbacDsp (provenance in `docs/references.md`).
4. MIDI Association, "Summary of MIDI 1.0 Messages", https://midi.org/summary-of-midi-1-0-messages
   (archive: http://web.archive.org/web/20261111090218/https://midi.org/summary-of-midi-1-0-messages).
5. Wikipedia, "MIDI", section "MIDI Polyphonic Expression".
