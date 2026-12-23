# Plan: Jays Bman

A finished plan moved out of `docs/roadmap.md`. Its sections keep their names; the state of every plan is in the index of `docs/roadmap.md`.

## Jays Bman

A simple Fender Bassman 5F6-A (tweed, 4x10) from biquads, built from the blocks of Jays Twin (plan of 2026-12-02,
`.claude/done/done-jays-bman-plugin.md`): the 5F6-A tone stack (the Yeh closed form with the Bassman values: bass pot 1M, mid 25k,
treble 250k, slope 56k, 250 pF and two 0.02 uF, with the amp's source 1.3k and load 1M), the atan drive, a 4x10 open-back
cabinet fitted to the Jensen P10R curve, level. No bright cap; face as Jays Twin: bass, mid, treble over gain, level. The author chose the amp
among the Bassman, an Ampeg SVT and a Baxandall head; the stack values come from the Bassman schematic, with the
Yet Another Tonestack Calculator (https://tonestack.yuriturov.com) as the cross-check.

| Step | Content | Status |
|---|---|---|
| 1 | Decision, sources and reference numbers, no plugin code: `documentation/JaysBman/` (values and sources, `p10r_8ohm.csv` taken from Jensen's page), rows in `docs/references.md`; `yatsc_bassman_5f6a.csv`, the YATSC model's response at 15 pot settings with and without its source (1.3k) and load (1M): the ideal model equals our closed form within 0.001 dB, the source and load change the response by up to 3.4 dB (1.4 dB rms at 5/5/5), the question step 2 decides | done |
| 2 | DSP blocks with unit tests: `c_toneStackBassman5F6A` and `toneStackAnalogLoaded()` (source and load, derived by `documentation/JaysBman/derive_tonestack.py`) in `FenderToneStack.h`, `BassmanCabinet.h` (P10R fit, `fit_cabinet.py`, assumed open back), tests, explore program, charts and README in `documentation/JaysBman/` | done |
| 3 | The pedal `plugins/jaysbman/` (JSON, `JaysBmanPedal.h`, per-pot tapers: bass audio, mid and treble linear; no highpass before the drive; makeup +5.1 dB, trim -3.6 dB), unit tests (`JaysBmanPedal_test.cpp`), host tests (`JaysBman_test.cpp`: sweeps without clicks, level against gain and presets, aliasing, low notes against the designed chain, no subnormals), `tests/host/JaysBmanExpected.cpp`, `docs/plugins/jaysbman.md`, README | done |
| 4 | Dwarf build, `perf`, device test (`test_jaysbman.py`), snapshot, definition of done; the author's listening test with a bass on the Dwarf | done except the listening test |

Measured in step 2: the derived loaded closed form equals a nodal analysis of the loaded circuit within 2e-6 dB (end stops
included) and Yeh and Smith's formula without source and load within 1e-14 dB; the Bassman set equals the YATSC model within
0.0009 dB (30 rows x 31 frequencies); the amp's source and load lower the stack by 1.9 dB at 20 Hz, 1.3 dB at 300 Hz and 0.8
dB at 5 kHz at 5/5/5 (up to 3.4 dB with the treble up), which is why the block models them; with all knobs at 5 the stack is
-8.2 dB at 40 Hz, -13.0 dB at 700 Hz, -6.6 dB at 4 kHz; cabinet fit 1.15 dB rms over 30 Hz to 8 kHz, at most 4.5 dB up to
6 kHz (the measured curve's 10 dB step at 1.8 to 2 kHz), level 95.4 dB SPL, with the open back (80 Hz, assumed as for the Twin)
-28.2 dB at 40 Hz; a highpass in front of the drive changes the third harmonic of a 40 Hz note by 1.4 dB at 20 Hz and by
4.6 dB at 40 Hz at a cost of 0.7 and 2.3 dB in level, and the stack already blocks DC, so the plan's highpass before the drive
is dropped (a voicing option above 40 Hz); the headers compile with the device's GCC 9.4 (`-Wall -Wextra -Wpedantic -Wshadow
-Wconversion`, no warnings); all 1240 tests, ASan on the DSP tests and `dev-warnings.sh` clean.

Measured in steps 3 and 4: the defaults (gain 3, level 0) are as loud as a bass chord peaking at -12 dBFS (0.005 dB apart in
RMS), gain 0 to 10 adds 19 dB, the presets lie within 0.4 dB of the defaults; knob sweeps and jumps stay within 1.13 times the
largest steady step (bass); aliases of the drive at gain 10 -100 dB (410 Hz) and -59 dB (1.3 kHz) re fundamental, at gain 7 -97 dB
or lower; low notes through the binary equal the designed chain within 0.003 dB: at the defaults 98 Hz +8.0 dB, 55 Hz -10.9 dB, 41 Hz
-21.6 dB, 31 Hz -33.0 dB; the device matches the Mac within 0.048 dB in the band gains from 250 Hz up (0.21 dB at 125 Hz, 63 Hz
reported only, up to 0.59 dB) and within 0.005 dB in the drive levels; no xruns; 2.1 to 2.3 points of mod-ui's DSP load at 256 frames
(jackd now runs at 256 frames, the Twin's row was measured at 128: the two rows are not comparable), binary 18 kB, 0.8 kB of memory.
With every control at its maximum, white noise at -12 dBFS peaks at +20.2 dBFS (Level +12 dB, gain 10, the cabinet's +10 dB
presence region): the device test's sanity ceiling is 24 dB for this plugin.

Open (Jays Bman): the author's listening test with a bass on the Dwarf. The cabinet takes the low end down hard (41 Hz is 30 dB
below 98 Hz at the defaults: the P10R curve falling 12 dB per octave below 100 Hz and the assumed 80 Hz open back); if the low E
sounds too thin, the open-back corner (`c_bassmanOpenBackHighpassHz`) is the first thing to change, then the fit below 100 Hz.

Possible later extension (the author, 2026-12-02): a dry/driven blend, so that the low end stays clean while the highs
break up. Not in the plan.

## Jays Bman compressor

A compressor as the first stage of Jays Bman and a Reggae preset (plan of 2026-12-02,
`.claude/done/done-jays-bman-compressor-reggae.md`). Decided by the author: before the amp; all controls (Threshold, Ratio, Attack,
Release, Makeup); off by default; no knob on the pedal face (it has room for six, the five compressor controls are in the
settings); the compressor of AbacDsp's `incoming/DSP/DynamicRangeCompression.cpp` rewritten as needed, not every option kept.
Chain: in -> compressor -> makeup -> tone stack -> drive -> cabinet -> level -> out.

| Step | Content | Status |
|---|---|---|
| 1 | DSP blocks with unit tests and documentation: `dsp/Analysis/EnvelopeFollower.h` (`PeakEnvelopeFollower`), `dsp/Dynamics/Compressor.h` (`compressorGainDb()`, mono RMS-detector compressor), tests (the curve against the cases of AbacDsp's test), `documentation/Compressor/` (curve, attack and release, detector against low notes), provenance and paper rows in `docs/references.md` | done |
| 2 | In the pedal: ports threshold, ratio, attack, release, makeup (no face knobs), the compressor values in every preset, preset Reggae (bass 10, mid 0, treble 0, gain 2, threshold -30 dB, ratio 4, attack 20 ms, release 200 ms, makeup +6 dB), unit and host tests, `documentation/JaysBman/` (Reggae chart) | done |
| 3 | Dwarf build, device test (compressor levels, jumps of ratio and makeup), `perf`, snapshot, definition of done, `docs/plugins/jaysbman.md`, README; the author's listening test of the compressor and Reggae on the Dwarf | done except the listening test |

Measured: the detector decided on measurement. A peak follower (what AbacDsp's compressor has without its RMS option) ripples
the gain of a 40 Hz sine at -12 dBFS (threshold -30 dB, ratio 4, attack 20 ms, release 100 ms) by 0.32 dB with harmonics at
-40 dB; the RMS stage (mean square, 20 ms) 0.03 dB and -60 dB (98 Hz: 0.13 dB and -47.7 dB against 0.005 dB and -75.8 dB). The
sidechain low cut of the source (150 Hz) makes the compressor deaf to the notes below it (0 dB of gain change for 40 Hz,
against -12.2 dB), so it was not ported; the RMS stage sets a floor of about 20 ms on the attack (90 % of the gain change after
29, 46 and 148 ms at attack 5, 20 and 100 ms). Ratio 1 with makeup 0 dB is bit for bit the plugin as it was (checked against
the committed version of the pedal over five presets and a knob move); a compressor test found that smoothing the ratio itself
clicked (the gain in dB is linear in 1/ratio: 0.3 dB per sample at the first samples of a move away from 1), now smoothed as
its reciprocal (largest step of a ratio sweep 1.07 times the largest steady step, was 2.1). A 20 dB level step at the input
leaves 5.0 dB at the output at ratio 4 (19.9 dB with the compressor off). Reggae is -0.15 dB from the defaults on the bass
chord (compressor reduction about 7 dB at the chord's level); against the defaults its tone stack and cabinet give +6.3 dB at
41 Hz, +4.0 dB at 98 Hz, -4.2 dB at 1 kHz and -17.3 dB at 3 kHz. Device: the compressor's level for three settings within 0.005
dB of the Mac, ratio and makeup jumps within 1.3 times the steady step, band gains with the makeup within 0.14 dB (125 Hz) and
0.005 dB from 250 Hz up, every control at its maximum peaks at +21.3 dBFS (Mac +20.8: makeup +24 dB), no xruns. CPU 2.8 to 2.9
points of mod-ui's DSP load with the compressor off (2.1 to 2.3 before the compressor; the detector runs also at ratio
1) and 3.5 with Reggae (a log and a pow per sample more), 1.0 kB of memory, 22 kB binary: statistics, nothing optimised. All 1285 tests, ASan on the new tests,
`dev-warnings.sh` clean.

Open: the author's listening test of the compressor and the Reggae preset on the Dwarf (the compressor values of the preset
are a first proposal), after which the plan file gets the prefix `done-`. The compressor's attack floor (RMS stage) is a
design decision that can be revisited: a shorter RMS time constant or a hybrid detector for a faster attack costs ripple on low
notes (`documentation/Compressor/`).
