# JaysTwin

Charts of the DSP blocks of the Jays Twin plugin, a Fender Twin Reverb (AB763, vibrato
channel): the tone stack `jp::FenderToneStack` (`dsp/Filters/FenderToneStack.h`), the bright
cap `jp::VolumeBright` (`dsp/Filters/VolumeBright.h`), the cabinet
(`dsp/Filters/TwinCabinet.h` on `dsp/Filters/BiquadCascade.h`) and the tube stages
`jp::TriodeStage` and `jp::PushPullPowerStage` (`dsp/NonLinear/`, verified on their own in
AbacDsp `documentation/NonLinear/TubeStages/`) and the spring tank `jp::SpringReverb`
(`dsp/Reverbs/SpringReverb.h`, verified in AbacDsp `documentation/Reverbs/Spring/`), put
together in `plugins/jaystwin/JaysTwinPedal.h`. Filter curves are the responses of the designed digital
sections at 48 kHz; the unit tests check them against the running filters, the circuit and
the measured cabinet targets. The charts of the stages compare with the previous pedal (0.1.1), which had
one atan drive (`jp::AtanDrive`, `dsp/NonLinear/AtanDrive.h`) after a tone stack with 14.2 dB
makeup; `JaysTwinExplore.cpp` rebuilds that chain for the comparison.

Regenerate with `dev-scripts/dev-docs-plots.sh JaysTwin` (program `JaysTwinExplore.cpp`,
data in `generated/`, rendering in `plots.sh`). The cabinet tables come from
`fit_cabinet.py`, their targets `fm3_jensen.csv` and `fm3_bludotone.csv` from `fm3_target.py`
(both below; `fm3_target.py` needs the local recordings and is not part of `plots.sh`). `twin_stages.py`
analyses the amp's gain stages for the overdrive (section "Overdrive: what the amp does"). The last section,
"The split", covers Jays TwinPreamp, Jays SpringTank and Jays TwinCab (`TwinSplitExplore.cpp`, `split_tanks.py`).

## Signal flow of the plugin

```mermaid
flowchart TD
    input([in, 1 V per full scale]) --> v2a["V2A 12AX7"] --> stack["tone stack (AB763 TMB)"]
    stack --> bright["volume + bright (1M pot, 120 pF)"] --> v2b["V2B 12AX7"] --> v4b["dry mix, V4B 12AX7"]
    v2b --> reverb["spring reverb"] --> v4b
    v4b --> pi["channel mix, 1 nF (141 Hz)"] --> power["phase inverter + 4 x 6L6GC, feedback"]
    power --> cabinet["cabinet (2x12, Jensen or Bludotone)"] --> level["output trim, level"] --> output([out])
```

The spring reverb box, from V2B to V4B:

```mermaid
flowchart TD
    v2b([from V2B]) --> dwell["dwell, 500 pF"] --> driver["V3 12AT7 driver, 25k:8 transformer"]
    driver --> diffuser["input diffuser"] --> tank["spring tank"]
    kick["kick (TankKick)"] --> tank
    tank --> recovery["V4A 12AX7 recovery"] --> pot["3 nF, Reverb pot, 470k"] --> v4b([to V4B])
```

The order and the component values are the amp's (section "Overdrive: what the amp does"). The
signals are volts from the input to the output transformer's secondary: full scale at the input
is 1 V at the guitar jack, a fixed trim per cabinet (`c_outputDb`, -42.3 dB with the Jensen,
-43.0 dB with the Bludotone) brings the secondary back so that the defaults are as loud as the
input with either cabinet (a chord peaking at -12 dBFS, RMS). V2A drives the
tone stack as a Thevenin source (its plate on the 100k load line, the stack with V2A's output
resistance, 31.7k, as source and the 1M pot as load), so the stack keeps its real loss and there
is no makeup gain. The gain knob is the volume pot from the amp's 1.5 (Gain 0, -49 dB) to 10 with
the pot's audio taper, then up to 1.5 times more from 10 to 11; it steers the bright cap with the
pot's position. V2B sits on the pot's wiper without a coupling cap (the source resistance is the
wiper's at volume 7, 200k; no bias shift), V4B gets the 3.3M dry path into 220k || 470k through
22 nF, summed with the reverb return (section "Spring reverb"), the channel mix halves the signal and the 1 nF into the phase inverter's 1M
makes a 141 Hz highpass. Antialiasing: the stages' first-order ADAA, no oversampling.

## Tone stack

![Tone stack response per knob](jt_tonestack.png)

The passive treble/mid/bass network with the AB763 Twin values (treble 250k and 250 pF, bass
250k and 0.1 uF, mid 10k and 0.047 uF, slope 100k; all log pots, modelled as an audio taper
with 10 % at mid travel). The coefficients are Yeh and Smith's closed form, checked against
a nodal analysis of the circuit (`tests/unit/Filters/FenderToneStack_test.cpp`, 1.6e-12 dB).
The digital filter is a first-order section and a biquad; at the warped frequency
fs / pi tan(pi f / fs) it equals the analog stack within 6e-4 dB at 48 kHz, and the warp
itself stays below 0.28 dB up to 5 kHz.

What the charts show is the Fender character: the controls interact, nothing is flat, and the
middle always sits lowest. With all three at 5 the response is -14.7 dB at 80 Hz, -25.0 dB at
500 Hz and -20.6 dB at 4 kHz; the dip moves from about 300 Hz (treble 10) to about 2 kHz
(treble 2.5) with the treble knob, because the treble pot is also part of the path for the
middle. Bass 0 to 10 lifts 80 Hz by 14.5 dB, treble 0 to 10 lifts 3 kHz by 31 dB, mid 0 to 10
fills 500 Hz by 7.7 dB. The stack loses 15 to 30 dB; in the pedal that loss stays (the stages
are in volts) and the gain of V2A and the later stages makes up for it, as on the amp. The charts
here are the unloaded stack; the pedal's has V2A as source and the 1M pot as load (chain chart
below).

## Bright

![Bright lift per volume position](jt_bright.png)

The 120 pF cap across the upper part of the 1M volume pot, driven by the tone stack's output
impedance (about 25k with the knobs at 5, taken as fixed): a first-order shelf with its zero
at 1 / (2 pi Ru C), 1.3 kHz at low volume, and a high-frequency limit of
(Rs + R) / (Rs + Rl). Up to volume 4 the curves nearly coincide below 4 kHz (lift 7.4 to
7.9 dB at 3 kHz), then the lift shrinks: 6.2 dB at volume 6, 3.3 dB at 8, none at 10. This is why the
bright switch of a Fender is loud and harsh at low volume and does nothing when the amp is
turned up. The digital shelf follows the circuit within 0.18 dB up to 4 kHz (the pole lies
near or above Nyquist, where the bilinear warp is largest).

## Cabinet

![The two cabinets: 1/6-octave targets and the biquad chains](jt_cabinet.png)

Two cabinets, one chain: eight biquads (HighPass, HighPass, four Peak, LowPass, LowPass) in
`dsp/Filters/TwinCabinet.h`, the same sections for both, only the parameters differ. The setting
Cabinet exchanges the coefficients and clears the chain's state: a click when switching, accepted,
as nobody switches the cabinet within a song (the author, 2026-12-04). Both are fitted to
measurements of cabinet simulations of a Fractal Audio FM3, recorded with `documentation/Recorder`
(a log sweep from the Dwarf through the FM3 with only its cab block, a mixer and a UMC202HD; that
chain is flat within 0.53 dB from 30 Hz to 12 kHz):

- Jensen (default): a Fender Twin Reverb 2x12, the FM3's "2x12 DOUBLE VERB" cabs MIX (factory
  slots 091, "'68 Fender Twin Reverb with two 12\" Jensen speakers", and 123), R121 and M160.
- Bludotone: a Bludotone open "Oval Back" 2x12 "with a pair of special Bludotone-designed
  KTS-style Austin Speaker Works speakers" (Cab Pack 17), the FM3's "2x12 Bludo ASW 57" A, B,
  B Off-axis and D. It was picked as a stand-in for a Twin with Celestion Bludotones, as
  recommended online; the Fractal wiki's cab list shows it is not one, so the setting carries
  the cabinet's name.

Descriptions as in the Fractal wiki's cab list (`docs/references.md`).

![The recordings of each cabinet, their power average and the target](jt_fm3_targets.png)

Target (`fm3_target.py`): per recording the level of both inputs, normalised to its mean power
from 200 Hz to 2 kHz; per cabinet the power average of its four recordings (mic types and
positions), smoothed to 1/6 octave (mean power within +-1/12 octave) at 57 points
1000 * 2^(k/6) Hz from 25 Hz to 16 kHz, 0 dB at the mean power from 500 Hz to 2 kHz. Below 1 kHz
the cabinet sets the curve, above it the microphone: the recordings of one cabinet differ by up
to 15 dB above 2 kHz (rms against the target 0.8 to 4.2 dB from 35 Hz to 8 kHz). Only the
smoothed magnitude targets, the scripts and the biquad tables are in the repository; the
recordings and the IRs are not (they stay in the Recorder's gitignored `generated/`). The
author's rule for data derived from the FM3's cabs: a few biquads on a smoothed magnitude curve,
no phase, nothing that could reproduce an IR. The targets can be remade only with the
recordings; the script documents how.

Fit (`fit_cabinet.py`): least squares in dB on the target interpolated to 1/24 octave, 35 Hz to
16 kHz, the points above 8 kHz weighted 0.3; each section bounded to its role (peaks within
+-15 dB, lowpasses from 3 kHz with Q at most 2, the level within 4 dB), no subsonic boost (at
most -10 dB at 20 Hz and below), several start sets per cabinet. The C++ chain against its target
(summary): Jensen 0.94 dB rms from 35 Hz to 8 kHz (worst 4.75 dB at 7.1 kHz, where the target is
jagged), 1.62 dB rms to 16 kHz; Bludotone 1.07 dB rms (worst 4.37 dB at 1.4 kHz, a narrow dip
the chain does not follow), 1.12 dB rms to 16 kHz (unit test `EachTableFitsItsTarget`). Wider
bounds fitted the Jensen better only above 12 kHz (1.27 dB rms to 16 kHz), with sections working
against each other: a +17.6 dB peak at 4.8 kHz against a lowpass at 2.1 kHz and a Q 3 resonance
near 18 kHz. Fitting only up to 8 kHz lost the Bludotone's shelf at 8 to 10 kHz (-30 instead of
-17 dB at 10 kHz). Eight sections were chosen from fits with 6, 7 and 8 (Bludotone 1.78, 1.36 and
1.08 dB rms; with 7 it keeps either the notch at 115 Hz or the peak at 790 Hz); the Jensen changes
little from 6 to 8. Four parameters sit on a bound: the Jensen's first lowpass at 3 kHz and the
second's Q at 0.5, its level at -4 dB, the Bludotone's notch at -15 dB.

What the cabinets do (the chain at 20 Hz, 40 Hz, 100 Hz, 1 kHz, 4 kHz, 10 kHz and 16 kHz):

| Cabinet | 20 Hz | 40 Hz | 100 Hz | 1 kHz | 4 kHz | 10 kHz | 16 kHz |
|---|---|---|---|---|---|---|---|
| Jensen | -16.1 | -1.0 | +4.6 | +0.1 | -1.0 | -25.6 | -46.7 |
| Bludotone | -41.2 | -18.7 | -4.0 | -0.4 | -0.1 | -17.1 | -41.0 |

The Jensen goes deep (a hump at 83 Hz, a plateau up to 500 Hz), dips at 1.6 kHz, has its presence
near 2.5 to 3.5 kHz and falls softly above 4 kHz. The Bludotone loses the bass below 150 Hz (a
notch at 115 Hz under a hump at 155 Hz), has a peak at 790 Hz, stays open up to 5 kHz, dips at
6.8 kHz and keeps a shelf about 16 dB down at 8 to 10 kHz. The previous cabinet (the Jensen C12K
datasheet curve on a baffle with an assumed 80 Hz open back, up to 0.3.0) had far less low end
below 80 Hz, a dip at 410 Hz that none of the recordings shows, and more presence from 1 to 8 kHz.

## The linear chain

![Tone stack, cabinet and both at the default settings](jt_chain.png)

For small signals every stage is linear and the pedal is the product of the stage gains at rest
(V2A, V2B, V4B, the power section with its feedback: 88.8 dB together with the channel mix and the
phase inverter's grid divider), the volume (-27.3 dB at gain 3), the loaded tone stack, the bright
cap, the 141 Hz highpass, the cabinet and the output trim (unit test
`SmallSignalsFollowTheLinearChain`, within 0.1 dB at 250 Hz and 1 kHz; the same with the Bludotone,
`CabinetSwitchExchangesTheChainAndStaysFinite`). With the knobs at 5 and the Jensen the result has
the Fender shape: a low hump at 89 Hz (+1.5 dB), flat to 400 Hz, the scoop from 700 Hz to 1.7 kHz
(-14.2 dB at 1.6 kHz, where the tone stack's scoop meets the cabinet's dip), the presence at
2.9 kHz (-4.2 dB), and a steep fall above 4 kHz. The bright cap at gain 3 lifts 1 kHz by 1.8 dB
and 4 kHz to +3.1 dB, where the cabinet still passes it.

The ADAA of the stages costs treble: for small signals its average over one sample is the
two-tap mean (1 + z^-1) / 2, cos(pi f / fs) in magnitude per stage. The three triodes give -1.42 dB
at 5 kHz; measured through the pedal it is -1.62 dB (3.4 two-tap means, the power stage's inside
its feedback loop counts less than one; unit test `AntialiasingCostsTrebleLikeThreeToFourTwoTapMeans`),
-0.34 dB at 2.3 kHz, about -7 dB at 10 kHz, where the cabinet has already fallen by 25 dB.

## Tube stages in the pedal

The charts of this section and of the linear chain run the dry amp (Reverb 0).

![THD per stage against Gain, and at the output transformer for three input levels](jt_harmonics.png)

A 440 Hz tone through copies of the pedal's stages, THD after 0.5 s of settling (bias shift
included). At 250 mV (a chord or a firm note peaking at -12 dBFS, left) the power section is the
first to distort, as the analysis below predicts: 2.1 % at Gain 3, 5.2 % at 5, past 10 % from
5.5, 18.9 % at 7, 36 % at 10. V4B reaches 1.8 % at 7 and 7.2 % at 10, V2B 1.0 % at 7 and 3.4 %
at 10. V2A distorts with the guitar alone: 0.96 % at 250 mV, the same for every Gain (it has the
plate on its unloaded 100k load line, the tone stack loading the Thevenin source behind it: an
approximation that puts its 1 % point at about 260 mV, where the static analysis below, on the
50k load line of plate resistor and stack, has 156 mV). The power curve has a dip at Gain 4.5: where the grids just reach grid current the
clipping and the crossover distortion of the class AB pair partly cancel. Right: the power section
at 62.5 mV reaches 10 % from Gain 9, at 250 mV from 5.5, at 1 V from 3.

![Level after a loud burst](jt_burst.png)

A quiet 1 kHz probe (10 mV), 200 ms of 800 mV at 110 Hz, the probe again, its level in 10 ms
windows against the level before. The burst drives grid current into the power grids, which
charges their 0.1 uF coupling caps; afterwards the tubes are biased colder and the probe falls
through the crossover gap: lowest about 20 ms after the burst, 10 to 15 dB down (Gain 3 to 7),
-2.0 to -3.4 dB after 50 ms, -0.2 to -0.3 dB after 100 ms, back after 200 ms with the 22 ms of the
220k grid leaks (unit test `ALoudBurstLeavesTheProbeQuieterForAWhile`). The first 20 ms are
uneven: the windows still hold the end of the burst, which the Jensen cabinet's low end lets ring. The previous pedal has no memory: its probe is back as soon as
the burst has left the window.

![Output level against Gain](jt_levels.png)

The chord of the host test (six open strings, peaking at -12 dBFS) and a 1 kHz tone at 100 uV,
in dB against the input. Small signals follow the volume pot: -30 dB at Gain 0, 0 dB at about 5,
+19 dB at 10, +3.5 dB more at 11; the chord rises with it until the power section saturates and
then hardly gets louder (+8.6 dB at 5, +11.3 dB at 7, +13.7 dB at 10, +14.0 dB at 11), as an
amp does. The previous pedal had a range of 21 dB for the chord, now it is 36 dB, mostly at low
Gain: Gain 0 to 2 are quiet, as the amp at 1.5 to 3. Level and the presets (re-levelled to equal
loudness) take this up.

![Intermodulation of a fifth](jt_imd.png)

A fifth (220 and 330 Hz, together 250 mV peak) through the pedal, components on the 110 Hz grid
in dB against the louder note: the harmonics of the notes (multiples of 220 or 330 Hz) and the
products between them (110, 550, 770 Hz...). At Gain 5 the harmonics sum to -20.4 dB and the
products to -21.8 dB (previous pedal: -27.0 and -23.8 dB); at 7 -12.7 and -12.1 dB (previous
-20.2 and -15.5 dB), both through the Jensen cabinet. The tube stages distort a chord more at the same Gain, with more products
from 1 to 4 kHz, where the previous pedal's atan fell off quickly.

### How the power stage is solved

The feedback ties the inverter's grid to the output of the same sample: `jp::PushPullPowerStage` solves
d = u - beta out(d) for the grid difference d in every sample, by Newton's method from the last sample's d, kept
inside a bracket (bisection where a step would leave it), down to a residual of 1e-10 V. A step costs one evaluation
of the loop: the slope comes from the same table lookups (the line between two points of the inverter's plate swing
tables, and for the antialiased power curve (f(x1) - mean) / (x1 - x0), the derivative of the mean over [x0, x1]),
the antiderivative at the previous sample is kept from the last solve, and the step that converged is not evaluated
again. This is arithmetic only: recorded outputs of the first port, which took the slope from a second evaluation,
still hold within 2e-5 V (`tests/unit/NonLinear/PushPullPowerStage_test.cpp`).


## Spring reverb

The send and the return are the AB763's (Robinette's layout, values in `docs/references.md`).
V2B's plate feeds, besides the dry path, the 22 nF and the 500 pF reverb filter in series into
the driver V3's 1M grid leak, a highpass near 315 Hz. V3 is a 12AT7 with both halves in parallel,
2.2k cathode with 25 uF, its plates on the primary of the reverb transformer 125A20B (25k:8 ohm)
from the "B" node (458 V); the model runs one half with the shared cathode and twice the 25k as
its load, small-signal gain 28.1 dB, with grid current and the bias shift of a `TriodeStage`. The
primary's DC resistance is not published (it would shift the bias by a few volts) and is left out,
as are the transformer's core saturation (a citable model exists, Jiles-Atherton, but no core data
of the 125A20B) and the drive coil's inductance. The secondary volts (turns ratio 1 / 55.9) go through
the input diffuser (below) into the tank, `jp::SpringReverb` with one of the spring types below; its output goes into the
recovery V4A, a 12AX7 on the tank's 2250 ohm coil with 220k across it (33.3 dB), whose plate drives
the 100k linear Reverb pot through 3 nF (a highpass at 401 Hz). The wiper reaches V4B's grid node
through 470k; with the dry source through 3.3M (plus V2B's 32.2k) and 220k to ground, the node is
V4B's dry source plus 3.3322M / 470k = 7.09 times the wiper, which is how the pedal sums them (the
wiper's own resistance, at most 25k against 470k, is neglected). Reverb 0 grounds the wiper: the
pedal is then bit-exact the dry amp (unit test `ReverbZeroIsExactlyTheDryAmp`).

No tank datasheet gives an efficiency (output volts per drive), so `c_tankGain`, the tank's output
per volt on the secondary, is the one free number. A first calibration (-33.7 dB) made Reverb 10 as
loud as the dry amp for the clean chord; on the Dwarf that was much too strong, and the author found
Reverb 0.3 of it right for Reverb 2 (2026-12-03). The gain is therefore 0.3 / 2 of it, -50.2 dB:
Reverb 10 is 16.0 dB below the dry amp (gain 3, peak -12 dBFS, Jensen cabinet, measured as the
output at Reverb 10 minus the dry output, once the tank is filled; unit test
`WetAtReverbTenIsSixteenAndAHalfDbBelowTheDry`; 16.4 dB with the C12K cabinet of 0.3.0, where
the gain was set), the default Reverb 2 about 30 dB below. The pot stays linear: Robinette's layout marks it "100K Lin"
(the other pots "Log"), and his remark that the 470k can be lowered "if you need more wet signal in
the mix when the reverb control is maxed out" fits a reverb that stays below the dry signal.

Input diffuser: every echo of the tank comes back after a round trip of a spring (56 and 60 ms);
on short damped notes (a muted pick) the clean onset of each one was heard as a fast repeat. Four
Schroeder allpasses in front of the tank, with the values of Dattorro's input diffuser (JAES 1997,
figure 1: 142, 107, 379 and 277 samples at 29761 Hz, gains 0.75, 0.75, 0.625, 0.625), lengths doubled
by the author's choice (9.5, 7.2, 25.5 and 18.6 ms; 458, 345, 1223 and 894 samples at 48 kHz),
spread each onset over about 61 ms. They are not part of the circuit: a real tank's transducers and
springs smear the onset in a way no paper gives numbers for, so this is a model choice by
listening. The measure is the periodicity of the tail's envelope: the log envelope in 2 ms windows
from 0.15 to 1.2 s, its straight decay removed, autocorrelated at lags of 40 to 80 ms (0 no repeat,
1 the same envelope every round trip). For a note falling with 10 ms the tank alone gives 0.73
without and 0.19 with the diffuser, for 30 ms 0.54 and 0.19, for 80 ms 0.59 and 0.25; the whole
pedal's wet tail (Reverb 10, gain 3) 0.07, 0.07 and 0.25 (unit test
`ShortDampedNotesHaveNoFastRepeat`: below 0.3 for 10 and 30 ms, where the pedal without
the diffuser gave 0.60 and 0.46). Dattorro's lengths without the doubling gave 0.08 for a click but
left the repeat of a longer note (0.61); the doubled ones work on both.

Kick (setting Kick, a momentary switch for a footswitch): a kicked or pushed combo moves the tank's
frame and transducers while the springs lag behind, and the springs crash; R. Elliott notes that a
tank needs protection against vibration and that a bump which lets the transducer magnets touch
their pole pieces makes "lots of unpleasant noise". No source gives the signal, so
`jp::TankKick` (`dsp/Generators/TankKick.h`) is a choice by listening: per press a main bump
(strength 0.6 to 1, random sign), 0 to 2 rattles 20 to 60 ms after it (0.15 to 0.35 of it), and the
cabinet rocking back once 0.3 to 0.6 s later (0.2 to 0.4 of it, opposite sign), each a half-sine of
3 to 8 ms, drawn from the seeded `jp::Random`. The pulses are added at the tank's input after the
diffuser (the springs are pushed by the frame, not through the drive coil), so the crash takes the
wet path: Reverb 0 silences it, as on the amp. A full jolt is 10 times the driver's largest swing
(-361 V on the primary): the author found the first level, the driver's swing itself, far too weak
on the Dwarf, as the mechanical push is much stronger than the drive (2026-12-03). Measured with the
first five kicks of the default seed on silence: Reverb 2 peaks at -15.2, -17.8, -17.0, -12.5 and
-20.3 dBFS, Reverb 10 at -5.5, -4.7, -4.5, -5.1 and -6.4 dBFS (Jensen cabinet; with the C12K
cabinet of 0.3.0 they spread from -1.8 to -24.1 dBFS); over a fading strum at Reverb 2 the kick
stood 14 dB above the playing (C12K). At 30 times the recovery tube and V4B clip and the kicks lose
their differences (Reverb 10 all within -3 to +1 dBFS), at 100 times everything clips.

The port is an LV2 trigger: mod-host sets it to 1 for a press and returns it to 0 right after the
plugin's run (mod-host `src/effects.c`, see `docs/references.md`). A press that lands while the
pedal runs would be reset before the next run reads it: on the Dwarf, with Jays Twin at about half
of each period, half the kicks were lost. The adapter therefore reads trigger ports again at the end
of `run()` (`lv2/Lv2Adapter.h`); since then 12 of 12 presses kick on the Dwarf.

Spring types (setting Spring): the only spring with published parameters is one spring of a Leem
Pro KA-1210 (Gamper et al., table 1, manual column: round trip 56 ms, fC 4300 Hz, 100 sections at
0.62). The papers' weak wide-band series (200 sections, mixed at -30 dB) is left out: with it the
pedal could not keep up on the Dwarf (36 to 62 xruns in 6 s; without it 46 points, the author
decided on 2026-12-03 to drop it). "Two springs" (default; the Twin's
4AB3C1B is a long two-spring tank) adds a second 7 % longer with fC 5 % lower, "Three springs" a
third 7 % shorter with fC 5 % higher, "One spring" is the KA-1210 spring alone; the springs are
coupled by 0.1 rad. The spread is the one chosen in AbacDsp `documentation/Reverbs/Spring/`, not
measured. Decay is the T60 at low frequencies, 1.2 to 4 s (the decay codes of the tank makers,
short 1.2 to 2.0 s to long 2.75 to 4.0 s), default 3.4 s, the middle of the long code; fC rings
longer, as in the papers (AbacDsp part 2). Dwell is a gain before the driver, -24 to +12 dB, 0 dB
being the amp, which has no dwell control.

![Reverb against the dry amp, the tail, the input diffuser and the kick](jt_reverb.png)

Top left: the chord at peak levels from -42 to 0 dBFS, the output at Reverb 10 minus the dry
output, against the dry output. At gain 3 and dwell 0 the wet stays at -16.0 dB up to -12 dBFS
(-15.9 dB) and rises to -14.9 dB at 0 dBFS, where the dry path compresses first. With 12 dB of dwell
it is -4.0 dB at -42 dBFS, -3.6 dB at -12 dBFS and -5.1 dB at 0 dBFS: at gain 3 the driver only
starts to clip at the top. At gain 7 the difference rises to -13.9 dB at -12 dBFS, where the power
section compresses the dry signal more than the quiet wet one, and is back at -16.0 dB at 0 dBFS,
where the wet path clips too. Driving the driver into clipping takes dwell and a loud signal: at
gain 7, chord at -12 dBFS, +12 dB of dwell gives 7.0 dB more reverb (unit test
`DwellDrivesTheDriverIntoClipping`). Top right: the output after 1 s
of the chord at gain 3, Reverb 10, in 20 ms windows: the tail falls in straight lines; the fall from
1.5 to 2.5 s gives a T60 of 1.20 s, 1.93 s and 3.23 s for Decay 1.2, 2 and 3.4 s (unit test
`TailDecaysAtTheDecaySetting`: within 15 %). Middle left: the tank alone (two springs, Decay 3.4 s) after
a note falling with 10 ms, envelope in 2 ms windows: without the diffuser an echo every 57 ms,
15 to 20 dB above the dips at first; with it the same level without the repeat. Middle right: the
pulses of the first kick of the default seed (main bump -0.68, a rattle at 33 ms, the rock back at
0.42 s). Bottom: the output for that kick on silence at the defaults, Reverb 10 and 2, in 2 ms
windows: the crash, the rock back, and the tail falling at the Decay setting.

## Reverb quality

The tank is the pedal's largest cost: about 21 of 35 points of mod-ui's DSP load on the Dwarf at the
defaults. The setting Reverb quality (settings only, default High) offers a cheaper tank and none:

- **High**: the tank as above, at the host rate, 100 sections per spring.
- **Econ**: the input diffuser, the kick and the tank at half the rate, between a half-band decimator
  and interpolator (`dsp/Filters/HalfbandFir.h`, 23 taps, Kaiser 90 dB: flat within 0.0003 dB to
  5 kHz, -89 dB from 19 kHz; `documentation/Filters/Halfband/`), and 50 sections per spring (the
  author's choice, 2026-12-05). What the tank returns is lowpassed at its fC of 4.3 kHz, so half
  the rate loses nothing it plays; the pair adds 21 samples (0.44 ms) to the tank's delay. Half the
  sections at half the rate are a quarter of the cascade's work.
- **Off**: the wet path (driver, diffuser, kick, tank, recovery, return) is not run. The output is
  exactly that of Reverb 0, whatever Reverb and Kick say (unit test
  `QualityOffIsExactlyReverbZeroAndIgnoresTheKick`).

Both tanks are made when the sample rate is set, so a switch allocates nothing; a switch clears the
whole wet path, the tail stops (unit test `QualitySwitchStopsTheTailAndStaysFinite`: nothing is
left 0.1 s after it).

![Reverb quality: one pass of the cascade, the wet of a short note, the tail](jt_quality.png)

Top: the group delay of one pass through the first spring's cascade, in theory. Per section the
delay in seconds stays (High 2.76 ms at DC for 100 sections, Econ 1.47 ms for 50); fewer sections
disperse less: the chirp's peak is 26.6 ms long in Econ against 48.5 ms in High. The peak of Econ
sits at 4.0 kHz, not at fC: at 24 kHz the stretch that puts the peak at 4.3 kHz (2.8 samples) is not
reachable with the spectral delay filter's whole delay plus a first-order Thiran allpass for the
fraction between 1 and 2 samples: its phase falls short below a stretch of 3 and jumps at 3, so
`stretchForTransition()` ends at 3, and theta = pi at fs / 6 = 4.0 kHz. All three springs of Econ
therefore share one dispersion (they still differ in their round trips). High has the same effect
on its second spring (fC 4085 Hz set, stretch 6, peak at 4.0 kHz); the first (4295 Hz) and the
third (4515 Hz) are where they are set. Middle: the wet of a note falling with 10 ms at Reverb 10,
in 2 ms windows: the same level and envelope. Bottom: the output after 1 s of the chord (gain 3,
Reverb 10, Decay 2 s): T60 1.93 s (High) and 1.96 s (Econ).

Measured (explore summary, unit tests `EconWetLevelIsHighs`, `EconTailDecaysAtTheDecaySettingWithoutFastRepeat`):

| | High | Econ |
|---|---|---|
| Wet at Reverb 10 against the dry, chord at -12 dBFS, gain 3 | -16.00 dB | -16.01 dB |
| T60 at Decay 2 s | 1.93 s | 1.96 s |
| Echo periodicity, note falling with 10, 30, 80 ms | 0.07, 0.07, 0.25 | 0.04, 0.04, 0.32 |
| Time per sample on the Mac (Off: 167 ns) | 351 ns | 244 ns |

Half the rate made the wet 0.80 dB louder (the tank alone on band-limited noise: 0.1 dB with one
spring, 0.5 to 0.7 dB with two; the cause is not isolated), so Econ's tank output is trimmed by
`c_econTrimDb`, -0.8 dB. On the Mac the reverb costs 184 ns per sample in High and 77 ns in Econ
(Off is the rest of the pedal), so Econ saves 58 % of it: less than the cascade's three quarters,
as the half-band pair, the recovery tube and the return stay. The Dwarf's numbers are in
`docs/plugins/jaystwin.md`.

## Overdrive: what the amp does

Targets for the rework of the drive (`docs/plans/jays-twin.md`, "Jays Twin overdrive"). `twin_stages.py` analyses the
gain stages of the AB763 Twin Reverb's vibrato channel statically with Koren's tube models and prints
`generated/twin_stages_summary.txt`; the numbers below come from it. It runs in `plots.sh` (numpy
only).

Circuit values (R. Robinette's AB763 Twin Reverb layout, V2.18): B+ 460 V (power tube plates), 458 V
(screens), 450 V (phase inverter), 410 V (preamp); V2A 12AX7, 100k plate, 1.5k cathode with 25 uF,
68k grid stopper; tone stack, 1M volume pot with 120 pF bright cap; V2B 12AX7, 100k plate, 820 ohm
cathode shared with V1B, 25 uF; 22 nF to the 3.3M dry mix resistor into V4B's 220k grid leak, the
reverb return through 470k; V4B 12AX7, 100k plate, 820 ohm shared with V4A; channel mix 220k from
each channel; 1 nF into the phase inverter (V6 12AT7, long-tailed pair: 82k and 100k plates, 470
ohm cathode, 22k tail, 1M grid leaks, the inverting grid on the feedback node through 0.1 uF); 0.1
uF to the power grids, 220k bias feed, 1.5k grid stoppers, bias -52 V; 4 x 6L6GC, 470 ohm screen
resistors, output transformer 2k plate to plate into 4 ohm (two 8 ohm speakers); feedback 820 ohm
from the 4 ohm tap into the 47 ohm tail resistor. Solid-state rectifier.

Method: Koren's triode (12AX7, 12AT7) and pentode (6L6GC) equations with the parameters of his
tube library; grid current as his RGI (2k for the triodes, 1k for the 6L6GC) behind an ideal diode,
loaded by the source impedance that drives the grid. Each 12AX7 stage is solved on its AC load line
through the operating point with the cathode bypassed; the phase inverter as a long-tailed pair
with its tail current solved; the power stage as two pairs of 6L6GC on an ideal transformer, screens
at their supply. Levels at 440 Hz with the tone stack at 5/5/5 and Reverb at 0. Simplifications: no
sag, no screen resistor drop, the diode's knee ignored (the grid-current corners in the charts are
sharper than on a real tube), the feedback taken as 47 / (820 + 47) of the secondary applied to the
inverting grid, the 82k plate on the phase inverter's input side (assumed: the side that the tail
drives less gets the larger load).

![12AX7 stages and the power section, static curves](jt_od_stages.png)

The 12AX7 stages (left) bias at about 1.3 mA and -2.1 V: towards cutoff (negative grid drive, the
plate rises) the curve bends softly, towards grid current (positive drive, the plate falls) it
stops at about +2 V, so they clip asymmetrically. Small-signal gains: V2A 47.7 (with the tone stack
as its load), V2B 59.0, V4B 57.3. The power section (right): open loop the phase inverter and the
power tubes give 10.8 (20.7 dB) from the phase inverter's grid to the 4 ohm secondary, with the
feedback 6.8 (16.7 dB), a loop gain of only 4.0 dB. With feedback the curve stays straighter for
longer and then meets the same hard ceiling: the power tubes' grids reach 0 V and draw current,
which the 1.5k stopper and the phase inverter's output impedance cannot drive (about 37 V peak at
the secondary; the static model gives 170 W because it has no sag and no screen drop, the amp is
rated 85 W). The phase inverter itself is far from clipping there: its swing reaches the power
grids' bias (52 V) at 2.6 V of grid drive, it reaches 1 % THD at 4.2 V.

![Guitar level at which each stage distorts, against the volume knob](jt_od_levels.png)

Where the amp distorts: the input level (440 Hz, peak) at which each stage reaches 1 % THD (left,
the onset) and 10 % (right, clearly driven), referred to the guitar jack through the gains and
losses of the chain (tone stack -26.4 dB at 440 Hz, the volume pot, the dry mix into V4B -27.3 dB,
the channel mix and the 1 nF into the phase inverter -7.5 dB with its 141 Hz highpass). The power
section distorts first: at 10 % THD from volume 3 up (at 3: 1.2 V against V2A's 1.46 V), at 1 % from
volume 4 up. At volume 5 it reaches 10 % THD at 414 mV
at the input, at 7 at 160 mV, at 10 at 41 mV. The mixer stage V4B is second from volume 7 (10 % at
1.3 V at volume 7, 335 mV at 10). V2B, the stage after the volume pot, is the last one to clip
(10 % at 3.5 V at volume 7, 0.9 V at 10). V2A depends on the guitar alone: 1 % at 156 mV, 10 % at
1.46 V. So the Twin's overdrive is power-amp distortion first, with the mixer stage joining at high
volume. The previous pedal (0.1.1) had its only clipper where V2B sits; the pedal now has the stages
(section "Tube stages in the pedal").

![2nd and 3rd harmonic of a 12AX7 stage and of the previous pedal's atan drive](jt_od_harmonics.png)

Harmonics against the drive, 0 dB at each curve's 1 % THD point: the triode stage (V2B) starts with
the 2nd harmonic (-40 dB at the 1 % point, -30 dB 10 dB above, -20 dB 20 dB above) and its 3rd
harmonic stays 20 to 35 dB lower until both sides clip; past 20 dB over the onset the clipping gets
more symmetric and the 3rd takes over. The atan drive (gain 7) has no 2nd harmonic at all (below
the chart, -240 dB) and its 3rd rises faster (-40, -23, -14 dB). The power section with its
push-pull stage is symmetric: odd harmonics, like the atan, but behind a feedback knee.

States that make the response dynamic (time constants from the component values):

| State | Time constant | Effect |
|---|---|---|
| Power grids, 0.1 uF into 220k | charge about 3 ms (through 1.5k, RGI 1k and the phase inverter's output, about 30k), discharge 22 ms | Grid current on loud peaks charges the coupling caps negative: the tubes bias colder, crossover gaps open, the sound thins and sputters, and recovers over tens of ms (bias shift, blocking) |
| V4B input, 22 nF through 3.3M + 220k | 77 ms | Bias shift of the mixer stage at high volume |
| Cathode bypass caps, 25 uF | V2A 37.5 ms (1.5k), V2B and V4B 20.5 ms (820 ohm) | The cathode follows the average current: the bias moves with the playing level |
| Phase inverter input, 1 nF into 1M | 1.1 ms (also the 141 Hz highpass) | Fast; mainly a bass cut before the power section |
| Supply | solid-state rectifier, small | Little sag (left out or small in the model) |

Targets for the new drive (met, section "Tube stages in the pedal"): the distortion of the power section first, symmetric, behind the
feedback knee and with the grid-current bias shift of the power grids (fast charge, about 22 ms
recovery); the mixer stage V4B as a second, asymmetric (even-harmonic) stage that joins at high
volume, with its own bias shift; the stage after the volume pot linear in practice; the gain knob
moving the level into both. The numbers of this section are the reference for the tests of the new
blocks.

## The split: Jays TwinPreamp, Jays SpringTank, Jays TwinCab

The three sections of the amp as plugins of their own, built from the blocks in `plugins/twinparts/` (copied from
`JaysTwinPedal.h`, which stays): Jays TwinPreamp (V2A, tone stack, volume and bright, V2B, a Level),
Jays SpringTank (dwell, driver, diffuser, tank, recovery, Tone, Reverb, the sum with the dry signal at V4B's grid) and
Jays TwinCab (per channel V4B, phase inverter and power section, one speaker, level). The stereo voicing follows
AbacDsp's stereo Twin (`examples/jaystwin`, `2068d96`): two tanks with their springs 3 % shorter and longer, the
cabinet's left speaker with its peaks lower and deeper, the right one higher and shallower. Program
`TwinSplitExplore.cpp` (data and `split_summary.txt` in `generated/`), spectra and coherence in `split_tanks.py`
(ported from AbacDsp `documentation/JaysTwin/stereo_tanks.py`, `be7c353`).

```mermaid
flowchart LR
    input([in]) --> preamp["Jays TwinPreamp"]
    preamp --> tankL["Jays SpringTank, Length -3 %"] --> cabL["Jays TwinCab, in L"]
    preamp --> tankR["Jays SpringTank, Length +3 %"] --> cabR["Jays TwinCab, in R"]
    cabL --> outL([out L])
    cabR --> outR([out R])
```

Between the plugins the signal is V2B's plate (and V4B's grid node) in volts over 16 V per full scale, a power of
two, so dividing and multiplying again is exact: chained at Level 0 dB, Tone 5, Length 0 and Spread 0 the three give
Jays Twin sample for sample (largest difference 0 over 2 s of the test chord; the unit and host tests check six and
three cases, the host test through the built binaries). SpringTank's second output, Wet, is the reverb alone before
the Reverb knob, at Wet level 0 dB what Reverb 10 adds: against Out minus In at Reverb 10 it differs by at most
7.5e-9 (Tone 0, 5 and 10, the test chord; one rounding of the sum), and Out is unchanged by it.

### Level between the plugins

![Jays TwinPreamp's output against Gain](jt_split_levels.png)

16 V per full scale makes TwinPreamp's defaults (Gain 3) as loud as the test chord (-22.98 against -22.89 dBFS rms).
The output rises with Gain from -44.9 dBFS rms (Gain 0) to +7.9 dBFS rms (Gain 11); its peak passes full scale at
Gain 6 and reaches +19 dBFS at 11. Into SpringTank and TwinCab that is fine (floats, the stages after it expect it),
into anything else it clips: hence Level (-30 to +12 dB), which turned down also drives the driver and the power
section less, like a master volume between the sections.

### Tone of SpringTank

![The Tone shelves as designed](jt_split_tone.png)

Not a circuit (the 6G15's tone network acts as a level in the Twin's wet band, `docs/plans/jays-twin.md` "Jays Twin split"):
two cookbook shelves (R. Bristow-Johnson's Audio EQ Cookbook, Q 0.707) after the return highpass, on the wet only.
Tone 5 is neutral (the shelves are skipped, an exact identity); towards 0 a high shelf at 2 kHz falls linearly to
-12 dB (8 kHz: -11.96 dB at Tone 0, 1 kHz -0.88 dB), towards 10 a low shelf at 500 Hz to -12 dB (100 Hz: -11.97 dB at
Tone 10, 1 kHz -0.89 dB). Each Tone setting is exactly the wet of Tone 5 through its shelf (unit test, error below
-111 dB), since the shelves sit after every non-linear stage.

![The wet of a noise burst per Tone](jt_split_wet.png)

The wet against the burst that excites it (energy spectra, 1/6 octave): at Tone 5 it lies within 10 dB of its largest
value (2.3 kHz) from 240 Hz to 4.6 kHz, the band left by the return's highpass and the springs' transition
frequency. Tone 0 takes 2.76 dB of the wet's energy between 400 Hz and 4.3 kHz, Tone 10 only 0.94 dB: the low shelf at
500 Hz works mainly below the wet band, where little is left (a corner for the author's listening).

### Two tanks for a stereo pair

![Coherence and level of the tails](jt_split_tanks.png)

The tails of one burst (Reverb 10, Tone 5, from 150 ms on): one tank twice is fully coherent (correlation 1); the
pair at Length -3 and +3 % correlates at +0.03, mean coherence 0.14 (40 to 500 Hz), 0.08 (500 Hz to 2 kHz) and 0.09
(2 to 8 kHz); their levels stay within 0.25 dB of Length 0's (AbacDsp's test asks for a correlation below 0.3 and the
level within 1 dB).

![Correlation of the tails against the distance of the pair](jt_split_correlation.png)

Any difference in Length decorrelates the tails: at Length -0.1 and +0.1 % the correlation is already -0.05, and it
stays below 0.08 up to 12 %. The correlation does not say how wide the pair sounds; at -3 and +3 % the round trips of
the two sides differ by about 3.4 ms (56 and 60 ms springs), which the ear has to judge (step 5 of the split).

![Echo periodicity per Length](jt_split_length.png)

Length scales every spring's round trip: the autocorrelation of the wet's log envelope after a click (its decay
removed) has its largest peak at 30, 60 and 120 ms for Length -50, 0 and +100 % (two springs of 56 and 60 ms).
The decay does not stay quite the same. Below 1 kHz, at Decay 3.4 s, the T60 is 3.36, 3.39 and 3.42 s for Length -50,
0 and +100 %, but at Decay 1 s it is 1.43, 1.09 and 1.00 s. Broadband the springs' transition region rings longer than
the setting (as in the papers' model), and the more so the shorter the springs: 2.41, 1.71 and 1.32 s at Decay 1 s, 6.86, 5.07 and 4.13 s at Decay 3.4 s. Hence a burst's tail is 2.9 dB
louder at Length -50 % and 2.8 dB quieter at +100 % than at Length 0 (0.15 to 1 s; +4.7 and -4.0 dB from 1 to 2 s).

### The speakers of a pair

![Left and right speaker against the fit, and their difference per Spread](jt_split_sides.png)

`designTwinCabinet(type, side, spread)` moves each peak and notch of the fit by `spread x frequency` (Jensen 2.5 %,
Bludotone 1 %) in frequency, lower on the left, and scales its depth by `spread x depth` (8 % and 4 %), deeper on the
left; then trims each side to the fit's mean level from 500 Hz to 2 kHz. From 35 Hz to 8 kHz the sides differ by
0.26, 0.51 and 1.00 dB rms at Spread 0.5, 1 and 2 (Jensen; worst 0.91, 1.79 and 3.28 dB at the 1.5 kHz notch) and
0.32, 0.64 and 1.28 dB rms (Bludotone; worst 1.17, 2.33 and 4.64 dB at the 6 kHz notch). The mean of both sides stays
within 0.24 dB of the fit at Spread 1 (Jensen; Bludotone 0.06 dB), 0.87 dB at Spread 2 (Jensen; Bludotone 0.22 dB).
