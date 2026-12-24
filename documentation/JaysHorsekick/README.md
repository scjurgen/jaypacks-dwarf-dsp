# Jays Horsekick

Charts of the metronome `plugins/jayshorsekick/` (`dsp/Sequencing/Meter.h` and `BarClock.h`,
`dsp/Sampler/WavFile.h` and `RoundRobinVoices.h`). The questions they answer: how exactly the clicks fall, which
accents a bar has, how they follow the board's transport, what happens at other sample rates and what was done to the
recordings.

Regenerate with `dev-scripts/dev-docs-plots.sh JaysHorsekick` (program `JaysHorsekickExplore.cpp`, data in
`generated/`, rendering in `plots.sh`); the numbers below are its `summary.txt`. For the timing and the accents the
pedal plays takes of one sample each, so a click is one sample of the output and its value is its level.

## Timing

![The latest click of 60 s against its ideal time, 40 to 300 bpm](jh_timing.png)

Running free, a click sounds on the first sample at or after its ideal time: less than one sample late (20.8 us at
48 kHz) at every whole tempo from 40 to 300 bpm, in 4/4 and 6/8, and no lateness adds up over the 60 s. The dips to
zero are the tempos with a whole number of samples per click. At 44.1 and 96 kHz (4/4, five tempos) the same holds.

Following the board, 120 s each at 40, 97, 120, 137.3 and 300 bpm: all 1389 clicks are there, at most one sample from
the board's beat, with blocks of 16, 128 and 1024 samples.

## Accents

![One bar of 4/4, 3+2/4, 6/8 and 4+4+3/8](jh_accents.png)

At the default levels the first click of the bar is strong (0 dB), the first of every further group medium (-6 dB),
the others weak (-12 dB). All 19 meters (S strong, M medium, w weak):

| Meter | Bar | Meter | Bar |
|---|---|---|---|
| 2/4 | `Sw` | 2+2+3/4 | `SwMwMww` |
| 3/4 | `Sww` | 2+3+2/4 | `SwMwwMw` |
| 4/4 | `SwMw` | 3+2+2/4 | `SwwMwMw` |
| 5/4 | `Swwww` | 6/8 | `SwwMww` |
| 3+2/4 | `SwwMw` | 9/8 | `SwwMwwMww` |
| 2+3/4 | `SwMww` | 4+4+3/8 | `SwwwMwwwMww` |
| 6/4 | `Swwwww` | 12/8 | `SwwMwwMwwMww` |
| 3+3/4 | `SwwMww` | 4+3+3+3/8 | `SwwwMwwMwwMww` |
| 7/4 | `Swwwwww` | | |
| 4+3/4 | `SwwwMww` | | |
| 3+4/4 | `SwwMwww` | | |

In the meters in 8ths the tempo counts dotted quarters, three clicks each.

## The board's transport

![Clicks, board beats, transport and Start over 12 s](jh_transport.png)

The board here is a model of mod-host as its source reads (`docs/references.md`): it sends the position in every block
while it rolls, and after a tempo change it counts the beats anew from the frame count.

- Start is on before the transport rolls: silent, and the first click comes with the transport, on 1.
- At 3.2 s the tempo changes from 120 to 150 bpm. The board's count jumps from beat 5.2 to beat 6, the third beat of
  the second bar. The metronome takes the new place, and leaves the click of that beat out because the last one
  sounded 0.1 s before, less than half a click (0.2 s).
- A stopped transport is silent; a restarted one starts on 1.
- Stop silences the metronome while the board goes on. Start again does not restart the bar: the next click is the
  board's next beat, here the second of the bar.

## Sample rates

![The first 4 ms of a wood block take at 44.1, 48 and 96 kHz](jh_rates.png)

A take is read with cubic Hermite interpolation at the ratio of its rate to the host's: the three curves lie on each
other and the take lasts 130.3 ms at all three. There is no filter against aliasing, so this is meant for hosts near
the 48 kHz of the takes.

## The takes

![Level over time of the first take of each instrument, recording and prepared](jh_takes.png)

`tools/prepare_horsekick_samples.py` cuts each tail after the last sample above -50 dB of its peak (with a 30 ms
fade) and gives every file the same loudness (ITU-R BS.1770 weighting), with no peak above -1 dBFS.

| Take 1 | Recording | Prepared |
|---|---|---|
| Bass drum | 476 ms, -3.2 dB peak | 321 ms, -3.8 dB peak |
| Snare | 339 ms, -1.9 dB peak | 279 ms, -7.5 dB peak |
| Soft hi-hat | 533 ms, -19.3 dB peak | 280 ms, -6.2 dB peak |
| Wood block | 251 ms, -9.0 dB peak | 130 ms, -1.2 dB peak |

The recordings are not in the repository; without them `plots.sh` leaves this chart as it is.
