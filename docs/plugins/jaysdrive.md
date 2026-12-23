# jaysdrive: a germanium overdrive computed from its circuit

`plugins/jaysdrive/` (`jp::JaysDrivePedal`), bundle `jaypacks-jaysdrive.lv2`, URI
`https://github.com/scjurgen/jaypacks-dwarf-dsp/plugins/jaysdrive`, display name "Jays Drive". Mono in, mono out. The
circuit is that of the Klon Centaur, solved part by part from the traced schematic: no captured profile, no neural net.

![jaysdrive pedal face in mod-ui](images/jaysdrive.png)

**Status:** 0.1.0 alpha. Mac tests pass, the smoke test on the Dwarf passes; listening, the output level, the device
test and the performance measurement are open (`docs/roadmap.md`, Jays Drive).

## How it works

```mermaid
flowchart TB
    input([in]) --> buffer["input buffer"] --> up["2x"]
    up --> network["input network"] --> stage["gain stage"] --> clipper["clipper and second clean path"] --> sum["summing amplifier"]
    network -- first clean path --> sum
    up -- buffered signal --> clipper
    sum --> down["1/2x"] --> tone["treble shelf"] --> out["output pot"] --> output([out])
    buffer -- "delayed, bleeds into the pot" --> out
```

- **One circuit, not filters around a shaper.** The networks of resistors and capacitors are solved by nodal analysis
  with the trapezoidal rule (`dsp/Circuit/`), the pair of germanium diodes inside their network at every sample, the
  three op-amps as ideal ones that stop at their supply limits (`JaysDriveCircuit.h`).
- **Gain** is a double pot. One half raises the gain of the stage in front of the diodes, the other takes the clean
  signal of the second path out of the sum. At Gain 0 the pedal is nearly flat and clean, at Gain 10 the diodes do the
  work. A part of the guitar always passes clean.
- **Diodes.** 0.35 V at 5 mA with an assumed emission coefficient, inside the data sheet of the D9E that clones use
  (which gives no forward curve).
- **Supplies.** The first op-amp has 3 V of swing either way, the others, on the charge pump, over 10 V. The tone
  stage reaches that limit with a hot signal at low Gain and much Treble.
- **Oversampling.** The part between the buffer and the summing amplifier runs at twice the host's rate between two
  half-band filters. **Latency** is 23 samples (0.48 ms at 48 kHz), not reported to the host.
- **Smoothing.** The pot positions follow over 20 ms; the circuit is solved again every 4 samples while one moves.

## Controls

| Control | Range | Default | What it does |
|---|---|---|---|
| Gain | 0 to 10 | 5 | from clean boost to germanium clipping |
| Treble | 0 to 10 | 5 | shelf from about 650 Hz up, -7 to +17 dB at 20 kHz |
| Output | 0 to 10 | 5 | the output pot |

## Levels

1.0 full scale is 1 V of the circuit at the input. The output is the circuit's voltage divided by 2.1, the lowest scale
at which the default knobs keep a full scale sine within full scale. A 440 Hz sine against bypass:

| Output, input peak | Gain 0 | Gain 5 | Gain 10 |
|---|---|---|---|
| 5, -26 dBFS | +1 dB | +12 dB | +20 dB |
| 5, -14 dBFS | +1 dB | +7 dB | +9 dB |
| 10, -26 dBFS | +7 dB | +18 dB | +26 dB |
| 10, -14 dBFS | +7 dB | +13 dB | +16 dB |

With Output above the middle and a hot input the pedal goes over full scale, where the Dwarf's outputs clip; turn
Output down then. The most is 14 dB over, at Gain 0 with full Treble and Output and a full scale input. The real pedal's
boost is another 6 dB (volts out for volts in). The scale is to be confirmed by ear (`docs/roadmap.md`, Jays Drive,
step 5).

## Against the circuit

The pedal is tested against `documentation/JaysDrive/reference.py`, which solves the whole schematic at 768 kHz:
small signals within 0.01 dB up to 1 kHz and 0.06 dB at 3 kHz, harmonics of a driven sine within 0.15 dB. At 8 kHz
the pedal reads up to 0.4 dB low: the trapezoidal rule at 96 kHz warps the two lowpasses of the circuit.

## Limits

- Aliasing has not been measured yet, nor whether 4x oversampling is worth its cost.
- At its limit the summing amplifier and the tone stage keep their minus input at ground, which the real circuit leaves.
- The pots and diodes have their nominal values; real ones spread widely.
