# Particklelay

Charts of the particle delay engine (`dsp/Delays/ParticleDelay.h`; plan in `docs/roadmap.md`, section "Particklelay").
The engine is one write-only delay line read by up to 64 particles, each with a distance, a signed rate, a life,
raised-cosine fades, a level and a pan that moves over the life. `ParticklelayExplore.cpp` writes the data and
`summary.txt`; all numbers here are from that summary (48 kHz, a line of 16 s = 768000 samples unless a chart says
otherwise). Regenerate with `dev-scripts/dev-docs-plots.sh Particklelay`. The exact behaviour (arrival to the sample,
the guard, the lifecycle) is in `tests/unit/Delays/ParticleDelay_test.cpp`.

## Fades

![fade](pd_fade.png)

A particle's gain over its life with a fade of 480 and of 4800 samples: a raised cosine in and out (Hann window,
`0.5 (1 - cos(pi x))`), exactly 0 at the first and at the last sample of a life and exactly 1 where a fade ends, so a
particle never starts or ends with a step. The gain is a chain of linear runs of at most 32 samples (at least 8 per fade,
so a fade of 32 samples has runs of 4); the values at the ends of a run are `1 - (remezCosP4(x) / remezCosP4(0))^2` (the
identity `0.5 (1 - cos(pi x)) = 1 - cos(pi x / 2)^2`, error of the polynomial 1.2e-3), and a sample costs one addition. The
measured gain follows the formula to 0.0093 for fades of 32 and 64 samples, 0.0086 at 100, 0.0088 at 255, 0.0027 at 480 and
0.0016 at 4800 (the chart's summary line: 0.003 for 480 and 4800); before step 3 of the optimization plan (a table of 257
values with linear interpolation) it was better than 0.0005.

## What the read does to a tone

![rate](pd_rate.png)

A sine is written into the line and a particle reads it back at a rate; the output tone is at `f * |rate|`. Top: the
level of that tone against what it should be; bottom: everything in the output that is not the tone, against the tone.

- At a whole-number rate (1, -1, 2, 4) the read position keeps the same fraction of a sample for the whole life, so the
  particle is a fixed fractional delay: no residual (below -134 dB), only the kernel's lowpass: -0.013 dB at 4 kHz,
  -0.195 dB at 8 kHz, -0.906 dB at 12 kHz and -5.72 dB at 20 kHz.
- At any other rate the fraction changes from sample to sample and the kernel's error becomes noise next to the tone:
  at the written frequency 1 kHz it is -91.3 dB, at 4 kHz -54.7 dB, at 8 kHz -35.4 dB and at 12 kHz -23.4 dB (rates 0.5,
  0.75, 1.5, 3.3 and -1.5 differ by less than 2 dB). The error depends on the frequency that was written, not on the
  rate. The level of the tone itself loses 0.008 dB at 4 kHz, 0.12 to 0.15 dB at 8 kHz and 0.55 dB at 12 kHz.
- There is no oversampling and no lowpass before a rate above 1: material written above `24 kHz / rate` folds back.
  The chart is made with a pure tone, which cannot show that; broadband material (noise, cymbals) at rate 2 does
  alias, and at rate 4 everything above 6 kHz.

So the engine is clean for what is written below about 4 kHz at every rate, and brightness is traded for noise above.
Whether that is wanted is for the listening; the rate range is limited to -4 to 4.

## The guard

![guard](pd_guard.png)

The read distance (samples behind the write head, on a log scale) over the life of five requests on a line of 20000
samples. The read head must stay between 4 samples (the interpolator reads up to two samples nearer than the distance, and
the write head must not overtake it) and the length of the line.

- Distance 1000, rate 3: the head closes in at 2 samples per sample, so the life is shortened from 5000 to 498, where
  the distance is 6 (the fade out ends the particle there).
- Distance 10, rate 4: it would arrive within 2 samples, which is shorter than the shortest life (64); the life stays at
  64 and the rate is limited to 1.094 (read distance 10 down to 4.094).
- Distances 19000 (rate -1) and 15000 (rate -4) run away from the write head and end at the end of the line: lives
  500 and 1000.
- Distance 10000, rate 0.5 fits: nothing changes.

Over a million random requests (distance -20 to 120 % of the line, rate -6 to 6, life 1 to 316000 samples on a log
scale) the life was shortened 61791 times, the rate limited or clamped to 4 in 428745, the distance clamped in 286308,
and 444213 were left as asked; the path of every one stayed between 4.000 and 768000.000 samples. A rate of 1 always
fits, so a request is never refused. The same invariant is checked sample by sample on the engine (and fails when the
shortening is removed, by mutation).

## Pan

![pan](pd_pan.png)

A particle that pans from -1 to 1 over 48000 samples: constant power (cos and sin over a quarter circle). The gains are
computed every 32 samples and ramped in between; the power stays within 0.038 dB of 0 over the life (the cosine and the sine are the polynomials
`remezCosP4` and `remezSinP3` of `dsp/Numbers/Approximation.h`, errors 6e-4 and 4.5e-3; the author accepted that the difference is not audible, 2026-12-22).

## A cloud

![cloud](pd_cloud.png)

White noise through a cloud of random particles (distance 0.1 to 2 s, rate 0.8 to 1.25, life 0.2 to 0.8 s, random pans,
each answered at once when it finishes), the power of the wet over the power of the input. At level 1 the wet grows
by 18.09 dB from 1 to 64 taps (10 log10(64) = 18.06 dB: uncorrelated particles add in power). A level of
`1 / sqrt(taps)` per particle keeps it at -2.54 dB for 1 tap and -2.51 dB for 64 (spread of the seven values
0.035 dB), which is the scaling of the wet that the plugin plan uses so that the Taps knob does not change the loudness.

## Cost

`ParticklelayBench.cpp` times the engine alone (no filters, no scripting, no adapter) per 128 frames at 48 kHz, one
`process()` call per sample, the best of three repeats of 6 s, white noise in, for 32, 50 and 64 taps (the worst cases;
the line is filled with 160000 samples of noise first, which covers the largest read distance). The budget of a block of
128 frames is 2666.7 us. Run on the Dwarf (cross-built with the toolchain's GCC 9.4 at -O3, started over ssh three times,
the median of the three runs, 2026-12-22; the routine is in `docs/working-with-claude-code.md`) and on the Mac for
comparison. "Playing": every tap has a particle with a life of 0.5 to 1.5 s, a random rate (0.5 to 2), pan sweep and
level. "Churn": lives of 64 samples (the shortest), so every particle is answered 750 times a second, with an answer at
once (no Lua). "Idle": the taps are asked for and never answered, so nothing plays (the cost of the loop over 64 slots
and of the noise source).

This is the baseline of the optimization plan (`docs/roadmap.md`, "Particklelay optimization"); the range is the lowest
to the highest of the three runs.

| Taps | Dwarf playing | Dwarf churn | Dwarf idle | Mac playing |
|---|---|---|---|---|
| 32 | 659 us, 24.7 % (635 to 696) | 775 us, 29.1 % (767 to 779) | 70.6 us, 2.6 % | 21.4 us, 0.80 % |
| 50 | 1045 us, 39.2 % (1040 to 1052) | 1169 us, 43.8 % (1149 to 1175) | 74.5 us, 2.8 % | 31.3 us, 1.17 % |
| 64 | 1318 us, 49.4 % (1314 to 1322) | 1471 us, 55.2 % (1419 to 1487) | 74.5 us, 2.8 % | 40.4 us, 1.52 % |

- One playing particle costs about 160 to 163 ns per sample at every tap count on the Dwarf, 4.9 ns on the Mac: the
  Dwarf is about 30 times slower. A block of 64 playing particles takes half of the Dwarf's time for a block, before the
  wet filters, the pedal and mod-host.
- Idle costs 71 to 75 us per block (2.6 to 2.8 %) at any number of taps, the loop over the 64 slots plus the noise
  source: the most that a list of playing particles could save at a low tap count.
- The shortest lives (churn) add 12 % at 64 taps: the engine's side of a request is cheap. What limits short lives is the
  Lua worker answering up to 750 requests per tap per second, not this block. The spread of the churn runs at 64 taps
  is 5 %, so a gain below that is not measurable there.
- Where the cost comes from is measured by the steps of the optimization plan, one change at a time (below).

### After each optimization step

Median of three runs on the Dwarf, us per block; every table of results starts with row 0, the baseline; the percentage is the
gain against the row before, a gain is only called one when the ranges of the runs do not overlap.

| Step | Playing 32 | Playing 50 | Playing 64 | Churn 64 | Idle 64 |
|---|---|---|---|---|---|
| 0 baseline (2026-12-22) | 659 | 1045 | 1318 | 1471 | 74.5 |
| 1 wrapped line (N + 4, the first 4 samples mirrored, no copy in `read()`) | 627 (-4.8 %) | 954 (-8.7 %) | 1192 (-9.6 %) | 1357 (-7.7 %) | 71.5 (not measurable) |
| 2 pan gains with `fastSinCos` | 647 (not measurable) | 975 (not measurable) | 1224 (not measurable) | 1348 (not measurable) | 76.8 (not measurable) |
| 2b pan gains with `remezCosP6` and `remezSinP5` (replaces step 2) | 636 (not measurable) | 961 (not measurable) | 1208 (not measurable) | 1349 (not measurable) | 75.8 (not measurable) |
| 2c pan position by a step per block in float, `remezCosP4` and `remezSinP3` (replaces 2b) | 639 (not measurable) | 962 (not measurable) | 1170 (-3.1 %, not measurable) | 1327 (-1.6 % against 2b) | 69.5 (not measurable) |
| 3 fades as linear runs from `remezCosP4`, the table removed | 539 (-15.6 %) | 813 (-15.5 %) | 1020 (-12.9 %) | 1278 (-3.7 %) | 70.9 (not measurable) |
| 4a slots above the highest active tap are not visited (same session as 4b, step 3 in it: 522, 784, 982, 1298, 67.9) | 511 (-2 %) | 805 (+3 %) | 1036 (+5.5 %) | 1276 (-1.7 %) | 4.4 (-94 %) |
| 4b events counted down per particle instead of checks per sample (on 4a) | 450 (-12.0 % against 4a) | 707 (-12.3 %) | 955 (-7.9 %) | 1280 (+0.3 %) | 4.8 |

Step 1 is bit-identical to the baseline (the fixed scenario of 15 s with 64 taps, rates -4.4 to 4.4, fades from 32
samples, `setTaps` and `restartAll`: 0 of 1440000 samples differ). Per playing particle and sample: 145.5 ns at 64 taps
(160.9 before). The Mac gained 4 % (playing 64: 40.4 to 38.1 us).

Step 2 on the Dwarf is inside the noise of step 1: the playing runs at 64 taps are 1205 to 1239 us against 1180 to 1232 before
(the median is 2.7 % higher, the ranges overlap), churn 1345 to 1368 against 1311 to 1413. The pan is computed once per 32
samples, which is too rarely for a saved `cos` and `sin` to show next to the 64 reads. On the Mac it shows: playing 64
38.1 to 30.4 us (-20 %), 50 taps 30.2 to 24.1 (-20 %), 32 taps 20.6 to 16.7 (-19 %), churn 64 43.0 to 33.2 (-23 %): the
Mac's `std::cos` and `std::sin` in double cost more than the glibc ones of the Dwarf. Against the baseline the output
differs in 951392 of 1440000 samples by at most 4.5e-7 (-109.5 dB against the rms of 0.134): the gains of
`fastSinCos` are within 1.44e-7 of `std::cos` and `std::sin` over the whole pan range and `l^2 + r^2` within 2.9e-7 of 1,
the sum of 64 particles turns that into a few float ulps. The float ramp of the gains (32 additions) has an error of the
same size (about 1e-6 over a 200000 sample life with either function), so it is not what the polynomial adds.

Step 2b replaces `fastSinCos` by the minimax polynomials of AbacDsp's `Approximation.h` (ported to
`dsp/Numbers/Approximation.h`): `remezCosP6` (error 6.7e-6) and `remezSinP5` (6.8e-5) on the normalised position
`(pan + 1) / 2`, so there is no multiplication by pi and no folding. Against the baseline 1407931 of 1440000 samples differ, by at
most 6.1e-5 (-66.8 dB against the rms of 0.134; the author accepted that the golden output does not hold: 2026-12-22);
`l^2 + r^2` is within 1.1e-4 of 1. On the Dwarf the playing runs at 64 taps are 1192 to 1209 us against 1180 to 1232 for
step 1 (the median is 1.3 % higher, the ranges overlap) and 1205 to 1239 for step 2: nothing is measurable, the pan is not
where the time goes. The Mac: playing 64 taps 30.4 to 29.5 us against step 2 (38.1 us before it), churn 64 taps 33.2 to 33.0.

Step 2c (the author, 2026-12-22: the division and the double of the pan, and the polynomials, are more than a pan needs): the
position on the quarter circle `(pan + 1) / 2` is kept per particle in float and moved by a precomputed step per block of 32
samples, clamped to the range between its start and its end (no division by the life, no double per update, no
`(pan + 1) * 0.5` per call), and the gains are `remezCosP4` (error 6e-4) and `remezSinP3` (error 4.5e-3). The power of a
sweep stays within 0.038 dB of 0 (before 0.000 dB); a hard pan leaks 6e-4 (-64 dB) into the other side; the position
differs from the exact one by 3.5e-5 after 4700 blocks (float sum of the steps; 0.002 degrees of the quarter circle). Against
the baseline the output differs by at most 3.6e-3 (-31.4 dB against the rms of 0.134; 1411019 of 1440000 samples). On the
Dwarf: playing 32 taps 639 us (636 before), 50 taps 962 (961), 64 taps 1170 (1208; ranges 1163 to 1217 and 1192 to 1209:
overlap), churn 64 taps 1327 (1349; 1321 to 1342 and 1348 to 1359: apart, 1.6 %), idle 69.5. The Mac: playing 64 taps
30.0 us (29.5), churn 64 taps 32.8 (33.0). Nothing of it is measurable in the playing case: the pan is a small part of
what a particle costs, at 64 taps the cost per particle and sample is 142.7 ns (145.5 after step 1).

Step 3 (fades as linear runs): per sample the gain of the fades is `value += step; --count`, the shape is computed once per run of at
most 32 samples (`remezCosP4` through `1 - (c / c(0))^2`), the 256 point table, `window()` and the three-way `if` chain of the
envelope are gone. This is the first step that shows on the Dwarf beyond the noise: playing 32 taps 639 to 539 us (ranges 591 to
640 and 523 to 541), 50 taps 962 to 813 (933 to 965 and 811 to 817), 64 taps 1170 to 1020 (1163 to 1217 and 968 to 1021), churn 32
taps 707 to 672, 50 taps 1069 to 1014, 64 taps 1327 to 1278 (1321 to 1342 and 1231 to 1289), all with ranges apart; against the
baseline (row 0) the playing runs are 18 %, 22 % and 23 % lower. A playing particle costs 124.4 ns per sample at 64 taps (160.9 at the
baseline). The Mac got slower by 16 to 20 % (playing 64 taps 30.0 to 34.7 us, churn 64 taps 32.8 to 39.4; not looked into: the
Dwarf is the target). Against step 2c the output differs by at most 1.5e-3 (-39.0 dB against the rms), against the baseline
by at most 3.8e-3 (-31.0 dB; the author accepted that the golden output does not hold).

Step 4 (the loop over the particles; the Dwarf was emptied with `modui.reset()` and found idle, about 1 % busy, before every
run, and the versions were run interleaved three times each; the first attempt at 4a was taken with a graph that was not
unloaded and is void): the idle row says what it is for, 68 us of walking 64 idle slots down to 4.4 us, and nothing else.
4a: a plain walk up to the highest tap that waits or plays (`m_activeEnd`, grown by `assign()`, lowered from the top when a
particle ends) skips the slots above the Taps setting. A list of the active indices instead cost 20 % when all 64 play
(playing 64 taps 1009 to 1217 us; a prefetch of the next particle did not help: 1257 us), the Cortex-A53 is an in-order
core and the walk with a compile-time bound is cheaper than an index. 4a alone is a gain only for few taps (playing 32 taps
-2 to -6 % in two sessions) and costs 3 to 5 % at 50 and 64 taps, where nothing is skipped; it is the default Taps of 16 that it
is for (48 idle slots, about 50 us of the 360 at that setting, not measured). 4b: per particle one countdown to the next
event (a pan block, the end of a run of the fades, the end of the life, every sample while a release changes the gain)
replaces the modulo, the run counter, the release checks and the release division of every sample; the fades, the pan and the
release happen at the same samples as before, the output is bit-identical to step 3 (0 of 1440000 samples differ, for 4a and
4b). 4b on its own, on step 3, in a third session: playing 541, 815, 1019 us become 478 (-11.7 %), 718 (-11.8 %) and 944 (-7.3 %),
churn 64 taps 1299 becomes 1195 (-8.0 %); with 4a: 467, 735, 944 and 1275. Together with the baseline of row 0 (660.7,
1054.3 and 1312.2 us playing, 1474 churn 64 taps in the first clean session): playing -29 %, -30 % and -28 %, churn 64 taps
-13.5 %. A playing particle costs 115.3 ns per sample at 64 taps (160.9 at the baseline). The Mac: playing 64 taps 34.7 to
19.7 us, churn 64 taps 39.4 to 29.5 us.
