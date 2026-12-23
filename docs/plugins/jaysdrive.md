# jaysdrive: a germanium overdrive computed from its circuit

`plugins/jaysdrive/` (`jp::JaysDrivePedal`), bundle `jaypacks-jaysdrive.lv2`, URI
`https://github.com/scjurgen/jaypacks-dwarf-dsp/plugins/jaysdrive`, display name "Jays Drive". Mono in, mono out. The
circuit is that of the Klon Centaur, solved part by part from the traced schematic: no captured profile, no neural net.

![jaysdrive pedal face in mod-ui](images/jaysdrive.png)

**Status:** 0.1.0 alpha. Mac tests pass, the smoke test on the Dwarf passes and the performance is measured;
listening, the output level and the device test are open (`docs/roadmap.md`, Jays Drive).

## How it works

```mermaid
flowchart TB
    input([in]) --> buffer["input buffer"] --> up["4x"]
    up --> network["input network"] --> stage["gain stage"] --> clipper["clipper and second clean path"] --> sum["summing amplifier"]
    network -- first clean path --> sum
    up -- buffered signal --> clipper
    sum --> down["1/4x"] --> tone["treble shelf"] --> out["output pot"] --> output([out])
    buffer -- "delayed, bleeds into the pot" --> out
```

- **One circuit, not filters around a shaper.** The networks of resistors and capacitors are solved by nodal analysis
  with the trapezoidal rule (`dsp/Circuit/`), the pair of germanium diodes inside their network at every sample, the
  three op-amps as ideal ones that stop at their supply limits (`JaysDriveCircuit.h`). The diodes are solved by
  Newton's method with a table for `exp` and fewer steps. That costs less than half of solving them with the math
  library's `exp` to the last digit, and on guitar the two outputs differ by 128 dB less than the signal
  (`documentation/JaysDrive/`, "Diode solve variants").
- **Gain** is a double pot. One half raises the gain of the stage in front of the diodes, the other takes the clean
  signal of the second path out of the sum. At Gain 0 the pedal is nearly flat and clean, at Gain 10 the diodes do the
  work. A part of the guitar always passes clean.
- **Diodes.** 0.35 V at 5 mA with an assumed emission coefficient, inside the data sheet of the D9E that clones use
  (which gives no forward curve).
- **Supplies.** The first op-amp has 3 V of swing either way, the others, on the charge pump, over 10 V. The tone
  stage reaches that limit with a hot signal at low Gain and much Treble.
- **Oversampling.** The part between the buffer and the summing amplifier runs at four times the host's rate, between
  two half-band interpolators and two decimators. At twice the rate the worst alias of a note up to 1.3 kHz at full
  Gain would be -46 dB under the fundamental instead of -72 dB (0.2 V). The price is that
  this part runs twice as often. **Latency** is 35 samples (0.73 ms at 48 kHz), not reported to the host.
- **Smoothing.** The pot positions follow over 20 ms; the circuit is solved again every 4 samples while one moves.

## Controls

| Control | Range | Default | What it does |
|---|---|---|---|
| Gain | 0 to 10 | 5 | from clean boost to germanium clipping |
| Treble | 0 to 10 | 5 | shelf from about 650 Hz up, -7 to +17 dB at 20 kHz |
| Output | 0 to 10 | 5 | the output pot |

## Levels

1.0 full scale is 1 V of the circuit at the input. The output is the circuit's voltage divided by 2.1, the lowest scale
at which the default knobs keep a full scale sine within full scale. The peak of a 440 Hz sine against bypass:

| Output, input peak | Gain 0 | Gain 5 | Gain 10 |
|---|---|---|---|
| 5, -26 dBFS | +1 dB | +11 dB | +19 dB |
| 5, -14 dBFS | +1 dB | +7 dB | +9 dB |
| 10, -26 dBFS | +7 dB | +18 dB | +25 dB |
| 10, -14 dBFS | +7 dB | +13 dB | +15 dB |

With Output above the middle and a hot input the pedal goes over full scale, where the Dwarf's outputs clip; turn
Output down then. The most is 14 dB over, at Gain 0 with full Treble and Output and a full scale input. The real pedal's
boost is another 6 dB (volts out for volts in). The scale is to be confirmed by ear (`docs/roadmap.md`, Jays Drive,
step 5).

## Against the circuit

The pedal is tested against `documentation/JaysDrive/reference.py`, which solves the whole schematic at 768 kHz:
small signals within 0.01 dB up to 1 kHz, 0.06 dB up to 4 kHz and 0.09 dB up to 8 kHz, harmonics of a driven sine
within 0.03 dB. At 16 kHz the pedal reads up to 0.4 dB low: the trapezoidal rule at 192 kHz warps the lowpasses of the
circuit. Charts: `documentation/JaysDrive/`.

## Performance on the Dwarf

<!-- perf:begin -->
| Settings | CPU (points of mod-ui's DSP load) | Range over the cycles |
|---|---|---|
| defaults | 18.9 | 18.7 to 19.2 |
| silent input, defaults | 0.7 | 0.5 to 0.9 |

Memory: the plugin allocates 5.4 kB when it is created (at 48 kHz, peak 5.4 kB, nothing while it runs; counted by its memory probe on 2026-12-23); the binary is 42 kB. Xruns while processing: 0.

Measured 2026-12-23 with tools/jp.py perf: plugin 0.1.0, commit 6d02ce9+changes, MOD OS v1.13.5.3315, jackd 48000 Hz, 128 frames; input siggen white noise at -12 dBFS; median of 3 cycles of 6 s with and without the plugin.
<!-- perf:end -->

## Limits

- A hard driven high sound still aliases: with a 1 V input and full Gain and Treble the worst alias of a note up to
  1.3 kHz is -51 dB under the fundamental, and of single high tones up to 10 kHz -21 dB.
- At its limit the summing amplifier and the tone stage keep their minus input at ground, which the real circuit leaves.
- The pots and diodes have their nominal values; real ones spread widely.
