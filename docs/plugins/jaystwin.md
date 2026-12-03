# jaystwin: a Fender Twin Reverb amp and cabinet

`plugins/jaystwin/` (`jp::JaysTwinPedal`), bundle `jaypacks-jaystwin.lv2`, URI
`https://github.com/scjurgen/jaypacks-dwarf-dsp/plugins/jaystwin`, display name "Jays Twin".
Mono in, mono out. A model of the Fender Twin Reverb (AB763 blackface, vibrato channel) for
guitar: its three preamp triodes, the tone stack with its real component values, the bright
switch, the phase inverter and the four 6L6GC power tubes with the amp's feedback, all with the
component values of the amp and the states that make a tube amp react to the playing, and a 2x12
open-back cabinet fitted to the measured response of the Jensen C12K speaker. No reverb, no
tremolo. The gain goes up to eleven.

![jaystwin pedal face in mod-ui](images/jaystwin.png)

## How it works

```mermaid
flowchart LR
    input([in, 1 V per full scale]) --> v2a["V2A 12AX7"] --> stack["tone stack (AB763 TMB)"]
    stack --> bright["volume + bright (1M pot, 120 pF)"] --> v2b["V2B 12AX7"] --> v4b["dry mix, V4B 12AX7"]
    v4b --> pi["channel mix, 1 nF (141 Hz)"] --> power["phase inverter + 4 x 6L6GC, feedback"]
    power --> cabinet["cabinet (C12K, open back)"] --> level["output trim, level"] --> output([out])
```

- **Signal in volts.** Full scale at the input is 1 V peak at the guitar jack: a chord peaking at
  -12 dBFS is 250 mV, a normal guitar. Every stage works in volts with the amp's component values
  (R. Robinette's AB763 layout), from the input to the 4 ohm secondary of the output transformer;
  a fixed trim of -38.2 dB brings the secondary back to the output.
- **Tube stages.** Koren's 12AX7, 12AT7 and 6L6GC equations, solved once when the plugin is created
  and tabulated (4097 points per curve); per sample each stage is a table lookup and one or two
  states. A triode (`jp::TriodeStage`) has its plate on the AC load line through its operating
  point, grid current, its input coupling cap and grid leak, and its cathode bypass cap; the power
  section (`jp::PushPullPowerStage`) is the 12AT7 long-tailed phase inverter, the power grids with
  their 0.1 uF coupling caps, the push-pull 6L6GC pair and the 820 / 47 ohm feedback, solved per
  sample without a delay in the loop. The caps make the drive depend on what came before: grid
  current on loud peaks charges the power grids' caps, the tubes bias colder, a quiet note right
  after a loud chord comes out up to 19 dB quieter and recovers over about 100 ms (22 ms leaks).
  Antialiasing: first-order ADAA (the mean of the curve between two samples), no oversampling.
  The stages were built and verified in AbacDsp (`documentation/NonLinear/TubeStages/` there).
- **V2A and the tone stack.** V2A is DC-coupled (68k stopper, the guitar's 1M at the jack) and
  drives the tone stack as a Thevenin source: its plate on the unloaded 100k load line, the
  stack with V2A's output resistance (31.7k) as source and the 1M volume pot as load. The stack
  is Yeh and Smith's closed-form transfer function of the AB763 network (treble 250k with
  250 pF, bass 250k with 0.1 uF, mid 10k with 0.047 uF, slope 100k; all log pots), checked
  against a nodal analysis of the circuit, run as a first-order section and a biquad. The knobs
  interact and the middle is always scooped (unloaded, all at 5: -14.7 dB at 80 Hz, -25.0 dB at
  500 Hz, -20.6 dB at 4 kHz). Its loss stays in the signal, as on the amp; there is no makeup.
- **Gain (the volume pot) and Bright.** Gain 0 to 10 is the amp's volume knob from 1.5 to 10:
  the audio taper of the 1M pot, -49 dB at Gain 0 (quiet, never silent), -27 dB at 3, -11 dB at
  7, 0 dB at 10; from 10 to 11, because the knob goes up to eleven (Spinal Tap,
  https://en.wikipedia.org/wiki/Up_to_eleven), up to 1.5 times more (+3.5 dB). The 120 pF bright
  cap across the upper part of the pot gives a treble shelf from about 1.3 kHz whose lift
  depends on the pot's position: about +7.7 dB at 3 kHz at Gain 2, +6.2 dB near 6, nothing at
  10. Bright is a toggle in the settings (no face control); switching crossfades its lift.
- **V2B, V4B, the channel mix.** V2B hangs on the pot's wiper without a coupling cap (its source
  resistance fixed at the wiper's value at volume 7, 200k); V4B gets V2B's plate through 22 nF
  and the 3.3M dry-mix resistor into 220k || 470k (the reverb return, Reverb at 0); the channel
  mix (220k from each channel) halves V4B's signal, and the 1 nF into the phase inverter's 1M
  grid leak cuts below 141 Hz before the power section.
- **Where it distorts.** As on the amp, the power section first: for 250 mV at the input it
  reaches 10 % THD from Gain 5.5 (2.1 % at 3, 19 % at 7), V4B joins at high gain (1.8 % at 7,
  7.2 % at 10), V2B stays nearly clean (3.4 % at 10). A chord gets louder with the gain until
  the power tubes saturate and then hardly more: +8.6 dB against the input at Gain 5, +13.9 dB
  at 10, +14.1 dB at 11 (small signals +3.5 dB from 10 to 11).
- **Cabinet.** Seven cookbook biquads fitted by least squares to the Jensen C12K 8 ohm curve
  of the Jensen specification sheet (0.68 dB rms from 30 Hz to 8 kHz): resonance near 125 Hz,
  a dip at 410 Hz, the narrow presence peak at 2.3 kHz, the steep fall above 4 kHz. The open
  back is an assumed first-order low cut at 80 Hz. The curve is the speaker on axis on a
  baffle, not a miked cabinet in a room.
- **Level.** In dB after the cabinet and the trim: at the defaults (Gain 3, Level 0) the output
  is as loud as the input (a chord peaking at -12 dBFS: within 0.03 dB in RMS), so switching the
  plugin in does not jump. Gain 0 is 22 dB quieter, Gain 10 14 dB louder; turn Level down at
  high gain. The presets are levelled to the defaults (within 0.3 dB).
- **Smoothing.** Every knob per sample (20 ms). The tone stack and the bright cap are
  redesigned every 16 samples while their knobs move, and their coefficients ramp linearly to
  each new design; the volume taper is applied per sample.
- **Treble and the ADAA.** For small signals the ADAA of a stage is a two-tap mean, -1.6 dB at
  5 kHz through the whole pedal (-0.34 dB at 2.3 kHz), where the cabinet is already falling.
- **Not modelled.** Power supply sag, the screen grids' resistors, the output transformer's
  inductance (after a very loud burst the unequal charge of the two power grids passes as a
  short offset), Miller capacitance, the reverb and the tremolo.
- **Latency.** None (the ADAA's half sample aside). **Memory.** 560 kB of tube tables per
  instance, built when the plugin is created (tens of ms on the Mac); nothing allocated while it
  runs.

The charts in `documentation/JaysTwin/` show the tone stack per knob, the bright lift per
volume, the cabinet against the datasheet curve, the linear chain at the defaults, THD per stage
against Gain, a loud burst and the recovery, the level against Gain and the intermodulation of a
fifth (each against the previous atan pedal), and the analysis of the amp's stages with Koren's
models that the pedal was built after.

## Techniques

| Technique | Where | Charts and theory |
|---|---|---|
| Closed-form tone stack (Yeh and Smith), verified by nodal analysis of the circuit | `dsp/Filters/FenderToneStack.h` | `documentation/JaysTwin/` (tone stack), https://ccrma.stanford.edu/~dtyeh/tonestack/ |
| Third-order filter split into a first-order section and a biquad: smallest pole by Newton's method, deflation from the constant end, poles mapped to z one by one and kept inside the unit circle | `dsp/Filters/FenderToneStack.h`, `dsp/Filters/BilinearTransform.h` | https://ccrma.stanford.edu/~jos/filters/Bilinear_Transformation.html |
| Bright cap as a first-order shelf from the divider of the volume pot | `dsp/Filters/VolumeBright.h` | `documentation/JaysTwin/` (bright) |
| Speaker response as a cascade of cookbook biquads fitted by bounded least squares to a traced datasheet curve | `dsp/Filters/TwinCabinet.h`, `dsp/Filters/BiquadCascade.h`, `documentation/JaysTwin/fit_cabinet.py`, `trace_chart.py` | `documentation/JaysTwin/` (cabinet), https://webaudio.github.io/Audio-EQ-Cookbook/audio-eq-cookbook.html |
| Biquads in transposed Direct Form II with per-type steps | `dsp/Filters/Biquad.h` | https://ccrma.stanford.edu/~jos/filters/Transposed_Direct_Forms.html |
| Coefficient ramps between control-rate designs (stable by convexity of the stability region) | `dsp/Filters/RampedBiquad.h` | |
| Koren's triode and pentode equations, operating points and load lines solved by bracketed root finding | `dsp/NonLinear/KorenTube.h` | `documentation/JaysTwin/` (overdrive analysis), AbacDsp `documentation/NonLinear/TubeStages/` |
| Coupling cap, grid leak and grid current by backward Euler, folded into one table variable | `dsp/NonLinear/GridCoupling.h` | AbacDsp `documentation/NonLinear/TubeStages/` (burst) |
| Tabulated curves with their exact antiderivative: first-order ADAA | `dsp/NonLinear/TabulatedCurve.h` | AbacDsp `documentation/NonLinear/TubeStages/` (aliasing) |
| Triode stage with cathode bypass; push-pull power stage with delay-free feedback by safeguarded Newton | `dsp/NonLinear/TriodeStage.h`, `PushPullPowerStage.h` | `documentation/JaysTwin/` (tube stages in the pedal) |
| Audio (log) pot taper | `dsp/Filters/FenderToneStack.h` (`audioTaper()`) | |
| Per-sample smoothing, design countdown per sample: output independent of the host's block size | `dsp/Parameters/ParameterSmoothing.h`, `plugins/jaystwin/JaysTwinPedal.h` | |

## Controls

| Control | Range | Default | Notes |
|---|---|---|---|
| Bass | 0 to 10 | 5 | On the pedal face (upper row); bass pot of the tone stack |
| Mid | 0 to 10 | 5 | On the pedal face (upper row); mid pot |
| Treble | 0 to 10 | 5 | On the pedal face (upper row); treble pot (it also moves the mid dip: about 300 Hz at 10, 2 kHz at 2.5) |
| Gain | 0 to 11 | 3 | On the pedal face (lower row); the volume pot from the amp's 1.5 to 10, then up to 1.5 times more; steers the bright cap |
| Level | -30 to +12 dB | 0 | On the pedal face (lower row) |
| Bright | off, on | off | Settings only |

Presets: "Clean" (the defaults), "Bright clean" (bass 4, mid 5, treble 6, gain 2, bright on,
level +6.5 dB), "Edge" (mid 6, gain 7, level -11.5 dB) and "Scooped" (bass 7, mid 2, treble 7,
level -0.5 dB); all equally loud within 0.3 dB for a chord.

## Using it

Suggestions, not measurements:

- Start with the tone knobs at 5 and set the gain for the amount of grit, then Level for the
  loudness. The Twin's clean character lives below 4 to 5 for a normal guitar; above that the
  power tubes break up and compress, and the pedal reacts to the picking: hit harder and it
  sags. Hot pickups break up earlier.
- Treble is the strongest tone knob and also sets where the mid dip sits; adjust Mid after
  Treble. Mid at 10 with bass and treble low gives the flattest response.
- Bright makes low-gain settings sparkle and does almost nothing above gain 8, like the
  switch on the amp.
- The cabinet already rolls off above 5 kHz: put the plugin last before the output, or turn
  off the cabinet simulation of any following plugin or amp.

## Aliasing

The stages have first-order ADAA, no oversampling. Measured at the output (after the cabinet),
relative to the fundamental of a -12 dBFS sine, all harmonics and their aliases: at 1.3 kHz the
aliases stay at -76 dB (gain 7), -44 dB (10) and -39 dB (11), 30 dB and more below the
harmonics; at 3.1 kHz at -41 dB (gain 7), -33 dB (10) and -28 dB (11), above the few harmonics
below Nyquist that the cabinet leaves (-36 to -39 dB). The previous atan pedal had -84 dB and
-42 dB at 3.1 kHz for gain 7 and 10: the triodes' even harmonics and the harder power-section
clipping alias more. The author decided on 2026-12-03 that no oversampling is needed for now;
a 2x oversampler around the stages stays a later option.

## Performance on the Dwarf

<!-- perf:begin -->
| Settings | CPU (points of mod-ui's DSP load) | Range over the cycles |
|---|---|---|
| defaults | 17.9 | 17.8 to 17.9 |
| preset Bright clean | 22.9 | 22.9 to 23.0 |
| preset Edge | 22.2 | 22.2 to 22.3 |
| preset Scooped | 19.6 | 19.5 to 19.6 |

Memory: the plugin allocates 547 kB when it is created (at 48 kHz, peak 547 kB, nothing while it runs; counted by its memory probe on 2026-12-03); the binary is 58 kB. Xruns while processing: 0.

Measured 2026-12-03 with tools/jp.py perf: plugin 0.2.0, commit d32c6ec+changes, MOD OS v1.13.5.3315, jackd 48000 Hz, 256 frames; input siggen white noise at -12 dBFS; median of 3 cycles of 6 s with and without the plugin.
<!-- perf:end -->

The tube stages cost about eight times the previous pedal (0.1.1, atan drive: 2.4 to 2.5
points). The presets with more gain cost more: the power stage's Newton solve takes more
steps when the feedback loop is driven. On the Mac: 36 us per 128 frames on an Apple M-series
core (1.4 % of real time; 0.1.1 took 1.9 us).

## Tests

`tests/unit/Plugins/JaysTwinPedal_test.cpp` (pedal: small signals follow the linear chain of
stage gains and filters within 0.1 dB, the ADAA's treble loss, the volume mapping, the power
section distorting first, the probe after a loud burst, eleven louder than ten, exact level,
bright, block split while knobs move, reset to the rest state), the DSP blocks' unit tests
(`tests/unit/Filters/Biquad_test.cpp`, `FenderToneStack_test.cpp`, `VolumeBright_test.cpp`,
`BiquadCascade_test.cpp`, `TwinCabinet_test.cpp`, `RampedBiquad_test.cpp`,
`tests/unit/NonLinear/KorenTube_test.cpp`, `GridCoupling_test.cpp`, `TabulatedCurve_test.cpp`,
`TriodeStage_test.cpp`, `PushPullPowerStage_test.cpp`)
and `tests/host/JaysTwin_test.cpp` (through the binary: TTL against the pedal, knob sweeps
and jumps without clicks, level against gain and the presets, aliasing, no subnormals in a
decaying tail), and on the device `tools/jp.py test-device jaystwin` (46 checks with
`jaystwin_expected`: bypass exact; band gains of white noise at -80 dBFS for five settings
within 0.088 dB of the Mac from 250 Hz up and within 0.35 dB at 125 Hz, 63 Hz reported only
(the meter cannot resolve the steep low cut of the cabinet and the 141 Hz highpass there:
coherence 0.96 to 0.99, the gain scatters by up to 0.7 dB between windows; at 125 Hz the
coherence is 0.984 and up); the level of a driven 237 Hz sine at -12 dBFS at gain 0, 5, 10 and
11 within 0.001 dB of the Mac; treble and gain jumps within 1.3 times the steady step; extremes,
silence after noise without denormals, addressing, xruns; the CPU is reported, not judged).

## Sources

1. D. T. Yeh and J. O. Smith, "Discretization of the '59 Fender Bassman Tone Stack", DAFx-06,
   https://ccrma.stanford.edu/~dtyeh/tonestack/ (the closed form; the same formulas in Faust's
   `tonestacks.lib`, https://github.com/grame-cncm/faustlibraries/blob/master/tonestacks.lib).
2. R. Robinette, AB763 model differences and the Twin Reverb layout,
   https://robrobinette.com/AB763_Model_Differences.htm,
   https://robrobinette.com/images/Guitar/AB763_Models/AB763_Twin_Reverb_Layout_DIYLC.pdf
   (component values, bright cap, mid pot).
3. Jensen Loudspeakers, C12K specification sheet, https://www.jensentone.com/vintage-ceramic/c12k
   (the speaker response the cabinet is fitted to).
4. R. Bristow-Johnson, Audio EQ Cookbook,
   https://webaudio.github.io/Audio-EQ-Cookbook/audio-eq-cookbook.html.
5. Cabinet simulation using biquad filters (the idea: a few biquads after a measured curve),
   http://www.redfelineninja.org.uk/daniel/2012/08/cabinet-simulation-using-biquads-filters/.
6. AbacDsp, `src/includes/Filters/Biquad.h` and `src/includes/NonLinear/` (the tube stages,
   ported), https://github.com/scjurgen/AbacDsp (provenance in `docs/references.md`).
7. N. Koren, "Improved vacuum-tube models for SPICE simulations", Glass Audio 8(5), 1996 (the triode and
   pentode equations and the tube parameters; link and archive in `docs/references.md`).
8. J. Pakarinen and D. T. Yeh, "A Review of Digital Techniques for Modeling Vacuum-Tube Guitar
   Amplifiers", Computer Music Journal 33(2), 2009 (grid current and bias shift, blocking).
9. J. Parker, V. Zavalishin and E. Le Bivic, "Reducing the Aliasing of Nonlinear Waveshaping
   Using Continuous-Time Convolution", DAFx-16, 2016 (first-order ADAA).
