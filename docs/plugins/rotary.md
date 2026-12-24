# rotary: a whole rotary speaker in one plugin

`plugins/rotary/` (`jp::RotaryPedal`), bundle `jaypacks-rotary.lv2`, URI
`https://github.com/scjurgen/jaypacks-dwarf-dsp/plugins/rotary`, display name "JP Rotary". Audio in, two audio outputs
(left and right mic), no CV, version 0.1.0 (alpha). Not yet listened to.

![rotary pedal face in mod-ui](images/rotary.png)

## What it does

The four plugins [JP LR4](jplr4.md), [JP Rotor Motor](rotormotor.md), [JP Rotor Horn](rotorhorn.md) and
[JP Rotor Drum](rotordrum.md) in one block, for a single plugin on the pedalboard. The input is split at the
crossover, the high band goes through the turning horn, the low band through the turning drum, each driven by its own
motor and heard by two mics, and both are summed into the outputs. The rotor angles stay inside, so there are no CV
ports; the modular plugins stay for patching them (a motor shared with other modules, a separate effect per band).

```mermaid
flowchart LR
    in([in]) --> split["split, crossover"]
    split -- low --> drum["drum"] --> sum(["sum, Level"])
    split -- high --> horn["horn"] --> sum
    motor["two motors"] -. angles .-> drum
    motor -. angles .-> horn
    sum --> out(["out L, R"])
```

## Controls

On the face:

| Control | Range | Default |
|---|---|---|
| Speed | Stop, Slow, Fast | Slow |
| Horn Radius | 0.05 to 0.3 m | 0.15 m |
| Horn Depth | 0 to 1 | 0.5 |
| Drum Depth | 0 to 1 | 0.4 |
| Mic Angle | 0 to 180 degrees | 90 |
| Level | -60 (off) to +12 dB | 0 dB |

In the settings (not on the face):

| Control | Range | Default |
|---|---|---|
| Crossover | 200 to 2000 Hz | 800 Hz |
| Drum Level | -60 (off) to +12 dB | -8 dB |
| Crosstalk | 0 to 1 (mono) | 0.3 |
| Angle Filter | 0 to 1 | 0 (off) |
| Reflections | Off, On | On |
| Drum Doppler | 0 to 0.75 ms | 0 (off) |
| Horn Slow, Horn Fast | 0.1 to 2 Hz, 3 to 16 Hz | 0.8, 6.7 Hz |
| Drum Slow, Drum Fast | 0.1 to 2 Hz, 1 to 10 Hz | 0.67, 5.7 Hz |
| Horn Accel, Horn Brake | 0.2 to 6 s | 1.2, 1.8 s |
| Drum Accel, Drum Brake | 1 to 20 s | 6, 7 s |
| Ramp Curve | 0 to 1 | 0 (linear) |
| Switch Delay | 0 to 1 s | 0 |
| Stop Mode | Random, Aligned | Aligned |
| Horn Stop Angle, Drum Stop Angle | 0 to 360 degrees | 0 (front); in Stop with Aligned they turn the stopped rotor by hand |

- The meaning, ranges and numbers of every control are those of the modular plugins: [rotormotor](rotormotor.md) for
  Speed, the speeds, the times, Ramp Curve, Switch Delay and Stop Mode, [rotorhorn](rotorhorn.md) for Radius, Horn
  Depth, Angle Filter and Reflections, [rotordrum](rotordrum.md) for Drum Depth and Drum Doppler, [jplr4](jplr4.md) for
  the crossover. Speed, Switch Delay, Stop Mode and Ramp Curve act on both rotors, Mic Angle and Crosstalk on horn and
  drum.
- Drum Level sets the drum against the horn (-8 dB is the drum plugin's default), Level the output.
- The crossover jumps its filter coefficients when it changes (see JP LR4): set it before playing, or turn it
  slowly.
- Address Speed to a footswitch or a knob to switch while playing.

## Tests

`tests/unit/Modulation/RotaryPedal_test.cpp` (the combined pedal equals the modular chain sample by sample, Level off,
a stopped rotor, the depths act on their own band, extremes), `tests/host/Rotary_test.cpp` (through the binary: the
rotation rates, Stop, Level, the defaults of Reflections, Doppler and Stop Mode), the generic host tests and the memory probe.
Device test `tools/jp.py test-device rotary` (`docs/testing.md`, L3): the rotors cannot be rebuilt on the Mac there, so
it measures the rotation rate and the standstill and checks the rest as the other plugins.

## Performance on the Dwarf

<!-- perf:begin -->
| Settings | CPU (points of mod-ui's DSP load) | Range over the cycles |
|---|---|---|
| defaults | 8.0 | 7.7 to 8.0 |
| defaults, Speed Fast | 8.0 | 7.9 to 8.2 |
| defaults, reflections on and Doppler 0.75 ms | 8.6 | 8.2 to 8.6 |
| defaults, everything on, Speed Fast | 8.6 | 8.5 to 8.9 |
| silent input, defaults | 8.1 | 7.8 to 8.2 |

Memory: the plugin allocates 3.8 kB when it is created (at 48 kHz, peak 3.8 kB, nothing while it runs; counted by its memory probe on 2026-12-24); the binary is 26 kB. Xruns while processing: 0.

Measured 2026-12-24 with tools/jp.py perf: plugin 0.1.0, commit f7c248c+changes, MOD OS v1.13.5.3315, jackd 48000 Hz, 128 frames; input siggen white noise at -12 dBFS; median of 3 cycles of 6 s with and without the plugin.
<!-- perf:end -->

## Sources

None of its own: `docs/references.md` section 2, the rows of the rotary speaker blocks (Smith et al., Allen and Berkley,
the speed of sound).
