# Plan: Jays Twin and its split plugins

A finished plan moved out of `docs/roadmap.md`. Its sections keep their names; the state of every plan is in the index of `docs/roadmap.md`.

## Jays Twin

A Fender Twin Reverb (AB763) for guitar (plan of 2026-10-16): the real tone stack (Yeh closed
form, AB763 values), the bright cap across the volume pot (follows the gain knob, a setting
without face control), a 2x12 cabinet, level. Face: bass, mid, treble over gain, level. Steps 1 to
3 built it with an atan drive and a cabinet fitted to the Jensen C12K datasheet curve with an
assumed open back; since 0.2.0 the drive is the amp's tube stages (section "Jays Twin overdrive"),
since 0.4.0 the cabinet is one of two fitted to FM3 measurements (section "Jays Twin cabinets").
Charts and method in `documentation/JaysTwin/README.md`.

| Step | Content | Status |
|---|---|---|
| 1 | DSP blocks with unit tests: `Biquad.h` (port), `BilinearTransform.h`, `FenderToneStack.h`, `VolumeBright.h`, `BiquadCascade.h`, `TwinCabinet.h` (C12K fit), `NonLinear/AtanDrive.h`; traced C12K curve, cabinet fit, charts | done |
| 2 | The pedal `plugins/jaystwin/` (JSON, `JaysTwinPedal.h`, smoothing, tone stack makeup gain, gain mapping, output trim), `RampedBiquad.h` (coefficient ramps between designs), pedal unit tests, host tests (sweeps without clicks, level against gain and presets, aliasing at high gain, no subnormals), `docs/plugins/jaystwin.md`, README; host tests discovered when ctest runs | done |
| 3 | Dwarf build, `perf`, device test (`test_jaystwin.py`, `jaystwin_expected`), snapshot, gain up to eleven; the author's listening test in Reaper (2026-10-16: sounds ok for now) | done |

Measured in step 1: closed form against a nodal analysis of the circuit 1.6e-12 dB; digital
against analog at the warped frequency 6e-4 dB (48 kHz), the warp up to 5 kHz 0.28 dB;
cabinet fit 0.68 dB rms over 30 Hz to 8 kHz (at most 2.4 dB up to 6 kHz); all headers compile
with the device GCC 9.4 (`-Wall -Wextra -Wpedantic -Wshadow -Wconversion`, no warnings).

Measured in step 2: small signals follow the designed chain within 0.02 dB; the defaults are
as loud as the input (a chord peaking at -12 dBFS, 0.2 dB apart in RMS), gain 0 to 10 adds
21 dB, the presets lie within 0.3 dB of the defaults; knob sweeps and jumps stay within 1.17
times the largest steady step (treble; designs applied at once every 16 samples made 3.1
times, hence the coefficient ramps, which equal a redesign per sample within 0.03 %); aliases
at gain 10 -98 dB (1.3 kHz) and -42 dB (3.1 kHz) re fundamental, at gain 7 -84 dB or lower;
1.9 us per 128 frames on the Mac.

Measured in step 3: 0.5 to 0.7 points of mod-ui's DSP load (defaults and presets), binary
22 kB, no xruns; the device matches the Mac within 0.054 dB in the band gains from 250 Hz up
and within 0.001 dB in the drive levels (47 checks). The author asked for the gain to go up
to eleven (Spinal Tap): 0 to 11, 3.6 dB of drive per step, the bright cap ends at 10.

The drive was replaced by the tube stages (section "Jays Twin overdrive", which also handles
their aliasing), the C12K cabinet and its assumed open back by two cabinets fitted to
measurements of the author's FM3 (section "Jays Twin cabinets").

## Jays Twin overdrive

The drive of Jays Twin becomes the stages that distort on a turned-up AB763 Twin Reverb, with their dynamics,
instead of one memoryless atan (plan of 2026-12-03, `.claude/done/done-jaystwin-overdrive.md`). Decided by the author: the
current drive is too simple and not dynamic; the stage blocks are implemented and documented in AbacDsp
(`src/includes/NonLinear/`) and ported back; sag and bias-shift amounts fixed from the circuit, no new controls;
this plan before the spring reverb (section "Jays Twin spring reverb" below). Face unchanged.

| Step | Content | Status |
|---|---|---|
| 1 | Diagnosis and targets, no plugin code: `documentation/JaysTwin/twin_stages.py` (the AB763's vibrato channel with Koren's tube models: operating points, gains, static curves, where each stage distorts against the volume, harmonics, time constants), README section "Overdrive: what the amp does", source rows in `docs/references.md` | done |
| 2 | AbacDsp: stateful stage blocks in `src/includes/NonLinear/` (`KorenTube.h`, `GridCoupling.h`, `TabulatedCurve.h`, `TriodeStage.h`, `PushPullPowerStage.h`), first-order ADAA, tests, `documentation/NonLinear/TubeStages/`; AbacDsp commit after the author approves its message | done (AbacDsp `70bae0c`; the exact rest state found in step 4: `d981f44`) |
| 3 | jaypacks: C++17 ports into `dsp/NonLinear/` (`KorenTube.h`, `GridCoupling.h`, `TabulatedCurve.h`, `TriodeStage.h`, `PushPullPowerStage.h`) with their 29 tests (also green under `mac-asan`), provenance rows (AbacDsp `70bae0c`, since step 4 `d981f44`) | done |
| 4 | The pedal (0.2.0): `JaysTwinPedal.h` with V2A, tone stack, volume and bright, V2B, V4B, channel mix and 141 Hz highpass, power section, cabinet; 1 V per full scale, Gain 0 to 10 = the pot from 1.5 to 10, 11 = x 1.5; presets re-levelled; exact rest state of the stages (AbacDsp `d981f44`, ported back); unit tests rewritten, host tests and `jaystwin_expected` adapted; `documentation/JaysTwin/` charts (THD per stage, burst, levels, intermodulation of a fifth, chain); A/B renders in `scratch/twin-ab/` (gitignored); docs | done |
| 5 | Dwarf build, device test, `perf`, snapshot check, definition of done; the oversampling decision (the author, 2026-12-03: none needed for now) | done |

Measured in step 1 (static, 440 Hz, tone stack 5/5/5): 12AX7 stages bias at about 1.3 mA and -2.1 V, gains V2A 47.7,
V2B 59.0, V4B 57.3, asymmetric (soft towards cutoff, a hard stop at about +2 V of grid drive where grid current
starts); the power section gives 20.7 dB open loop and 16.7 dB with the feedback (loop gain 4.0 dB) and then a hard
ceiling when the power grids reach 0 V. The power section distorts first: 10 % THD from volume 3 up (at volume 5 at
414 mV at the guitar jack, at 7 at 160 mV, at 10 at 41 mV); the mixer stage V4B is second from volume 7 (1.3 V at 7,
335 mV at 10); V2B, where the plugin's atan sits, is last (3.5 V at 7, 0.9 V at 10); V2A 10 % at 1.46 V at any
volume. A triode stage starts with the 2nd harmonic (-40 dB at 1 % THD, -20 dB 20 dB above), the atan has none.
Dynamic states: power grids charge in about 3 ms and recover in 22 ms, V4B's input 77 ms, cathode caps 20 to 38 ms.
The static model has no sag and no screen drop (170 W where the amp is rated 85 W).

Measured in step 2 (AbacDsp `documentation/NonLinear/TubeStages/README.md`, 48 kHz): the C++ stages reproduce step 1
(V4B 1.2947 mA, gain 57.27, 1 % THD at 0.211 V at the grid; inverter operating point to the digit; power section
10.79 open loop, 6.807 closed). The stages carry the dynamics: after 200 ms of 8 V at the inverter grid the power
grids hold 51 V and 46 V of bias shift, a 1 kHz probe comes back at 0.97 of its gain 6.82 for 10 ms, 5.77 after
50 ms, 6.82 after 200 ms (crossover gap and recovery); on a falling level both stages distort more than on a rising
one. The push-pull pair is separable (0.0035 % against the coupled solve), the feedback is solved per sample without
a loop delay. Aliasing: first-order ADAA gains about 7 dB; a hard-driven 12AX7 stage stays above -60 dB re the
harmonics from about 600 Hz up (-57.9 dB at 770 Hz, -34.5 dB at 4.6 kHz), the power section is below -108 dB up to
1.2 kHz and -62 dB at 4.6 kHz. A 2x oversampler is not needed for now (the author, 2026-12-03).
Cost on the Mac: 16 ns per sample for a triode stage, 152 ns for the power section.

Measured in step 4 (`documentation/JaysTwin/README.md`): for 250 mV at the input the power section reaches 10 % THD
from Gain 5.5 (2.1 % at 3, 19 % at 7), V4B 1.8 % at 7 and 7.2 % at 10, V2B 3.4 % at 10; a quiet probe after 200 ms of
800 mV comes back 19 dB lower after 10 ms (Gain 5), -3 dB after 50 ms, recovered after 200 ms; a chord rises by 36 dB
from Gain 0 to 11 (the previous pedal 21 dB) and saturates above 7; a fifth at Gain 5 has intermodulation products at
-20 dB (previous -25 dB). Small signals follow the linear chain within 0.1 dB; the ADAA costs -1.6 dB at 5 kHz. Aliases
at 3.1 kHz -41 dB (Gain 7) to -28 dB (11), above the harmonics that the cabinet leaves, at 1.3 kHz 30 dB and more below
them: input for the oversampling decision. 560 kB of tables per instance, nothing allocated in `run()`; 36 us per 128
frames on the Mac (0.1.1: 1.9 us).

Measured in step 5: the Dwarf build passes its checks (GCC 9.4, exports, symbol versions, modgui); the device test
passes 46 checks (band gains within 0.088 dB of the Mac from 250 Hz up, the driven 237 Hz levels within 0.001 dB, no
denormals; the 125 Hz coherence limit lowered to 0.98 because the 141 Hz highpass steepens the low cut, and the CPU
check turned into a report). `perf`: 17.9 points of mod-ui's DSP load at the defaults, 19.6 to 22.9 for the presets
(0.1.1: 2.4 to 2.5), 547 kB, binary 58 kB, no xruns. The author's decision on the aliasing at high notes and high
gain (3.1 kHz): no oversampling needed for now.

## Jays Twin spring reverb

Jays Twin gets the spring reverb of the AB763 (plan of 2026-12-03, `.claude/done/done-jaystwin-spring-reverb.md`), implemented
and documented in AbacDsp, then ported. Decided by the author (2026-12-03): one loop per spring with a stretched
allpass cascade (spectral delay filter), 2 to 4 springs on a near-identity matrix, no modulation at the start, the
weak wide-band chirp series optional; the amplitude dependence from the 12AT7 driver as a tube stage and from the
transformer's saturation in the send, the latter only with a citable model; a Reverb knob on the face (the sixth, 0
exactly dry) and three settings without face controls: spring type (parameter sets), decay, dwell (send level); the
efficient form (chirp straightening, multirate) only if the Dwarf's numbers call for it.

| Step | Content | Status |
|---|---|---|
| 1 | AbacDsp: `Filters/SpectralDelayFilter.h` (stretched allpass cascade, fractional stretch through a Thiran allpass, group delay and response in theory) with tests; `documentation/Reverbs/Spring/` part 1: six structures on an impulse and a plucked note, chirp times, echo period and contrast; the answer to the FDN question | done (AbacDsp `dcf91d6`) |
| 2 | AbacDsp: `Reverbs/SpringReverb.h` (per spring a main loop with the spectral delay filter, 40 Hz DC blocker, one-pole damping and 8th-order lowpass at fC, and an optional wide-band loop; up to four springs on Givens rotations; decay with a ratio for fC), 9 tests, documentation part 2 (impulse responses, T60 against frequency, tail, cost); AbacDsp commit after the author approves its message | done (AbacDsp `27228a4`) |
| 3 | jaypacks: C++17 ports `dsp/Filters/SpectralDelayFilter.h`, `dsp/Reverbs/SpringReverb.h` with their 15 tests (also green under `mac-asan`, the headers compiled with GCC 9.4), provenance rows (AbacDsp `27228a4`) | done |
| 4 | Jays Twin with the tank (0.3.0): port `reverb` (face, sixth knob), settings `spring`, `decay`, `dwell`; send, driver, tank, recovery and return in `JaysTwinPedal.h`; presets, 7 new unit tests and 1 host test, `documentation/JaysTwin/` (reverb charts), plugin page, snapshot | done |
| 5 | Dwarf build, device test (53 checks: transfer at Reverb 0, four reverb levels against the Mac, reverb jumps), `perf` (46.5 points at the defaults, 48.6 to 52.0 for the presets, 0 xruns) and tables, snapshot (six knobs), Krachpedal site refreshed locally (jaystwin-0.3.0.zip, card text with the spring reverb); upload to server staging and the author's review | done except the upload |
| 6 | The author's listening on the Dwarf (2026-12-03): Reverb 2 much too strong, a fast repeat on short damped notes. Input diffuser in front of the tank (Dattorro's four input allpasses, lengths doubled, the author's choice), tank gain 16.5 dB lower (Reverb 0.3 of the first calibration sounded right for 2); 2 new unit tests, wet tests on the new level, charts (diffuser panel), docs, device test, `perf`, site zip | done except the upload |
| 7 | Kick ("rock the amp", asked by the author on 2026-12-03; a momentary switch, not a toggle): `dsp/Generators/TankKick.h` (seeded episodes of half-sine jolts: main bump, rattles, rock back) added at the tank's input after the diffuser, port `kick` (LV2 trigger, settings only), the generator's `trigger` property; the adapter reads trigger ports again at the end of `run()` (on the Dwarf half the presses were lost to mod-host's reset after the run). Full jolt first the driver's largest swing, then 10 times it after the author's listening (not heard at a low Reverb); 5 + 2 + 3 new unit tests, a generator test, kick charts, docs, device test (63 checks, three kicks), `perf` (47.3 points at the defaults, 49.0 to 52.7 for the presets, 992 kB), site zip | done except the author's listening to the new level and the upload |

Measured in step 1 (AbacDsp `documentation/Reverbs/Spring/README.md`, 48 kHz, one spring of a Leem Pro KA-1210 from
Gamper et al.: round trip 56 ms, fC 4300 Hz, 100 sections, a 0.62, loop gain -0.8, T60 1.73 s): the stretch for
4300 Hz is 5.6498 samples; one pass delays by 2.76 ms at DC, 10.95 ms at 3 kHz and 48.46 ms at fC; the running filter
matches the theory within 0.1 %, and the chirps of a spring loop arrive where the theory puts them (echo 5 within
1 ms). Eigenghost's 16-line tank turns every spring property into noise, also with a spectral delay filter in front of
it or in every line: echo contrast 4 to 6 dB from 0.4 s on, as decaying noise (4.2 dB). One spring loop keeps
61 to 91 dB, two springs on a near-identity rotation 14 to 18 dB (echo period 57 ms, autocorrelation 0.93), four
springs on a full Hadamard fall to noise level by 0.4 s. The tank is its own small structure: one loop per spring,
near-identity coupling, no full Hadamard.

Measured in step 2 (same README, part 2): the echo period at 1 and 3 kHz is the delay line plus one pass of the
cascade within 0.6 samples; the T60 follows the theory (pass over loop gain, with damping and DC blocker) within
3.2 % from 250 Hz to fC. With a flat loop gain, as in the papers, fC rings 1.8 times longer than the lows (3.15 s
against 1.74 s at a setting of 1.73 s); a damping ratio of 0.5 halves it at fC but also shortens 2 to 3 kHz (one
pole). The textbook DC blocker lifts the loop gain by up to 0.26 % and made a 1 ms loop at 100 s grow: it is scaled
to a peak gain of 1. A 40 s tail has no subnormal sample. Cost on the Mac per sample: one spring's main series
154 ns, two springs 331 ns; the wide-band series (200 sections, one serial chain) adds 717 ns per spring, so two
springs with both series take 1766 ns. The wide-band series is left out of Jays Twin (step 4, below); modulation
stays out.

Measured in step 4 (`documentation/JaysTwin/README.md`, "Spring reverb"): the send and return are the AB763's
(Robinette's layout): 500 pF into the 12AT7 driver (28.1 dB, two halves in parallel on the 125A20B's 25k), the tank,
the 12AX7 recovery (33.3 dB), 3 nF into the linear Reverb pot (401 Hz), 470k into V4B's grid node. No published
tank efficiency: the tank's output per secondary volt is set by the author's listening (step 6) to -50.2 dB, so that
Reverb 10 is 16.4 dB below the dry amp for the clean chord (within 0.3 dB at 44.1 and 96 kHz); Reverb 0 is bit-exact
dry. The driver is nearly linear at dwell 0 for a clean chord and compresses with dwell: at gain 7 on a chord at
-12 dBFS, +12 dB of dwell gives +7.2 dB of reverb. The tail falls at the Decay setting (T60 1.23, 1.95 and 3.24 s
for 1.2, 2 and 3.4 s). The
transformer's saturation stays out: a citable model (Jiles-Atherton, as in circuit simulation) exists, but no core
data of the 125A20B. Spring types: two springs (default), three, one, from the one calibrated spring of the
literature (the KA-1210 above) and the spread of AbacDsp's part 1; no short-tank set (no published values).
With the wide-band series the pedal overran the Dwarf (36 to 62 xruns in 6 s; 274 us per 128 frames on the Mac);
without it 46.0 points at the defaults, 0 xruns (one window; 0.2.0: 17.9), 98 us on the Mac. The author dropped
the series (2026-12-03). Memory 992 kB per instance with the input diffuser of step 6 and the kick of step 7 (547 kB before the reverb).

Measured in step 6 (same README section): the tail's envelope periodicity at the echo period (0 no repeat, 1 the
same envelope every round trip) for a note falling with 10 ms is 0.73 in the tank alone without the input diffuser
and 0.19 with it (30 ms: 0.54 and 0.19), the pedal's wet tail 0.60 before and 0.18 after (30 ms: 0.46 and 0.15).
Dattorro's lengths undoubled helped a click but not a longer note (0.59 to 0.61); doubled they help both. The wet
level does not change with the diffuser (allpasses).

Measured in step 7 (same README section): the first five kicks of the default seed on silence peak at -12.8, -19.8,
-19.3, -10.9 and -24.1 dBFS at Reverb 2 and at -2.1, -5.7, -5.5, -1.8 and -9.5 dBFS at Reverb 10 (Dwarf and Mac
identical); over a fading strum at Reverb 2 a kick stands 14 dB above the playing. With the jolt at the driver's
swing the kicks were 20 dB lower (-19 dBFS at Reverb 10); at 30 times the recovery tube and V4B clip and the kicks
sound alike. Before the adapter change 2 of 3 presses were lost on the Dwarf, after it 12 of 12 kicked.

## Jays Twin cabinets

Jays Twin's cabinet (the Jensen C12K datasheet fit with an assumed 80 Hz open back) becomes two cabinets
fitted to measurements of FM3 cab IRs, selectable in the settings (plan of 2026-12-04,
`.claude/done/done-jaystwin-two-cabinets.md`). Decided by the author (2026-12-04): per cabinet the power average of four
mic positions, smoothed to 1/6 octave; only the smoothed targets, the scripts and the biquad tables are committed,
never the IRs or the recordings; one chain of 8 biquads for both (only the values differ), fitted down to 35 Hz;
the setting Cabinet (settings only, default Jensen); a click when switching is accepted (nobody switches within a
song). The second cabinet was meant as a Twin with Greenbacks; the Fractal wiki shows the FM3's "2x12 Bludo ASW"
is a Bludotone oval-back cab with Austin Speaker Works speakers, so the setting carries the name Bludotone (the
author, 2026-12-04).

| Step | Content | Status |
|---|---|---|
| 1 | Targets: `documentation/JaysTwin/fm3_target.py` (recordings of `documentation/Recorder`, power average, 1/6-octave smoothing), `fm3_jensen.csv` ("2x12 DOUBLE VERB" MIX 091 and 123, R121, M160), `fm3_bludotone.csv` ("2x12 Bludo ASW 57" A, B, B Off-axis, D), chart `jt_fm3_targets.png` | done |
| 2 | Fit: `fit_cabinet.py` for both (HighPass, HighPass, 4 Peak, LowPass, LowPass; 35 Hz to 16 kHz, bounded roles); 6, 7 and 8 sections compared, 8 chosen; tight bounds chosen over wide ones (no sections working against each other) | done |
| 3 | Code (0.4.0): `TwinCabinet.h` (two tables, `TwinCabinetType`, `designTwinCabinet`, `setTwinCabinet`; open-back section gone), `JaysTwinPedal.h` (`setCabinet`: coefficients exchanged and the state cleared, both designs made in `setSampleRate`; output trim per cabinet -42.3 and -43.0 dB), port `cabinet` (settings only), preset Scooped re-levelled (-1.5 dB) | done |
| 4 | Presets and the cabinet: no research, the presets do not set the cabinet (the author, 2026-12-05) | dropped |
| 5 | Tests: `TwinCabinet_test.cpp` rewritten (each table against its target, no subsonic boost, falls above the data, the switch, other rates), pedal test of the switch, host test of both cabinets' levels | done |
| 6 | Documentation: `documentation/JaysTwin/` (explore program and charts for both cabinets, README), plugin page, references (Fractal wiki cab list with archive, smoothing, Nelder-Mead), `c12k_8ohm.csv` and `trace_chart.py` removed (git keeps them) | done |
| 7 | Device: `build-dwarf`, `test-device jaystwin` (with the cabinet), `perf` and tables; the author listens on the Dwarf; Krachpedal site refresh prepared locally | open |

Measured in steps 2 and 3 (`documentation/JaysTwin/README.md`, "Cabinet"): Jensen 0.94 dB rms from 35 Hz to 8 kHz
(worst 4.75 dB at 7.1 kHz), 1.62 dB to 16 kHz; Bludotone 1.07 dB rms (worst 4.37 dB at 1.4 kHz), 1.12 dB to 16 kHz;
wider bounds fitted the Jensen better only above 12 kHz with a +17.6 dB peak against a 2.1 kHz lowpass. 6, 7 and 8
sections: Bludotone 1.78, 1.36 and 1.08 dB rms, Jensen 1.19, 1.09 and 1.05 dB (35 Hz to 8 kHz). The defaults are as
loud as the input with both cabinets (-0.03 and +0.05 dB), the presets within 0.35 dB of the defaults with the
Jensen. Changed with the cabinet: Reverb 10 is 16.0 dB below the dry amp (16.4 with the C12K), kicks at Reverb 2
peak at -12 to -20 dBFS (was -11 to -24), aliases at 3.1 kHz -46 dB at gain 7 (was -41 dB).

## Jays Twin reverb quality

A setting to save CPU on the Dwarf, where the tank was about 28 of 48 points (plan of 2026-12-05,
`.claude/done/done-jaystwin-reverb-quality.md`). Decided by the author (2026-12-05): Reverb quality Off | Econ | High in the
settings, default High, the presets do not set it; Econ runs the tank at half the rate with fewer sections (both);
the tool `perf` measures settings beyond the presets.

| Step | Content | Status |
|---|---|---|
| 1 | `dsp/Filters/HalfbandFir.h` (Kaiser half-band FIR, polyphase decimator and interpolator, amplitude in theory), 6 unit tests, `documentation/Filters/Halfband/` (three lengths, the pair) | done |
| 2 | Jays Twin 0.5.0: port `quality`; Econ: diffuser, kick and tank at half the rate, 50 sections, trim -0.8 dB; Off: no wet path; both tanks made when the rate is set, a switch clears the wet path; 6 new pedal tests, 1 new host test, the subnormal test at Econ | done |
| 3 | Documentation: `documentation/JaysTwin/` ("Reverb quality", `jt_quality.png`), plugin page, README, references (half-band, Kaiser's formulas) | done |
| 4 | Device: `build-dwarf`, `test-device` (72 checks: Off at Reverb 10 against the dry amp, Econ's reverb level), `perf` with `EXTRA_SETTINGS` in `tools/device_tests/perf.py` (Econ and Off) and the tables; the author listens on the Dwarf (Econ against High, the number of sections); Krachpedal site after that | done except the listening and the site |

Measured (`documentation/JaysTwin/README.md`, "Reverb quality"; `docs/plugins/jaystwin.md`): on the Dwarf at the
defaults High 41.8, Econ 28.7, Off 20.3 points (Econ saves about 60 % of the reverb's cost; the half-band pair, the
recovery and the return stay), memory 1106 kB; on the Mac 415, 292 and 204 ns per sample. Econ's wet is within 0.01 dB of High's after a -0.8 dB trim (half the rate made it 0.80 dB louder, cause not
isolated), T60 1.96 s against 1.93 s at Decay 2 s, echo periodicity 0.04 (10 and 30 ms notes) against 0.07. Found on
the way: at half the rate the spectral delay filter cannot put the chirp's peak at 4.3 kHz (its whole delay plus a
first-order Thiran allpass for a fraction of 1 to 2 samples falls short below a stretch of 3 and jumps at 3), so all
springs of Econ peak at 4.0 kHz; High has the same on its second spring (4085 Hz set, 4000 Hz). A change to
`SpectralDelayFilter` (an AbacDsp port) is the author's decision.

## Jays Twin spring tank speedup

The tank's cost on the Dwarf, ported from AbacDsp (plan of 2026-12-16, `.claude/done/done-spectral-delay-shorter-chain.md`).
The transfer functions stay; a part is kept only if `perf` shows a gain on the device.

| Step | Content | Status |
|---|---|---|
| 1 | Shorter dependency chain in the allpass section of `dsp/Filters/SpectralDelayFilter.h` (AbacDsp `e7dda13`), a recorded-value test; `perf` also measures three springs and one | done, the author listens (High, Econ) |
| 2 | The springs' cascades side by side (`SpectralDelayBank`, AbacDsp `7b07c5c`), 4 tests of the bank, a recorded-value test of the reverb | done |
| 3 | The lanes of one section as one vector (GCC and clang vector extensions; not in AbacDsp) | done, the author listens (Two, Three and One, High and Econ) |

Measured in step 1, old against new at 128 frames on the Dwarf: defaults 51.0 -> 47.9 points, three springs 64.7 ->
60.2, one spring 38.1 -> 35.4, Econ 31.9 -> 29.9, Off 20.8 -> 19.1. Off does not run the changed code, so about 1.7
points of the difference are not the filter's (cause not isolated; the web UI was open for the old code and closed
during the new run): the filter's share at the defaults is about 1.5 points. On the Mac High goes from 668 to 503 ns
per sample.

Measured in step 2 against step 1: three springs 60.2 -> 53.0 points, defaults 47.9 -> 47.9, one spring 35.4 -> 36.7,
Econ 29.9 -> 31.2, Off 19.1 -> 20.5. Off and one spring do not run the bank and read 1.3 points higher, so that much
is a shift between the runs; counted out, the bank saves about 8.6 points with three springs, 1.3 with two at High and
nothing at Econ. Memory 1085 -> 1106 kB, binary 98 -> 110 kB. On the Mac High goes from 495 to 415 ns per sample.
GCC 9.4 does not vectorise the stretched lane loops; the springs' instructions are interleaved.

Measured in step 3 against step 2: defaults 47.9 -> 41.8 points, three springs 53.0 -> 48.4, Econ 31.2 -> 28.7,
presets 6.7 to 7.1 lower; Off (20.3) and one spring (36.9), which do not run the bank, within 0.2. The tank alone on the
Dwarf (two springs, High) takes 3.4 instead of 4.5 to 5.0 us per sample. Two-wide vectors only (two independent chains
for three springs) gained nothing with three springs and was not kept. On the Mac the pedal's time per sample stays
(the tank alone, outside the pedal, is about 38 % slower with clang).

## Jays Twin split

The three sections of Jays Twin as three plugins of their own, to be combined in the Dwarf's graph, for example as a
stereo amp (plan of 2026-12-16, `.claude/done/done-jaystwin-split-three-plugins.md`): Jays TwinPreamp (mono; V2A, tone stack,
volume and bright, V2B), Jays SpringTank (mono in; dwell, driver, diffuser, tank, recovery, a new Tone, Reverb, the
sum with the dry signal; since step 6 a second output with the wet alone), Jays TwinCab (stereo; per side V4B, power section, cabinet, level). The cut and the stereo
voicing follow AbacDsp's stereo Twin (`examples/jaystwin`, `2068d96`): two SpringTank instances with their springs'
round trips 3 % shorter and longer, the cabinet's left speaker with its peaks lower and deeper, the right one higher
and shallower. Decided by the author (2026-12-16): Jays Twin stays as it is (only its page gets a line pointing to
the three); SpringTank is a reverb plugin, the other two simulators; the spring settings may go beyond a real tank;
SpringTank's face Dwell, Tone, Reverb (as the Fender 6G15 Reverb Unit), Tone two shelving cuts with a neutral
centre; TwinPreamp gets a Level knob; Length and Spread continuous settings; no kick in SpringTank for now (see
"Next").

| Step | Content | Status |
|---|---|---|
| 1 | Research: the 6G15's tone network (Fender schematic, `docs/references.md`), the level between the plugins | done |
| 2 | Shared blocks in `plugins/twinparts/` (`TwinCircuit.h`, `TwinPreampBlock.h`, `TwinSpringTankBlock.h` with Tone and Length, `TwinPowerCabBlock.h`; copied from `JaysTwinPedal.h`, which stays), the speakers of a pair in `dsp/Filters/TwinCabinet.h` (AbacDsp `2068d96`); 5 new cabinet tests, 4 tests of the blocks | done |
| 3 | The three plugins (0.1.0, alpha; `plugins/jaystwinpreamp/`, `plugins/jaysspringtank/`, `plugins/jaystwincab/`) with unit tests (the chain against Jays Twin, Tone, Length, Decay, Dwell, Spread, stereo), host tests (the chain of the three binaries against Jays Twin's, sweeps, stereo channels; `Lv2Host.h` `processAll()` returns every output), `build-dwarf` of each | done |
| 4 | Documentation: `documentation/JaysTwin/` section "The split" (`TwinSplitExplore.cpp`, `split_tanks.py` after AbacDsp `be7c353`: TwinPreamp's level, Tone, the wet per Tone, the stereo tanks, Length, the speakers per Spread), plugin pages, README, references, snapshots, the see-also line in `docs/plugins/jaystwin.md` | done |
| 5 | Device: `*Expected.cpp` (`tests/host/TwinSplitExpected.h` shared, the stereo graph as `jaystwincab_expected --chain`) and device tests of the three (`tools/device_tests/twinsplit.py` shared; TwinCab's step `stereo` builds the stereo graph and leaves it loaded for playing), `perf` of each and of the stereo graph; the author listens | device tests and perf done; listening open |
| 6 | SpringTank wet output (0.2.0; plan `.claude/done/done-jaysspringtank-wet-output.md`): a second output Wet, the reverb after Tone and before the Reverb knob (at Wet level 0 dB what Reverb 10 adds to Out), and the setting Wet level (-24 to +24 dB, not on the face); Out unchanged, the chain still Jays Twin. Decided by the author (2026-12-17): Wet independent of Reverb; bypass a don't-care on Wet; the device test plays Out left and Wet right. Unit, host and device tests (`twinsplit.py` benches with any number of inputs and outputs; the generic host test `EveryControlReachesThePlugin` compares every audio output) | done; the author's listening to Wet open |

Found in step 1: the 6G15's return (Fender schematic, H-FA) is the 7025's plate on 100k, .1 uF into the Tone pot, 50k
linear, whose far end goes through .01 uF to ground; the wiper goes through 250 pF into the 250k Mixer (StewMac's
redraw says 100k for the pot; the Fender drawing is taken). The network's action, relative to Tone 10, is a first-order
shelf with its pole at 318 Hz (nodal analysis): in the 6G15, whose 250 pF leaves a wet rising up to about 3 kHz, that is
a treble control; in the Twin's wet path, highpassed at 401 Hz, it lowers the whole band above about 800 Hz nearly
evenly, a level rather than a tone. Not taken. Decided by the author (2026-12-16): Tone is two shelving cuts, not
faithful to a circuit: Tone 5 (centre) is neutral, the Twin's wet path; towards 0 a high shelf takes the sparkle out,
towards 10 a low shelf the low end, each down to -12 dB at the end of the knob; the corners sit inside the wet band
(401 Hz highpass of the return, 4.3 kHz fC of the tank) and are set in step 3, checked by the author's listening.
Level between the plugins: at Gain 3 V2B's plate swings 24.07 dB above the input for the test chord
(peak 3.85 V for an input peak of 0.239), so 16 V per full scale makes TwinPreamp's defaults as loud as its input.
TwinPreamp's output then rises with Gain from -22 dB (Gain 0) to +31 dB (Gain 11) against the defaults: at Gain 7
peak 1.6, at 10 peak 6.1, at 11 peak 8.9 times full scale. Between SpringTank and TwinCab that is no problem (floats),
into anything else it clips: hence TwinPreamp's Level knob (0 dB keeps the chain equal to Jays Twin; turned down it
also drives SpringTank's driver and TwinCab's power section less, like a master volume between them).

Measured in step 2: the three blocks chained through 16 V per full scale give Jays Twin sample for sample (1.5 s of the
test chord with the knobs moved halfway, six cases: presets, High, Econ and Off, both cabinets, 44.1, 48 and 96 kHz).
The speakers of a pair at spread 1 differ by 0.51 dB rms (Jensen) and 0.64 dB (Bludotone) from 35 Hz to 8 kHz, as in
AbacDsp; spread 0.5 and 2 give 0.26 and 1.00 dB (Jensen), 0.32 and 1.28 dB (Bludotone). A cookbook shelf at 0 dB is
not an exact identity as compiled (fused multiply-adds: up to 2.9e-6 against the input, none with
`-ffp-contract=off`), so the Tone shelves are skipped while Tone rests at 5.

Measured in step 3: the three pedals chained (in place, blocks of 1 to 256 samples, knobs moved halfway) and the three
built binaries chained in the host give both of TwinCab's outputs equal to Jays Twin sample for sample at Spread 0.
TwinPreamp at its defaults is -0.09 dB against the test chord. SpringTank: Reverb 0 and quality Off pass the input
exactly; each Tone setting is the wet of Tone 5 through the designed shelf (error -111 dB and less); tanks at Length -3
and +3 % correlate at 0.10 after a noise burst, their tails within 0.23 dB of Length 0's; Decay 0.5 and 10 s give a
T60 of 0.51 and 10.03 s below 1 kHz (broadband the tail rings longer near fC, as in the papers' model; in Jays Twin
the cabinet takes most of that away); Dwell +24 dB raises a quiet wet by 23.97 dB, a full-scale one by 10.6 dB (the
driver clips). TwinCab at Spread 1: left +0.21, right -0.23 dB against Spread 0 (Jensen; Bludotone +0.11, -0.12 dB),
left minus right -24 dB (Jensen) and -28 dB (Bludotone) below the signal; each input reaches only its own output.
Sweeps and jumps stay within the steady steps (largest ratio 1.21: Spread jumped between 0 and 2, a setting that
exchanges the cabinet's coefficients at once). After a loud chord at Gain 11 TwinPreamp's output settles to a constant
-145 dBFS (a recursive state one rounding step from rest; silence from the start gives 0), which TwinCab's inverter
highpass removes.

Found in step 4 (`documentation/JaysTwin/README.md`, "The split"), for the author's listening in step 5: the wet lies
within 10 dB of its largest value from 240 Hz to 4.6 kHz, so the low shelf at 500 Hz (Tone 10) takes only 0.94 dB of
the wet's energy between 400 Hz and 4.3 kHz, the high shelf at 2 kHz (Tone 0) 2.76 dB: a higher corner for the low
shelf would make Tone's right half stronger. Any two Lengths decorrelate the tails (below 0.08 from 0.1 % apart), so
the distance of the pair changes only how far the echoes sit apart. Length moves the decay: below 1 kHz the T60 holds
at Decay 3.4 s (3.36 to 3.42 s from Length -50 to +100 %) but not at 1 s (1.43, 1.09, 1.00 s); broadband shorter springs
ring much longer (Decay 3.4: 6.86, 5.07, 4.13 s), so a tail at Length -50 % is about 3 dB louder and at +100 % about
3 dB quieter than at Length 0.

Measured in step 5 (2026-12-16, all device checks pass): TwinPreamp's band gains within 0.091 dB of the Mac from 63 Hz
to 8 kHz (the largest at 63 Hz with Bass 10, the meter's most scattered band), its sine levels within 0.001 dB;
SpringTank's sine levels through the tank (eleven settings) within 0.001 dB; TwinCab's band gains within 0.049 dB from
250 Hz up, its levels within 0.002 dB; the stereo graph per side within 0.001 dB of the same graph on the Mac. The
tightest margin is Spread jumped between 0 and 2 on TwinCab's left side: 1.27 times the steady step against the limit
of 1.3 (1.21 on the Mac). CPU (`tools/jp.py perf`): TwinPreamp 4.2 points, SpringTank 19.8 (Econ 8.3, Off 0.8),
TwinCab 31.8; the stereo graph as a whole 57.8 to 57.9 points at High and 46.1 to 46.3 with both tanks at Econ, less
than the sum of the single figures (75.6), for a reason not known. Open: the author's listening (the Tone corners, the
stereo pair, Length and Spread).

Measured in step 6 (2026-12-17, all device checks pass): on the Mac Wet equals Out minus In at Reverb 10 within 7.5e-9
(one rounding of the sum) and Out is unchanged (the chain still Jays Twin sample for sample). On the Dwarf
SpringTank's sine levels (fourteen settings, Reverb 0 and Wet level -24 and +24 dB among them) are within 1.4e-6 dB of
the Mac on Out and 4.5e-5 dB on Wet; the closest jump margin is Dwell on Wet, 1.23 times the steady step; with every
control at its maximum Wet peaks at +21.2 dBFS (Wet level +24 dB). The stereo graph per side stays within 0.0006 dB of
the Mac, its CPU 58.2 points at High and 46.7 at Econ. CPU of SpringTank (`tools/jp.py perf`): see its page. Open: the
author's listening to Wet.

## Jays Twin power stage speedup

Jays TwinCab's CPU (plan of 2026-12-23, `.claude/done/done-twin-power-stage-speedup.md`): the power stage was about 80 %
of each channel and runs twice. Its loop is solved per sample by Newton's method, which took the slope from a second
evaluation. The output stays; a part is kept only if the Dwarf shows a gain.

| Step | Content | Status |
|---|---|---|
| 1 | Recorded outputs of the power stage as it was (small sine, loud burst, noise with and without antialiasing, antialiasing switched mid-signal, beyond the tables) | done |
| 2 | No second evaluation of a converged step, the antiderivative at the previous sample kept, `TabulatedCurve` multiplies by 1 / step | done |
| 3 | The Newton slope from the table lookups (`TabulatedCurve` hands out derivatives), 2 tests | done, the author listens |
| 4 | Device: benchmark of the three versions, device tests and `perf` of the four Twin plugins | done |

Steps per sample are unchanged (2.99 on noise at -12 dBFS, 1.63 on decaying notes), evaluations of the loop fell from
7.98 and 5.28 to 3.99 and 2.63. Against the code before, ahead of the cabinet, the power stage differs by -191 dB.

On the Dwarf, us per 128 frames at 48 kHz (a block lasts 2667 us), noise at -12 dBFS, a throwaway benchmark, median of
three interleaved runs on an empty graph:

| | before | step 2 | step 3 |
|---|---|---|---|
| power stage, one channel | 307 | 235 | 169 |
| Jays TwinCab `process()` | 691 | 581 | 444 |
| Jays Twin `process()` | 1053 | 965 | 928 |

`perf`, points at the defaults (before: the figures of 2026-12-17): Jays TwinCab 31.3 -> 19.7, Jays Twin 40.7 -> 35.3 (presets 6.3 to 7.7 lower), Jays
TwinPreamp 5.0 -> 4.3, Jays SpringTank 20.2 -> 20.2. The stereo graph of the split plugins, device tests of the same
day: 63.1 -> 47.1 points with both tanks at High, 50.6 -> 34.8 at Econ. No xruns.

The pedals' outputs cannot be compared below the cabinet's own noise: its float biquads differ from the same cascade
in double by -73 dB on a full-scale square, and one-bit changes of single input samples move the noise by as much.
