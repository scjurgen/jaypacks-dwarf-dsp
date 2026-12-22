# Jays Comp

Charts of the guitar compressor `jp::JaysCompPedal` (`plugins/jayscomp/`), which runs `jp::Compressor`
(`dsp/Dynamics/Compressor.h`) with its own detector window and knee. The question they answer: which detector does a
guitar compressor need, when the bass compressor's 20 ms mean square is too slow for the pick. Design and use:
`docs/plugins/jayscomp.md`; the block itself and its static curve: `documentation/Compressor/`.

Regenerate with `dev-scripts/dev-docs-plots.sh JaysComp` (program `JaysCompExplore.cpp`, data in `generated/`,
rendering in `plots.sh`); the numbers below are its `summary.txt`. Settings unless said otherwise: threshold -30 dB,
ratio 4, attack 10 ms, release 200 ms, knee 6 dB.

## Low notes against the window

![Gain ripple and harmonics of low guitar notes over the detector window](jc_detector.png)

A short window lets the gain follow the wave of a low note, which adds harmonics. Sines at -12 dBFS: low B of a
7 string (62 Hz), low E (82 Hz) and A (110 Hz). Harmonics 2 to 8 relative to the fundamental at 62 Hz:

| Window | release 200 ms | release 20 ms |
|---|---|---|
| peak (none) | -48 dB | -32 dB |
| 1 ms | -50 dB | -35 dB |
| 2 ms | -53 dB | -38 dB |
| 20 ms | -71 dB | -57 dB |

## Attack

![Attack of an 82 Hz sine by detector window](jc_attack.png)

The window sets the fastest attack there is. An 82 Hz sine starting from silence reaches 90 % of its gain reduction
after (attack at its lowest, 0.5 ms): peak 2.2 ms, 1 ms 2.9 ms, 2 ms 3.4 ms, 5 ms 9.1 ms, 20 ms 27 ms.

## The pick

![Reduction the pick escapes over the detector window, for five attack settings](jc_pick.png)

On the 54 notes of the recording `documentation/PeakPitch/samples/guitar-7-string-chromatic.wav` (peak -12 dBFS): the
gain change 100 to 200 ms after each attack minus the gain change at the pick's peak, with the threshold of every
setting chosen so that the sustain loses 6 dB (the detectors read different levels). The wider the spread over the
attack settings, the more the Attack knob does:

| Window | attack 0.5 ms | attack 30 ms |
|---|---|---|
| peak (none) | 0.25 dB | 4.55 dB |
| 1 ms | 1.12 dB | 4.41 dB |
| 2 ms | 1.67 dB | 4.42 dB |
| 20 ms | 4.03 dB | 4.35 dB |

**Chosen: 1 ms.** With 20 ms the pick escapes by the same amount at any attack. A peak detector catches it best but
has the most distortion on low notes; 1 ms keeps most of the range of the Attack knob for 2 to 4 dB less distortion.
2 ms is the alternative should low notes turn out too rough.

## Curve and auto gain

![The knee at four widths, and the auto gain at four ratios](jc_curve.png)

Auto gain is a fixed makeup: what a signal at -24 dB detector level loses at the current settings (at threshold -30 dB
and knee 6 dB: 3 dB at ratio 2, 4.5 dB at 4, 5.7 dB at 20). All curves meet the dry line there. The reference level
was chosen on the recording; RMS level of the output against the input:

| Reference | threshold -30 dB, ratio 4 | threshold -40 dB, ratio 8 |
|---|---|---|
| -12 dB | +8.8 dB | +10.6 dB |
| -18 dB | +4.3 dB | +5.4 dB |
| -24 dB | -0.2 dB | +0.1 dB |

## Low Cut

![Gain reduction over frequency for five settings of the low cut](jc_lowcut.png)

The highpass is in front of the detector only. Gain reduction of a sine at -12 dBFS at the pedal's defaults:

| Low Cut | 82 Hz | 196 Hz | 1 kHz |
|---|---|---|---|
| off (20 Hz) | 12.5 dB | 12.0 dB | 11.4 dB |
| 80 Hz | 10.5 dB | 11.9 dB | 11.4 dB |
| 150 Hz | 4.5 dB | 11.1 dB | 11.4 dB |
| 300 Hz | 0 dB | 5.9 dB | 11.4 dB |
| 500 Hz | 0 dB | 0.4 dB | 11.2 dB |
