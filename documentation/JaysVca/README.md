# Jays VCA

Charts of the control voltage gain `jp::JaysVcaPedal` (`plugins/jaysvca/`) and its curve
(`dsp/Numbers/ThreePointCurve.h`). The questions they answer: does the curve through three gains stay between them,
what does Smooth do to a voltage that jumps, and what does a delay's wet signal look like when the compressor's Gain
Reduction output ducks it. Design and use: `docs/plugins/jaysvca.md`.

Regenerate with `dev-scripts/dev-docs-plots.sh JaysVca` (program `JaysVcaExplore.cpp`, data in `generated/`, rendering
in `plots.sh`); the numbers below are its `summary.txt`.

## The curve

![Gain against control voltage for five settings](jv_curve.png)

A monotone cubic in dB (Fritsch and Carlson; the middle slope after Fritsch and Butland, the end slopes as in pchip).
All five settings leave the range of their three gains by 0 dB, also where two of them are equal (no dip before the
drop of 0, 0, -30) and where the middle one is the lowest (0, -30, 0). Three gains on a line give a straight line.

## Smooth

![Gain over time when the control voltage jumps](jv_smooth.png)

A one pole in dB, the same both ways. The voltage jumps from 0 to 10 V and back after 500 ms; 27 of the 30 dB are
reached after:

| Smooth | 90 % of the way |
|---|---|
| 1 ms | 2.3 ms |
| 20 ms | 46 ms |
| 100 ms | 230 ms |
| 500 ms | not within the 500 ms of the jump |

## Ducking

![An echo's wet signal ducked by the playing, and the compressor's Gain Reduction voltage](jv_duck.png)

An echo (380 ms, repeating) of a played phrase with bends. Jays Comp listens to the dry playing (threshold -40 dB,
ratio 20, release 300 ms) and its Gain Reduction output drives the VCA at the default gains. The voltage averages
2.4 V and peaks at 6.9 V: the wet is 7 dB quieter on average and up to 21 dB quieter right after a note, and returns to
full level in the pauses.
