# Plan: Eigenghost, Eigenghost stereo input and Strangers Ghost

A finished plan moved out of `docs/roadmap.md`. Its sections keep their names; the state of every plan is in the index of `docs/roadmap.md`.

## Eigenghost refinements

The Eigenghost items of the author's `TODO.md` (plan of 2026-10-16): line bulge default 0.6
(early reflections first), a pre-delay (0 to 200 ms, default 20 ms), the diffuser in metres
(spread 3 and bulge 0.4 fixed) and a 0.5 Hz modulation on lines 4 and 5 with a depth in cents
(0 to 20, default 4). Pre-delay and depth are settings; the face stays as it is.

| Step | Content | Status |
|---|---|---|
| 1 | `dsp/BlockProcessors/BlockProcVibrato.h` (port, sine LFO, allpass interpolation), callback latency in `FdnTank`, unit tests | done |
| 2 | The pedal and JSON (bulge 0.6, pre-delay, diffuser in metres, modulation on lines 4 and 5, version 0.1.1), pedal and host tests, charts (new: modulation), docs | done |
| 3 | Dwarf build (version script for the exports), `perf`, device test (modulation check), presets Plate and Small room, fractional pitch; the author's listening test (also of the presets with the new defaults) | done, listening open |
| 4 | Wet default -30 dB (was -6), preset Wet levels lowered by 24 dB to keep their balance (Hall -30, Shimmer -28, Dark octave down -29, Plate -32, Small room -34), snapshot | done |

Measured in step 1: the vibrato's pitch deviation equals the set cents within 1 % (4, 10, 20
cents at 0.5 Hz); a depth-0 vibrato with its latency registered leaves the loop length exact
(T60 2.027 s against 2.028 s without); with two modulated lines a lossless tank loses 0.18 dB
(4 cents) and 0.41 dB (20 cents) over 10 s. Hermite interpolation (the plan) filtered the
lines on every pass (a 10 s decay fell to 8.2 s in the highs); the allpass, agreed with the
author, keeps them at 9.85 to 9.92 s.

Measured in step 2: the pre-delay moves the wet onset by exactly its samples, a change every
133 ms stays at -110 dB above 5 kHz; the depth smooths over 500 ms; with the new defaults the
first echo comes at 97.5 ms at diffusion 0 (pre-delay, diffuser 42 ms at 1.3 m, shortest line),
the echo density reaches 0.9 after 140 ms (308 ms without diffusion), the decay fits 0.491,
0.969, 2.79, 8.90 s for 0.5, 1, 3, 10 s (shorter mean lines: 17 instead of 12 passes per
second through the damped lines), wet level +1.2, +5.5, +8.3 dB, left/right correlation 0.09.
The modulation spreads a 1 kHz tail (outside +-3 Hz: 36 % at 0, 47 % at 4, 98 % at 20 cents)
but does not lower the strongest late-tail mode against the mean (18.3 dB at 0, 18.1 dB at 4
cents); the listening test decides.

Measured in step 3: 6.0 points of mod-ui's DSP load at the defaults (4.7 before the
refinements; 7.2 with `std::sin` per sample in the vibrato, which a cross-built benchmark
showed as 40 of its 49 us per 128 frames; now one sine per block and a rotation, 17 us); wet
levels on the device within 0.02 dB of the Mac; the modulation raises the residual beside a
held 1 kHz tone from -108.5 dB (depth 0) to +4.4 dB (20 cents). Presets "Plate" (dense after
30 ms, 2.56 s) and "Small room" (dense after 40 ms, 0.66 s) added at the author's request;
Pitch 1 and 2 take fractional semitones. The Dwarf build exports only `lv2_descriptor`
through `lv2/exports.map` (a `std::vector` member had become visible).

## Eigenghost stereo input

0.2.0 (the author, 2026-12-18): a second input, a setting Input (Mono, the default, or Stereo) and a drop-down Reverb
feed (Left+Right, Left, Right). Stereo keeps the dry sides; the reverb stays mono. Tests, device test and performance
done; listening open. Bypassed with only In L connected, the right output is silent.

## Strangers Ghost

A second reverb beside Eigenghost (the author, 2026-12-19): no pitch lines, a mono aux input into the reverb only,
entering before the pre-delay, before the diffuser or into the tank. The core is `plugins/ghostparts/GhostReverb.h`.

| Step | What | Status |
|---|---|---|
| 1 | Core moved out of `EigenghostPedal.h`; Eigenghost's output bit identical before and after (44.1, 48, 96 kHz) | done |
| 2 | Aux path with unit tests | done |
| 3 | Plugin `strangersghost`, host tests, silence gate subject | done |
| 4 | `documentation/StrangersGhost/`, plugin page, snapshot | done |
| 5 | Dwarf: device test, performance, listening | device tests and performance done, for Eigenghost on the shared core too; listening open |
