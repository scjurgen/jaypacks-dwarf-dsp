# SilenceGate

Checks of the silence gate: `jp::SilenceGate` (`dsp/Analysis/SilenceGate.h`) behind `lv2/Lv2Adapter.h` and inside
`MorphexsynthEffects` (`dsp/Synthesizer/MorphexsynthEffects.h`). The gate stops calling a plugin's `process()` while
its inputs and outputs have been silent, and passes the input on; the question here is how long it has to wait, and
whether a closed gate changes what comes next.

Regenerate the charts with `dev-scripts/dev-docs-plots.sh SilenceGate` (program `SilenceGateExplore.cpp`, data in
`generated/`, rendering in `plots.sh`). The checks against the real plugins are `tests/host/SilenceGate_test.cpp`
(with `SilenceGateRig.h`), `tests/unit/Lv2/Lv2AdapterSilence_test.cpp`, `tests/unit/Analysis/SilenceGate_test.cpp` and
the hold tests of the pedals.

## What the gate does

- Two meters, never compared with each other: the peak of all audio inputs and the peak of all audio outputs, per
  sample, against one threshold of -80 dBFS (`c_thresholdDb`; the Dwarf's input with a guitar plugged in and its
  volume off measures -85 to -80 dBFS, a closed abGate gives exact 0.0; both measured by the author on 2026-12-17).
- One countdown, the hold time. A sample above the threshold on any input or output restarts it. When it has run
  for the whole hold, the gate closes.
- Closed: `process()` is not called, the input is copied to the output (outputs without an input get 0). The first
  input sample above the threshold opens the gate, at that sample, without a reset and without smoothing.
- A changed control value opens the gate at once. A pedal that is not run cannot ramp to a new setting: with Jays
  Copycat's Mix taken to 0 while the gate was closed, the next note differed from a run without the gate by -17 dBFS
  (`SilenceGateControls.AControlChangedWhileTheGateIsClosedHasSettledWhenTheInputReturns`). The same holds for a press
  of a trigger port: Jays Twin's Kick sounds without any input (found by the device test,
  `Lv2AdapterSilence.ATriggerPressOpensTheGate`).
- The hold time covers what the output cannot show: audio that sits in a delay line, and a compressor's envelope.
  Decays and repeats are not in it: while they are audible the output meter keeps the gate open.

## Hold times

| Plugin | Hold | Why |
|---|---|---|
| Jays Bman | 0.1 s + 9 release times (1.0 s at the default release of 100 ms, 9.1 s at 1000 ms) | the compressor's gain error falls by 12 dB per release time, see below |
| Jays TwinPreamp, Jays TwinCab, Jays Twin, Jays SpringTank | 0.1 s (blueprint key `silence-tail`) | filters and the spring tank; the reverb decay is covered by the output meter |
| Chronochroma | the longest delay of a tap or the feedback head at the set tempo, plus 0.1 s (8.1 s for four taps of 1/1 at 120 bpm, 24.1 s at 40 bpm) | what sits in the line does not show until it comes out; repeats are covered by the output meter |
| Jays Copycat | the loop time (Time, or the note value at the board tempo, at most 8 s) plus 0.1 s | the repeats of a quiet note do not show between two passes; a held loop is audible, so the gate stays open by itself |
| Eigenghost, Strangers Ghost | pre-delay + six diffuser stages at their longest + the longest tank line (at most 0.5 s) + 0.1 s | the decay is covered by the output meter |
| Morphexsynth | inside the pedal, on the effects bus: the longest line of the bus (chorus 50 ms, the tank's longest line at the current size, at most 0.5 s) + 0.1 s | the voice sum is the input meter, a sounding voice keeps the gate open |
| Ship Ahoy, Dissanova | none yet | a script clock runs inside `process()`, see the end |
| Jays Comp | none | it has CV outputs, which the gate cannot stand in for |
| Siggen, Midiscript, Meter, Probe | none | sources and plugins without an audio path |

## Jays Bman: the compressor

![Jays Bman, second burst against the hold](sg_bman.png)

At its hardest setting (threshold -60 dB, ratio 20, attack 5 ms, gain 10) the compressor holds up to 57 dB of gain
reduction when the burst ends, and the output shows nothing of it once the input is silent. A gate that closes early
freezes that gain, and the next burst meets the wrong gain. The chart is the difference between a run that never
stopped and a gated run, for three release times. It falls by 12 dB per release time (the envelope follower's
release is the time for 12 dB) and first reaches -60 dB below the output peak at 8.25 release times for 100 ms and
7.75 for 300 and 1000 ms. The pedal asks for 9 release times plus 100 ms: at 9 the difference is -80 dBFS (peak
+4 dBFS) in `tests/host/SilenceGate_test.cpp`, and a hold of 5 release times (the first guess) gave -32 dBFS, which is
how the factor was found.

## Eigenghost: the reverb tail

![Eigenghost, second burst against the hold](sg_eigenghost.png)

The gate waits for the output to fall below -80 dBFS, then for the hold. The remaining difference is the part of the
tail below the threshold that a closed gate stops: -88 to -116 dB below the peak after 0.3 s at decays of 3 to 0.5 s
(wet -6 dB, modulation off). The plateau at -240 dB is a run in which the gate never closed (the hold is longer than
the silence of 8 s).

## The plugins as built

The shipped bundles against the same tables built with a hold of 0: burst, silence of 3 to 30 s, burst; defaults, all
controls at their lowest, all at their highest, and a worst case (Bman: the compressor at its hardest; Eigenghost: a
long pre-delay and size). The largest difference in dBFS (output peak in brackets):

| Plugin | defaults | lowest | highest | worst |
|---|---|---|---|---|
| jaysbman | -240 (+3) | -240 (+1) | -240 (+21) | -80 (+4) |
| jaystwinpreamp | -120 (-9) | -141 (-12) | -63 (+32) | |
| jaystwincab | -76 (-9) | -95 (-10) | -59 (+3) | |
| jaystwin | -76 (-11) | -147 (-14) | -240 (+4) | |
| jaysspringtank | -79 (-6) | -240 (-6) | -240 (+17) | |
| eigenghost | -65 (-5) | -240 (-6) | -240 (+13) | -79 (-6) |
| chronochroma | -100 (-4) | -240 (-6) | -240 (-10) | |
| jayscopycat | -89 (-2) | -240 (-5) | -240 (+2) | |

A value of -240 dBFS means identical to the bit (the gate never closed or the state was exactly zero). The test
allows a difference of 50 dB below the output peak (or 4 times the threshold): what a closed gate freezes is at or
below the threshold at the output, and a reverb tank holds more than its output shows. With a hold that is too short
the test fails as it should: Bman at 0.1 s +1.3 dBFS, Chronochroma at its highest setting at 0.1 s -7 dBFS.

## Not covered

- Free-running modulation. A closed gate also stops LFOs and pitch shifter windows, so the next burst meets them at
  another phase than in a run that never stopped. The sound is the same, the samples are not. Eigenghost with its
  modulation depth and shimmer at their defaults differs by -29 dBFS (peak -5 dBFS) for that reason; the tests pin
  `modDepth` and `shimmer` to 0. The same holds for the chorus and phaser of Morphexsynth's bus (the test turns their
  mixes off).
- Ship Ahoy and Dissanova run a tempo clock and a script from `process()`; a closed gate would stop the clock and the
  steps would fall off the tempo grid. They have no hold until the clock can run while the gate is closed.
