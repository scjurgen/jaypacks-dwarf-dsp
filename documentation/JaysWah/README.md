# Jays Wah

Charts of the swept filter `jp::JaysWahPedal` (`plugins/jayswah/`) on `dsp/Filters/PoleMixingBandpassFilter.h` and the
tapers of `dsp/Numbers/Taper.h`. The questions they answer: how the tapers move the cutoff, what the five filter types
look like, whether the resonance peak sits at the frequency asked for, how much the loudness changes with resonance
and what compensation that needs, and which control voltages Jays Comp gives for a guitar. Design and use:
`docs/plugins/jayswah.md`.

Regenerate with `dev-scripts/dev-docs-plots.sh JaysWah` (program `JaysWahExplore.cpp`, data in `generated/`, rendering
in `plots.sh`); the numbers below are its `summary.txt`. The recordings are those of `documentation/PeakPitch/samples/`.

## Tapers

![Cutoff against position for the seven tapers](jw_taper.png)

Linear, Square and Square Root are shapes in Hz. The four Log tapers move in equal frequency ratios; Log is a straight
line on the logarithmic scale.

## Filter types

![Response of the five filter types at three cutoffs, and three notches](jw_response.png)

Small signal responses at resonance 70 %. The bandpass peak follows the cutoff; lowpass and highpass are mixes of the
same stages, and at 2500 Hz the notch's dip sits at about 3.2 kHz. The last panel shows why the notch type uses the
"4 pole notch" mix (new, appended to the preset table): it is the 2 pole notch twice, twice as deep and twice as wide
on the dB scale, where the table's double notches are two dips an octave and more apart.

## Where the peak is

![Deviation of the bandpass peak from the cutoff](jw_peak.png)

| Resonance | Largest deviation, 50 to 8000 Hz |
|---|---|
| 30 % | 11 % (near 8 kHz, a broad peak) |
| 70 % | 3.3 % |
| 95 % | 2.0 % |

## Loudness against resonance

![Level over resonance without and with compensation](jw_level.png)

RMS level of the recordings through the filter, averaged in dB over five cutoffs from 300 to 2500 Hz. Without
compensation (dB relative to resonance 0, at 25, 50, 75 and 100 %; the pedal holds these values with the sign turned):

| Type | 25 % | 50 % | 75 % | 100 % |
|---|---|---|---|---|
| Lowpass | 0.2 | 0.5 | 1.0 | 3.5 |
| Highpass | 0.8 | 1.9 | 3.7 | 8.9 |
| Bandpass | 1.4 | 3.3 | 6.2 | 13.0 |
| Notch | -0.1 | -0.3 | -0.5 | -0.7 |
| Phaser | 0.9 | 2.2 | 4.6 | 10.9 |

With the compensation the level stays within 1.1 dB over the whole range (the rest is the straight line between the
table's steps). The table fits guitar-like material only: on white noise, whose energy lies mostly above the peak,
Highpass drops by 9 dB and Phaser by 7 dB at resonance 100 %.

## Full resonance

With the CV sweeping at 7 Hz over 50 to 8000 Hz at resonance 100 %, the peak output is below -7.7 dBFS for full scale
white noise (Notch 0.9 dBFS) and below -10 dBFS for the guitar at -12 dBFS peak: the loop's saturator bounds it.

## The control voltage of a guitar

The Envelope output of Jays Comp (1 V per 6 dB of detector level, 10 V = 0 dB) while notes sound:

| Recordings scaled to a peak of | 5 % | median | 95 % |
|---|---|---|---|
| -18 dBFS | 2.3 V | 4.5 V | 5.7 V |
| -12 dBFS | 3.0 V | 5.5 V | 6.7 V |
| -6 dBFS | 3.2 V | 6.4 V | 7.7 V |

Hence the defaults CV at Start 3 V and CV at Stop 7 V.
