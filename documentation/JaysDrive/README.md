# Jays Drive: reference solution of the circuit

`reference.py` solves the whole schematic of the Klon Centaur in numpy, independently of any C++ code: the exact
small signal response in the frequency domain and the nonlinear waveforms by the trapezoidal rule at 768 kHz. It is
the yardstick for the blocks and the pedal of Jays Drive (`docs/plugins/jaysdrive.md`, plan in `docs/roadmap.md`), and
its test values are those of `tests/unit/Plugins/JaysDrivePedal_test.cpp`. Sources: `docs/references.md`.
Numbers below are from the program's summary (`generated/summary.txt`); regenerate with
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
