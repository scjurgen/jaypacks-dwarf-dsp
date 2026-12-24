# rotorhorn: the treble horn of a rotary speaker

`plugins/rotorhorn/` (`jp::RotorHornPedal` on `jp::RotaryHorn`), bundle `jaypacks-rotorhorn.lv2`, URI
`https://github.com/scjurgen/jaypacks-dwarf-dsp/plugins/rotorhorn`, display name "JP Rotor Horn". Audio in, two audio
outputs, one CV input (Phase), version 0.2.0 (alpha). Deployed on the Dwarf; not yet listened to.

![rotorhorn pedal face in mod-ui](images/rotorhorn.png)

## What it does

Two virtual mics hear a turning horn mouth. For each mic the signal is delayed by the travel time, which is shortest
when the horn faces the mic (this gives the Doppler shift), and made quieter as the horn turns away. The angle comes
from the CV at Phase, 10 V per turn: use it with [JP Rotor Motor](rotormotor.md), behind the High output of
[JP LR4](jplr4.md). Without a cable at Phase the horn rests at the front.

## Controls

| Control | Range | Default | Where |
|---|---|---|---|
| Radius | 0.05 to 0.3 m | 0.15 m | face |
| Depth | 0 to 1 | 0.5 | face |
| Mic Angle | 0 to 180 degrees | 90 | face |
| Level | -60 (off) to +12 dB | 0 dB | face |
| Crosstalk | 0 to 1 (mono) | 0.3 | settings |
| Angle Filter | 0 to 1 | 0 (off) | settings |
| Reflections | Off, On | Off | settings |

- Radius sets the Doppler depth: the delay swings by radius / 343 m/s each way (0.44 ms at 0.15 m, 32 cents at
  6.7 Hz).
- Angle Filter darkens the direct sound as the horn turns away from a mic: a one-pole lowpass whose coefficient moves
  linearly with the angle, transparent facing the mic, at 1 and directly away -3.5 dB at 2 kHz and -12.9 dB at 8 kHz
  on top of the level modulation. It does not touch the reflections.
- Reflections adds the cabinet: three bounces per mic (rear, left, right of the horn, a box 0.7 x 0.5 m, mic 0.75 m),
  each leaving the horn along its own direction, through a 4 kHz lowpass, mixed with a 0.5 wall coefficient. Strong
  at the first numbers: it combs the level between -7 and +3 dB at the front (`documentation/Rotary/`). Off costs
  nothing.
- The base delay is 0.92 ms (44 samples at 48 kHz) for every radius, the same as the drum's.
- With JP LR4 the two bands are flat in sum at the centre delay. The horn's mics sit before or after that centre, so
  around the crossover the level depends on the rotor's angle: at rest at the front, 0.4 dB down at 0.05 m, 3.6 dB at
  0.15 m, and a notch at 0.3 m (`documentation/Rotary/`).

## Tests

`tests/unit/Modulation/Rotary_test.cpp` (delay and gain against the geometry, Doppler shift, band sum, angle filter, reflections),
`tests/host/Rotor_test.cpp` (through the binary: CV ranges, no click at the wrap, level), the generic host tests and
the memory probe. Device test `tools/jp.py test-device rotorhorn`
(`docs/testing.md`, L3).

## Performance on the Dwarf

<!-- perf:begin -->
| Settings | CPU (points of mod-ui's DSP load) | Range over the cycles |
|---|---|---|
| defaults | 2.4 | 2.3 to 2.5 |
| defaults, angle filter 1 | 2.6 | 2.6 to 2.9 |
| defaults, reflections on | 5.6 | 5.5 to 5.6 |
| defaults, angle filter 1 and reflections on | 5.8 | 5.8 to 5.8 |
| silent input, defaults | 2.5 | 2.4 to 2.5 |

Memory: the plugin allocates 2.5 kB when it is created (at 48 kHz, peak 2.5 kB, nothing while it runs; counted by its memory probe on 2026-12-24); the binary is 18 kB. Xruns while processing: 0.

Measured 2026-12-24 with tools/jp.py perf: plugin 0.2.0, commit f7c248c+changes, MOD OS v1.13.5.3315, jackd 48000 Hz, 128 frames; input siggen white noise at -12 dBFS; median of 3 cycles of 6 s with and without the plugin.
<!-- perf:end -->

## Sources

`docs/references.md` section 2: Smith, Serafin, Abel and Berners (Doppler by a modulated delay), Allen and Berkley (image method, for the reflections), the speed of sound.
