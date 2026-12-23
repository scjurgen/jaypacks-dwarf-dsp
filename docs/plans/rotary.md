# Plan: JP LR4 and the rotary speaker

A finished plan moved out of `docs/roadmap.md`. Its sections keep their names; the state of every plan is in the index of `docs/roadmap.md`.

## JP LR4

A mono Linkwitz-Riley band split (Low and High outputs), so that effects work on the high band only (the author,
2026-12-20). Levels -60 (off) to +12 dB, a delay per output for an effect's latency, slope 12 or 24 dB.

| Step | What | Status |
|---|---|---|
| 1 | `dsp/Filters/LinkwitzRileySplit.h`, `dsp/Delays/CrossfadeDelay.h` with tests | done |
| 2 | Plugin `jplr4`, host tests | done |
| 3 | `documentation/LinkwitzRiley/`, plugin page, snapshot | done |
| 4 | Dwarf: device test, performance, listening | done |

## Rotary speaker

Three plugins fed by JP LR4, the rotor angles sent as control voltages, the first CV ports of this project (the author,
2026-12-20). Names: `rotormotor`, `rotorhorn`, `rotordrum`.

| Step | What | Status |
|---|---|---|
| 1 | CV ports in generator, adapter, test host and memory probe | done; checked on the Dwarf (cable, same cycle, `docs/device.md`); CV jacks in the web UI to be looked at |
| 2 | `dsp/Modulation/RotorMotor.h` with tests, plugin `rotormotor` | done; device test and performance done |
| 3 | `RotaryHorn.h`, plugin `rotorhorn` | done; device test and performance done |
| 4 | `RotaryDrum.h`, plugin `rotordrum`, band sum | done; device test and performance done; listening open |
| 5 | Tuning by ear: depth, radius, mic angle, drum level, ramp times | open |
| 6 | Early reflections for the horn | done in part 2 below |
| 7 | Angle-dependent lowpass, drum Doppler, ramp curve (directivity exponent not done) | done in part 2 below |

`documentation/Rotary/`: at the default radius the two bands dip 3.6 dB around 950 Hz with the rotors at rest.

### Rotary speaker, part 2

Settings added to the three plugins, all off by default (the author, 2026-12-20); plan
`.claude/done/done-rotary-reflections-doppler-curve.md`.

| Step | What | Status |
|---|---|---|
| 1 | Ramp curve in `RotorMotor`, rotormotor 0.2.0: Ramp Curve | done |
| 2 | Drum Doppler in `RotaryDrum`, rotordrum 0.2.0: Doppler (0 to 0.75 ms) | done |
| 3 | Angle-dependent lowpass in `RotaryHorn`, rotorhorn 0.2.0: Angle Filter | done |
| 4 | Horn reflections in `RotaryHorn`: Reflections (three bounces, not the plan's four images: the front image would arrive before the direct sound) | done |
| 5 | Explore program and charts in `documentation/Rotary/` | done |
| 6 | Device tests and performance of the three plugins | see the plugin pages |
| 7 | Listening and tuning of the constants (the reflections are strong at the first numbers: a 10 dB comb) | open |

### Rotary speaker, combined

JP Rotary: the four plugins in one, no CV (the author, 2026-12-20); plan `.claude/done/done-rotary-combined-plugin.md`. The
three modular plugins and JP LR4 stay.

| Step | What | Status |
|---|---|---|
| 1 | `RotaryPedal`, blueprint, unit test against the modular chain | done |
| 2 | Host test (no expected program: the rotors cannot be reproduced on the Mac) | done |
| 3 | Device test, perf settings | done |
| 4 | Snapshot and documentation | done |
| 5 | Verification and device runs | see the plugin page |
| 6 | Listening (the author's) | open |
