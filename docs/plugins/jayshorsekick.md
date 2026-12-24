# jayshorsekick: metronome with drum takes

`plugins/jayshorsekick/` (`jp::JaysHorsekickPedal`), bundle `jaypacks-jayshorsekick.lv2`, URI
`https://github.com/scjurgen/jaypacks-dwarf-dsp/plugins/jayshorsekick`, display name "Jays Horsekick". No audio input,
stereo out: connect it to the outputs of the board beside the effect chain.

![jayshorsekick pedal face in mod-ui](images/jayshorsekick.png)

**Status:** 0.1.0 alpha. Mac tests pass, device test passes (`tools/jp.py test-device jayshorsekick`), performance
measured. Listened to by the author on the Dwarf (2026-12-24): works fine, BD+HH too.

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
  takes ring at once, so a long take is not cut by the next click. The takes are the author's own old recordings
  (originals in `samples/`).
- **BD+HH.** A fifth choice: the bass drum on the first click of the bar and of every further group, the hi-hat on
  the others, each with its own takes in turn. 4/4 is BD, HH, BD, HH; 3+2/4 is BD, HH, HH, BD, HH. The bass drum
  plays at Strong and Medium, the hi-hat at Weak: turn Weak up to balance the two.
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
| Instrument | BD, SD, HH, Wood, BD+HH | Wood | On the face |
| Rhythm | the 19 meters above | 4/4 | On the face. Running free a new meter starts at the next bar line, following the board at the next click |
| Tempo | 40 to 300 bpm | 120 | On the face; only with Source Own |
| Strong, Medium, Weak | -60 to +6 dB | 0, -6, -12 | On the face; -60 is off |
| Start/Stop | off, on | off | The labelled button on the face; can be assigned to a footswitch |
| Source | Transport, Own | Transport | In the settings |

No presets. The footswitch drawn on the face is the bypass.

## Limits

- The metronome counts its own bars from the start of the transport: in a meter whose length differs from the board's
  beats per bar, its bar lines are not the board's.
- The board's beats per bar have no effect, a change while rolling included: the metronome takes out the jump it
  would make in its count. One added after such a change counts from the board's bar times its beats per bar, so two
  added at different times can differ.
- The takes peak near full scale: above about +1 dB the loudest level clips at the output (wood block at +6 dB: 5 dB
  over).
- The takes are 48 kHz and are resampled without a filter against aliasing at other rates.

## Performance on the Dwarf

<!-- perf:begin -->
| Settings | CPU (points of mod-ui's DSP load) | Range over the cycles |
|---|---|---|
| defaults | 1.2 | 1.2 to 1.3 |
| running, 4/4 at 120 bpm | 1.5 | 1.3 to 1.5 |
| running, BD, 12/8 at 300 bpm | 5.1 | 4.8 to 5.1 |

Memory: the plugin allocates 1592 kB when it is created (at 48 kHz, peak 1629 kB, nothing while it runs; counted by its memory probe on 2026-12-24); the binary is 30 kB. Xruns while processing: 0.

Measured 2026-12-24 with tools/jp.py perf: plugin 0.1.0, commit becbc0b+changes, MOD OS v1.13.5.3315, jackd 48000 Hz, 128 frames; input none (no audio input); median of 3 cycles of 6 s with and without the plugin.
<!-- perf:end -->

## Tests

`tests/unit/Sequencing/` and `tests/unit/Sampler/` (the blocks), `tests/unit/Plugins/JaysHorsekickPedal_test.cpp`,
`tests/host/JaysHorsekick_test.cpp` (through the binary, with a simulated board transport: every click's sample, take
and level against the files of the bundle) and the generic host tests. On the device
`tools/jp.py test-device jayshorsekick` drives the board's transport, records the outputs and explains every sample of
the recordings with the takes of the bundle: Start and Stop, meters and accents, BD+HH, changes of tempo and of
beats per bar, joining, bypass, addressing and xruns.

## Sources

"Time signature", Wikipedia, https://en.wikipedia.org/wiki/Time_signature (simple, compound and additive meters);
ITU-R BS.1770 (the loudness of the takes). Full source list: `docs/references.md`, section 2.
