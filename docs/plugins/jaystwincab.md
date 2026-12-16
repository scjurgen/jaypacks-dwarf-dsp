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

## Performance on the Dwarf

<!-- perf:begin -->
Not measured yet (`docs/roadmap.md`, "Jays Twin split", step 5).
<!-- perf:end -->

## Tests

`tests/unit/Plugins/JaysTwinCabPedal_test.cpp` (Spread 0 equal channels, the sides' difference and level at Spread 1,
the channels apart, in-place and crossed buffers), `tests/unit/Filters/TwinCabinet_test.cpp` (the sides: their
difference, their mean against the fit, the corners, Spread 0 the fit, the difference scaling with Spread),
`tests/unit/Plugins/JaysTwinChain_test.cpp` (with Jays TwinPreamp and Jays SpringTank against Jays Twin), and
`tests/host/JaysTwinCab_test.cpp` (through the binary: TTL against the pedal, Level and Spread swept and jumped
without clicks on both channels, the channels apart also with the host's in-place buffers, Spread 0 equal channels,
no subnormals), `tests/host/JaysTwinChain_test.cpp`; the generic host tests and the memory probe. A device test
follows in step 5 of the split.

## Sources

The sources of Jays Twin's power section and cabinets (`docs/plugins/jaystwin.md`, "Sources", 2 to 9); the speakers
of a pair after AbacDsp's stereo Twin (`src/includes/Filters/TwinCabinet.h`, https://github.com/scjurgen/AbacDsp,
provenance in `docs/references.md`).
