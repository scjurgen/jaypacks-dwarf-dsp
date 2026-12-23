# Jays Gate

Charts of the noise gate `jp::NoiseGate` (`dsp/Dynamics/NoiseGate.h`) and the pedal around it
(`plugins/jaysgate/`). The questions they answer: what passes against the level, how long opening and closing take,
and what happens to a played phrase with hiss under it. Design and use: `docs/plugins/jaysgate.md`.

Regenerate with `dev-scripts/dev-docs-plots.sh JaysGate` (program `JaysGateExplore.cpp`, data in `generated/`, rendering
in `plots.sh`); the numbers below are its `summary.txt`.

## Threshold and hysteresis

![Output against the level of a sine, rising and falling](jg_threshold.png)

A 1 kHz sine at Threshold -40 dB. A shut gate opens from -39.8 dB (the first step above the threshold), an open one
stays open down to -45.8 dB: the 6 dB of hysteresis. What passes is the input at unity; what does not is digital silence
(drawn at -60 dB).

## Times

![Gain over time after a burst, for three release times](jg_timing.png)

| Release | Fully open after | Starts to close | -60 dB after | Exactly 0 after |
|---|---|---|---|---|
| 20 ms | 1 ms | 100 ms after the signal | 20 ms | 30 ms |
| 500 ms | 1 ms | 100 ms | 500 ms | 750 ms |
| 4000 ms | 1 ms | 100 ms | 4 s | 6 s |

The gain falls evenly in dB; below -90 dB it is 0.

## The attack

![The first 5 ms after the gate opens](jg_onset.png)

The first note of a recorded phrase at Threshold -60 dB. The gate opens while the signal is still at the threshold, so
the 1 ms ramp changes samples by at most -59.6 dB, under a note that peaks at -12.7 dB. A signal that jumps from
silence to full level would lose its first millisecond.

## A phrase with hiss

![Level of a phrase with hiss before and after the gate](jg_phrase.png)

A played phrase with bends, 3 s of hiss alone before and after, hiss of -66 dB under all of it; Threshold -60 dB,
Release 500 ms. The gate opens once and stays open through the phrase (23.6 s, the short gaps between the notes are
bridged); the 29.5 s hold 5.15 s of digital silence. Between the notes the hiss passes with them: a gate only removes
noise where nothing is played.
