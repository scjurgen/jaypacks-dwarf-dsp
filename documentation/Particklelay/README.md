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
`0.5 (1 - cos(pi x))`), exactly 0 at the first and at the last sample of a life, so a particle never starts or ends with
a step. The measured gain follows the formula to better than 0.0005 (table of 257 values with linear
interpolation).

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
computed every 32 samples and ramped in between; the power stays within 0.000 dB of 0 over the life (below 0.0005 dB).

## A cloud

![cloud](pd_cloud.png)

White noise through a cloud of random particles (distance 0.1 to 2 s, rate 0.8 to 1.25, life 0.2 to 0.8 s, random pans,
each answered at once when it finishes), the power of the wet over the power of the input. At level 1 the wet grows
by 18.08 dB from 1 to 64 taps (10 log10(64) = 18.06 dB: uncorrelated particles add in power). A level of
`1 / sqrt(taps)` per particle keeps it at -2.53 dB for 1 tap and -2.51 dB for 64 (spread of the seven values
0.030 dB), which is the scaling of the wet that the plugin plan uses so that the Taps knob does not change the loudness.

## Cost

`ParticklelayBench.cpp` times the engine alone (no filters, no scripting, no adapter) per 128 frames at 48 kHz, one
`process()` call per sample, the best of three runs of 6 s, white noise in. The budget of a block of 128 frames is
2666.7 us. Run on the Dwarf (cross-built with the toolchain's GCC 9.4 at -O3, started over ssh, 2026-12-21; the routine
is in `docs/working-with-claude-code.md`) and on the Mac for comparison. "Playing": every tap has a particle with a
life of 0.5 to 1.5 s, a random rate (0.5 to 2), pan sweep and level. "Churn": lives of 64 samples (the shortest), so
every particle is answered 750 times a second, with an answer at once (no Lua). "Idle": the taps are asked for and
never answered, so nothing plays (the cost of the loop over 64 slots and of the noise source).

| Taps | Dwarf playing | Dwarf churn | Mac playing |
|---|---|---|---|
| 8 | 210 us, 7.9 % | 236 us, 8.9 % | 8.2 us, 0.31 % |
| 16 | 360 us, 13.5 % | 406 us, 15.2 % | 12.7 us, 0.48 % |
| 32 | 675 us, 25.3 % | 755 us, 28.3 % | 22.2 us, 0.83 % |
| 64 | 1282 us, 48.1 % | 1435 us, 53.8 % | 39.7 us, 1.49 % |

- One playing particle costs about 157 ns per sample at 64 taps (165 at 32, 176 at 16, 205 at 8: the fixed part is
  spread over fewer particles) on the Dwarf, 4.9 ns on the Mac: the Dwarf is about 30 times slower. A block of
  64 playing particles takes almost half of the Dwarf's time for a block, before the wet filters, the pedal and mod-host.
- Idle costs 65 us per block (2.4 %) on the Dwarf at any number of taps, the loop over the 64 slots plus the noise source.
- The shortest lives (churn) add 12 % at 64 taps: the engine's side of a request is cheap. What limits short lives is the
  Lua worker answering up to 750 requests per tap per second (step 3 and 4 of the plan), not this block.
- Nothing is optimised: performance is statistics only. Where the cost comes from is not measured; candidates are the
  4-point Hermite read with a ring wrap, the double arithmetic of the distance, and the envelope, and the loop that
  visits all 64 slots instead of a list of playing particles.
