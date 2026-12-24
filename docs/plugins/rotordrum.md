# rotordrum: the bass drum of a rotary speaker

`plugins/rotordrum/` (`jp::RotorDrumPedal` on `jp::RotaryDrum`), bundle `jaypacks-rotordrum.lv2`, URI
`https://github.com/scjurgen/jaypacks-dwarf-dsp/plugins/rotordrum`, display name "JP Rotor Drum". Audio in, two audio
outputs, one CV input (Phase), version 0.2.0 (alpha). Deployed on the Dwarf; not yet listened to.

![rotordrum pedal face in mod-ui](images/rotordrum.png)

## What it does

Two virtual mics hear the turning opening of the drum: the level falls as it turns away. The signal is delayed by 0.92 ms, the centre delay
of [JP Rotor Horn](rotorhorn.md), so that both bands arrive together. By default there is no Doppler shift; the Doppler
setting adds one. The angle comes from the CV at Phase, 10 V per turn: use it with [JP Rotor Motor](rotormotor.md), behind the
Low output of [JP LR4](jplr4.md).

## Controls

| Control | Range | Default | Where |
|---|---|---|---|
| Depth | 0 to 1 | 0.4 | face |
| Mic Angle | 0 to 180 degrees | 90 (set it as the horn's) | face |
| Level | -60 (off) to +12 dB | -8 dB (0.4 of the horn) | face |
| Crosstalk | 0 to 1 (mono) | 0.3 | settings |
| Doppler | 0 to 0.75 ms | 0 (off) | settings |

- Doppler is the swing of the delay: the delay moves by this much each way with the angle, shortest when the opening
  faces the mic. The pitch deviation is the tone's frequency times 2 pi times the rotor Hz times the swing (1 kHz at
  5.7 Hz and 0.75 ms: +-26.8 Hz). At 0.31 ms the drum's delay swing matches a 0.15 m horn's, which keeps the bands
  together around the crossover (`documentation/Rotary/`).

## Tests

`tests/unit/Modulation/Rotary_test.cpp`, `tests/host/Rotor_test.cpp`, the generic host tests and the memory probe. Device test
`tools/jp.py test-device rotordrum` (`docs/testing.md`, L3). Analysis: `documentation/Rotary/`.

## Performance on the Dwarf

<!-- perf:begin -->
| Settings | CPU (points of mod-ui's DSP load) | Range over the cycles |
|---|---|---|
| defaults | 1.5 | 1.4 to 1.7 |
| defaults, Doppler 0.75 ms | 1.8 | 1.7 to 2.0 |
| silent input, defaults | 1.6 | 1.6 to 1.6 |

Memory: the plugin allocates 0.9 kB when it is created (at 48 kHz, peak 0.9 kB, nothing while it runs; counted by its memory probe on 2026-12-24); the binary is 14 kB. Xruns while processing: 0.

Measured 2026-12-24 with tools/jp.py perf: plugin 0.2.0, commit f7c248c+changes, MOD OS v1.13.5.3315, jackd 48000 Hz, 128 frames; input siggen white noise at -12 dBFS; median of 3 cycles of 6 s with and without the plugin.
<!-- perf:end -->
