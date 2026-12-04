# JaysBman

Sources, targets and charts of the DSP blocks of the Jays Bman plugin, a simple Fender Bassman
5F6-A (tweed, 4x10) built from the blocks of Jays Twin: the tone stack `jp::FenderToneStack`
(`dsp/Filters/FenderToneStack.h`, component set `c_toneStackBassman5F6A`), the cabinet
(`dsp/Filters/BassmanCabinet.h` on `dsp/Filters/BiquadCascade.h`) and the drive
`jp::AtanDrive` (`dsp/NonLinear/AtanDrive.h`); the compressor in front of the amp has its own folder,
`documentation/Compressor/`. The curves are the responses of the designed
digital sections at 48 kHz (the analog ones where the chart says so); the unit tests check them
against the running filters, the circuit and the YATSC model.

Regenerate the charts with `dev-scripts/dev-docs-plots.sh JaysBman` (program
`JaysBmanExplore.cpp`, data in `generated/`, rendering in `plots.sh`). The cabinet table comes
from `fit_cabinet.py` (target `p10r_8ohm.csv`), the loaded tone stack's coefficients from
`derive_tonestack.py` (needs sympy, which is not in the project's `.venv`).

## Signal flow of the plugin

```mermaid
flowchart LR
    input([in]) --> comp["compressor (documentation/Compressor)"] --> stack["tone stack (5F6-A TMB, 1.3k source, 1M load)"]
    stack --> drive["atan drive (gain knob)"] --> cabinet["cabinet (4x10 P10R, open back)"] --> level["level"] --> output([out])
```

The order is the amp's reduced to what is modelled: the tone stack follows the preamp, the
power amp is not modelled. There is no bright cap (the amp's bright channel has none in this
stack) and, as the drive test below shows, no highpass in front of the drive. A makeup gain
after the stack and the output trim are set when the pedal is built (step 3).

## Tone stack values of the 5F6-A

The passive treble/mid/bass network of `jp::FenderToneStack` (`ToneStackComponents`), values
read from the annotated schematic of the amp (Rob Robinette), checked against the model file
`Bassman5F6A.js` of Yet Another Tonestack Calculator (YATSC) and the AmpBooks page on the
Bassman stack (R1 56k, C2 and C3 0.02 uF, RM 25k):

| Part | 5F6-A | `ToneStackComponents` | Pot, taper |
|---|---|---|---|
| Treble pot | 250k | `r1` | linear |
| Bass pot | 1M (wired as a variable resistor) | `r2` | audio ("10A" in YATSC: 10 % at mid travel) |
| Mid pot | 25k | `r3` | linear |
| Slope resistor | 56k | `r4` | |
| Treble cap | 250 pF | `c1` | |
| Bass cap | 0.02 uF | `c2` | |
| Mid cap | 0.02 uF | `c3` | |
| Source | 1.3k (cathode follower V2B; the value of the YATSC model) | `rSource` | |
| Load | 1M (grid leak of the phase inverter) | `rLoad` | |

Differences against the Twin set (250k, 250k, 10k, 100k, 250 pF, 0.1 uF, 0.047 uF): the bass
pot is four times larger, the bass cap five times smaller (the stack passes more bass), the mid
pot is 25k and linear, like the treble pot. `setControls()` of the block applies the audio
taper to all three pots; the pedal uses `setPotFractions()` with the audio taper for the bass
pot and the knob travel itself for mid and treble. The charts below do the same. The "10A"
taper of YATSC (piecewise linear with dead zones) is not reproduced: the audio taper of the
block has the same 10 % at mid travel and is the one the Twin uses.

![Tone stack response per knob](jb_tonestack.png)

With all three knobs at 5 the response is -8.2 dB at 40 Hz, -6.6 dB at 100 Hz, -13.0 dB at
700 Hz and -6.6 dB at 4 kHz (maximum -5.1 dB at 19.9 kHz): the stack loses 5 to 13 dB where the
Twin's loses 15 to 25 dB, and the scoop is a shallow dip at 700 Hz. Bass 0 to 10 lifts 40 Hz by
14.4 dB (from -17.1 to -2.7 dB), mid 0 to 10 fills 800 Hz by 11.6 dB, treble 0 to 10 lifts 4 kHz
by 11.5 dB. The controls interact, as on the amp: the mid dip moves with the treble knob.

## Source and load of the amp

![With and without the amp's source and load](jb_loading.png)

The Twin's stack is driven by an ideal source and unloaded. For the Bassman the source (1.3k)
and the load (1M) lower the response by 1.9 dB at 20 Hz, 1.3 dB at 300 Hz and 0.8 dB at 5 kHz with
the knobs at 5 (2.7, 2.2 and 0.7 dB with the treble at 10): partly a level that the makeup gain
absorbs, partly a tilt of about 1 dB towards the low end. The block therefore models them: `toneStackAnalogLoaded()` is a closed form with
`rSource` and `rLoad`, derived symbolically by `derive_tonestack.py` from the node equations of
the circuit (the header of the script lists them) and printed as C++. Its coefficients are
polynomials in the resistances without a division by a pot part, so a pot at its end stop is
exact. `toneStackAnalog()` takes Yeh and Smith's closed form when `rSource` is 0 and `rLoad`
infinite (the Twin, unchanged, bit for bit) and the derived one otherwise.

Checks (`tests/unit/Filters/FenderToneStack_test.cpp`): the derived form equals a nodal analysis
of the loaded circuit within 2e-6 dB (random pots and every pot at its end stops; the nodal
solver replaces a zero resistance by 1 mOhm, which accounts for that figure), and with no
source and no load equals Yeh and Smith's within 1e-14 dB.

## Cross-check against YATSC

![Closed form and the YATSC model](jb_yatsc.png)

`yatsc_bassman_5f6a.csv`: the response of the YATSC model `Bassman5F6A.js` at 15 pot settings
(the three pots at the middle, each pot alone at 0, 0.1 and 1, and four corner combinations), 20
Hz to 20 kHz, 10 points per decade, in two models: "yatsc" as the tool has it (source 1.3k, load
1M) and "ideal" (source 0.001 ohm, load 1e12 ohm). The numbers come from running the model's
coefficient expressions in node (2026-12-02); the code is not copied here, the repository states
no licence. The pot proportions are those of the model's `splitPotValue()` (bass = RB / 1M, mid =
RM2 / RM, treble = RT2 / RT; they map to l, m, t of `toneStackAnalog()` with no flip), not knob
positions: the YATSC tapers differ from ours, so knob positions would mix two things.

The closed form (with `c_toneStackBassman5F6A`, and with source and load removed) equals the model
within 0.0009 dB at all 30 rows x 31 frequencies (the CSV has three decimals): two independent
derivations of the same circuit, the model's from the TSC expressions and ours from the node
equations. The unit test `BassmanEqualsTheYatscModel` reads the CSV.

## Cabinet

![Jensen P10R curve and the biquad chain](jb_cabinet.png)

Target: the Jensen P10R 8 ohm curve of Jensen's product page (IEC baffle, 1 W, 1 m; the
speaker of the Bassman from 1954 to early 1960), `p10r_8ohm.csv`: 121 points, 12 per octave,
the numbers of the page's chart (not a trace, so no reading error). Jensen's sheet for the P10Q,
the 5F6-A's speaker from early 1960, is a chart image only; a fit to it would change only the
CSV and the table.

Fit: `fit_cabinet.py` (the method of Jays Twin's former C12K fit, with the bounds of the P10R)
fits seven cookbook sections by least squares in dB (30 Hz to 8 kHz, points above 6 kHz weighted
0.3): two highpasses (resonance at 105 Hz and the steeper fall of the finite baffle), a cut at
405 Hz, a broad presence peak at 2.7 kHz, a cut at 10 kHz and two lowpasses. Result: 1.15 dB rms,
at most 4.5 dB off up to 6 kHz, level 95.4 dB SPL. The 4.5 dB is the measured curve's own
structure: a 10 dB step between 1.8 kHz and 2 kHz that seven smooth sections cannot follow
(the C12K curve that Jays Twin used up to 0.3.0 has no such step and fitted to 0.68 dB rms). The fit is below the curve
under 30 Hz (outside the fit) and from 10 kHz up (6 to 9 dB at 10 to 14 kHz, 21 to 38 dB at 16 to 20
kHz): the chain falls faster than the speaker, as the C12K fit did, and no section has a resonance
there. Three sections sit on their bounds (the lower highpass at Q 0.5, a lowpass at Q 2, the
cut at 10 kHz).

The open back is an assumption, the one Jays Twin made up to 0.3.0: a first-order highpass at
80 Hz (-5.3 dB at 100 Hz for the Twin's C12K cabinet; here the speaker's own resonance is at 105 Hz, so the whole
cabinet is +1.4 dB at 100 Hz and -28.2 dB at 40 Hz). The tweed Bassman cabinet is open back
(Wikipedia, Fender Bassman; Robinette: "a Fender style open back cab and speaker" for the 5F6-A
tone). A baffle has no rear wave; an open-back cabinet loses low end where the rear wave reaches
the front in antiphase. For a bass the assumption matters more than for the Twin: it decides how
much of the low E (41 Hz) and the low B of a five-string (31 Hz) the cabinet passes. A
measurement of an amp (or a modeller) can replace the target curve and this stage later, with
only the CSV and the table changing. The curve is the speaker on axis, not a miked cabinet; four
speakers are taken as one.

## Drive

![Third harmonic of a 40 Hz note, with a highpass in front of the drive](jb_drive.png)

y = atan(d x) / atan(d) as in Jays Twin (`documentation/JaysTwin/README.md`). The plan had a
highpass in front of the drive "to keep sub-bass out of the shaper". The chart tests that: a
40 Hz note (amplitude 0.1, d = 10, the third harmonic read by a DFT over whole cycles) through a
first-order highpass at 0, 20, 40, 80 and 160 Hz in front of the atan.

| Highpass | Fundamental re no highpass | Third harmonic re fundamental |
|---|---|---|
| none | 0 dB | -24.9 dB |
| 20 Hz | -0.7 dB | -26.3 dB (1.4 dB lower) |
| 40 Hz | -2.3 dB | -29.5 dB (4.6 dB lower) |
| 80 Hz | -5.8 dB | -36.4 dB (11.5 dB lower) |
| 160 Hz | -10.8 dB | -46.4 dB (21.6 dB lower) |

A highpass at or below the lowest note changes the distortion by a dB or two, and the
stack already blocks DC (its numerator has a zero at s = 0), so nothing needs protecting. Above
40 Hz the highpass is a voicing choice (it thins the bass and tightens the distortion at a fixed
ratio: the third harmonic falls twice as fast in dB as the fundamental, as the cubic term of
the atan says). The pedal has no highpass in front of the drive.

## The linear chain

![Tone stack, cabinet and both at the default settings](jb_chain.png)

For small signals (below the drive's knee) the plugin is tone stack x cabinet. With the knobs
at 5 the result has the Bassman character with the P10R: a hump at 120 Hz where the speaker's
resonance meets the stack's bass, a shallow scoop around 500 to 700 Hz, the broad presence region
from 2 to 5 kHz (+10 dB in the cabinet at 2.7 kHz) and a fall of 18 dB from 6 to 10 kHz. The
cabinet at 1 kHz is +1.1 dB; the level staging comes with the pedal.

## The Reggae preset

![Tone stack x cabinet at the Reggae settings against the defaults](jb_reggae.png)

The Reggae preset sets bass 10, mid 0 and treble 0 (and the compressor on, which is not in this
chart). For small signals, against the defaults (all at 5), the tone stack and the cabinet give
+6.3 dB at 41 Hz, +4.0 dB at 98 Hz, +2.1 dB at 250 Hz, -4.2 dB at 1 kHz and -17.3 dB at 3 kHz:
the mids and the treble are gone and the low end is up, around the speaker's resonance at 105 Hz.
The preset's level is chosen on the chord of the host test (-0.15 dB against the defaults).

## Possible future extension

A dry/driven blend (bass players keep the low end clean while the highs break up): not in the
plugin, noted at the author's request (2026-12-02) as a possible later addition.
