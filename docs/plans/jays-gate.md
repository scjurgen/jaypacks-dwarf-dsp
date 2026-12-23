# Jays Gate

A very simple noise gate of our own (`jaysgate`), to take the place of abGate at the input of the author's pedalboard,
for consistency with the other plugins. Plan of 2026-12-23; the page is `docs/plugins/jaysgate.md`, the charts are in
`documentation/JaysGate/`.

## The gate it replaces

abGate (`http://hippie.lt/lv2/gate`), first in the chain, read on the Dwarf on 2026-12-23: Threshold -70 dB, Attack
10 ms in the running graph and 30 ms in the saved boards, Hold 500 ms, Decay 1000 ms, Range -90 dB (mute). It compares
each sample's peak with one threshold (no hysteresis), ramps the gain linearly and reloads the hold at every sample
above the threshold. AbacDsp had no stand-alone gate to port, so the block is new.

## Decisions (the author, 2026-12-23, on the session's proposal)

- Two knobs: Threshold (-90 to -20 dB, default -70, the same meaning as in abGate) and Release (20 to 4000 ms,
  default 500).
- Fixed: attack 1 ms, hold 100 ms, closing 6 dB below Threshold, full mute.
- Left out: meter or open lamp, key input, range, stereo, CV output.
- No silence tail: the adapter's silence gate would pass quiet noise on where this gate mutes it.

## Steps

| Step | Content | Status |
|---|---|---|
| 1 | `dsp/Dynamics/NoiseGate.h` with unit tests | done |
| 2 | Pedal, blueprint, host test, Mac build | done |
| 3 | `documentation/JaysGate/`: explore program, charts | done |
| 4 | Listening build on the Dwarf; the author compares with abGate | installed; listening open |
| 5 | Device test (`test_jaysgate.py`), performance, sanitizer build | done |
| 6 | Documents, snapshot, definition of done | done |

## Measured

- Opens above the threshold, closes 6 dB lower (a sine at -40 dB: -39.8 and -45.8 dB); fully open after 1 ms; starts
  to close 100 ms after the signal; exact 0 after 1.5 release times more.
- On the Dwarf (2026-12-23): bit for bit above the threshold and digital silence below it, the recorded release at
  60.0 dB per release time, 0.3 points of DSP load (within the scatter of the measurement), 0.2 kB, no xruns.
- The generic host test "every control reaches the plugin" skips jaysgate: its noise never lets the gate close;
  `tests/host/JaysGate_test.cpp` drives both controls instead.

## Open

The author's listening: whether the fixed hold, hysteresis and attack and the default Release hold up with the drive
behind the gate.
