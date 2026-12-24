# rotormotor: the motor of a rotary speaker, as control voltages

`plugins/rotormotor/` (`jp::RotorMotorPedal` on `jp::RotorMotor`), bundle `jaypacks-rotormotor.lv2`, URI
`https://github.com/scjurgen/jaypacks-dwarf-dsp/plugins/rotormotor`, display name "JP Rotor Motor". No audio, two CV
outputs (Horn Phase, Drum Phase), version 0.2.0 (alpha). Deployed on the Dwarf.

![rotormotor pedal face in mod-ui](images/rotormotor.png)

## The rotary speaker

Four plugins make it: [JP LR4](jplr4.md) splits at 800 Hz, [JP Rotor Horn](rotorhorn.md) takes the high band,
[JP Rotor Drum](rotordrum.md) the low band, and this motor turns both. [JP Rotary](rotary.md) is the same four in one
plugin, without the control voltages.

```mermaid
flowchart LR
    in([in]) --> split["JP LR4, 800 Hz"]
    split -- Low --> drum["JP Rotor Drum"] --> out(["out L, R"])
    split -- High --> horn["JP Rotor Horn"] --> out
    motor["JP Rotor Motor"] -. Drum Phase .-> drum
    motor -. Horn Phase .-> horn
```

## The control voltage

One ramp per rotor, 0 to 10 V for one turn, held while the rotor rests. Horn and drum take the voltage modulo 10 V, so
any sawtooth also turns them (-5 to +5 V is one turn as well). Each output can be replaced by another source on its
own.

## Controls

| Control | Range | Default | Where |
|---|---|---|---|
| Speed | Stop, Slow, Fast | Slow | face |
| Horn Slow, Horn Fast | 0.1 to 2 Hz, 3 to 16 Hz | 0.8, 6.7 Hz | face |
| Drum Slow, Drum Fast | 0.1 to 2 Hz, 1 to 10 Hz | 0.67, 5.7 Hz | face |
| Horn Accel, Horn Brake | 0.2 to 6 s | 1.2, 1.8 s | settings |
| Drum Accel, Drum Brake | 1 to 20 s | 6, 7 s | settings |
| Switch Delay | 0 to 1 s | 0 | settings |
| Stop Mode | Random, Aligned | Random | settings |
| Horn Stop Angle, Drum Stop Angle | 0 to 360 degrees | 0 (front) | settings |
| Ramp Curve | 0 to 1 | 0 (linear) | settings |

- Accel and brake times are for the full range between rest and the fast speed; Slow to Fast takes the matching part.
- Stop Mode Aligned: the rotor keeps turning until braking at its brake rate brings it to rest at the stop angle, so
  stopping takes longer than the brake time. Turning the stop angle while stopped moves the rotor to that angle at once
  (by hand, no glide); while it is still braking, it lands on the new angle.
- Ramp Curve blends the linear ramp (0) with a first-order lag (1): fast at the start, a long tail at the end. The
  aligned stop stays linear. No measured Leslie curve exists; the shape is by ear (`documentation/Rotary/`).
- Address Speed to a footswitch or knob to switch while playing.

The speeds and times are starting values for listening, not measurements of a cabinet.

## Tests

`tests/unit/Modulation/RotorMotor_test.cpp` (ramp times, switch delay, both stop modes), `tests/host/Rotor_test.cpp`
(the CV outputs through the binary), the generic host tests and the memory probe. Device test `tools/jp.py test-device rotormotor`
(`docs/testing.md`, L3). Analysis:
`documentation/Rotary/`.

## Performance on the Dwarf

<!-- perf:begin -->
| Settings | CPU (points of mod-ui's DSP load) | Range over the cycles |
|---|---|---|
| defaults | 1.0 | 0.9 to 1.0 |

Memory: the plugin allocates 0.6 kB when it is created (at 48 kHz, peak 0.6 kB, nothing while it runs; counted by its memory probe on 2026-12-24); the binary is 14 kB. Xruns while processing: 0.

Measured 2026-12-24 with tools/jp.py perf: plugin 0.2.0, commit f7c248c+changes, MOD OS v1.13.5.3315, jackd 48000 Hz, 128 frames; input none (no audio input); median of 3 cycles of 6 s with and without the plugin.
<!-- perf:end -->

## Sources

`docs/references.md` section 2: the rotor speeds and the ramp time ranges.
