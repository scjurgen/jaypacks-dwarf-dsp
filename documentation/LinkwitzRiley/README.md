# Linkwitz-Riley split

Checks `dsp/Filters/LinkwitzRileySplit.h`, the crossover of the plugin JP LR4: a Butterworth filter applied twice per
band, so each band is -6 dB at the cutoff and low + high is flat in level. 48 kHz; numbers from `generated/summary.txt`
of `LinkwitzRileyExplore` (`dev-scripts/dev-docs-plots.sh LinkwitzRiley`).

## Response

![response](lr_response.png)

12 dB per octave (2nd order, one biquad with Q 0.5, high inverted) and 24 dB (4th order, two Butterworth biquads), both
at 500 Hz. At 40, 500 and 8000 Hz each band is within 0.015 dB of the analog crossover mapped by the bilinear transform
(down to -60 dB), and the sum is flat within 0.015 dB. Above the cutoff the low band falls faster than 12 or 24 dB per
octave towards half the sample rate: that is the bilinear transform.

## Phase of the sum

![phase](lr_phase.png)

The sum is not the input but an allpass of it: 1st order for 12 dB (0 to -180 degrees), 2nd order for 24 dB (0 to -360
degrees, drawn wrapped).

## One output late

![late](lr_late.png)

What the plugin's delays are for: an effect with latency on one output. At a 500 Hz cutoff, 0.1 ms costs 0.14 dB,
0.3 ms 1.3 dB, and 1 ms (half a period) cancels the sum at the cutoff.
