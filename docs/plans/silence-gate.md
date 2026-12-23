# Plan: Silence gate

A finished plan moved out of `docs/roadmap.md`. Its sections keep their names; the state of every plan is in the index of `docs/roadmap.md`.

## Silence gate

Plugins stop processing while nothing audible goes in or comes out, and pass the input on (plan of 2026-12-17,
`.claude/done/done-silence-bypass.md`). One gate in `lv2/Lv2Adapter.h` for every plugin with an audio input and output, a hold
time per plugin, and a second use inside Morphexsynth's effects bus. Facts and numbers: `documentation/SilenceGate/`,
mechanism: `docs/architecture.md`, blueprint key `silence-tail`: `docs/plugin-json.md`.
Decided by the author (2026-12-17): the output is measured on its own (any output above the threshold restarts the
countdown, input and output are never compared); the first plugin in a chain is abGate (threshold from -70 dB, a
closed abGate gives exact 0.0), so the silence detector uses one fixed threshold of -80 dBFS; no smoothing when the
gate opens; a bypassed plugin passes the live input, which with a guitar plugged in and its volume off is noise at
-85 to -80 dBFS (measured by the author); Jays Bman's hold covers the compressor's release.

| Step | Content | Status |
|---|---|---|
| 1 | Bypass and abGate measured by the author (see above) | done |
| 2 | `dsp/Analysis/SilenceGate.h` (two meters, one countdown, trailing quiet run, first loud sample) with unit tests | done |
| 3 | `Lv2Adapter`: gate around `process()` (bypass copy, sample-exact wake, in place, MIDI and controls unaffected); blueprint key `silence-tail`, `c_silenceTail`, optional `silenceTail()` of the pedal; adapter and generator tests | done |
| 4 | Hold times: Jays Bman (0.1 s + 9 release times), TwinPreamp, TwinCab, Twin, SpringTank (0.1 s), Chronochroma (longest delay), Eigenghost (pre-delay, diffuser, longest line); host tests of the shipped bundles against a build with hold 0 (`tests/host/SilenceGate_test.cpp`: defaults, lowest, highest, worst case; a too short hold must show), `documentation/SilenceGate/` | done |
| 5 | Morphexsynth: the gate on the effects bus (`MorphexsynthEffects::processGated()`, voice sum as input meter, a sounding voice keeps it open) with unit tests | done |
| 6 | Device: `build-dwarf`, `test-device` for the eight changed plugins (found: a trigger press must open the gate, the Kick of Jays Twin sounds without input; the transfer tests of the Twin parts and Bman use noise at -76 dBFS, at -80 the gate passes it on unprocessed), `perf` with a silent-input window (`SILENT_SETTLE`, label "silent input, defaults"); listening behind abGate | tests and perf done; the author's listening open |

Accepted by the author (2026-12-17), to be redesigned if it disturbs in use: Ship Ahoy and Dissanova have no hold
(a tempo clock and a script run inside `process()`, a closed gate would stop the clock and the steps would fall off the
tempo grid), and a closed gate stops free-running LFOs and pitch shifter windows (Eigenghost's modulation and shimmer,
the chorus and phaser of Morphexsynth): the sound is the same, the phase at the next burst is not that of a run that
never stopped.
