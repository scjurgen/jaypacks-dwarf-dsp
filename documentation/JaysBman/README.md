# JaysBman

Sources and targets of the Jays Bman plugin, a simple Fender Bassman 5F6-A (tweed, 4x10) from
biquads, built from the blocks of Jays Twin. This folder holds, so far (Jays Bman step 1), the
numbers the DSP is checked against; the explore program, the charts and the cabinet fit follow
with step 2 and are described here when they exist.

## Tone stack values of the 5F6-A

The passive treble/mid/bass network of `jp::FenderToneStack` (`dsp/Filters/FenderToneStack.h`,
`ToneStackComponents`), values read from the annotated schematic of the amp (Rob Robinette,
checked against the model file `Bassman5F6A.js` of Yet Another Tonestack Calculator, YATSC, and
the AmpBooks page on the Bassman stack: R1 56k, C2 and C3 0.02 uF, RM 25k):

| Part | 5F6-A | `ToneStackComponents` | Pot, taper (YATSC model) |
|---|---|---|---|
| Treble pot | 250k | `r1` | RT, linear |
| Bass pot | 1M (wired as a variable resistor) | `r2` | RB, "10A" audio, 10 % at mid travel |
| Mid pot | 25k | `r3` | RM, linear |
| Slope resistor | 56k | `r4` | |
| Treble cap | 250 pF | `c1` | |
| Bass cap | 0.02 uF | `c2` | |
| Mid cap | 0.02 uF | `c3` | |

Differences against the Twin set (`c_toneStackTwinReverbAB763`: 250k, 250k, 10k, 100k, 250 pF,
0.1 uF, 0.047 uF): the bass pot is four times larger, the caps are smaller (the bass cap is
5 times smaller, so the stack passes more bass and shifts its action upwards), the mid pot
is 25k, not 10k, and its taper is linear, as is the treble pot's. `setControls()` of the block
applies the audio taper to all three pots: the pedal uses `setPotFractions()` with its own tapers
(step 3).

In the amp the stack is driven by a cathode follower (V2B, low source impedance, YATSC models
it as 1.3k) and followed by the phase inverter's coupling network (YATSC: 1M load). The block
assumes an ideal source and no load; how much that matters is measured in step 2.

Not on the schematic and not modelled: the amp has a bright channel (a bright cap across
the volume pot, 100 pF) and a presence control in the feedback loop; Jays Bman has neither
(plan: no bright port).

## Speaker

`p10r_8ohm.csv`: the sound pressure of the Jensen P10R (8 ohm, 10 inch alnico; fs 97 Hz, Qts 1.62,
94.2 dB at 1 W, 1 m) on an IEC baffle, 20 Hz to 20 kHz, 121 points, as published on the
Jensen product page. These are the numbers of the page's chart, not a trace, so unlike the Twin's
C12K curve there is no reading error to state. The 4x10 cabinet of the Bassman has four of
these in parallel (2 ohm load on the schematic's output transformer): the fit target is the shape
of one speaker; the level is set by the makeup gain.

The P10R was the Bassman's speaker from late 1954 until early 1960; the 5F6-A switched to
the P10Q (40 W, alnico, 8 or 16 ohm) in early 1960 (Wikipedia, Fender Bassman). The P10R was
chosen because Jensen publishes its curve as data (the P10Q sheet is a PDF chart that would
have to be traced) and because it is the speaker of the 59 Bassman reissue. A fit to the P10Q
curve would only change this CSV and the cabinet table.

The cabinet of the tweed Bassman is open back (Wikipedia, Fender Bassman; Robinette: "Fender
style open back cab" for the 5F6-A tone), so, as for the Twin, the baffle curve gets an assumed
open-back low cut in addition (to be fitted in step 2, with the same stated assumption that a
measurement of an amp or a modeller can replace).

## Cross-check numbers from YATSC

`yatsc_bassman_5f6a.csv`: the response of the YATSC model `Bassman5F6A.js` at 15 pot settings (the
three pots at the middle, each pot alone at 0, 0.1 and 1, and four corner combinations), 20 Hz to
20 kHz, 10 points per decade, in two models: "yatsc" as the tool has it (source 1.3k, load 1M) and
"ideal" (source 0.001 ohm, load 1e12 ohm), which is the circuit of `FenderToneStack.h`. The
numbers come from running the model's coefficient expressions in node (2026-12-02); the code is not
copied here, the repository states no licence. The pot proportions are those of the model's
`splitPotValue()` (bass = RB / 1M, mid = RM2 / RM, treble = RT2 / RT), not knob positions: the
YATSC tapers differ from ours, so knob positions would mix two things.

What the numbers show:

- **Closed form and YATSC agree.** The "ideal" model equals `toneStackAnalog()` of the block within
  0.001 dB at the six settings compared (all three pots at the middle, bass, mid and treble alone
  at 0.1, and the corners (1, 0, 1) and (0, 1, 0)), with the pot proportions mapped one to one (bass
  to `l`, mid to `m`, treble to `t`, no flip). Two independent derivations of the same circuit.
- **The source and the load matter.** The 1.3k source and the 1M load of the amp (YATSC) change
  the response by 0.3 to 3.4 dB against the ideal circuit, and by 1.4 dB rms with all pots at the
  middle: the loaded stack is lower everywhere, by 2.6 dB at 20 Hz, 1.3 dB at 300 Hz and 0.8 dB above
  5 kHz (so partly a level the makeup gain absorbs, partly a tilt of about 1.8 dB towards the low end),
  most with the treble pot turned up (3.4 dB at 20 Hz). Whether
  step 2 adds the two resistors to the closed form (new coefficients, checked against the nodal
  analysis) or accepts the difference and levels with the makeup gain is decided there with the
  numbers on the table; this is the one design question step 1 leaves.

## Possible future extension

A dry/driven blend (bass players keep the low end clean while the highs break up): not in the
plugin, noted at the author's request (2026-12-02) as a possible later addition.
