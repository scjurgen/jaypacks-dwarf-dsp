# jaystetrachoir: four voice scale harmonizer

`plugins/jaystetrachoir/` (`jp::JaysTetrachoirPedal`), bundle `jaypacks-jaystetrachoir.lv2`, URI
`https://github.com/scjurgen/jaypacks-dwarf-dsp/plugins/jaystetrachoir`. Mono in, stereo out. Four voices that follow
the played note in a key and scale. For single notes.

![jaystetrachoir pedal face in mod-ui](images/jaystetrachoir.png)

## How it works

```mermaid
flowchart TB
    input([in]) --> analysis["analysis"] --> voice["voice: shift"] --> delay["delay"] --> level["level"] --> pan["pan"] --> mix["sum of 4"] --> output([out L, out R])
    analysis -- "peaks" --> note["note"] --> interval["scale interval"] -- "semitones" --> voice
    input -- "dry, centred" --> mix
```

One phase vocoder analysis feeds the four voices, as in Khans Voice (`plugins/voiceparts/VoiceShifterPedal.h`). Its
spectral peaks also give the played note (`dsp/Analysis/PeakNoteReader.h`, `documentation/PeakPitch/`), so the
interval applies to the very frame that is shifted. `dsp/Numbers/ScaleInterval.h` turns note, key, scale and interval
into semitones.

## Controls

On the face:

| Control | Range | Default | What it does |
|---|---|---|---|
| Key | C to B | C | first note of the scale |
| Scale | major, natural, harmonic and melodic minor (ascending), dorian, phrygian, lydian, mixolydian, locrian | major | |
| Interval 1 to 4 | -octave to +octave in scale steps, Unison in the middle | +3rd, +5th, -octave, -4th | the voice |

In the settings, per voice: Voice (on, off; voice 4 is off by default), Delay, Sync, Level and Pan as in Khans Voice.
For the pedal: Just, Dry, Economy, Tempo (board tempo, for Sync).

The shift is a whole number of semitones between two notes of the scale, so bends and vibrato carry into the voices.
A note outside the scale, and silence, keep the last interval. Before the first note of the scale the voices have the
intervals of the key note.

## Just intonation

With **Just** on, each voice is a pure 5-limit interval above or below the played note instead of an equal tempered
one:

| Semitones | 1 | 2 | 3 | 4 | 5 | 6 | 7 | 8 | 9 | 10 | 11 | 12 |
|---|---|---|---|---|---|---|---|---|---|---|---|---|
| Ratio | 16/15 | 9/8 | 6/5 | 5/4 | 4/3 | 45/32 | 3/2 | 8/5 | 5/3 | 9/5 | 15/8 | 2/1 |

The played note is the reference, not the key, so it works with any tuning of the instrument. Two voices are not
always pure against each other (a third and a fifth are).

## Presets

They set the voices and Dry, not Key, Scale, Just or Economy.

| Preset | Voices |
|---|---|
| Third Above | +3rd |
| Third Below | -3rd |
| Sixth Above | +6th |
| Triad Above | +3rd, +5th |
| Triad Around | +3rd, -4th |
| Octave Triad | +3rd, +5th, -octave |
| Seventh Chord Below | -3rd, -5th, -7th |
| Four Voices | +3rd, +5th, -4th, -octave |

## Limits

- One note at a time. Chords give unpredictable intervals.
- The note is read from 70 Hz to 1.5 kHz, and the reference is A = 440 Hz.
- A new note is read about 40 ms after its onset on guitar recordings, so its start keeps the previous interval.
- A 3rd harmonic more than 10 dB above the first two is read a fifth high.
- Economy: notes below about F#2 are read unreliably.

The figures and charts are in `documentation/PeakPitch/`.

## Performance on the Dwarf

<!-- perf:begin -->
| Settings | CPU (points of mod-ui's DSP load) | Range over the cycles |
|---|---|---|
| defaults | 21.3 | 21.2 to 21.4 |
| preset Third Above | 12.5 | 12.3 to 12.6 |
| preset Third Below | 12.4 | 12.3 to 12.6 |
| preset Sixth Above | 12.7 | 12.6 to 12.8 |
| preset Triad Above | 17.1 | 17.0 to 17.2 |
| preset Triad Around | 16.9 | 16.9 to 17.0 |
| preset Seventh Chord Below | 21.0 | 20.8 to 21.3 |
| preset Four Voices | 25.5 | 25.4 to 25.6 |
| defaults, Economy | 18.0 | 18.0 to 18.4 |
| defaults, one voice | 12.6 | 12.3 to 12.6 |
| defaults, four voices | 25.4 | 25.2 to 25.6 |
| silent input, defaults | 0.9 | 0.9 to 1.1 |

Memory: the plugin allocates 4774 kB when it is created (at 48 kHz, peak 4774 kB, nothing while it runs; counted by its memory probe on 2026-12-18); the binary is 98 kB. Xruns while processing: 0.

Measured 2026-12-18 with tools/jp.py perf: plugin 0.1.0, commit 877db99+changes, MOD OS v1.13.5.3315, jackd 48000 Hz, 128 frames; input siggen white noise at -12 dBFS; median of 3 cycles of 6 s with and without the plugin.
<!-- perf:end -->

## Status

0.1.0 alpha. Mac tests and the device test (`tools/jp.py test-device jaystetrachoir`) pass, performance measured. Listening
(the author, 2026-12-18): works fine.
