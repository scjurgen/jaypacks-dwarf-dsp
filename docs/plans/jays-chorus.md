# Plan: Jays Chorus

A finished plan moved out of `docs/roadmap.md`. Its sections keep their names; the state of every plan is in the index of `docs/roadmap.md`.

## Jays Chorus

The chorus of AbacDsp's Jays Twin as its own pedal, rebuilt as a stereo chorus routed like the Roland Dimension D:
stereo in and out with a Mono/Stereo switch, Speed and Depth (the author, 2026-12-18). Mono takes the left input.

| Step | What | Status |
|---|---|---|
| 1 | `dsp/Modulation/DimensionChorus.h` (cross-feed, antiphase triangle LFO) with tests, `documentation/DimensionChorus/` | done |
| 2 | Plugin `jayschorus`, host tests, snapshot, plugin page | done |
| 3 | Dwarf: device test, performance, listening | device test and performance done; listening open |

Open (the author, 2026-12-18): to be listened to at leisure. Under consideration, not decided: Speed 0.1 to 10 Hz
instead of 4 Hz, and the Depth range (the swing is up to 3 ms each way).
