# VoiceSteal

Checks of how a voice ends when another note takes it over: `jp::StealFade` (`dsp/Synthesizer/StealFade.h`) with
`jp::MorphexsynthVoice`, as `plugins/morphexsynth` uses them. The questions here: does a steal still click, and how long
does the fade have to be.

Regenerate the charts with `dev-scripts/dev-docs-plots.sh VoiceSteal` (program `VoiceStealExplore.cpp`, data in
`generated/`, rendering in `plots.sh`). The checks are `tests/unit/Synthesizer/StealFade_test.cpp`,
`MorphexsynthVoice_test.cpp` and `VoiceAllocator_test.cpp` there, and the three steal tests in
`tests/unit/Plugins/MorphexsynthPedal_test.cpp`.

## What happens at a steal

1. The old voice renders its next 256 samples (5.3 ms at 48 kHz) at once. They are multiplied by half a raised cosine
   (1 at the first sample, 0 at the end, flat at both) and added to a stereo ring buffer.
2. The voice is silenced and starts the new note from zero, like a free voice: phases, filter, envelopes, gain.
3. The ring buffer is added to the sum of the voices like one more voice. Several steals add up in it.

The technique is the author's. Before it, the voice was triggered while it sounded: phases and envelopes went on, but the
filter was cleared and the gain of the new velocity set at once, so the output jumped to 0 within one sample.

## The output around a steal

![A stolen bass note](vs_waveform.png)

A low note (E2, the oscillators, envelopes and filter of the factory patch Warm Bass) is taken over by E3 at a lower
velocity. The largest step from one sample to the next is 0.0018 before the steal. In the millisecond after it, it is
0.070 for the voice triggered while it sounds and 0.0019 with the fade.

## The length of the fade

![Spectrum of the end of the old note](vs_length.png)

The old note alone, ended at the middle of the window (Hann, 8192 samples). Highest level in dB (a full-scale sine is 0):

| End | from 300 Hz up | from 1 kHz up | from 3 kHz up |
|---|---|---|---|
| cut at once | -56 | -72 | -81 |
| 128 samples | -59 | -101 | -128 |
| 256 samples | -69 | -106 | -139 |
| 512 samples | -68 | -109 | -152 |
| the note goes on | -63 | -105 | -153 |

With 256 samples nothing sticks out above what the note itself has there; 512 samples gain nothing that could be heard and
cost twice as much. Below 300 Hz the end of a note is part of the note, whatever the fade.

What a steal costs on the Dwarf is in `docs/plans/morphexsynth.md`, "Morphexsynth voice stealing".
