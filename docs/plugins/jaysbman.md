# jaysbman: a simple Fender Bassman amp and cabinet for bass

`plugins/jaysbman/` (`jp::JaysBmanPedal`), bundle `jaypacks-jaysbman.lv2`, URI
`https://github.com/scjurgen/jaypacks-dwarf-dsp/plugins/jaysbman`, display name "Jays Bman".
Mono in, mono out. A simple model of the Fender Bassman 5F6-A (tweed, 4x10) for bass guitar,
built from biquad filters: the amp's tone stack with its real component values, loaded like the
amp loads it, a soft atan drive and a 4x10 open-back cabinet fitted to the measured response of
the Jensen P10R speaker. No bright channel, no presence control, no power amp.

![jaysbman pedal face in mod-ui](images/jaysbman.png)

## How it works

```mermaid
flowchart LR
    input([in]) --> stack["tone stack (5F6-A TMB, 1.3k source, 1M load)"] --> makeup["x makeup (+5.1 dB)"]
    makeup --> drive["atan drive (gain knob)"] --> cabinet["cabinet (P10R, open back)"] --> level["level"] --> output([out])
```

- **Tone stack.** The passive treble/mid/bass network of the 5F6-A (treble 250k linear with
  250 pF, bass 1M audio with 0.02 uF, mid 25k linear with 0.02 uF, slope 56k) as a third-order
  transfer function, with the amp's source (1.3k, the cathode follower in front) and load (1M,
  the phase inverter's grid leak behind). The closed form is derived symbolically from the node
  equations (`documentation/JaysBman/derive_tonestack.py`) and checked against a nodal
  analysis of the circuit and against the response of the Yet Another Tonestack Calculator's
  Bassman model (0.0009 dB). It runs as a first-order section and a biquad (the cubic
  denominator is factored in double before the bilinear transform). With all three knobs at 5
  the stack gives -8.2 dB at 40 Hz, -6.6 dB at 100 Hz, -13.0 dB at 700 Hz and -6.6 dB at 4 kHz;
  bass 0 to 10 lifts 40 Hz by 14.4 dB, mid 0 to 10 fills 800 Hz by 11.6 dB, treble 0 to 10 lifts
  4 kHz by 11.5 dB. The knobs interact, as on the amp. A fixed makeup of +5.1 dB puts the
  stack's maximum at 5/5/5 at 0 dB.
- **Pots.** As on the amp: the bass pot has an audio taper (10 % of the pot at mid travel),
  mid and treble are linear.
- **Drive.** y = atan(d x) / atan(d) with d = 10^(36 / 20 x gain / 10), from 1 at gain 0 to 63
  at gain 10. Small signals gain d / atan(d), so turning the gain up is louder and more
  compressed: a bass chord peaking at -12 dBFS comes out 19 dB louder at gain 10 than at 0.
  Odd harmonics only; memoryless, no oversampling (aliasing below). There is no highpass in
  front of it: the tone stack already blocks DC, and a corner at the lowest note changes the
  distortion by a dB or two (`documentation/JaysBman/README.md`).
- **Cabinet.** Seven cookbook biquads fitted by least squares to the Jensen P10R 8 ohm curve of
  Jensen's product page (1.15 dB rms from 30 Hz to 8 kHz, at most 4.5 dB off up to 6 kHz): the
  speaker's resonance near 105 Hz, a dip at 405 Hz, the broad presence region around 2.7 kHz
  (+10 dB), the fall above 4 kHz. The open back is an assumed first-order low cut at 80 Hz, the
  Twin's assumption, not a measurement. The curve is the speaker on axis on a baffle, not a miked
  cabinet in a room; the four speakers are taken as one.
- **Level.** In dB after the cabinet, with a fixed trim of -3.6 dB: at the defaults (gain 3,
  level 0) the output is as loud as the input (a bass chord peaking at -12 dBFS: 0.005 dB
  apart in RMS), so switching the plugin in does not jump. At high gain the output is louder;
  turn Level down there. The presets are levelled to the defaults (within 0.4 dB).
- **Smoothing.** Every knob per sample (20 ms). The tone stack is redesigned every 16 samples
  while its knobs move, and its coefficients ramp linearly to each new design; the output does
  not depend on how the host splits the audio into blocks.
- **Not modelled.** The preamp tubes, the phase inverter and the power amp (no sag, no
  power-amp clipping, no output transformer), the amp's bright channel and presence control.
- **Low notes.** The cabinet and the assumed open back take the low end down: at the defaults
  a small signal at 98 Hz (a G2) is +8.0 dB, at 55 Hz -10.9 dB, at 41 Hz (the low E) -21.6 dB
  and at 31 Hz (the low B of a five-string) -33.0 dB, measured through the binary and equal to
  the designed chain within 0.003 dB. That is the P10R curve with the Twin's 80 Hz open-back
  assumption; whether it sounds right for a bass is what the listening test decides, and the
  open-back corner is the first thing to change if it does not.
- **Latency.** None. **Memory.** No buffers; see the table below.

The charts in `documentation/JaysBman/` show the tone stack per knob, what the source and load do,
the closed form against the YATSC model, the cabinet against Jensen's curve, a low note through
the drive with and without a highpass and the linear chain at the defaults.

## Techniques

| Technique | Where | Charts and theory |
|---|---|---|
| Tone stack closed form with source and load, derived symbolically from the node equations; the unloaded case is Yeh and Smith's closed form | `dsp/Filters/FenderToneStack.h`, `documentation/JaysBman/derive_tonestack.py` | `documentation/JaysBman/` (tone stack, loading, YATSC), https://ccrma.stanford.edu/~dtyeh/tonestack/, https://en.wikipedia.org/wiki/Nodal_analysis |
| Third-order filter split into a first-order section and a biquad: smallest pole by Newton's method, deflation from the constant end, poles mapped to z one by one and kept inside the unit circle | `dsp/Filters/FenderToneStack.h`, `dsp/Filters/BilinearTransform.h` | https://ccrma.stanford.edu/~jos/filters/Bilinear_Transformation.html |
| Speaker response as a cascade of cookbook biquads fitted by bounded least squares to a published curve | `dsp/Filters/BassmanCabinet.h`, `dsp/Filters/BiquadCascade.h`, `documentation/JaysBman/fit_cabinet.py` | `documentation/JaysBman/` (cabinet), https://webaudio.github.io/Audio-EQ-Cookbook/audio-eq-cookbook.html |
| Coefficient ramps between control-rate designs | `dsp/Filters/RampedBiquad.h` | |
| atan soft clipping with unity at full scale | `dsp/NonLinear/AtanDrive.h` | `documentation/JaysTwin/` (drive), https://ccrma.stanford.edu/~jos/pasp/Soft_Clipping.html |
| Audio (log) pot taper for the bass pot, linear for mid and treble | `dsp/Filters/FenderToneStack.h` (`audioTaper()`), `plugins/jaysbman/JaysBmanPedal.h` | |
| Per-sample smoothing, design countdown per sample: output independent of the host's block size | `dsp/Parameters/ParameterSmoothing.h`, `plugins/jaysbman/JaysBmanPedal.h` | |

## Controls

| Control | Range | Default | Notes |
|---|---|---|---|
| Bass | 0 to 10 | 5 | On the pedal face (upper row); bass pot of the tone stack (audio taper) |
| Mid | 0 to 10 | 5 | On the pedal face (upper row); mid pot (linear) |
| Treble | 0 to 10 | 5 | On the pedal face (upper row); treble pot (linear) |
| Gain | 0 to 10 | 3 | On the pedal face (lower row); drive |
| Level | -30 to +12 dB | 0 | On the pedal face (lower row) |

Presets: "Clean" (the defaults), "Scooped" (bass 7, mid 2, treble 7, level -1 dB), "Vintage
drive" (bass 6, treble 4, gain 7, level -10 dB) and "Mid push" (bass 4, mid 8, gain 4, level
-2 dB); all equally loud within 0.4 dB for a bass chord.

## Using it

Suggestions, not measurements:

- Start with the tone knobs at 5 and set the gain for the amount of grit, then Level for the
  loudness. Above gain 7 the drive compresses noticeably.
- Mid fills the dip near 800 Hz: 11.6 dB between 0 and 10 (bass and treble at 5). Treble lifts
  above 1 kHz and moves the dip a little (lower with more treble).
- The cabinet already rolls off above 5 kHz and has a strong presence region from 2 to 5 kHz: put
  the plugin last before the output, or turn off the cabinet simulation of any following plugin
  or amp.

## Aliasing

The drive has no oversampling. Measured at the output (after the cabinet), relative to the
fundamental of a -12 dBFS sine: at gain 7 the aliases stay at -98 dB (410 Hz) and -97 dB
(1.3 kHz); at gain 10 at -100 dB (410 Hz) and -59 dB (1.3 kHz, where the harmonics are at
-3 dB). The notes of a bass are low: only their upper harmonics fold back, and the cabinet's
fall above 4 kHz hides most of that.

## Performance on the Dwarf

<!-- perf:begin -->
| Settings | CPU (points of mod-ui's DSP load) | Range over the cycles |
|---|---|---|
| defaults | 2.1 | 2.1 to 2.2 |
| preset Scooped | 2.1 | 2.1 to 2.1 |
| preset Vintage drive | 2.2 | 2.1 to 2.2 |
| preset Mid push | 2.2 | 2.1 to 2.3 |

Memory: the plugin allocates 0.8 kB when it is created (at 48 kHz, peak 0.8 kB, nothing while it runs; counted by its memory probe on 2026-12-02); the binary is 18 kB. Xruns while processing: 0.

Measured 2026-12-02 with tools/jp.py perf: plugin 0.1.0, commit d99f3f1+changes, MOD OS v1.13.5.3315, jackd 48000 Hz, 256 frames; input siggen white noise at -12 dBFS; median of 3 cycles of 6 s with and without the plugin.
<!-- perf:end -->

## Tests

`tests/unit/Plugins/JaysBmanPedal_test.cpp` (pedal: small signals follow the designed chain
within 0.02 dB, makeup, the amp's pots, exact level, drive mapping, block split while knobs
move, reset), the DSP blocks' unit tests (`tests/unit/Filters/FenderToneStack_test.cpp`: the
loaded closed form against a nodal analysis, against Yeh and Smith and against the YATSC model;
`BassmanCabinet_test.cpp`, `BiquadCascade_test.cpp`, `RampedBiquad_test.cpp`,
`tests/unit/NonLinear/AtanDrive_test.cpp`) and `tests/host/JaysBman_test.cpp` (through the
binary: TTL against the pedal, knob sweeps and jumps without clicks, level against gain and the
presets, aliasing, low notes against the designed chain, no subnormals in a decaying tail), and
on the device `tools/jp.py test-device jaysbman` (`jaysbman_expected`: bypass exact; band gains
of white noise at -80 dBFS for five settings within 0.048 dB of the Mac from 250 Hz up and
within 0.21 dB at 125 Hz, 63 Hz reported only (the meter cannot resolve the cabinet's steep low
cut there: coherence 0.96 to 0.99, up to 0.59 dB from the Mac); the drive level of a 98 Hz sine
at gain 0, 5 and 10 within 0.005 dB of the Mac; treble and gain jumps within 1.3 times the
steady step; extremes, silence, addressing, xruns).

## Sources

1. Fender Bassman 5F6-A schematic, annotated by R. Robinette,
   https://robrobinette.com/images/Guitar/Bassman/5F6A_Annotated_Fender_Schematic.pdf
   (component values, signal path); the tone stack models of the Yet Another Tonestack
   Calculator, https://tonestack.yuriturov.com (source 1.3k, load 1M, the cross-check numbers).
2. D. T. Yeh and J. O. Smith, "Discretization of the '59 Fender Bassman Tone Stack", DAFx-06,
   https://ccrma.stanford.edu/~dtyeh/tonestack/ (the closed form of the unloaded stack).
3. Jensen Loudspeakers, P10R product page, https://www.jensentone.com/vintage-alnico/p10r (the
   speaker response the cabinet is fitted to); Wikipedia, Fender Bassman,
   https://en.wikipedia.org/wiki/Fender_Bassman (speakers by year, open-back cabinets).
4. R. Bristow-Johnson, Audio EQ Cookbook,
   https://webaudio.github.io/Audio-EQ-Cookbook/audio-eq-cookbook.html.
5. AbacDsp, `src/includes/Filters/Biquad.h` (ported with Jays Twin), https://github.com/scjurgen/AbacDsp
   (provenance in `docs/references.md`).

Full source list with archive links: `docs/references.md`, section 2.
