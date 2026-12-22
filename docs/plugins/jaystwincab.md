# jaystwincab: stereo power amp and speakers of a Fender Twin Reverb

`plugins/jaystwincab/` (`jp::JaysTwinCabPedal`), bundle `jaypacks-jaystwincab.lv2`, URI
`https://github.com/scjurgen/jaypacks-dwarf-dsp/plugins/jaystwincab`, display name "Jays TwinCab".
Stereo in, stereo out, version 0.1.0 (alpha). The output section of Jays Twin (`docs/plugins/jaystwin.md`) for each
of two channels: the third preamp stage V4B (where the amp mixes in the reverb), the phase inverter, the four 6L6GC
power tubes with the amp's feedback, one speaker of the 2x12 cabinet and the level. It is the last of three plugins
that together are Jays Twin (Jays TwinPreamp, `docs/plugins/jaystwinpreamp.md`; Jays SpringTank,
`docs/plugins/jaysspringtank.md`): there, at Spread 0, each channel is exactly the amp.

![jaystwincab pedal face in mod-ui](images/jaystwincab.png)

## How it works

```mermaid
flowchart LR
    inL([in L]) --> v4bL["x 16, V4B"] --> powerL["phase inverter + 4 x 6L6GC"] --> cabL["left speaker"] --> outL([out L])
    inR([in R]) --> v4bR["x 16, V4B"] --> powerR["phase inverter + 4 x 6L6GC"] --> cabR["right speaker"] --> outR([out R])
```

- **The output of Jays Twin, twice.** `plugins/twinparts/TwinPowerCabBlock.h`, copied from `JaysTwinPedal.h`: V4B,
  the channel mix and the 1 nF into the phase inverter (141 Hz), the push-pull power stage with the amp's feedback
  and the grid-current bias shift, the cabinet fitted to measured responses (Jensen or Bludotone), the output trim and
  Level. Details: `docs/plugins/jaystwin.md` and `documentation/JaysTwin/README.md`. The two channels share only
  their settings; each input reaches only its own output.
- **Levels.** Each input is read as V4B's grid node over 16 V per full scale, the line level of the three plugins;
  other signals drive the power tubes harder or softer.
- **The speakers of a pair** (after AbacDsp's stereo Twin): no two speakers of a cabinet are alike. The left one has
  the peaks and notches of the fit a little lower and deeper, the right one higher and shallower; Spread scales the
  difference (Jensen: 2.5 % in frequency and 8 % in depth at Spread 1, Bludotone: 1 % and 4 %). Each side keeps the
  fit's level from 500 Hz to 2 kHz, so the image stays centred (within 0.23 dB on the test chord at Spread 1). The
  sides differ by 0.51 dB rms at Spread 1 and 1.00 dB at 2 (Jensen; Bludotone 0.64 and 1.28 dB) from 35 Hz to 8 kHz,
  most at the notches (charts in `documentation/JaysTwin/` "The speakers of a pair"). Spread and Cabinet exchange the
  filters' coefficients at once (Cabinet also clears them, a click).

## Controls

| Control | Range | Default | Notes |
|---|---|---|---|
| Level | -30 to +12 dB | 0 dB | On the pedal face; both channels |
| Cabinet | Jensen, Bludotone | Jensen | Settings only; the 2x12 cabinet (a change clicks) |
| Spread | 0 to 2 | 1 | Settings only; how far the two speakers differ, 0 both as the fit |

No presets.

## Using it

Suggestions, not measurements:

- The stereo amp: Jays TwinPreamp, then two Jays SpringTanks (Length -3 and +3 %), one into each input. With Spread
  at 1 the channels differ by the speakers and by the reverb tails; Spread 0 and both tanks at Length 0 give the mono
  Jays Twin on both sides.
- One mono signal into both inputs gives a subtle stereo picture from the speakers alone; raise Spread for more.
- Two different signals (two guitars, two preamps) give two amps of the same kind side by side.
- The cabinet rolls off above 4 to 5 kHz: put the plugin last before the output, or turn off the cabinet simulation of
  any following plugin.

## Silence gate

Silent inputs and outputs (at or below -80 dBFS) for 0.1 s stop the processing; the inputs are passed on, and the first louder sample starts it again at that sample (`documentation/SilenceGate/`). Put abGate first in the chain: a guitar with its volume off is noise at about -80 dBFS, which keeps the gate open.

## Performance on the Dwarf

<!-- perf:begin -->
| Settings | CPU (points of mod-ui's DSP load) | Range over the cycles |
|---|---|---|
| defaults | 31.3 | 30.8 to 31.5 |
| silent input, defaults | 0.7 | 0.5 to 0.8 |

Memory: the plugin allocates 580 kB when it is created (at 48 kHz, peak 580 kB, nothing while it runs; counted by its memory probe on 2026-12-17); the binary is 50 kB. Xruns while processing: 0.

Measured 2026-12-17 with tools/jp.py perf: plugin 0.1.0, commit 0c48994+changes, MOD OS v1.13.5.3315, jackd 48000 Hz, 128 frames; input siggen white noise at -12 dBFS; median of 3 cycles of 6 s with and without the plugin.
<!-- perf:end -->

Adding the plugin to a board takes about 340 ms (Jays Twin 460 ms, a small plugin 110 to 160 ms, most of that
mod-ui's own; median of 8 adds on an empty graph, 2026-12-22). The time goes into the tube stage tables, solved
from the circuit when the plugin is created; the two channels have the same tables, so they are solved once.

The stereo graph of "Using it" (TwinPreamp, two SpringTanks, TwinCab, all at their defaults), measured as a whole in
the device test on 2026-12-16 and 2026-12-17 (siggen and two meters running beside it, their load subtracted; four
runs): 57.8 to 58.2 points with both tanks at High, 46.1 to 46.7 with both at Econ. That is less than the sum of the single figures
above and on the other pages (75.6 at High); the reason is not known. With other plugins on the board, Econ on both
tanks leaves the most room.

## Tests

`tests/unit/Plugins/JaysTwinCabPedal_test.cpp` (Spread 0 equal channels, the sides' difference and level at Spread 1,
the channels apart, in-place and crossed buffers), `tests/unit/Filters/TwinCabinet_test.cpp` (the sides: their
difference, their mean against the fit, the corners, Spread 0 the fit, the difference scaling with Spread),
`tests/unit/Plugins/JaysTwinChain_test.cpp` (with Jays TwinPreamp and Jays SpringTank against Jays Twin), and
`tests/host/JaysTwinCab_test.cpp` (through the binary: TTL against the pedal, Level and Spread swept and jumped
without clicks on both channels, the channels apart also with the host's in-place buffers, Spread 0 equal channels,
no subnormals), `tests/host/JaysTwinChain_test.cpp`; the generic host tests and the memory probe. On the device
`tools/jp.py test-device jaystwincab` (with `jaystwincab_expected`; the shared steps in
`tools/device_tests/twinsplit.py`; the step `stereo` needs Jays TwinPreamp and Jays SpringTank installed, which their
own device tests do): bypass exact on both sides; band gains of white noise at -76 dBFS (-80 until the silence gate, which passes signals at or below -80 dBFS on unprocessed; the figures here were measured at -80) on both inputs at Spread 0, 1
and 2, both cabinets and Level -6 dB, per side within 0.1 dB of the Mac from 250 Hz up (2026-12-16, two runs: at most 0.049 dB)
and within 0.5 dB at 125 Hz (at most 0.26 dB, Bludotone at Spread 2), 63 Hz reported only (the cabinet's steep low
cut, as for Jays Twin: up to 0.41 dB from the Mac, coherence 0.978 to 0.994); the level of a 237 Hz sine at -12 dBFS per
side for six settings within 0.002 dB of the Mac; level and spread jumps within 1.3 times the steady step (Spread on
the left at 1.27 times: the coefficients change at once, 1.21 times on the Mac); extremes, silence after noise without
denormals, addressing; the stereo graph (TwinPreamp into two SpringTanks at Length -3 and +3 %, into TwinCab) against
the same graph on the Mac, per side within 0.001 dB at Reverb 0 and at Reverb 2; xruns; the CPU is reported, not
judged. The test leaves the stereo graph loaded for playing, with the Dwarf's input 1 into TwinPreamp.

## Sources

The sources of Jays Twin's power section and cabinets (`docs/plugins/jaystwin.md`, "Sources", 2 to 9); the speakers
of a pair after AbacDsp's stereo Twin (`src/includes/Filters/TwinCabinet.h`, https://github.com/scjurgen/AbacDsp,
provenance in `docs/references.md`).
