# Compressor

Sources, targets and charts of the compressor in front of Jays Bman: `jp::Compressor`
(`dsp/Dynamics/Compressor.h`), its static curve `jp::compressorGainDb()` and the envelope follower
`jp::PeakEnvelopeFollower` (`dsp/Analysis/EnvelopeFollower.h`). The program compares what the
detector does to low notes, because that decided the design.

Regenerate the charts with `dev-scripts/dev-docs-plots.sh Compressor` (program
`CompressorExplore.cpp`, data in `generated/`, rendering in `plots.sh`); the numbers below are its
`summary.txt`. The curve is also checked against the cases of AbacDsp's test in
`tests/unit/Dynamics/Compressor_test.cpp`.

The knee and the length of the mean square window are settable; the values here (6 dB, 20 ms) are the defaults and
what Jays Bman runs. The guitar compressor Jays Comp takes the same block with 1 ms (`documentation/JaysComp/`).

## Where it comes from

The compressor of AbacDsp's older DSP library (`incoming/DSP/src/DynamicRangeCompression.cpp`,
working tree, not a commit: `docs/references.md`): gain computer with a quadratic soft knee,
a peak envelope follower with attack and release as the time for 12 dB, optional RMS detection,
a sidechain filter, lookahead, gate modes, stereo. Gain computer: Giannoulis, Massberg and Reiss,
"Digital Dynamic Range Compressor Design - A Tutorial and Analysis", JAES 60(6), 2012 (feed-forward
design, soft knee). Rewritten for one channel and for a bass; what was left out and why is at the end.

```mermaid
flowchart LR
    input([in]) --> rms["mean square (20 ms), root"] --> follower["peak follower (attack, release, 12 dB range)"]
    follower --> db["level in dB"] --> curve["gain computer (threshold, ratio, knee 6 dB)"] --> gain["x gain"]
    input --> gain --> output([out])
```

Feed-forward: the level is measured on the input and the gain is applied to the same sample, so
there is no latency. At ratio 1 the output is the input bit for bit.

## Static curve

![Output level and gain change against input level](cp_curve.png)

Below the knee nothing changes; above it the output rises by 1/ratio dB per dB. The soft knee is
6 dB wide, centred on the threshold: at the threshold itself the gain change is -0.56 dB at ratio
4 (a hard corner would have 0). At -15 dB input (threshold -30 dB) the gain change is -7.5 dB at
ratio 2, -11.3 dB at 4 and -14.3 dB at 20. The curve is the one of the AbacDsp test: hard knee,
6 dB knee, other thresholds and ratios agree with its expected values to 1e-4 dB.

## Attack and release

![Gain change after the start and the end of a loud sine](cp_dynamics.png)

Attack and release are the times the envelope needs to move 12 dB (the follower's range), the gain
follows in dB; the release is a straight line in dB. The RMS stage (a 20 ms one-pole on the mean
square) comes before the follower, so the fastest the compressor can react is about 20 ms. For a
98 Hz sine at -12 dBFS starting from silence (threshold -30 dB, ratio 4, release 100 ms, final gain
change -11.2 dB):

| Attack | 50 % of the gain change after | 90 % after |
|---|---|---|
| 5 ms | 8.3 ms | 28.9 ms |
| 20 ms | 17.6 ms | 46.2 ms |
| 100 ms | 52.9 ms | 148.1 ms |

And for the sine dropping from -12 to -45 dBFS (below the threshold; attack 5 ms):

| Release | 50 % of the gain change gone after | 90 % gone after |
|---|---|---|
| 50 ms | 73.9 ms | 113.3 ms |
| 200 ms | 171.6 ms | 285.8 ms |
| 1000 ms | 691.4 ms | 1261.5 ms |

The times include the RMS stage, which is why a release of 50 ms needs 113 ms for 90 %.

## The detector and low notes

![Gain ripple and harmonics of a low sine by detector](cp_ripple.png)

A peak follower follows the waveform of a low note: a 40 Hz sine has a period of 25 ms, so the
rectified signal dips to zero every 12.5 ms and the gain moves with it, twice per period. The gain
ripple is a modulation of the note, which adds harmonics. At threshold -30 dB, ratio 4, attack 20
ms, release 100 ms, sine at -12 dBFS:

| Detector | 40 Hz ripple | 40 Hz harmonics | 98 Hz ripple | 98 Hz harmonics |
|---|---|---|---|---|
| peak | 0.32 dB | -40.0 dB | 0.13 dB | -47.7 dB |
| RMS 20 ms | 0.03 dB | -60.3 dB | 0.005 dB | -75.8 dB |

The harmonics are relative to the fundamental. A longer release helps both (the charts go to 1000
ms), but the RMS stage is 20 dB better at the same release (at the cost of the 20 ms floor on the
attack, above). It reads a sine 3 dB lower than the peak does (mean gain change -11.4 dB against -12.2 dB), which the
threshold takes into account by being a threshold on the RMS level.

![Mean gain change of a sine by frequency, with and without a highpass in the detector](cp_lowcut.png)

AbacDsp's compressor also has a sidechain low cut (150 Hz) for the same purpose. For a bass it is the
wrong tool: the compressor stops hearing the notes below the cut. A 40 Hz sine at -12 dBFS gets
0 dB of gain change with the highpass (against -12.2 dB without) and a 98 Hz sine -6.1 dB (against
-12.2 dB). The class has no sidechain filter.

## What was left out of the AbacDsp compressor

- Stereo, the silence detector, the gate and gate-pass modes, the lookahead (the plugin is mono and
  needs no latency).
- The sidechain high boost, the sidechain low cut (see above), the peak and the peak plus RMS
  detection options: the RMS stage is the detection. In the source the RMS window was the attack
  time (a window shorter than the 25 ms period of a 40 Hz note follows the wave); here it is fixed
  at 20 ms, and the attack is the follower's. The source also put its low cut after taking the
  absolute value of the input, where a filter removes the level; it is not carried over.
- Automatic makeup and the ratio limit above which the source switches to a limiter (ratio 200): the
  plugin has a Makeup knob after the compressor and a ratio of at most 20.
- Smoothing of threshold, ratio and level (linear transitions in the source): the plugin smooths
  them per sample (threshold in dB, the ratio as its reciprocal, makeup as a gain).
