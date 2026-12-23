# Lab

Charts of the signal graph behind the `lab` plugin (`dsp/Graph/`): do the sources give what they promise, what do
the shaping nodes do to a control voltage, and does the output depend on the block size of the host?

Regenerate with `dev-scripts/dev-docs-plots.sh Lab` (program `LabExplore.cpp`, data in `generated/`, rendering in
`plots.sh`); the numbers below are its `summary.txt`. Design and use: `docs/plugins/lab.md`.

## LFO

![Six of the eight LFO waveforms at 5 Hz](lab_lfo.png)

`Lfo` steps `LfoGenerators` (`dsp/Generators/SynthLfo.h`) at the sample rate, without its smoother. The sample and
hold waveforms start at 0 until their first half cycle is over; Brown is noise centred on the rate.

## Shaping a control voltage

![A timeline with slew and threshold, and an envelope on a tone burst](lab_cv.png)

A timeline draws straight lines between its points. `Slew` covers 90 % of a step in its time (40 ms asked, 40 ms
measured). `Threshold` opens at its upper level and closes below the lower one. `Envelope` follows the peak with
times over 60 dB.

## Controller to voltage

![Voltage against controller value](lab_midi.png)

`CcCv` keeps the ends and the centre of the 7 bit range: 0, 64 and 127 give the lower end, the middle and the upper
end. Dividing by 128 would stop 0.08 V short of 10 V.

## Sources and timing

| Measurement, 10 s at 48 kHz | Result |
|---|---|
| Sine 1 kHz, largest difference from sin | 2.8e-8 |
| Noise at 0 dBFS: mean, RMS (uniform noise: 0.5774) | -0.0011, 0.5776 |
| A sine whose frequency is wired to an LFO, run in calls of 32 and of 7 samples | identical |

A wire into a parameter is applied every 32 samples at fixed positions, so the output does not depend on the host's
block size.
