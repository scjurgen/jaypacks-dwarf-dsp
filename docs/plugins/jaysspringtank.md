# jaysspringtank: the spring reverb of a Fender Twin Reverb

`plugins/jaysspringtank/` (`jp::JaysSpringTankPedal`), bundle `jaypacks-jaysspringtank.lv2`, URI
`https://github.com/scjurgen/jaypacks-dwarf-dsp/plugins/jaysspringtank`, display name "Jays SpringTank".
Mono in, two outputs (Out: dry and reverb as the amp mixes them; Wet: the reverb alone), version 0.2.0 (alpha), a
reverb plugin. The spring reverb of Jays Twin
(`docs/plugins/jaystwin.md`) as a plugin of its own, with a Tone control and settings beyond a real tank: the send
and dwell, the 12AT7 driver and its transformer, an input diffuser, the spring tank, the 12AX7 recovery tube and the
return, mixed with the dry signal as the amp mixes it. It is the middle of three plugins that together are Jays Twin
(Jays TwinPreamp, `docs/plugins/jaystwinpreamp.md`; Jays TwinCab, `docs/plugins/jaystwincab.md`): there, at Tone 5
and Length 0, it is exactly the amp's reverb. Two of them at Length -3 and +3 % give two different tails from one
signal, for a stereo amp. No kick for now (a CV input for it is planned, `docs/roadmap.md` "Next").

![jaysspringtank pedal face in mod-ui](images/jaysspringtank.png)

## How it works

```mermaid
flowchart TB
    input([in, line level]) --> volts["x 16 V per full scale"] --> dwell["Reverb In, dwell, 500 pF"]
    dwell --> driver["V3 12AT7 driver, 25k:8 transformer"] --> diffuser["input diffuser"] --> tank["spring tank"]
    tank --> recovery["V4A 12AX7 recovery"] --> ret["3 nF, return highpass"] --> tone["Tone: high or low shelf"]
    tone --> reverb["Reverb"] --> sum["+ dry, as at V4B's grid"]
    volts --> sum --> line["/ 16"] --> output([out])
    tone --> wetlevel["Wet level, / 16"] --> wet([wet])
```

- **The reverb of Jays Twin.** `plugins/twinparts/TwinSpringTankBlock.h`, copied from `JaysTwinPedal.h`: the
  driver and recovery triodes, the parametric spring tank (per spring a loop of stretched allpass filters, after
  Parker and Gamper et al.), Dattorro's input diffuser doubled, Reverb quality High, Econ (the tank at half the rate
  between half-band filters) and Off. Details: `docs/plugins/jaystwin.md` and `documentation/JaysTwin/README.md`
  ("Spring reverb", "Reverb quality").
- **Levels.** The input is read as V2B's plate over 16 V per full scale and the output is V4B's grid node over the
  same, the line level of the three plugins: after Jays TwinPreamp the driver sees what it sees in the amp. Reverb 0
  passes the input exactly (also with quality Off).
- **Reverb In** is a switch for the footswitches, on by default. Off takes the signal from the driver (ramped in
  20 ms): nothing new reaches the tank, the tail rings out, and the dry signal on Out stays. Unlike Reverb 0 it does
  not cut what is already ringing.
- **Tone** is not a circuit of the amp (the 6G15 reverb unit's tone network acts as a level in the Twin's wet band,
  `docs/plans/jays-twin.md` "Jays Twin split"): two cookbook shelves on the wet, after the return. 5 is neutral (the
  shelves are skipped); towards 0 a high shelf at 2 kHz takes the sparkle out, down to -12 dB at 0; towards 10 a low
  shelf at 500 Hz takes the low end out, down to -12 dB at 10. Charts: `documentation/JaysTwin/` ("Tone of
  SpringTank"). The wet lies mostly between 240 Hz and 4.6 kHz, so Tone 0 is the stronger end (2.8 dB less wet in
  that band, against 0.9 dB at 10).
- **Length** shortens or lengthens every spring, -50 to +100 %: the echoes come faster or slower (their period
  measured at 30, 60 and 120 ms for -50, 0 and +100 %). Shorter springs ring longer broadband (their transition
  region rings longer than the Decay setting) and their tail is louder (a burst's tail 2.9 dB louder at -50 %, 2.8 dB quieter at +100 %). Any two Lengths give uncorrelated tails
  (correlation below 0.08 from 0.1 % apart): AbacDsp's stereo Twin uses -3 and +3 %.
- **Decay** is the T60 at low frequencies, 0.5 to 10 s (a real tank: about 1.2 to 4 s); measured 0.51 and 10.03 s
  below 1 kHz at Length 0. Away from Length 0 and at short decays it drifts (1.43 s for Decay 1 at -50 %).
- **Dwell** -24 to +24 dB: the send into the driver. A quiet signal follows it in dB; a loud one drives the driver
  into clipping (+24 dB on a full-scale chord gives 10.6 dB more wet).
- **Wet output.** Wet carries the reverb alone, after Tone and before the Reverb knob: at Wet level 0 dB it is what
  Reverb 10 adds to Out (on the Mac Wet equals Out minus In within 7.5e-9 for the test chord at -12 dBFS, one rounding of the sum;
  `documentation/JaysTwin/`, `split_summary.txt`), whatever Reverb is
  set to. Reverb mixes only Out: at Reverb 0 Out is exactly dry and the reverb is still on Wet. Wet level (-24 to
  +24 dB, a setting) scales Wet alone. With Reverb quality Off Wet is silent. Bypass is checked on Out only (on Wet a
  don't-care: a bypassed reverb cuts its tail anyway).
- Spring, Length and Reverb quality clear the tank when they change; Dwell, Tone, Reverb and Wet level are smoothed
  per sample; Decay sets the tank's loop gain at once, without clearing it.

## Controls

| Control | Range | Default | Notes |
|---|---|---|---|
| Dwell | -24 to +24 dB | 0 dB | On the pedal face; send level into the driver, 0 as on the amp |
| Tone | 0 to 10 | 5 | On the pedal face; 5 neutral, towards 0 a high shelf (2 kHz), towards 10 a low shelf (500 Hz), each to -12 dB |
| Reverb | 0 to 10 | 2 | On the pedal face; the amp's reverb pot: 0 dry, 10 the full reverb |
| Spring | Two springs, Three springs, One spring | Two springs | Settings only; a change clears the tank |
| Decay | 0.5 to 10 s | 3.4 s | Settings only; T60 at low frequencies |
| Length | -50 to +100 % | 0 % | Settings only; every spring's round trip; a change clears the tank |
| Reverb quality | Off, Econ, High | High | Settings only; Econ costs much less CPU, Off passes the input; a change clears the tank |
| Wet level | -24 to +24 dB | 0 dB | Settings only; gain of the Wet output, 0 dB = what Reverb 10 adds to Out |
| Reverb In | off, on | on | Settings only, for a footswitch; off: nothing new reaches the tank, the tail rings out |

No presets.

## Using it

Suggestions, not measurements:

- After Jays TwinPreamp and before Jays TwinCab it is the Twin's reverb; Reverb around 2 is a light room, 10 the full
  reverb. Because TwinCab's power tubes come after it, the reverb gets distorted with the guitar at high gain, as on
  the amp.
- Stereo: two SpringTanks, one at Length -3 %, one at +3 %, fed by one TwinPreamp, into the two inputs of TwinCab.
  Keep their other settings equal.
- Tone towards 3 to 4 tames a bright, splashy reverb; towards 6 to 7 keeps it out of the low end of a full chord.
- Wet alone: set Reverb to 0 and take Wet into another effect (a delay, a modulation) or to a separate output, and mix
  it back at the end of the chain; Wet level sets how much. With Reverb above 0 Out already carries some reverb, so
  the two add up.
- Directly after the guitar or after another pedal the driver gets less (or more) than in the amp: set Dwell by ear.
  Long Decays and Length +100 % go beyond any real tank: slow, dark, metallic.

**Ducking:** send the `Wet` output through [Jays VCA](jaysvca.md), steered by Jays Comp's Reduction CV, and the reverb steps back while you play.

## Silence gate

Silent input and outputs (at or below -80 dBFS) for 0.1 s stop the processing; the input is passed on to Out, Wet gets 0, and the first louder input sample starts it again at that sample. The tank's tail keeps the gate open by itself (the outputs are measured too) until it is below -80 dBFS (`documentation/SilenceGate/`). Put abGate first in the chain: a guitar with its volume off is noise at about -80 dBFS, which keeps the gate open.

## Performance on the Dwarf

<!-- perf:begin -->
| Settings | CPU (points of mod-ui's DSP load) | Range over the cycles |
|---|---|---|
| defaults | 20.2 | 20.0 to 20.5 |
| defaults, reverb quality econ | 8.7 | 8.4 to 8.8 |
| defaults, reverb quality off | 0.8 | 0.8 to 0.8 |
| defaults, three springs | 26.9 | 26.8 to 27.5 |
| defaults, one spring | 16.1 | 15.9 to 16.2 |
| silent input, defaults | 0.6 | 0.5 to 0.7 |

Memory: the plugin allocates 626 kB when it is created (at 48 kHz, peak 626 kB, nothing while it runs; counted by its memory probe on 2026-12-23); the binary is 86 kB. Xruns while processing: 0.

Measured 2026-12-23 with tools/jp.py perf: plugin 0.2.0, commit 3bf9324+changes, MOD OS v1.13.5.3315, jackd 48000 Hz, 128 frames; input siggen white noise at -12 dBFS; median of 3 cycles of 6 s with and without the plugin.
<!-- perf:end -->

## Tests

`tests/unit/Plugins/JaysSpringTankPedal_test.cpp` (Reverb 0 exact, Wet equal to Out minus In at Reverb 10 and the
same at every Reverb, Wet level an exact gain on Wet only and smoothed, quality Off silent on Wet, in place equal to
separate buffers, each Tone the wet of Tone 5 through its shelf, two tanks at -3 and +3 % uncorrelated at equal level,
the T60 at Decay 0.5 and 10 s, Dwell +24 dB),
`tests/unit/Plugins/TwinParts_test.cpp` (Tone neutral at 5 and back to exactly neutral, Length scaling every round
trip), `tests/unit/Plugins/JaysTwinChain_test.cpp` (with Jays TwinPreamp and Jays TwinCab against Jays Twin), and
`tests/host/JaysSpringTank_test.cpp` (through the binary: TTL against the pedal, Tone, Reverb, Dwell and Wet level
swept and jumped without clicks on both outputs, Reverb 0 and quality Off exact on Out, Wet against Out minus In and
unchanged at Reverb 0, silent at quality Off, Wet level -24 and +24 dB on Wet only, Econ as loud as High, no
subnormals in the tail),
`tests/host/JaysTwinChain_test.cpp`; the generic host tests and the memory probe. On the device
`tools/jp.py test-device jaysspringtank` (with `jaysspringtank_expected`; the shared steps in
`tools/device_tests/twinsplit.py`; Out on the left audio output, Wet on the right): bypass, Reverb 0 and Reverb 10
with the quality Off exact on Out; the level of a sine at -12 dBFS on both outputs, after 6 s of silence and 2 s of
filling the tank (decay 1.2 s), at Reverb 10, 5 and 0, Dwell +12 dB, three and one spring, Econ, Tone 10, Length -50
and +100 % and Wet level -24 and +24 dB on 237 Hz, Tone 5 and 0 on 2 kHz, each within 0.0001 dB of the Mac
(2026-12-17); tone, reverb, dwell and wet level jumps within 1.45 times the steady step on both outputs (1.3 until
2026-12-23; the closest then was Dwell on Wet, 1.23); extremes (peaks below +20 dBFS on Out and +44 dBFS on Wet; +21.2 dBFS on Wet with every control
at its maximum), silence after noise without denormals, addressing, xruns; the CPU is reported, not judged.

## Sources

The sources of Jays Twin's reverb (`docs/plugins/jaystwin.md`, "Sources", 2, 4, 6, 10 to 14); the Fender 6G15 reverb
unit (its face Dwell, Tone, Reverb; schematic and Wikipedia in `docs/references.md`); the stereo pair of tanks after
AbacDsp's stereo Twin (`examples/jaystwin`, https://github.com/scjurgen/AbacDsp, provenance in `docs/references.md`).
