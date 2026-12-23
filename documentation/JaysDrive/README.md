# Jays Drive: the circuit's reference solution and the pedal against it

`reference.py` solves the whole schematic of the Klon Centaur in numpy, independently of any C++ code: the exact
small signal response in the frequency domain and the nonlinear waveforms by the trapezoidal rule at 768 kHz. It is
the yardstick for the blocks and the pedal of Jays Drive (`docs/plugins/jaysdrive.md`, plan in `docs/roadmap.md`), and
its test values are those of `tests/unit/Plugins/JaysDrivePedal_test.cpp`. `JaysDriveExplore.cpp` runs the pedal
itself (`plugins/jaysdrive/`) against it. Sources: `docs/references.md`. Numbers below are from the two programs'
summaries (`generated/summary.txt`, `generated/summary_pedal.txt`); regenerate with
`dev-scripts/dev-docs-plots.sh JaysDrive`.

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

Over Gain and Treble the pedal at 48 kHz is within 0.01 dB of the reference up to 1 kHz, 0.06 dB up to 4 kHz, 0.09 dB up
to 8 kHz and 0.39 dB up to 16 kHz (there at full Gain). The left panels are the pedal's gain, the circuit's divided by
2.1.

![Waveforms of the pedal and the reference](jd_pedal_waveforms.png)

A 1 kHz sine, taken after the pedal's latency of 35 samples: the difference to the reference is -53 dB (0.5 V at full
Gain, the hardest case) to -73 dB.

## Harmonics

![Odd harmonics over Gain at 200 Hz and 1 kHz](jd_harmonics.png)

The diodes are a symmetric pair, so only odd harmonics appear: the second is at least 166 dB under the fundamental. At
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

In this program 2x costs half as much as 4x and 1x a quarter. On the Dwarf the pedal takes 29 points of DSP load, and
took 17 as a 2x build (`tools/jp.py perf`, 2026-12-23; the current figure is on the plugin page).

## Level

![Peak output of a full scale sine, and output against input](jd_level.png)

With the default knobs a full scale sine peaks at -0.1 dBFS at most. Gain 0 with full Treble and Output takes it to
+14.3 dBFS, all knobs at maximum to +6.6 dBFS. An input of 30 times full scale at all maximum stays at 10.4 V, the
circuit's supply limit. The small signal gain at 1 kHz is 13.15 to 13.16 dB at 44.1, 48 and 96 kHz.
