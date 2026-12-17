# jaystwinpreamp: the preamp of a Fender Twin Reverb

`plugins/jaystwinpreamp/` (`jp::JaysTwinPreampPedal`), bundle `jaypacks-jaystwinpreamp.lv2`, URI
`https://github.com/scjurgen/jaypacks-dwarf-dsp/plugins/jaystwinpreamp`, display name "Jays TwinPreamp".
Mono in, mono out, version 0.1.0 (alpha). The preamp of Jays Twin (`docs/plugins/jaystwin.md`) as a plugin of its
own: the first 12AX7 stage, the AB763 tone stack, the volume pot with the bright cap and the second 12AX7 stage. It is
the first of three plugins that together are Jays Twin: Jays TwinPreamp, Jays SpringTank
(`docs/plugins/jaysspringtank.md`) and Jays TwinCab (`docs/plugins/jaystwincab.md`). Chained in that order with Level
at 0 dB, Tone 5, Length 0 and Spread 0 they give Jays Twin's output sample for sample; with two SpringTanks and the
stereo TwinCab they make a stereo amp.

![jaystwinpreamp pedal face in mod-ui](images/jaystwinpreamp.png)

## How it works

```mermaid
flowchart LR
    input([in, 1 V per full scale]) --> v2a["V2A 12AX7"] --> stack["tone stack (AB763 TMB)"]
    stack --> bright["volume + bright (1M pot, 120 pF)"] --> v2b["V2B 12AX7"]
    v2b --> line["/ 16 V per full scale"] --> level["Level"] --> output([out])
```

- **The stages of Jays Twin.** `plugins/twinparts/TwinPreampBlock.h`, copied from `JaysTwinPedal.h`: the same
  component values, Koren triodes with grid current, bias shift and first-order ADAA, the closed-form tone stack and
  the bright cap steered by Gain. How each part works and why: `docs/plugins/jaystwin.md` ("How it works") and
  `documentation/JaysTwin/README.md`.
- **The line level between the plugins.** The output is V2B's plate swing over 16 V per full scale: a power of two,
  so Jays SpringTank and Jays TwinCab, which multiply by 16 again, see the volts of the amp exactly. At the defaults
  (Gain 3) the plugin is as loud as its input (-0.09 dB for the test chord, a guitar chord peaking at -12 dBFS).
- **Level.** With Gain the output rises by about 31 dB from Gain 3 to 11 and falls by 22 dB to Gain 0; its peak
  passes full scale from Gain 6 on (chart in `documentation/JaysTwin/` "Level between the plugins"). Into
  SpringTank and TwinCab that is no problem (floats), into anything else it clips: Level brings it back. Turned
  down it also drives the reverb's driver and the power section less, like a master volume between the sections.
  Smoothed per sample.

## Controls

| Control | Range | Default | Notes |
|---|---|---|---|
| Bass | 0 to 10 | 5 | On the pedal face; bass pot of the tone stack |
| Mid | 0 to 10 | 5 | On the pedal face; mid pot |
| Treble | 0 to 10 | 5 | On the pedal face; treble pot (it also moves the mid dip) |
| Gain | 0 to 11 | 3 | On the pedal face; the volume pot from the amp's 1.5 to 10, then up to 1.5 times more; steers the bright cap |
| Level | -30 to +12 dB | 0 dB | On the pedal face; 0 dB keeps the chain equal to Jays Twin |
| Bright | off, on | off | Settings only |

No presets.

## Using it

Suggestions, not measurements:

- In front of Jays SpringTank and Jays TwinCab, leave Level at 0 dB: the chain is then Jays Twin, and Gain drives
  the power tubes in TwinCab as on the amp. The preamp alone distorts little even at high gain; the Twin's breakup
  comes from the power section.
- As a stereo amp: TwinPreamp into two SpringTanks (Length -3 and +3 %), each into one input of TwinCab
  (`docs/plugins/jaystwincab.md`).
- Alone, or in front of other plugins: turn Level down by about as much as Gain is above 3 (about -16 dB at Gain 7,
  -27 dB at 10, -31 dB at 11; chart `documentation/JaysTwin/jt_split_levels.png`). The output has no cabinet:
  it is the bright, unfiltered preamp.

## Silence gate

Silent input and output (at or below -80 dBFS) for 0.1 s stop the processing; the input is passed on, and the first louder sample starts it again at that sample (`documentation/SilenceGate/`). Put abGate first in the chain: a guitar with its volume off is noise at about -80 dBFS, which keeps the gate open.

## Performance on the Dwarf

<!-- perf:begin -->
| Settings | CPU (points of mod-ui's DSP load) | Range over the cycles |
|---|---|---|
| defaults | 5.0 | 4.7 to 5.1 |
| silent input, defaults | 1.0 | 0.7 to 1.1 |

Memory: the plugin allocates 258 kB when it is created (at 48 kHz, peak 258 kB, nothing while it runs; counted by its memory probe on 2026-12-17); the binary is 34 kB. Xruns while processing: 0.

Measured 2026-12-17 with tools/jp.py perf: plugin 0.1.0, commit 0c48994+changes, MOD OS v1.13.5.3315, jackd 48000 Hz, 128 frames; input siggen white noise at -12 dBFS; median of 3 cycles of 6 s with and without the plugin.
<!-- perf:end -->

## Tests

`tests/unit/Plugins/JaysTwinPreampPedal_test.cpp` (the defaults as loud as the input, the level against Gain, Level
an exact gain after the stages), `tests/unit/Plugins/JaysTwinChain_test.cpp` (the three pedals against Jays Twin
sample for sample, in place, blocks of 1 to 256 samples, knobs moved, 44.1 and 48 kHz),
`tests/unit/Plugins/TwinParts_test.cpp` (the blocks), and `tests/host/JaysTwinPreamp_test.cpp` (through the binary:
TTL against the pedal, knob sweeps and jumps without clicks, the defaults and Level in dB, the tail after a loud
chord), `tests/host/JaysTwinChain_test.cpp` (the three binaries against Jays Twin's); the generic host tests and the
memory probe. On the device `tools/jp.py test-device jaystwinpreamp` (with `jaystwinpreamp_expected`; the shared steps
in `tools/device_tests/twinsplit.py`): bypass exact; band gains of white noise at -76 dBFS (-80 until the silence gate, which passes signals at or below -80 dBFS on unprocessed; the figures here were measured at -80) for six tone and gain
settings within 0.1 dB of the Mac in every band from 63 Hz to 8 kHz (2026-12-16: at most 0.091 dB, at 63 Hz with Bass
10, where the meter's band scatters most); the level of a 237 Hz sine at -12 dBFS at Gain 0, 3, 5, 10 and 11 and at
Level -30 and +12 dB within 0.001 dB of the Mac; treble, gain and level jumps within 1.3 times the steady step;
extremes (+31.5 dBFS peak with every control at its maximum), silence after noise without denormals, addressing,
xruns; the CPU is reported, not judged.

## Sources

The sources of Jays Twin's preamp (`docs/plugins/jaystwin.md`, "Sources", 1, 2, 6 to 9); the cut between the
sections after AbacDsp's stereo Twin (`examples/jaystwin`, https://github.com/scjurgen/AbacDsp, provenance in
`docs/references.md`).
