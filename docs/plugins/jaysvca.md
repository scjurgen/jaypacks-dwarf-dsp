# jaysvca: a gain steered by a control voltage, for ducking

`plugins/jaysvca/` (`jp::JaysVcaPedal`), bundle `jaypacks-jaysvca.lv2`, URI
`https://github.com/scjurgen/jaypacks-dwarf-dsp/plugins/jaysvca`, display name "Jays VCA". Stereo in, stereo out, with
one control voltage input. Made to duck the wet signal of a delay or a reverb with the Gain Reduction output of
[Jays Comp](jayscomp.md), so that the effects do not need CV inputs of their own.

![jaysvca pedal face in mod-ui](images/jaysvca.png)

**Status:** 0.1.0 alpha. Mac tests pass, device test passes (`tools/jp.py test-device jaysvca`), performance measured
on the Dwarf; listening is open.

## How it works

```mermaid
flowchart LR
    cv([CV]) --> position["position between CV at Start and CV at End"] --> curve["curve through 3 gains, in dB"]
    curve --> smooth["Smooth"] --> gain["x gain"]
    input([In L, In R]) --> gain --> output([Out L, Out R])
```

- **Curve.** The CV gives a position from 0 to 1 between CV at Start and CV at End, clamped there. Gain at Start, Mid
  and End are the gains in dB at 0, 0.5 and 1. A monotone cubic (`dsp/Numbers/ThreePointCurve.h` [1][2][3]) goes
  through the three: it passes each of them, never leaves their range, and three points on a line give a straight line.
- **Smooth.** The time constant of the gain in dB towards its new value, the same falling and rising: after 2.3 time
  constants it has made 90 % of the way. 1 ms follows the CV as it is (Jays Comp's CVs already have the compressor's
  attack and release).
- **Ends.** At -60 dB the output is silent. With nothing at CV the voltage is 0 V and the gain is Gain at Start; at
  0 dB the output is the input bit for bit.
- **CV ends.** CV at End may lie below CV at Start, which turns the curve round. Moving one end past the other while
  playing switches between Start and End, as fast as Smooth lets it.
- **Smoothing and latency.** The three gains and the two CV ends per sample over 20 ms. No latency. No buffers. Both
  channels get the same gain.

The charts are in `documentation/JaysVca/`.

## Controls

| Control | Range | Default | Notes |
|---|---|---|---|
| Gain at Start | -60 to +12 dB | 0 | On the pedal face; gain at CV at Start and below |
| Gain at Mid | -60 to +12 dB | -15 | On the pedal face; gain half way |
| Gain at End | -60 to +12 dB | -30 | On the pedal face; gain at CV at End and above |
| Smooth | 1 to 2000 ms | 1 | On the pedal face |
| CV at Start | 0 to 10 V | 0 | Settings only |
| CV at End | 0 to 10 V | 10 | Settings only |

No presets.

## Ducking a delay or reverb

```mermaid
flowchart LR
    guitar([guitar]) --> comp["Jays Comp"] --> out([amp or next pedal])
    guitar --> effect["delay or reverb, wet only"] --> vca["Jays VCA"] --> out
    comp -- Reduction CV --> vca
```

The guitar goes into the effect and, beside it, straight on to where it went before. Only the effect's wet signal goes
through Jays VCA, into the same input as the dry signal. Where Jays Comp should not change the sound, take the guitar's
dry path around it: it is then only the source of the CV (Threshold sets when the ducking starts, Ratio how deep it
goes, Release how fast the effect comes back).

The wet signal alone, per effect:

| Effect | Wet only |
|---|---|
| [Jays SpringTank](jaysspringtank.md) | the `Wet` output (mono) |
| [Jays Copycat](jayscopycat.md) | the `Send` output (mono, the repeat) without the Loop FX, or `Out L`/`Out R` at Mix 100 % |
| [Jays Basement](jaysbasement.md) | the `Wet` output (mono), or Dry -60 dB |
| [Eigenghost](eigenghost.md), [Strangers Ghost](strangersghost.md) | Dry -60 dB |
| [Particklelay](particklelay.md) | Dry 0 % |
| [Chronochroma](chronochroma.md) | Mix 100 % (the dry signal is then 147 dB down) |
| [Khans Voice](khansvoice.md), [Jays Tetrachoir](jaystetrachoir.md) | Dry -60 dB |

Jays Twin has no wet output: use the split version with Jays SpringTank.

## The three gains

| Start, Mid, End (dB) | CV | What it does |
|---|---|---|
| 0, -15, -30 | Reduction | the default: the wet drops by exactly what Jays Comp reduces (10 V = 30 dB) |
| 0, 0, -30 | Reduction | ducks only when you play hard |
| 0, -24, -30 | Reduction | ducks early and deep |
| -60, -15, 0 | Envelope | a swell: the signal comes up with the level of the playing |

**Bypass:** mod-host does not run a bypassed plugin: the signal passes at unity gain.

## Performance on the Dwarf

<!-- perf:begin -->
| Settings | CPU (points of mod-ui's DSP load) | Range over the cycles |
|---|---|---|
| defaults | 1.1 | 1.0 to 1.4 |
| silent input, defaults | 1.2 | 1.1 to 1.2 |

Memory: the plugin allocates 0.4 kB when it is created (at 48 kHz, peak 0.4 kB, nothing while it runs; counted by its memory probe on 2026-12-22); the binary is 14 kB. Xruns while processing: 0.

Measured 2026-12-22 with tools/jp.py perf: plugin 0.1.0, commit 614a06d+changes, MOD OS v1.13.5.3315, jackd 48000 Hz, 128 frames; input siggen white noise at -12 dBFS; median of 3 cycles of 6 s with and without the plugin.
<!-- perf:end -->

Measured with nothing at CV. While the CV moves the plugin works out its gain every sample.

## Tests

`tests/unit/Plugins/JaysVcaPedal_test.cpp` (unity bit for bit, the defaults against Jays Comp's scale, the three gains,
the CV ends, bad CV values, silence at -60 dB, Smooth, no step when knobs jump, block size and in place),
`tests/unit/Numbers/ThreePointCurve_test.cpp`, `tests/host/JaysVca_test.cpp` (through the binary: port order, TTL
defaults, the binary equals the pedal, the CV input) and the generic host tests. On the device
`tools/jp.py test-device jaysvca` (`jaysvca_expected`: bypass and no cable exact; inputs, CV and outputs recorded and
rebuilt on the Mac within -140 dB; -3 dB per volt at the defaults; knob jumps, extremes, addressing, xruns).

## Sources

1. F. N. Fritsch and R. E. Carlson, "Monotone Piecewise Cubic Interpolation", SIAM Journal on Numerical Analysis
   17(2), 238-246, 1980, https://doi.org/10.1137/0717021.
2. F. N. Fritsch and J. Butland, "A Method for Constructing Local Monotone Piecewise Cubic Interpolants", SIAM Journal
   on Scientific and Statistical Computing 5(2), 300-304, 1984, https://doi.org/10.1137/0905021 (the slope at the
   middle point).
3. C. Moler, "Numerical Computing with MATLAB", chapter "Interpolation" (pchip: the slopes at the ends),
   https://www.mathworks.com/content/dam/mathworks/mathworks-dot-com/moler/interp.pdf.

Full source list with archive links: `docs/references.md`, section 2.
