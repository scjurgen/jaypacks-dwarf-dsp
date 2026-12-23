# Jays Drive: the circuit's reference solution and the pedal against it

`reference.py` solves the whole schematic of the Klon Centaur in numpy, independently of any C++ code: the exact
small signal response in the frequency domain and the nonlinear waveforms by the trapezoidal rule at 768 kHz. It is
the yardstick for the blocks and the pedal of Jays Drive (`docs/plugins/jaysdrive.md`, plan in `docs/roadmap.md`), and
its test values are those of `tests/unit/Plugins/JaysDrivePedal_test.cpp`. `JaysDriveExplore.cpp` runs the pedal
itself (`plugins/jaysdrive/`) against it. Sources: `docs/references.md`. Numbers below are from the two programs'
summaries (`generated/summary.txt`, `generated/summary_pedal.txt`); regenerate with
`dev-scripts/dev-docs-plots.sh JaysDrive`.
`JaysDriveBench.cpp` times the pedal on the Dwarf, `JaysDriveQuality.cpp` compares the diode solve variants, and `fit_approximations.py` reproduces the fitted constants of
`dsp/Numbers/FastExp.h` and `WrightOmega.h`.

Checks of the solver: the tone stage netlist against its closed form (1e-14 dB), a 10 uV sine stepped in time against
the frequency domain (0.000 dB at 1 kHz), and the waveform at 768 kHz against twice the rate (difference -94 dB).

## What is assumed

| Item | Value | Status |
|---|---|---|
| Topology and part values | Chittum's trace of unit S698; Aion FX's documentation reads the same | two transcriptions of one opened unit |
| Pots | linear (100k dual Gain, 10k Treble, 10k Output) | from both |
| Supplies | 9 V, about +16.2 V and -8.6 V from the charge pump, reference 4.5 V | from ElectroSmash's figure |
| Op-amps | ideal, but the output stops 1.5 V short of each rail | TL07x data sheet, typical at +-15 V, assumed to hold here |
| Diodes, "anchored" | 0.35 V at 5 mA (measured on the original's diodes), emission coefficient 1.6 | the point is measured, the coefficient is assumed |
| Diodes, "klonCentaur" | Is 15 uA, n 1 | as KlonCentaur has them; no source given there |

## Diodes

![Forward voltage of the two diode models](jd_diodes.png)

The two models differ by about 0.2 V: at 5 mA 0.350 V against 0.150 V, and at 0 V 19.6 kohm against 862 ohm. The second
loads the clipper node even for tiny signals, so the pedal with it is about 6 dB quieter from Gain 0.25 to 1 (at 1 kHz,
Gain 0.5: 19.6 dB against 13.9 dB). The pedal uses "anchored"; the choice is to be confirmed by ear.

## Small signal response

![Response over Gain and Treble](jd_response.png)

Treble and Output at mid. At Gain 0 the pedal is nearly flat (7.5 dB at 1 kHz); from there the mid hump grows to
41.6 dB at Gain 1. The bleed of the buffered signal through R26 changes the response by 0.6 dB at most.

## Tone stage

![Tone stage against KlonCentaur's formula](jd_tone.png)

The stage is a first order shelf: -7.4 / +2.9 / +17.1 dB at 20 kHz for Treble 0, mid and 1. KlonCentaur's formula
(`ToneFilterProcessor`) has another denominator and gives -6.6 / +4.5 / +19.6 dB.

## The clipper node and the second feed forward path

![KlonCentaur's split against the schematic](jd_split.png)

In the schematic C11 and R15 connect the clipper node (between C10 and R16) to the wiper of the second Gain gang.
KlonCentaur models the clipper and that path separately and gives C11 and R15 their own way into the summing
amplifier. The difference is not small:

- In the real network the clipped signal takes a second route through C11 and R15 to the wiper and on through R17 and
  C12, R18, which lifts its treble. The split has no such route, and is up to 6 dB quieter from 4 to 8 kHz at middle
  Gain.
- With a 1 kHz sine of 0.2 V at Gain 0.25 and 0.75 the difference signal is -10 to -15 dB, and the third harmonic is
  4 dB stronger in the coupled network.
- At Gain 1 the wiper is at ground and both agree (within 0.3 dB).

## Waveforms

![Waveforms at 1 kHz](jd_waveforms.png)

With all controls at their maximum and a 1 V sine the output peaks at 4.3 V (anchored diodes) and 2.8 V (KlonCentaur's).
That is not the loudest setting: at Gain 0 with full Treble and Output the clean paths take a 1.5 kHz sine of 1 V to
10.9 V, the tone stage at its supply limit. The plugin takes 2.1 V as full scale: its default knobs stay within it, settings like this
one with a hot input go over.

## The pedal against the reference

![Small signal response of the pedal and its difference to the reference](jd_pedal_response.png)

The gain is measured with an impulse and with its negative, half the difference, so that even distortion does not count
as gain. Over Gain and Treble the pedal at 48 kHz is within 0.01 dB of the reference up to 1 kHz, 0.06 dB up to 4 kHz, 0.09 dB up
to 8 kHz and 0.39 dB up to 16 kHz (there at full Gain). The left panels are the pedal's gain, the circuit's divided by
2.1.

![Waveforms of the pedal and the reference](jd_pedal_waveforms.png)

A 1 kHz sine, taken after the pedal's latency of 35 samples: the difference to the reference is -53 dB (0.5 V at full
Gain, the hardest case) to -73 dB.

## Harmonics

![Odd harmonics over Gain at 200 Hz and 1 kHz](jd_harmonics.png)

The diodes are a symmetric pair, so only odd harmonics appear: the second is at least 155 dB under the fundamental (what
is left of it comes from the table `exp`, "Diode solve variants"). At
200 Hz the higher ones come in later along the Gain pot than at 1 kHz, the circuit having less gain for the lows.

## Oversampling: aliasing

![Aliasing without, with 2x and with 4x oversampling](jd_aliasing.png)

Everything from 30 Hz to 20 kHz that is not a harmonic of the input sine, against the fundamental. Above 20 kHz lies the
transition of the half-band filters, which fold around Nyquist by design, so it is not counted. 1x and 2x are the same
circuit blocks at another rate, assembled by the explore program; its 4x assembly is bit identical to the pedal.

Worst case for fundamentals up to 1319 Hz (the range of a guitar's notes), and up to 10 kHz in brackets:

| Input and knobs | 1x | 2x | 4x (the pedal) |
|---|---|---|---|
| 0.2 V, all at mid | -88 dB (-33) | -138 dB (-65) | -137 dB (-108) |
| 0.2 V, Gain 10 | -37 dB (-4) | -46 dB (-16) | -72 dB (-23) |
| 0.2 V, Gain and Treble 10 | -35 dB (-9) | -47 dB (-19) | -71 dB (-28) |
| 1 V, Gain and Treble 10 | -30 dB (-4) | -39 dB (-18) | -51 dB (-21) |

This decided for 4x: at high Gain the guitar range gains 12 to 27 dB over 2x. With the knobs at mid 2x would do.

## Oversampling: response and cost

![Difference to the reference at full Gain for the three rates](jd_oversampling.png)

At full Gain, against the reference: without oversampling 1.6 dB low at 8 kHz and 8.5 dB at 16 kHz, at 2x 0.37 and
1.6 dB, at 4x 0.09 and 0.39 dB.

In this program 2x costs half as much as 4x and 1x a quarter. On the Dwarf the pedal takes 19 points of DSP load
(`tools/jp.py perf`, 2026-12-23; the current figure is on the plugin page); with the reference solve it took 29, and a
2x build 17.

## Level

![Peak output of a full scale sine, and output against input](jd_level.png)

With the default knobs a full scale sine peaks at -0.1 dBFS at most. Gain 0 with full Treble and Output takes it to
+14.3 dBFS, all knobs at maximum to +6.6 dBFS. An input of 30 times full scale at all maximum stays at 10.4 V, the
circuit's supply limit. The small signal gain at 1 kHz is 13.15 to 13.16 dB at 44.1, 48 and 96 kHz.

## Cost per block

`JaysDriveBench.cpp` times the pedal and each block of its path on the Dwarf, in microseconds per 128 frames at 48 kHz
(a block lasts 2667 us), median of three runs on an empty graph, 2026-12-23. Each block is fed what it sees in the
pedal; the program checks that its copy of the path gives the pedal's output. Signals: white noise at -12 dBFS (as
`tools/jp.py perf`) and decaying notes; knobs at mid or at 10.

| Part | Noise, mid | Notes, mid | Noise, all 10 |
|---|---|---|---|
| **whole pedal** | **501** | **390** | **505** |
| clipper | 324 | 217 | 321 |
| - its diode solve | 217 | 112 | 213 |
| - its matrix arithmetic | 92 | 93 | 93 |
| half-band filters | 43 | 43 | 43 |
| input network | 16 | 16 | 16 |
| gain stage | 18 | 18 | 22 |
| summing stage | 10 | 10 | 10 |
| tone stage, output network, input buffer | 10 | 10 | 10 |
| Newton steps per sample | 2.79 | 1.01 | 2.73 |

The diode solve is 43 % of the pedal on a busy signal; with the reference solve the pedal took 804 us and the solve 468
of them, mostly in `std::exp` and `std::log1p`. While a knob moves the circuit is solved again every 4 samples: 805 us
with Gain moving, 571 us with Output moving.

Everything timed is inlined (`__attribute__((flatten))`): without that the compiler left some calls out of line and not
others as the file grew, and the same solve (the reference) read anywhere from 468 to 633 us.

The same program writes the pedal's output for noise, notes and a sweep over five knob settings
(`JaysDriveBench golden DIR`), the yardstick for changes of the arithmetic.

## Diode solve variants

The pedal solves its diodes with **C + E + F** (`jp::DriveDiodeSolve`): Newton's method with `exp` from a table, fewer
steps and the pair's quotients worked out once. The reference it was measured against is Newton's method with `std::exp`
and `std::log1p` until a step below 1 uV (`jp::DriveReferenceSolve`). All in `double`.

| Name | What it is | Code |
|---|---|---|
| reference | Newton's method, `std::exp`, the root's bound with `std::log1p` | `jp::DiodePort`, `jp::DiodePair` |
| cheap bound | only `log1p` replaced by `fastLog()` | `dsp/Numbers/FastExp.h` |
| B | `exp` from the exponent bits and a degree 5 polynomial | `jp::PolynomialMath` |
| C | `exp` from a table of 256 entries, interpolated | `jp::TableMath` |
| D | no iteration: the closed form through the Wright omega function | `dsp/Circuit/DiodeClosedForm.h` |
| E | fewer steps: start on the line through the last two solutions, stop after a step below 100 uV | `jp::NewtonFewerSteps` |
| F | fewer divisions: 1 / (n Vt), Is / (n Vt) and 1 / Is worked out once; goes with any Newton variant | `jp::PreparedDiodePair` |

![Distance from the root over the open circuit voltage and over the port resistance](jd_diode_solve.png)

Cost of the solve alone on the Dwarf, us per 128 frames at 48 kHz (`JaysDriveBench.cpp`, the signals of "Cost per
block", median of three runs, 2026-12-23), and the largest distance from the root (volts, at the clipper's 950 ohm):

| Variant | Noise, mid | Notes, mid | Noise, all 10 | Steps (noise, mid) | Error |
|---|---|---|---|---|---|
| reference | 469 | 332 | 471 | 3.57 | 1e-11 |
| cheap bound | 439 | 303 | 441 | 3.57 | 1e-11 |
| B polynomial `exp` | 329 | 229 | 330 | 3.57 | 4e-9 |
| C table `exp` | 285 | 202 | 286 | 3.57 | 4e-8 |
| E wider stop step | 406 | 289 | 412 | 2.91 | 1e-7 |
| E extrapolated start | 464 | 308 | 459 | 3.47 | 1e-11 |
| E both | 398 | 220 | 389 | 2.79 | 1e-7 |
| B + E | 275 | 151 | 270 | 2.79 | 1e-7 |
| C + E | 242 | 136 | 237 | 2.79 | 2e-7 |
| F fewer divisions | 448 | 310 | 450 | 3.57 | 1e-11 |
| B + F | 310 | 210 | 313 | 3.57 | 4e-9 |
| C + F | 261 | 178 | 263 | 3.57 | 4e-8 |
| B + E + F | 258 | 131 | 253 | 2.79 | 1e-7 |
| **C + E + F, the pedal** | **219** | **115** | **216** | 2.79 | 2e-7 |
| **D closed form** | **164** | **149** | **187** | none | 3e-6 |

- D is the cheapest where the signal is busy, and its cost hardly depends on the signal or the knobs. Its error is that
  of leaving the blocking diode approximate: 3 uV at 950 ohm (99 dB under a clipped 0.3 V), but it grows with the port
  resistance and passes 1 mV near 20 kohm. It fits this clipper, not every diode circuit.
- C + E + F is the cheapest that works at any resistance, and the cheapest of all on the notes, where the warm start
  leaves few steps. The table (C) beats the polynomial (B) on this processor.
- F saves about 20 us whatever it goes with. A cheaper `exp` saves less than its own cost suggested (469 to 285 or
  329 us): the rest of a Newton step, with its two remaining divisions, is what is left.
- The errors of F are those of the variant it goes with (the chart does not draw it).
- The pedal takes 18.9 points of DSP load on the Dwarf with C + E + F, and took 28.8 with the reference solve.

## What the variants do to the sound

`JaysDriveQuality.cpp` runs the whole pedal with each variant in the clipper (`jp::BasicDriveClipper`) and subtracts
the output of the reference solve: guitar recordings (79 s, `documentation/Chronochroma/samples/`,
`documentation/PeakPitch/samples/`), sines at three levels and a sweep, at four knob settings. With the pedal's solve the
program's chain is the pedal bit for bit. All in `double`, on the Mac; the errors on the Dwarf's build are those of the
table above, and there the pedal's output is within -130 dB of what the reference solve gave.

| Variant | Residual, guitar (dB under the output) | Peak residual (dBFS) | Response, 20 Hz to 20 kHz (dB) | Aliasing above the reference's (dB) |
|---|---|---|---|---|
| B polynomial `exp` | -140 | -112 | 0.00002 | 0.01 |
| C table `exp` | -128 | -110 | 0.08 (see below) | 0.12 |
| D closed form | -93 | -92 | 0.0005 | 0.06 |
| E fewer steps | -128 | -110 | 0.000004 | 0.08 |
| B + E + F | -128 | -110 | 0.00002 | 0.08 |
| C + E + F, the pedal | -128 | -110 | 0.08 (see below) | 0.18 |

![Residual over Gain on guitar recordings and over the input level](jd_quality_residual.png)

![Output and residual spectra](jd_quality_spectrum.png)

- Every residual is far below anything audible: the largest, D's, is 93 dB under the signal. The floor of the others is
  the rounding of the 32 bit output (about -190 dBFS per bin in the spectra).
- D's residual is a gain difference of about 0.0002 dB (the blocking diode left approximate): it sits at the harmonics of
  the signal, not between them, and is the same share of the output at every small level.
- The table is not symmetric around zero: its chords lie above `exp`, so below about 0.1 mV across the diodes the pair
  conducts 0.13 % differently in the two directions, a weak rectifier. That is the 0.08 dB, at 20 Hz where the response
  is already 32 dB down, in an impulse of 1e-5; on a 1 kHz sine the residual rises from -135 dB at -40 dBFS to -98 dB at
  -80 dBFS. A table read with |x| and mirrored would not have it (not built).
- Harmonics of 200 Hz and 1 kHz within 90 dB of the fundamental differ by at most 0.0007 dB (D), the others by less than
  0.00001 dB. So the distance to the circuit's solution ("Waveforms", "The pedal against the reference") is the reference
  solve's for every variant.
- Aliasing and noise between the harmonics peak at -21 dB for the reference and every variant (1 V into Gain and Treble 10, a
  10 kHz sine); point by point they are at most 0.18 dB above the reference's.
- Ten minutes of guitar (a 10 s loop): the residual is the same at the end as at the start, and every variant's own
  output repeats exactly, so nothing drifts.
- After signal, 60 s of silence: every output is below -240 dBFS at the end. On the way down the 32 bit output passes
  through subnormal numbers for a few hundred samples, the reference's too.

`float` is not part of this comparison: it was timed in a probe and dropped (`docs/roadmap.md`, "Circuit efficiency").

