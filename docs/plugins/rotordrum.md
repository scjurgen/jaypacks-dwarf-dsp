# rotordrum: the bass drum of a rotary speaker

`plugins/rotordrum/` (`jp::RotorDrumPedal` on `jp::RotaryDrum`), bundle `jaypacks-rotordrum.lv2`, URI
`https://github.com/scjurgen/jaypacks-dwarf-dsp/plugins/rotordrum`, display name "JP Rotor Drum". Audio in, two audio
outputs, one CV input (Phase), version 0.1.0 (alpha). Deployed on the Dwarf; not yet listened to.

![rotordrum pedal face in mod-ui](images/rotordrum.png)

## What it does

Two virtual mics hear the turning opening of the drum: the level falls as it turns away. There is no Doppler shift.
The signal is delayed by 0.92 ms, the centre delay of [JP Rotor Horn](rotorhorn.md), so that both bands arrive
together. The angle comes from the CV at Phase, 10 V per turn: use it with [JP Rotor Motor](rotormotor.md), behind the
Low output of [JP LR4](jplr4.md).

## Controls

| Control | Range | Default | Where |
|---|---|---|---|
| Depth | 0 to 1 | 0.4 | face |
| Mic Angle | 0 to 180 degrees | 90 (set it as the horn's) | face |
| Level | -60 (off) to +12 dB | -8 dB (0.4 of the horn) | face |
| Crosstalk | 0 to 1 (mono) | 0.3 | settings |

## Tests

`tests/unit/Modulation/Rotary_test.cpp`, `tests/host/Rotor_test.cpp`, the generic host tests and the memory probe. No
device test yet. Analysis: `documentation/Rotary/`.

## Performance on the Dwarf

<!-- perf:begin -->
<!-- perf:end -->

Not measured yet.
