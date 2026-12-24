# jayshorsekick: metronome with drum takes

`plugins/jayshorsekick/` (`jp::JaysHorsekickPedal`), bundle `jaypacks-jayshorsekick.lv2`, URI
`https://github.com/scjurgen/jaypacks-dwarf-dsp/plugins/jayshorsekick`, display name "Jays Horsekick". No audio input,
stereo out: connect it to the outputs of the board beside the effect chain.

![jayshorsekick pedal face in mod-ui](images/jayshorsekick.png)

**Status:** 0.1.0 alpha. Mac tests pass, device test passes (`tools/jp.py test-device jayshorsekick`); the
performance figures and the author's listening are open.

## How it works

```mermaid
flowchart TB
    board([Board transport]) --> clock["bar clock: where the next click is"]
    own([Tempo]) --> clock
    clock --> accent["accent of the click in the meter"]
    accent --> takes["next take of the instrument, at the level of the accent"]
    takes --> output([Out L and R])
```

- **Sound.** Four instruments, four takes each, played in turn: bass drum, snare, soft hi-hat, wood block. Up to eight
  takes ring at once, so a long take is not cut by the next click. The takes are the author's own old recordings.
- **Accents.** The first click of the bar plays at Strong, the first of every further group at Medium, the others at
  Weak: 4/4 is strong, weak, medium, weak; 3+2/4 is strong, weak, weak, medium, weak.
- **Meters.** 2/4 to 7/4 with the composed ones 3+2, 2+3, 3+3, 4+3, 3+4, 2+2+3, 2+3+2 and 3+2+2, and 6/8, 9/8,
  4+4+3/8, 12/8 and 4+3+3+3/8. In the meters in 8ths the tempo counts dotted quarters, three clicks each.
- **Start/Stop.** Off when the plugin is added. Start begins every instrument with its first take.

The blocks are `dsp/Sequencing/Meter.h`, `BarClock.h`, `dsp/Sampler/WavFile.h` and `RoundRobinVoices.h`; the charts
are in `documentation/JaysHorsekick/`.

## Source: the board or its own tempo

**Transport** (the default) follows the board's tempo and beats. While the transport is stopped the metronome is
silent. It follows whether Start is on or not, so Start does not restart the bar: the next click is the board's next
beat, at its place in the bar counted from the start of the transport. A transport that starts finds a started
metronome on 1. Tempo has no effect.

**Own** uses Tempo, and Start clicks at once, on 1. The transport has no effect.

## Controls

| Control | Range | Default | Notes |
|---|---|---|---|
| Instrument | BD, SD, HH, Wood | Wood | On the face |
| Rhythm | the 19 meters above | 4/4 | On the face. Running free a new meter starts at the next bar line, following the board at the next click |
| Tempo | 40 to 300 bpm | 120 | On the face; only with Source Own |
| Strong, Medium, Weak | -60 to +6 dB | 0, -6, -12 | On the face; -60 is off |
| Start/Stop | off, on | off | The labelled button on the face; can be assigned to a footswitch |
| Source | Transport, Own | Transport | In the settings |

No presets. The footswitch drawn on the face is the bypass.

## Limits

- The metronome counts its own bars from the start of the transport: in a meter whose length differs from the board's
  beats per bar, its bar lines are not the board's.
- A change of the board's beats per bar while the transport rolls moves the accent: the board keeps its bar number,
  and the metronome counts its place from bar times beats per bar. A change of tempo leaves the bar as it is.
- The takes peak near full scale: above about +1 dB the loudest level clips at the output (wood block at +6 dB: 5 dB
  over).
- The takes are 48 kHz and are resampled without a filter against aliasing at other rates.

## Performance on the Dwarf

<!-- perf:begin -->
Not measured yet. On the Mac its memory probe counts about 1.6 MB, nearly all of it the 16 takes, and nothing while it
runs.
<!-- perf:end -->

## Tests

`tests/unit/Sequencing/` and `tests/unit/Sampler/` (the blocks), `tests/unit/Plugins/JaysHorsekickPedal_test.cpp`,
`tests/host/JaysHorsekick_test.cpp` (through the binary, with a simulated board transport: every click's sample, take
and level against the files of the bundle) and the generic host tests. On the device
`tools/jp.py test-device jayshorsekick` drives the board's transport, records the outputs and explains every sample of
the recordings with the takes of the bundle: Start and Stop, meters and accents, tempo changes, joining, bypass,
addressing and xruns.

## Sources

"Time signature", Wikipedia, https://en.wikipedia.org/wiki/Time_signature (simple, compound and additive meters);
ITU-R BS.1770 (the loudness of the takes). Full source list: `docs/references.md`, section 2.
