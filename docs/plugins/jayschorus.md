# jayschorus: a stereo chorus after the Dimension D

`plugins/jayschorus/` (`jp::JaysChorusPedal`), bundle `jaypacks-jayschorus.lv2`, URI
`https://github.com/scjurgen/jaypacks-dwarf-dsp/plugins/jayschorus`, display name "Jays Chorus". Stereo in, stereo
out, version 0.1.0 (alpha), a chorus plugin. The chorus of AbacDsp's Jays Twin, rebuilt as a stereo chorus routed like
the Roland Dimension D.

![jayschorus pedal face in mod-ui](images/jayschorus.png)

## How it works

```mermaid
flowchart LR
    inl([in L]) --> da["delay 9 ms + lfo"]
    inr([in R]) --> db["delay 14 ms - lfo"]
    inl --> suml(["out L = sum"])
    inr --> sumr(["out R = sum"])
    da --> suml
    db --> sumr
    da --> hpa["highpass 200 Hz, inverted"] --> sumr
    db --> hpb["highpass 200 Hz, inverted"] --> suml
```

- The dry signal goes around the delays at its own level; the delayed signals are added at -1 dB. Nothing is fed back
  into a delay.
- One triangle LFO drives both delays in antiphase: while one side shifts up in pitch, the other shifts down by as
  much.
- `dsp/Modulation/DimensionChorus.h`; charts and numbers: `documentation/DimensionChorus/`.

## Controls

| Control | Range | Default | Notes |
|---|---|---|---|
| Speed | 0 to 10 | 5 | 0.1 to 4 Hz, geometric (5 is 0.63 Hz) |
| Depth | 0 to 10 | 5 | swing of the delays up to 3 ms; 0 passes both inputs exactly |
| Input | Stereo, Mono | Stereo | Mono feeds both channels from the left input |

No presets. No latency. Changing Depth or Input glides in 20 ms.

## Using it

- With a mono source set Input to Mono, or the right output gets only the crossed signal.
- With a mono source it is wide (left and right correlate by -0.12 on white noise) and folds back to mono close to the
  dry signal. Each output is louder than the input, 3.6 dB on white noise; there is no level control.
- Depth above 1 does not make it wider; Speed and Depth set how much the pitch moves (6.6 cent at 5 and 5, up to 85
  cent at 10 and 10).

## Silence gate

Silent inputs and outputs (at or below -80 dBFS) for 0.1 s stop the processing; the inputs are passed on, and the first
louder input sample starts it again. The LFO stands still while the gate is closed.

## Tests

`tests/unit/Modulation/DimensionChorus_test.cpp` (the chorus), `tests/host/JaysChorus_test.cpp` (through the binary:
Depth 0 exact, stereo cross-feed, Mono equal to the left input on both, Speed and Depth, the glide of a Depth change);
the generic host tests and the memory probe. On the device
`tools/jp.py test-device jayschorus` (with `jayschorus_expected`): Depth 0 and bypass exact on both outputs; levels of
sines at Speed 10 against the Mac within 0.1 dB; with the right input unplugged, Input Stereo and Mono as on the Mac;
speed, depth and input jumps without clicks; extremes, addressing, xruns.

## Performance on the Dwarf

<!-- perf:begin -->
| Settings | CPU (points of mod-ui's DSP load) | Range over the cycles |
|---|---|---|
| defaults | 1.8 | 1.1 to 1.8 |
| silent input, defaults | 1.1 | 0.7 to 1.3 |

Memory: the plugin allocates 16 kB when it is created (at 48 kHz, peak 16 kB, nothing while it runs; counted by its memory probe on 2026-12-18); the binary is 14 kB. Xruns while processing: 0.

Measured 2026-12-18 with tools/jp.py perf: plugin 0.1.0, commit b6e9cf2+changes, MOD OS v1.13.5.3315, jackd 48000 Hz, 128 frames; input siggen white noise at -12 dBFS; median of 3 cycles of 6 s with and without the plugin.
<!-- perf:end -->

## Status

0.1.0 alpha. Mac tests and device test pass, performance measured; not yet listened to (`docs/roadmap.md`, Jays Chorus).

## Sources

`docs/references.md`: AbacDsp's `DimensionChorus.h` and the knob mapping of its Jays Twin (section 3), the routing of
the Roland SDD-320 (section 2).
