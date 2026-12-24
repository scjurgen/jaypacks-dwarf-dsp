# jaystwin: a Fender Twin Reverb amp and cabinet

`plugins/jaystwin/` (`jp::JaysTwinPedal`), bundle `jaypacks-jaystwin.lv2`, URI
`https://github.com/scjurgen/jaypacks-dwarf-dsp/plugins/jaystwin`, display name "Jays Twin".
Mono in, mono out. A model of the Fender Twin Reverb (AB763 blackface, vibrato channel) for
guitar: its three preamp triodes, the tone stack with its real component values, the bright
switch, the phase inverter and the four 6L6GC power tubes with the amp's feedback, all with the
component values of the amp and the states that make a tube amp react to the playing, the spring
reverb with its 12AT7 driver and recovery tube, and a 2x12 open-back cabinet (a Twin with
Jensen speakers or a Bludotone oval back), each a few filters fitted to measured cabinet
responses. No tremolo. The gain
goes up to eleven.

See also the same amp in three plugins, to combine in the graph (for example as a stereo amp): Jays TwinPreamp
(`docs/plugins/jaystwinpreamp.md`), Jays SpringTank (`docs/plugins/jaysspringtank.md`) and Jays TwinCab
(`docs/plugins/jaystwincab.md`); chained at their neutral settings they give this plugin's output sample for sample.

![jaystwin pedal face in mod-ui](images/jaystwin.png)

## How it works

```mermaid
flowchart TD
    input([in, 1 V per full scale]) --> v2a["V2A 12AX7"] --> stack["tone stack (AB763 TMB)"]
    stack --> bright["volume + bright (1M pot, 120 pF)"] --> v2b["V2B 12AX7"] --> v4b["dry mix, V4B 12AX7"]
    v2b --> reverb["spring reverb"] --> v4b
    v4b --> pi["channel mix, 1 nF (141 Hz)"] --> power["phase inverter + 4 x 6L6GC, feedback"]
    power --> cabinet["cabinet (Jensen or Bludotone)"] --> level["output trim, level"] --> output([out])
```

The spring reverb box, from V2B to V4B:

```mermaid
flowchart TD
    v2b([from V2B]) --> dwell["Reverb In, dwell, 500 pF"] --> driver["V3 12AT7 driver, 25k:8 transformer"]
    driver --> diffuser["input diffuser"] --> tank["spring tank"]
    kick["kick (TankKick)"] --> tank
    tank --> recovery["V4A 12AX7 recovery"] --> pot["3 nF, Reverb pot, 470k"] --> v4b([to V4B])
```

- **Signal in volts.** Full scale at the input is 1 V peak at the guitar jack: a chord peaking at
  -12 dBFS is 250 mV, a normal guitar. Every stage works in volts with the amp's component values
  (R. Robinette's AB763 layout), from the input to the 4 ohm secondary of the output transformer;
  a fixed trim per cabinet (-42.3 dB Jensen, -43.0 dB Bludotone) brings the secondary back to the
  output.
- **Tube stages.** Koren's 12AX7, 12AT7 and 6L6GC equations, solved once when the plugin is created
  and tabulated (4097 points per curve); per sample each stage is a table lookup and one or two
  states. A triode (`jp::TriodeStage`) has its plate on the AC load line through its operating
  point, grid current, its input coupling cap and grid leak, and its cathode bypass cap; the power
  section (`jp::PushPullPowerStage`) is the 12AT7 long-tailed phase inverter, the power grids with
  their 0.1 uF coupling caps, the push-pull 6L6GC pair and the 820 / 47 ohm feedback, solved per
  sample without a delay in the loop (Newton's method, the slope from the table lookups,
  `documentation/JaysTwin/README.md`). The caps make the drive depend on what came before: grid
  current on loud peaks charges the power grids' caps, the tubes bias colder, a quiet note right
  after a loud chord comes out 10 to 15 dB quieter and recovers over about 100 ms (22 ms leaks).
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
  and the 3.3M dry-mix resistor into 220k || 470k, summed with the reverb return; the channel
  mix (220k from each channel) halves V4B's signal, and the 1 nF into the phase inverter's 1M
  grid leak cuts below 141 Hz before the power section.
- **Where it distorts.** As on the amp, the power section first: for 250 mV at the input it
  reaches 10 % THD from Gain 5.5 (2.1 % at 3, 19 % at 7), V4B joins at high gain (1.8 % at 7,
  7.2 % at 10), V2B stays nearly clean (3.4 % at 10). A chord gets louder with the gain until
  the power tubes saturate and then hardly more: +8.6 dB against the input at Gain 5, +13.7 dB
  at 10, +14.0 dB at 11 (small signals +3.5 dB from 10 to 11).
- **Spring reverb.** The AB763's send and return: V2B's plate through 22 nF and the 500 pF
  reverb filter (a highpass near 315 Hz) into the 12AT7 driver (both halves in parallel, 28 dB,
  with grid current and bias shift like the other stages) on the 25k:8 ohm reverb transformer;
  an input diffuser; the tank; the 12AX7 recovery on the tank's coil; 3 nF into the 100k linear Reverb pot (401 Hz);
  through 470k into V4B's grid, where it sums with the dry path (7.09 times the wiper against
  V2B's plate, from 3.3M and 470k). So the reverb goes through V4B and the power tubes and breaks
  up with them. The tank (`jp::SpringReverb`) has one loop per spring, each with a chain of 100
  stretched allpass filters that makes every echo a chirp (the low frequencies arrive first),
  and an 8th-order lowpass at the spring's transition frequency; the springs are coupled by a
  small rotation so the echoes stay distinct. The papers' weak wide-band chirp series is left
  out: with it the Dwarf could not keep up. Its values are the one
  spring with published parameters (a Leem Pro KA-1210 spring, Gamper et al.: round trip 56 ms,
  4.3 kHz), plus a second and third spring 7 % longer and shorter: not a measured Fender tank.
  Each echo returns after a spring's round trip (56 and 60 ms); on short damped notes their
  clean onsets were heard as a fast repeat. Four allpasses in front of the tank with the values
  of Dattorro's input diffuser, lengths doubled (9.5, 7.2, 25.5, 18.6 ms), spread each onset over
  about 61 ms: the repeat of a muted note's tail in the tank falls from 0.73 to 0.19 on a 0 to 1
  scale (0.07 at the pedal's output). The
  diffuser is a choice by listening, not part of the circuit. No tank datasheet gives an
  efficiency; the tank's gain is set by the author's listening on the Dwarf: Reverb 10 is 16 dB
  below the dry amp on a clean chord, the default Reverb 2 about 30 dB below. The driver hardly
  clips at dwell 0 with a clean chord; Dwell +12 dB drives it into clipping on loud playing (at
  gain 7, on a chord at -12 dBFS, the reverb then rises 7.0 dB instead of 12). Reverb 0 is
  bit-exact the dry amp. Not modelled: the transformer's core saturation (no core data), the
  drive coil's inductance.
- **Kick.** A momentary switch (Kick, in the settings; assign it to a footswitch) that kicks the
  amp: per press a main bump, up to two rattles 20 to 60 ms later and the cabinet rocking back
  once 0.3 to 0.6 s later, with random strengths, signs and timing (seeded, the same on Mac and
  Dwarf), each a short half-sine pushed into the springs after the diffuser. The springs crash, and
  the crash takes the wet path like every echo, so Reverb 0 silences it, as on the amp. A full jolt
  is 10 times the driver's largest swing, because a kicked tank moves far harder than the drive
  coil can push: at Reverb 2 a kick peaks at -12 to -20 dBFS on silence, clearly above the
  playing; at Reverb 10 at -4 to -7 dBFS. The shape of the jolt is a choice by listening; no source
  gives it. It is a trigger, not a toggle: a switch left on would keep the amp rocking.
- **Reverb quality.** A setting to save CPU on the Dwarf, where the tank is most of the cost.
  **High** (default) is the tank as described. **Econ** runs the diffuser, the kick and the tank at
  half the sample rate between a half-band decimator and interpolator (23 taps: flat to 5 kHz, -89 dB
  from 19 kHz; the tank returns nothing above its 4.3 kHz lowpass) with 50 allpass sections per
  spring instead of 100: on the Dwarf 23.4 points at the defaults instead of 35.3. Its chirps are
  about half as long, and at half the rate the chirps of all springs peak at 4.0 kHz (at High 4.3,
  4.0 and 4.5 kHz: the spectral delay filter cannot place the peak just below a whole stretch); the
  level, the decay and the diffused onset stay (wet within 0.01 dB of High, trimmed by 0.8 dB).
  **Off** skips the whole wet path (14.5 points): the output is exactly that of Reverb 0, Reverb
  and Kick do nothing. A change stops the tail.
- **Cabinet.** Two 2x12 open-back cabinets in the setting Cabinet, each eight biquads in the same
  chain (two highpasses, four peaks, two lowpasses; only the values differ), fitted by least
  squares to the smoothed response (1/6 octave) of cabinet simulations of a Fractal Audio FM3,
  recorded through the Dwarf, four mic positions per cabinet averaged. **Jensen** (default; the
  FM3's "2x12 DOUBLE VERB" cabs, a Twin Reverb with Jensen speakers): deep bass (-1 dB at 40 Hz, a hump at
  83 Hz), a dip at 1.6 kHz, presence near 3 kHz, a soft fall above 4 kHz; 0.94 dB rms from
  35 Hz to 8 kHz. **Bludotone** (the "2x12 Bludo ASW 57" cabs: a Bludotone open oval-back 2x12
  with two Austin Speaker Works speakers, not a Fender cabinet): the bass
  falls off below 150 Hz (-19 dB at 40 Hz, a notch at 115 Hz under a hump at 155 Hz), a peak at
  790 Hz, open up to 5 kHz, then a dip at 6.8 kHz and a shelf at 8 to 10 kHz (-17 dB at 10 kHz
  against -26 dB for the Jensen); 1.07 dB rms. The curves hold the speakers, the open back, the
  microphones and the room. Switching exchanges the coefficients and clears the filters at once:
  it clicks (switch between songs). Only the smoothed curves and the filter values are in the
  repository, not the recordings or the FM3's IRs.
- **Level.** In dB after the cabinet and the trim: at the defaults (Gain 3, Level 0, Reverb 2)
  the output is as loud as the input with either cabinet (a chord peaking at -12 dBFS: within
  0.1 dB in RMS), so
  switching the plugin in does not jump. Gain 0 is 22 dB quieter, Gain 10 14 dB louder; turn
  Level down at high gain. The presets are levelled to the defaults with the Jensen (within
  0.5 dB).
- **Smoothing.** Every knob and the dwell per sample (20 ms); Spring, Decay, Cabinet and Reverb
  quality apply when they change (a new spring type clears the tank, a new cabinet its filters, a
  new quality the wet path). The tone stack and the bright cap are
  redesigned every 16 samples while their knobs move, and their coefficients ramp linearly to
  each new design; the volume taper is applied per sample.
- **Treble and the ADAA.** For small signals the ADAA of a stage is a two-tap mean, -1.6 dB at
  5 kHz through the whole pedal (-0.34 dB at 2.3 kHz), where the cabinet is already falling.
- **Not modelled.** Power supply sag, the screen grids' resistors, the output transformer's
  inductance (after a very loud burst the unequal charge of the two power grids passes as a
  short offset), Miller capacitance, the 10 pF across the 3.3M dry-mix resistor, the reverb
  transformer's saturation and the tremolo.
- **Latency.** None (the ADAA's half sample aside). **Memory.** 992 kB per instance (tube tables,
  the tank's delay lines and the diffuser), built when the plugin is created (tens of ms on the Mac); nothing
  allocated while it runs.

The charts in `documentation/JaysTwin/` show the tone stack per knob, the bright lift per
volume, the two cabinets against their measured targets (and the recordings behind them), the
linear chain at the defaults, THD per stage
against Gain, a loud burst and the recovery, the level against Gain and the intermodulation of a
fifth (each against the previous atan pedal), the reverb against the dry amp over the input
level and the dwell, its tail against the decay, the tank's repeat without and with the input
diffuser, the pulses and the crash of a kick, and the analysis of the amp's stages with
Koren's models that the pedal was built after. The tank itself (chirps, echo timing, decay per
frequency, cost) is verified in AbacDsp `documentation/Reverbs/Spring/`.

## Techniques

| Technique | Where | Charts and theory |
|---|---|---|
| Closed-form tone stack (Yeh and Smith), verified by nodal analysis of the circuit | `dsp/Filters/FenderToneStack.h` | `documentation/JaysTwin/` (tone stack), https://ccrma.stanford.edu/~dtyeh/tonestack/ |
| Third-order filter split into a first-order section and a biquad: smallest pole by Newton's method, deflation from the constant end, poles mapped to z one by one and kept inside the unit circle | `dsp/Filters/FenderToneStack.h`, `dsp/Filters/BilinearTransform.h` | https://ccrma.stanford.edu/~jos/filters/Bilinear_Transformation.html |
| Bright cap as a first-order shelf from the divider of the volume pot | `dsp/Filters/VolumeBright.h` | `documentation/JaysTwin/` (bright) |
| Cabinet response as a cascade of cookbook biquads fitted by bounded least squares to the power average of measured responses, smoothed to 1/6 octave; two tables on one chain, switched by exchanging coefficients | `dsp/Filters/TwinCabinet.h`, `dsp/Filters/BiquadCascade.h`, `documentation/JaysTwin/fit_cabinet.py`, `fm3_target.py`, `documentation/Recorder/` | `documentation/JaysTwin/` (cabinet), https://webaudio.github.io/Audio-EQ-Cookbook/audio-eq-cookbook.html |
| Biquads in transposed Direct Form II with per-type steps | `dsp/Filters/Biquad.h` | https://ccrma.stanford.edu/~jos/filters/Transposed_Direct_Forms.html |
| Coefficient ramps between control-rate designs (stable by convexity of the stability region) | `dsp/Filters/RampedBiquad.h` | |
| Koren's triode and pentode equations, operating points and load lines solved by bracketed root finding | `dsp/NonLinear/KorenTube.h` | `documentation/JaysTwin/` (overdrive analysis), AbacDsp `documentation/NonLinear/TubeStages/` |
| Coupling cap, grid leak and grid current by backward Euler, folded into one table variable | `dsp/NonLinear/GridCoupling.h` | AbacDsp `documentation/NonLinear/TubeStages/` (burst) |
| Tabulated curves with their exact antiderivative: first-order ADAA | `dsp/NonLinear/TabulatedCurve.h` | AbacDsp `documentation/NonLinear/TubeStages/` (aliasing) |
| Triode stage with cathode bypass; push-pull power stage with delay-free feedback by safeguarded Newton | `dsp/NonLinear/TriodeStage.h`, `PushPullPowerStage.h` | `documentation/JaysTwin/` (tube stages in the pedal) |
| Audio (log) pot taper | `dsp/Filters/FenderToneStack.h` (`audioTaper()`) | |
| Spring tank: per spring a feedback loop with a spectral delay filter (stretched allpass cascade, fractional stretch through a Thiran allpass), DC blocker, lowpass at fC; springs on Givens rotations; from two springs on their cascades run side by side as vectors | `dsp/Reverbs/SpringReverb.h`, `dsp/Filters/SpectralDelayFilter.h`, `SpectralDelayBank.h` | AbacDsp `documentation/Reverbs/Spring/`, `documentation/JaysTwin/` (spring reverb) |
| Reverb quality Econ: the tank at half the rate between a linear-phase half-band FIR decimator and interpolator (Kaiser window, polyphase), fewer allpass sections | `dsp/Filters/HalfbandFir.h`, `plugins/jaystwin/JaysTwinPedal.h` | `documentation/Filters/Halfband/`, `documentation/JaysTwin/` (reverb quality), https://en.wikipedia.org/wiki/Half-band_filter |
| Input diffuser: four Schroeder allpasses in series with Dattorro's input diffuser values, lengths doubled | `plugins/jaystwin/JaysTwinPedal.h`, `dsp/Diffuser/SchroederAllpass.h` | `documentation/JaysTwin/` (spring reverb), https://ccrma.stanford.edu/~jos/pasp/Schroeder_Allpass_Sections.html |
| Kick: seeded random episodes of half-sine pulses (main bump, rattles, rock back) added at the tank's input | `dsp/Generators/TankKick.h`, `dsp/Numbers/Random.h` | `documentation/JaysTwin/` (spring reverb) |
| Trigger ports read again at the end of `run()`, so a press that lands while the pedal runs survives mod-host's reset after the run | `lv2/Lv2Adapter.h`, `lv2/PortTable.h` | `tests/unit/Lv2/Lv2AdapterTrigger_test.cpp` |
| Summing node of two sources into a grid as one Thevenin source (superposition) | `plugins/jaystwin/JaysTwinPedal.h` | `documentation/JaysTwin/` (spring reverb) |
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
| Reverb | 0 to 10 | 2 | On the pedal face (lower row); the 100k linear Reverb pot: 0 is the dry amp, 10 is 16 dB below the dry signal on a clean chord |
| Spring | Two springs, Three springs, One spring | Two springs | Settings only; the tank's springs (a change clears the tank) |
| Decay | 1.2 to 4 s | 3.4 s | Settings only; T60 of the tank at low frequencies |
| Dwell | -24 to +12 dB | 0 dB | Settings only; send level into the driver, 0 as on the amp |
| Kick | press | - | Settings only, a momentary switch (LV2 trigger) for a footswitch; each press kicks the amp and the springs crash |
| Reverb In | off, on | on | Settings only, for a footswitch; off: nothing new reaches the tank, the tail rings out and the amp plays on (Kick still crashes) |
| Cabinet | Jensen, Bludotone | Jensen | Settings only; the 2x12 cabinet (a change clicks) |
| Reverb quality | Off, Econ, High | High | Settings only; Econ saves about 60 % of the reverb's CPU, Off all of it (Reverb and Kick then do nothing); a change stops the tail |

Presets: "Clean" (the defaults), "Bright clean" (bass 4, mid 5, treble 6, gain 2, bright on,
level +6.5 dB), "Edge" (mid 6, gain 7, level -11.5 dB) and "Scooped" (bass 7, mid 2, treble 7,
level -1.5 dB), all with Reverb 2 and the reverb settings at their defaults; all equally loud
within 0.5 dB for a chord with the Jensen. The presets set neither the cabinet nor the reverb
quality: loading one keeps those chosen.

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
- Reverb around 2 is a light room behind the guitar; 10 is the full reverb, still 16 dB below
  the dry signal on a clean chord. For surf, add Dwell (+12 dB brings it up to about 4 dB below
  the dry signal on clean playing). Because the reverb enters before the power tubes, at high gain it gets distorted
  with the guitar, as on the amp; for a clean reverb on a driven sound, turn the gain down and
  use a separate reverb after the plugin.
- Reverb In on a footswitch: play the phrase with reverb, switch off and play on dry while the tail rings out.
- Kick: assign it to a footswitch for the surf crash; with Reverb up and a long Decay the crash
  rings on. Every press is different.
- Dwell up makes the driver clip: the reverb gets denser and more compressed on hard picking.
  Decay sets how long the tail rings; One spring sounds sparser and more metallic than two or
  three.
- The cabinet already rolls off above 4 to 5 kHz: put the plugin last before the output, or turn
  off the cabinet simulation of any following plugin or amp. Jensen for a full, deep clean sound;
  Bludotone for a tighter bottom, more low mids and more top.

## Aliasing

The stages have first-order ADAA, no oversampling. Measured at the output (after the cabinet),
relative to the fundamental of a -12 dBFS sine, all harmonics and their aliases, with the Jensen
cabinet: at 1.3 kHz the aliases stay at -73 dB (gain 7), -41 dB (10) and -37 dB (11), 27 dB and
more below the harmonics; at 3.1 kHz at -46 dB (gain 7), -32 dB (10) and -30 dB (11), at gain
10 and 11 above the few harmonics below Nyquist that the cabinet leaves (-33 to -35 dB). The
previous atan pedal had -84 dB and -42 dB at 3.1 kHz for gain 7 and 10 (with the C12K cabinet of
0.3.0): the triodes' even harmonics and the harder power-section clipping alias more. The author decided on 2026-12-03 that no oversampling is needed for now;
a 2x oversampler around the stages stays a later option.

## Silence gate

Silent input and output (at or below -80 dBFS) for 0.1 s stop the processing; the input is passed on, and the first louder sample starts it again at that sample. A Kick press opens the gate at once (a trigger may sound without any input; found on the device, where a kick on silence made no sound with the gate closed). The spring tank's tail keeps the gate open by itself (the output is measured too) until it is below -80 dBFS (`documentation/SilenceGate/`). Put abGate first in the chain: a guitar with its volume off is noise at about -80 dBFS, which keeps the gate open.

## Performance on the Dwarf

<!-- perf:begin -->
| Settings | CPU (points of mod-ui's DSP load) | Range over the cycles |
|---|---|---|
| defaults | 36.7 | 36.2 to 36.8 |
| preset Bright clean | 41.9 | 41.3 to 42.4 |
| preset Edge | 42.0 | 41.2 to 42.6 |
| preset Scooped | 38.3 | 37.7 to 38.5 |
| defaults, reverb quality econ | 23.5 | 23.0 to 24.0 |
| defaults, reverb quality off | 15.3 | 14.8 to 15.4 |
| defaults, three springs | 43.6 | 43.6 to 43.8 |
| defaults, one spring | 31.1 | 30.8 to 31.5 |
| silent input, defaults | 0.8 | 0.7 to 1.2 |

Memory: the plugin allocates 1106 kB when it is created (at 48 kHz, peak 1106 kB, nothing while it runs; counted by its memory probe on 2026-12-24); the binary is 114 kB. Xruns while processing: 0.

Measured 2026-12-24 with tools/jp.py perf: plugin 0.5.0, commit f7c248c+changes, MOD OS v1.13.5.3315, jackd 48000 Hz, 128 frames; input siggen white noise at -12 dBFS; median of 3 cycles of 6 s with and without the plugin.
<!-- perf:end -->

The spring reverb takes about 21 of these points at High (Reverb quality Off: 14.5 at the
defaults): two springs of 100 stretched allpass sections each, run all the time, also at
Reverb 0, so that the tail is there when the knob comes up. Three springs read 42.0 points in
all, one spring 31.6: from two springs on, the cascades run side by side, one section of all
springs as one vector. Econ (half the rate, 50 sections) takes about 9 points for the reverb,
23.4 in all: it saves about 60 % of the reverb's cost, less than the cascade's three quarters,
as the half-band pair, the recovery tube and the return stay (on the Mac: 184 ns per sample for
the reverb at High, 77 ns at Econ). Both tanks are made when the plugin is created: 1106 kB in
all. With the tank's wide-band
series as well (200 more sections per spring) the pedal overran the Dwarf (36 to 62 xruns in 6 s),
so that series is left out (the author, 2026-12-03); chirp straightening stays a later option. The tube stages cost about six times the
previous pedal (0.1.1, atan drive: 2.4 to 2.5 points). The presets with more gain cost more: the
power stage's Newton solve takes more steps when the feedback loop is driven. On the Mac: 45 us
per 128 frames at High, 31 us at Econ and 21 us at Off on an Apple M-series core (0.1.1 took 1.9 us; the explore
summary, chord at the defaults).

## Tests

`tests/unit/Plugins/JaysTwinPedal_test.cpp` (pedal: small signals follow the linear chain of
stage gains and filters within 0.1 dB, the ADAA's treble loss, the volume mapping, the power
section distorting first, the probe after a loud burst, eleven louder than ten, exact level,
bright, block split while knobs and reverb settings move, reset to the rest state, Reverb 0
bit-exact dry, the cabinet switch, the wet level at Reverb 10, the linear Reverb pot, the dwell driving the driver
into clipping, the settings reaching the tank, the tail's T60 against Decay, the calibration at
44.1 and 96 kHz, the diffuser's lengths and the repeat of short damped notes, a kick crashing
through the wet path and silent at Reverb 0, only a rising edge kicking; reverb quality: Off
bit-exact Reverb 0 and deaf to the kick, Econ's sections and rate, its wet level within 0.2 dB of
High at 44.1, 48 and 96 kHz, its T60 and repeat, its kick, switches that stop the tail),
`tests/unit/Generators/TankKick_test.cpp` (the episodes' ranges over 500 seeds, half-sine pulses,
the end of an episode, a kick during a pulse, reset and seeds),
`tests/unit/Lv2/Lv2AdapterTrigger_test.cpp` (a press written during the run reaches the setter),
the DSP blocks' unit tests
(`tests/unit/Filters/Biquad_test.cpp`, `FenderToneStack_test.cpp`, `VolumeBright_test.cpp`,
`BiquadCascade_test.cpp`, `TwinCabinet_test.cpp` (each table against its target, no subsonic
boost, the switch), `RampedBiquad_test.cpp`,
`tests/unit/NonLinear/KorenTube_test.cpp`, `GridCoupling_test.cpp`, `TabulatedCurve_test.cpp`,
`TriodeStage_test.cpp`, `PushPullPowerStage_test.cpp`, `tests/unit/Filters/SpectralDelayFilter_test.cpp`,
`SpectralDelayBank_test.cpp`, `tests/unit/Reverbs/SpringReverb_test.cpp`, `tests/unit/Filters/HalfbandFir_test.cpp`)
and `tests/host/JaysTwin_test.cpp` (through the binary: TTL against the pedal, knob sweeps
and jumps without clicks (tone and gain on the dry amp, the Reverb knob), level against gain and
the presets, both cabinets' levels, Econ's level and Off against Reverb 0, aliasing, no subnormals in a decaying
tail, dry and with the reverb at High and Econ), and on the
device `tools/jp.py test-device jaystwin` (72 checks with `jaystwin_expected`: bypass exact; band
gains of white noise at -76 dBFS (-80 until the silence gate, which passes signals at or below -80 dBFS on unprocessed; the figures here were measured at -80) for seven settings at Reverb 0 or with reverb quality Off at
Reverb 10, one with the Bludotone cabinet,
within 0.1 dB of the Mac from 250 Hz up (2026-12-04: 0.025 dB with the Jensen, 0.087 dB with the
Bludotone, at 250 Hz on its low hump) and within 0.5 dB at 125 Hz (once 0.57 dB at bass 0, mid 10, treble 0 on 2026-12-03, 0.19 dB in the next
run: the scatter of this band; once a coherence of 0.9989 against 0.999 from 250 Hz up), 63 Hz reported only (the meter cannot resolve the steep
low cut of the cabinet and the 141 Hz highpass there: coherence 0.96 to 0.99, the gain scatters
by up to 0.8 dB between windows; at 125 Hz the coherence is 0.989 and up); the level of a driven
237 Hz sine at -12 dBFS at gain 0, 5, 10 and 11 within 0.001 dB of the Mac; the same sine with the
reverb (Reverb 10 and 5, dwell +12 at gain 7, three springs, reverb quality Econ; decay 1.2 s,
after the tank has emptied) within 0.001 dB of the Mac; three kicks on silence at Reverb 10, each crashing (the same
peaks as on the Mac); treble, gain and reverb jumps within 1.3 times the steady
step; extremes, silence after noise without denormals, addressing, xruns; the CPU is reported,
not judged).

## Sources

1. D. T. Yeh and J. O. Smith, "Discretization of the '59 Fender Bassman Tone Stack", DAFx-06,
   https://ccrma.stanford.edu/~dtyeh/tonestack/ (the closed form; the same formulas in Faust's
   `tonestacks.lib`, https://github.com/grame-cncm/faustlibraries/blob/master/tonestacks.lib).
2. R. Robinette, AB763 model differences and the Twin Reverb layout,
   https://robrobinette.com/AB763_Model_Differences.htm,
   https://robrobinette.com/images/Guitar/AB763_Models/AB763_Twin_Reverb_Layout_DIYLC.pdf
   (component values, bright cap, mid pot, the reverb send, driver, transformer and return).
3. Fractal Audio Systems, FM3 cabinet library (the factory cabs "2x12 DOUBLE VERB" and
   "2x12 Bludo ASW 57", measured through the FM3; link and archive in `docs/references.md`).
4. R. Bristow-Johnson, Audio EQ Cookbook,
   https://webaudio.github.io/Audio-EQ-Cookbook/audio-eq-cookbook.html.
5. Cabinet simulation using biquad filters (the idea: a few biquads after a measured curve),
   http://www.redfelineninja.org.uk/daniel/2012/08/cabinet-simulation-using-biquads-filters/.
6. AbacDsp, `src/includes/Filters/Biquad.h`, `src/includes/NonLinear/` (the tube stages) and
   `src/includes/Reverbs/SpringReverb.h` with `Filters/SpectralDelayFilter.h` and `SpectralDelayBank.h` (the tank), ported, https://github.com/scjurgen/AbacDsp (provenance in `docs/references.md`).
7. N. Koren, "Improved vacuum-tube models for SPICE simulations", Glass Audio 8(5), 1996 (the triode and
   pentode equations and the tube parameters; link and archive in `docs/references.md`).
8. J. Pakarinen and D. T. Yeh, "A Review of Digital Techniques for Modeling Vacuum-Tube Guitar
   Amplifiers", Computer Music Journal 33(2), 2009 (grid current and bias shift, blocking).
9. J. Parker, V. Zavalishin and E. Le Bivic, "Reducing the Aliasing of Nonlinear Waveshaping
   Using Continuous-Time Convolution", DAFx-16, 2016 (first-order ADAA).
10. J. Parker, "Efficient Dispersion Generation Structures for Spring Reverb Emulation", EURASIP
   Journal on Advances in Signal Processing 2011, 646134, https://doi.org/10.1155/2011/646134
   (the tank's structure).
11. H. Gamper, J. Parker and V. Välimäki, "Automated calibration of a parametric spring reverb
   model", DAFx-11, https://www.dafx.de/paper-archive/2011/Papers/39_e.pdf (the spring's values).
12. R. Robinette, "How the AB763 Deluxe Reverb works",
   https://robrobinette.com/How_The_AB763_Deluxe_Reverb_Works.htm (the reverb send, driver,
   recovery and mix; the node that powers the reverb transformer).
13. Mojotone, "Reverb tanks FAQ", https://www.mojotone.com/blog/reverb-tanks-faq (tank type and
   decay codes; archive link in `docs/references.md`).
14. J. Dattorro, "Effect Design, Part 1: Reverberator and Other Filters", JAES 45(9), 1997,
   https://ccrma.stanford.edu/~dattorro/EffectDesignPart1.pdf (the input diffuser's lengths and
   gains, figure 1 and table 1).
15. R. Elliott, "Care and Feeding of Spring Reverb Tanks", https://sound-au.com/articles/reverb.htm
   (a bump makes the transducers noisy; the mechanism behind the kick; archive link in
   `docs/references.md`).
16. mod-host, `src/effects.c` (trigger ports returned to their default after each run; pinned
   link in `docs/references.md`).
