# khansvoice: four voice pitch shifter

`plugins/khansvoice/` (`jp::KhansVoicePedal`), bundle `jaypacks-khansvoice.lv2`, URI
`https://github.com/scjurgen/jaypacks-dwarf-dsp/plugins/khansvoice`. Mono in, stereo out. Four voices on one phase
vocoder, after the harmonizer chords of guitarist Steve Khan: the played note on top, the other voices below it.

![khansvoice pedal face in mod-ui](images/khansvoice.png)

## How it works

```mermaid
flowchart LR
    input([in]) --> analysis["analysis"] --> voice["voice: shift"] --> delay["delay"] --> level["level"] --> pan["pan"] --> mix["sum of 4"] --> output([out L, out R])
    input -- "dry, centred" --> mix
```

One analysis (`dsp/Spectral/PhaseVocoderPitchShifter.h`, `documentation/PhaseVocoder/`) feeds four voices. The code is
`plugins/voiceparts/VoiceShifterPedal.h`, shared with Jays Basement and Jays Tetrachoir.

## Controls

Per voice 1 to 4:

| Control | Range | Default | What it does |
|---|---|---|---|
| Pitch (face) | -12 to +12 semitones, fractions included | -3, -5, -8, -10 | the interval |
| Voice | on, off | on | off: faded out and not computed |
| Delay | 0 to 1000 ms | 0 | total delay of this voice, used when Sync is Off |
| Sync | Off, 1/32 T to 1/1 | Off | the delay as a note value at the board tempo |
| Level | -60 (off) to +12 dB | -6 | level of this voice |
| Pan | -100 to 100 % | -60, -20, 20, 60 | constant power, -3 dB per side in the centre |

For the pedal:

| Control | Range | Default | What it does |
|---|---|---|---|
| Dry | -60 (off) to +12 dB | 0 | the input, in the centre |
| Economy | on, off | off | off: 27 ms of latency; on: 21 ms, less CPU, low notes suffer earlier |
| Tempo | 40 to 300 BPM | board tempo | for Sync |

**Delay is the whole delay** of a voice: the shifter's latency is taken out, and a shorter setting (or Delay 0) gives
just the latency. Changing the delay, the note value or the tempo glides, which bends the pitch while it moves.

A voice that is switched on starts from silence and fades in after the latency; nothing from before comes out of its
delay.

## Presets

The chord presets give the intervals below the played note; a voice without one is off, delays are 0, levels -6 dB,
dry 0 dB.

| Preset | Khan's sound |
|---|---|
| C7 (-2 -5 -8 -12) | not named |
| C6/9#11 (-3 -6 -8 -10) | not named |
| C6b9#11 (-3 -6 -8 -11) | #51 |
| C6sus4 (-3 -5 -7 -12) | #48 |
| C6 (-3 -5 -8) | #42 |
| Cdim(b6) (-4 -6 -9) | #12 |
| C7sus2 (-2 -5 -10) | #18 |
| Cm6(add11) (-3 -7 -9) | from "Blue Zone 41" |
| Csus2 (-5 -10 -12) | #46 |
| C5 (-5 -12) | not Khan's: fourth and octave below, voices at -60 and 60 % |

The chord names say what one played note sounds as, with that note as the root (written C); the chord moves with every
note. C6/9#11, C6b9#11 and Cm6(add11) have no fifth.

Two further presets: **Octaves (+12 -12)**, one voice an octave up and one an octave down, -60 and 60 %; **Octave
Down (-12)**, one voice in the centre at +3 dB without the dry signal. **Detune 2** is two voices at -10 and +10
cents, -100 and 100 %, -6 dB each, dry at -3 dB.

Two detune presets with all four voices at -6 dB, dry at -3 dB, pitches -14, +7, -7 and +14 cents, pans -100, -40, 40 and
100 %: **Detune 4** without delay, **Detune Echo** with the voices at 1/8, 1/4, 1/4 D and 1/2 of the board tempo, so
four echoes an eighth apart.

## Performance on the Dwarf

<!-- perf:begin -->
| Settings | CPU (points of mod-ui's DSP load) | Range over the cycles |
|---|---|---|
| defaults | 24.9 | 24.8 to 24.9 |
| preset C7 (-2 -5 -8 -12) | 24.7 | 24.6 to 24.8 |
| preset C6/9#11 (-3 -6 -8 -10) | 24.7 | 24.6 to 24.8 |
| preset C6b9#11 (-3 -6 -8 -11) | 24.7 | 24.6 to 24.9 |
| preset C6sus4 (-3 -5 -7 -12) | 25.0 | 24.8 to 25.1 |
| preset C6 (-3 -5 -8) | 20.6 | 20.6 to 20.7 |
| preset Cdim(b6) (-4 -6 -9) | 20.6 | 20.5 to 20.6 |
| preset C7sus2 (-2 -5 -10) | 20.6 | 20.6 to 20.8 |
| preset Cm6(add11) (-3 -7 -9) | 20.7 | 20.6 to 20.9 |
| preset Csus2 (-5 -10 -12) | 20.5 | 20.4 to 20.6 |
| preset C5 (-5 -12) | 16.3 | 16.3 to 16.4 |
| preset Octaves (+12 -12) | 16.8 | 16.7 to 16.8 |
| preset Octave Down (-12) | 11.8 | 11.5 to 11.8 |
| preset Detune 2 | 16.5 | 16.5 to 16.6 |
| preset Detune 4 | 24.9 | 24.9 to 25.1 |
| preset Detune Echo | 25.3 | 25.2 to 25.3 |
| defaults, Economy | 21.1 | 20.7 to 21.1 |
| defaults, one voice | 11.8 | 11.7 to 11.9 |
| defaults, two voices | 16.4 | 16.4 to 16.5 |
| silent input, defaults | 0.5 | 0.4 to 0.9 |

Memory: the plugin allocates 4774 kB when it is created (at 48 kHz, peak 4774 kB, nothing while it runs; counted by its memory probe on 2026-12-18); the binary is 98 kB. Xruns while processing: 0.

Measured 2026-12-18 with tools/jp.py perf: plugin 0.1.0, commit 877db99+changes, MOD OS v1.13.5.3315, jackd 48000 Hz, 128 frames; input siggen white noise at -12 dBFS; median of 3 cycles of 6 s with and without the plugin.
<!-- perf:end -->

## Limits

As Jays Basement: low notes lose harmonics when shifted down, and shifting up leaves out what would land above
Nyquist. A guitar chord as input is shifted as a whole; single notes sound cleanest.

## Status

0.1.0 alpha. Mac tests and the device test (`tools/jp.py test-device khansvoice`) pass, performance measured (the presets from C5 (-5 -12) on and both detune
presets are not in the table yet). The author's listening (2026-12-18): very good with Economy off, good with
Economy on when playing above about the low A. MIDI input for the intervals is open
(`docs/plans/pitch-shifters.md`, Jays Basement).
