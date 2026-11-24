# chronochroma: tempo delay with a colour module per tap

`plugins/chronochroma/` (`jp::ChronochromaPedal`), bundle `jaypacks-chronochroma.lv2`, URI
`https://github.com/scjurgen/jaypacks-dwarf-dsp/plugins/chronochroma`. Mono in, stereo out.
A delay with four taps whose times are note values at the board tempo; each tap has a level,
a pan and a colour module tuned to a note: a resonant 24 dB lowpass, a ring modulator that
morphs from sine to square, a comb that rings at the note, or an odd-harmonic comb.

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
flowchart LR
    in([in]) --> il["Input level"] --> sum((+)) --> clamp["clamp to [-1, 1]"] --> line["delay line"]
    line --> fb["feedback head (Fb Time)"] --> fbl["Feedback"] --> sum
    line --> tap["tap 1 .. 4 (Time)"] --> mod["module: Off, Filter, Ring, Comb, Comb Odd"] --> color["Color"] --> lvl["Level"] --> pan["Pan"] --> wet((wet L, R))
    in --> mix["Mix (constant power)"]
    wet --> mix --> out([out L, out R])
```

- **The line.** One ring buffer for the longest note value at the slowest tempo (4/1 at
  40 bpm: 24 s, 4.6 MB at 48 kHz). The write is Input x in + Feedback x the feedback head,
  clamped hard to [-1, 1]: at 100 % with the input still coming in, the line clips instead of
  growing without bound. At 100 % a repeat returns unchanged (it holds for 40 passes and more,
  bit for bit); with Input 0 % the line holds what is in it.
- **Taps.** Each tap reads the line at its note value: Off, or one of the 23 values below. A
  tap set to Off fades out (20 ms time constant) and costs nothing after that. The taps read the line, which
  holds the repeats, so every tap repeats at the feedback time as well.
- **Times.** Note values at the tempo, rounded to whole samples (1/4 at 120 bpm is 24000
  samples at 48 kHz). The tempo port carries `designation: beatsPerMinute`: mod-ui fills it with
  the board tempo (`docs/device.md`, "Tempo"); without a host tempo it is the Tempo control
  (40 to 300 bpm). A change of a time or of the tempo crossfades the head linearly from the old
  to the new position in 30 ms (a request during a fade waits; the newest wins). Nothing bends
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
- **Smoothing.** Input, Feedback, Mix and every tap's Level, pan gains and Color per sample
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
back in time.

The charts in `documentation/Chronochroma/` show the tap arrivals at three tempos, a tempo
change, Comb and Comb Odd against their closed form, the Filter at four Amounts with and
without its gain, the ring carrier and product across the morph, the feedback decay per percent
with the clamp, the stereo spread of the defaults, and the loudness of each module against
Amount on two guitar recordings with and without the level curves.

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

Common to every plugin (the LV2 adapter, `lv2/Lv2Adapter.h`): any host block size,
flush-to-zero for denormal floats while `run()` executes (`lv2/FlushDenormals.h`), NaN
control values ignored, no allocation, locks or I/O in `run()`.

## Controls

On the pedal face: Input, Fb Time, Feedback, Mix. The others are in mod-ui's settings and can
be addressed on the Dwarf.

| Control | Range | Default | Notes |
|---|---|---|---|
| Input | 0 to 100 % | 100 | Level into the line |
| Fb Time | note values | 1/4 | Time of the feedback head |
| Feedback | 0 to 100 % | 35 | 100 %: a repeat returns unchanged |
| Mix | 0 to 100 % | 50 | Constant power; 0: the input exactly |
| Tempo | 40 to 300 bpm | 120 | Filled by mod-ui with the board tempo |
| T1 .. T4 Time | Off, note values | 1/8, 1/4, 1/4 D, Off | |
| T1 .. T4 Level | 0 to 100 % | 80, 65, 50, 50 | Linear |
| T1 .. T4 Pan | -100 to 100 % | -50, +50, -25, +25 | Constant power |
| T1 .. T4 Module | Off, Filter, Ring, Comb, Comb Odd | Off | |
| T1 .. T4 Note | C to B | A | Pitch of the module, with the octave |
| T1 .. T4 Octave | 1 to 9 | 4 | |
| T1 .. T4 Color | 0 to 100 % | 100 | Module output against the plain tap |
| T1 .. T4 Amount | 0 to 100 % | 50 | Filter: resonance; Ring: sine to square; Comb, Comb Odd: ring time 0.1 to 10 s |

Presets (they set every control but the tempo, so nothing is left over from the one before; a
proposal, to be tuned by ear):

- **Dotted ladder:** taps 1/8 D, 1/4 D, 1/2 D, 1/1 D wide apart, the two late ones through the
  Filter at A4 and C4 (Amount 30 and 20 %), feedback 1/4 D at 45 %.
- **Ring cascade:** taps 1/16, 1/8, 1/8 D, 1/4, all Ring at A4, E5, A5, E6, the carrier going
  from sine to square from tap to tap; feedback 1/2 at 20 %.
- **Comb chord:** taps 1/8, 1/4, 1/4 D, 1/2 through Combs at A3, C#4, E4 (an A major triad) and
  a Comb Odd at A2; feedback 1/2 at 30 %.
- **Triplet wash:** taps 1/8 T, 1/4 T, 1/2 T, 1/1 T, the two late ones through the Filter at E4
  and A3, feedback 1/2 T at 60 %.
- **Odd bells:** three Comb Odd taps (1/8, 1/4 T, 1/4 D) at E5, B5, G#5 with a long ring
  (Amount 70 %, Color 80 %); feedback 1/4 at 25 %.

Played with noise, every preset comes out within 0.8 to 3 dB of the input level (left output,
`tests/host/Chronochroma_test.cpp`).

## Using it

Suggestions, not measurements:

- Start with one module at a time: put a Comb on the 1/4 D tap and pick its note from the
  key of the song; the repeats then sound a chord tone each time.
- Comb Odd at a low note (A2, E2) under a guitar adds a hollow, woody undertone; at high notes
  (octave 5 and up) it rings like small bells.
- Ring at Amount 0 % on a tap tuned a fifth or an octave above the played notes stays musical;
  toward square it turns metallic. Color below 100 % blends the ring back with the plain repeat.
- Feedback near 100 % with a short Fb Time builds up quickly and reaches the clamp: hold the
  input back (Input) or keep Feedback below 90 % for long tails.

## Performance on the Dwarf

<!-- perf:begin -->
| Settings | CPU (points of mod-ui's DSP load) | Range over the cycles |
|---|---|---|
| defaults | 3.1 | 2.9 to 3.1 |
| preset Dotted ladder | 4.7 | 4.6 to 4.8 |
| preset Ring cascade | 7.8 | 7.8 to 7.9 |
| preset Comb chord | 5.0 | 4.9 to 5.0 |
| preset Triplet wash | 4.7 | 4.6 to 4.8 |
| preset Odd bells | 3.9 | 3.8 to 4.0 |

Memory: the plugin allocates 5018 kB when it is created (at 48 kHz, peak 5018 kB, nothing while it runs; counted by its memory probe on 2026-11-24); the binary is 58 kB. Xruns while processing: 0.

Measured 2026-11-24 with tools/jp.py perf: plugin 0.1.0, commit d414c05+changes, MOD OS v1.13.5.3315, jackd 48000 Hz, 256 frames; input siggen white noise at -12 dBFS; median of 3 cycles of 6 s with and without the plugin.
<!-- perf:end -->

## Tests

`tests/unit/Plugins/ChronochromaPedal_test.cpp` (pedal: Mix 0 bit for bit, silence with
Input 0 and after the longest tap with Feedback 0, tap arrivals at 40, 120 and 300 bpm,
feedback hold and clamp, pan law, ring and comb pitch, the Filter passband on its level curve,
the shape of the level curves, the soft limiter, the comb tap against the bare comb times its
level, Color 0, module crossfade), the unit tests of the blocks (`tests/unit/Numbers/NoteValue_test.cpp`,
`tests/unit/Delays/MultiTapDelay_test.cpp`, `tests/unit/Filters/TunedComb_test.cpp`) and
`tests/host/Chronochroma_test.cpp` (through the binary: TTL against the pedal, Mix 0, every
control that the generic tests exempt acting with its tap and module on, every module, the
board tempo, a note entry, the presets). The generic host tests and the memory probe run on
the bundle as on every plugin. On the device, `tools/jp.py test-device chronochroma`
(`tools/device_tests/test_chronochroma.py`, expected levels from `chronochroma_expected`): Mix 0
and bypass exact; tap 1/4 on its exact sample at the board tempo set through mod-ui (120 and
90 bpm, two sines whose periods divide the delay leave a difference of -150.5 dB, and a tempo
the tap did not follow leaves -3 dB); the level of noise through each module at A4 against the
Mac within 0.19 dB (Off -0.001, Filter -13.68, Ring -3.00, Comb -14.69, Comb Odd -16.08 dB);
module changes every 100 ms, every control at its extremes, every module at Amount 100 % with
feedback 100 % and silence after noise without a non-finite or denormal sample; addressing of
knob 1, knob 2 and footswitch B; no xruns while processing.

## Sources

1. J. O. Smith, "Feedback Comb Filters", "First-Order Allpass Interpolation" and "The
   Karplus-Strong Algorithm", Physical Audio Signal Processing,
   https://ccrma.stanford.edu/~jos/pasp/.
2. Wikipedia, "Dotted note", "Tuplet", "Scientific pitch notation".
3. AbacDsp, `src/includes/Filters/TunedComb.h` and `examples/spectraltap`,
   https://github.com/scjurgen/AbacDsp (provenance in `docs/references.md`).
