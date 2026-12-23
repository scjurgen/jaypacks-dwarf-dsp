# jaysgate: noise gate

`plugins/jaysgate/` (`jp::JaysGatePedal`), bundle `jaypacks-jaysgate.lv2`, URI
`https://github.com/scjurgen/jaypacks-dwarf-dsp/plugins/jaysgate`, display name "Jays Gate". Mono in, mono out, two
controls. It mutes the signal while nothing is played; its place is first, behind the input.

![jaysgate pedal face in mod-ui](images/jaysgate.png)

**Status:** 0.1.0 alpha. Mac tests pass, device test passes (`tools/jp.py test-device jaysgate`), performance measured
on the Dwarf; the author's listening is open.

## How it works

```mermaid
flowchart TB
    input([In]) --> level["peak of each sample"] --> state["open above Threshold, closed 6 dB below it after 100 ms"]
    state --> ramp["gain: up in 1 ms, down in Release"]
    input --> gain["x gain"]
    ramp --> gain --> output([Out])
```

- **Opening.** A sample above Threshold opens the gate; the gain rises to 1 within 1 ms. No lookahead, no latency.
- **Staying open.** While the gate is open, every sample above the close level, 6 dB under Threshold, restarts a hold
  of 100 ms. So a note that decays through the threshold does not stutter, and low notes do not close the gate between
  their periods.
- **Closing.** When the hold has run out the gain falls evenly in dB, by 60 dB in the Release time, and is exactly 0
  below -90 dB (1.5 Release times). A new note during the fall ramps up from where the gain is.
- **Open and closed.** A fully open gate passes the input bit for bit, a closed one gives digital silence, so the
  plugins behind it can go to sleep in their silence gates.

The block is `dsp/Dynamics/NoiseGate.h`; the charts are in `documentation/JaysGate/`.

## Controls

| Control | Range | Default | Notes |
|---|---|---|---|
| Threshold | -90 to -20 dBFS | -70 | On the pedal face; the peak a sample must exceed to open |
| Release | 20 to 4000 ms | 500 | On the pedal face; time the gain takes to fall by 60 dB |

No presets.

## Setting it

With the guitar volume up and no string touched, raise Threshold until the noise stops, then a few dB more. If quiet
notes are cut off, lower it again or lengthen Release.

Coming from abGate: Threshold means the same (the peak of a sample), so the number carries over. abGate's Attack, Hold
and Range have no knob here, and its Decay (a linear fall of the gain) corresponds to Release (a fall in dB, which is
quieter sooner at the same time).

**Bypass:** mod-host does not run a bypassed plugin: the signal passes unchanged.

## Limits

- It removes noise only where nothing is played; under a note the noise passes with it.
- It has no key input: behind a drive it listens to the driven signal, noise included.

## Performance on the Dwarf

<!-- perf:begin -->
| Settings | CPU (points of mod-ui's DSP load) | Range over the cycles |
|---|---|---|
| defaults | 0.3 | -0.1 to 0.7 |
| silent input, defaults | -0.3 | -0.5 to -0.2 |

Memory: the plugin allocates 0.2 kB when it is created (at 48 kHz, peak 0.2 kB, nothing while it runs; counted by its memory probe on 2026-12-23); the binary is 10 kB. Xruns while processing: 0.

Measured 2026-12-23 with tools/jp.py perf: plugin 0.1.0, commit d0ee2fc+changes, MOD OS v1.13.5.3315, jackd 48000 Hz, 128 frames; input siggen white noise at -12 dBFS; median of 3 cycles of 6 s with and without the plugin.
<!-- perf:end -->

## Tests

`tests/unit/Dynamics/NoiseGate_test.cpp` (exact silence below the threshold, attack, hold, hysteresis, release times,
a low note, a decaying note, sample rate), `tests/unit/Plugins/JaysGatePedal_test.cpp` (bit for bit and exact 0, block
size and in place, ranges), `tests/host/JaysGate_test.cpp` (through the binary: ports, defaults, the binary equals the
pedal, both controls) and the generic host tests. On the device `tools/jp.py test-device jaysgate` (bypass, levels
above and below the threshold, hysteresis, the recorded release at 60 dB per release time, extremes, addressing,
xruns).

## Sources

1. "Noise gate", Wikipedia, https://en.wikipedia.org/wiki/Noise_gate (threshold, attack, hold, release, range,
   hysteresis).
2. A. Bruzas, abGate, `gate.cpp`, https://github.com/antanasbruzas/abGate (the gate compared against; project page
   https://abgate.sourceforge.io/).

Full source list with archive links: `docs/references.md`, section 2. The times and the hysteresis are choices for the
sound, not taken from a source.
