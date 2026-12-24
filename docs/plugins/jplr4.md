# jplr4: a Linkwitz-Riley band split

`plugins/jplr4/` (`jp::JpLr4Pedal`), bundle `jaypacks-jplr4.lv2`, URI
`https://github.com/scjurgen/jaypacks-dwarf-dsp/plugins/jplr4`, display name "JP LR4". One input, two outputs (Low,
High), version 0.1.0 (alpha), a utility plugin.

![jplr4 pedal face in mod-ui](images/jplr4.png)

## What it is for

Running a chorus, ring modulator or rotary speaker simulation on the upper frequencies only, so that the bass stays dry:
Low goes straight on, High through the effect, and both are joined again at the next input or output.

```mermaid
flowchart LR
    in([in]) --> split["Linkwitz-Riley split"]
    split --> ld["level, delay"] --> low([Low])
    split --> hd["level, polarity, delay"] --> high([High])
    low --> mix(["join"])
    high --> fx["effect"] --> mix
```

The rotary speaker: [JP Rotor Horn](rotorhorn.md) on High and [JP Rotor Drum](rotordrum.md) on Low, both turned by
[JP Rotor Motor](rotormotor.md), at a cutoff of 800 Hz. [JP Rotary](rotary.md) is the same chain in one plugin.

## Controls

| Control | Range | Default | Where |
|---|---|---|---|
| Cutoff | 40 Hz to 8 kHz, logarithmic | 500 Hz | face |
| Low, High | -60 (off) to +12 dB | 0 dB | face |
| Slope | 12 dB or 24 dB per octave | 24 dB | settings |
| Low Delay, High Delay | 0 to 50 ms, whole samples | 0 | settings |
| Invert High | off, on | off | settings |

No presets, no latency at delay 0. All changes glide or crossfade (20 ms).

## Using it

- With both levels at 0 dB and no delay, Low + High is flat in level in both slopes; the phase is that of an allpass, so
  mixing the sum with the unsplit input colours it.
- In the 12 dB slope the plugin already inverts High; Invert High flips it on top.
- An effect with latency on High: raise Low Delay by that latency. To find it by ear, make the effect neutral, switch
  Invert High on, set Low Delay for the thinnest sound around the cutoff, then switch Invert High off. A delay that
  varies (granular pitch shifters) can only be matched on average.
- Dragging a delay in the web UI may step coarser than the delay resolves; its value field takes an exact number (the
  settings panel behind the gear).
- Up to +12 dB on each output, without a limiter: a loud input can clip.
- Processing the low band instead (compressor, octaver): delay High.

## Tests

`tests/unit/Filters/LinkwitzRileySplit_test.cpp`, `tests/unit/Delays/CrossfadeDelay_test.cpp`,
`tests/host/JpLr4_test.cpp` (through the binary: band separation, flat sum, polarity, levels and off, delays, no
clicks, no zipper from a jumping cutoff); the generic host tests and the memory probe. On the device `tools/jp.py test-device jplr4` (with
`jplr4_expected`). Analysis: `documentation/LinkwitzRiley/`.

## Performance on the Dwarf

<!-- perf:begin -->
| Settings | CPU (points of mod-ui's DSP load) | Range over the cycles |
|---|---|---|
| defaults | 1.4 | 1.3 to 1.5 |
| silent input, defaults | 1.3 | 1.2 to 1.4 |

Memory: the plugin allocates 20 kB when it is created (at 48 kHz, peak 20 kB, nothing while it runs; counted by its memory probe on 2026-12-24); the binary is 18 kB. Xruns while processing: 0.

Measured 2026-12-24 with tools/jp.py perf: plugin 0.1.0, commit f7c248c+changes, MOD OS v1.13.5.3315, jackd 48000 Hz, 128 frames; input siggen white noise at -12 dBFS; median of 3 cycles of 6 s with and without the plugin.
<!-- perf:end -->

## Status

0.1.0 alpha. Mac tests and device test pass, performance measured, checked in the web UI and ready (`docs/plans/rotary.md`,
JP LR4).

## Sources

`docs/references.md`: AbacDsp's `LinkwitzRileySplit.h` (section 3), Linkwitz 1976 (section 2).
