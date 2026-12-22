# jaysbasement: pitch shifter

`plugins/jaysbasement/` (`jp::JaysBasementPedal`), bundle `jaypacks-jaysbasement.lv2`, URI
`https://github.com/scjurgen/jaypacks-dwarf-dsp/plugins/jaysbasement`. Mono in, stereo out and a third output with the wet signal alone. A phase vocoder pitch
shifter from an octave down to an octave up, mainly an octaver.

![jaysbasement pedal face in mod-ui](images/jaysbasement.png)

## How it works

```mermaid
flowchart LR
    input([in]) --> vocoder["phase vocoder"] --> delay["delay 0-1000 ms"] --> wet["wet"] --> pan["pan"] --> mix["sum"] --> output([out L, out R])
    wet --> wetOut([Wet out])
    input -- "dry, centred" --> mix
```

The vocoder is `dsp/Spectral/PhaseVocoderPitchShifter.h` (charts and limits in `documentation/PhaseVocoder/`). It runs on the
pedal's own grid of 128 samples, so the output does not depend on the host's block size.

**Delay is the whole delay.** The dry signal is not delayed. The shifter itself needs 27 ms (21 ms with Economy, at
48 kHz); that latency is taken out of the Delay setting, so 250 ms means 250 ms, and any setting below the latency
gives just the latency. A small detune against the dry signal is therefore also a short delay, not a pure beat. The
plugin reports no latency port: a host would move the dry signal too.

## Controls

| Control | Range | Default | What it does |
|---|---|---|---|
| Pitch (face) | -12 to +12 semitones, fractions included | -12 | the interval |
| Delay | 0 to 1000 ms | 0 | total delay of the shifted signal, see above |
| Dry | -60 (off) to +12 dB | -60 | the input, in the centre (-3 dB per side) |
| Wet | -60 (off) to +12 dB | 0 | the shifted signal |
| Wet out (audio output) | | | the shifted signal alone, after Delay and at the Wet level in dB, centred (Pan and Dry do not touch it) |
| Pan | -100 to 100 % | 0 | places the shifted signal only; constant power, -3 dB per side in the centre |
| Economy | on, off | off | off: 10 frames, 27 ms; on: 8 frames, 21 ms, less CPU, low notes suffer earlier |

Pitch glides (5 ms, so the knob or a pedal assigned to it works as a whammy), the delay glides (100 ms), so changing it bends the pitch while it moves. Switching Economy
fades the shifted signal out, starts the other vocoder and fades in again.

**Ducking:** send the `Wet` output through [Jays VCA](jaysvca.md), steered by Jays Comp's Reduction CV, and the shifted signal steps back while you play.

## Presets

| Preset | Pitch | Delay | Dry, Wet |
|---|---|---|---|
| Octave down | -12 | 0 | 0 dB, 0 dB |
| Fourth down | -5 | 0 | 0 dB, 0 dB |
| Fifth down | -7 | 0 | 0 dB, 0 dB |
| Detune down | -0.1 | 36 ms | 0 dB, 0 dB |
| Doubler | -0.05 | 51 ms | 0 dB, 0 dB |

## Limits

Low notes lose harmonics when shifted down: an octave down keeps the first eight harmonics from about 110 Hz, with
Economy from about 165 Hz; at 82 Hz (low E) single harmonics are missing either way. Shifting up leaves out what
would land above Nyquist: an octave up, nothing of the input above 12 kHz is heard.

## Performance on the Dwarf

<!-- perf:begin -->
| Settings | CPU (points of mod-ui's DSP load) | Range over the cycles |
|---|---|---|
| defaults | 10.9 | 10.7 to 11.0 |
| preset Octave down | 10.9 | 10.5 to 11.0 |
| preset Fourth down | 10.9 | 10.7 to 11.0 |
| preset Fifth down | 11.0 | 10.7 to 11.2 |
| preset Detune down | 11.1 | 10.7 to 11.1 |
| preset Doubler | 11.1 | 10.8 to 11.1 |
| defaults, Economy | 9.2 | 8.9 to 9.2 |
| silent input, defaults | 0.9 | 0.5 to 1.0 |

Memory: the plugin allocates 318 kB when it is created (at 48 kHz, peak 318 kB, nothing while it runs; counted by its memory probe on 2026-12-21); the binary is 82 kB. Xruns while processing: 0.

Measured 2026-12-21 with tools/jp.py perf: plugin 0.3.0, commit 051b1ef+changes, MOD OS v1.13.5.3315, jackd 48000 Hz, 128 frames; input siggen white noise at -12 dBFS; median of 3 cycles of 6 s with and without the plugin.
<!-- perf:end -->

## Status

0.3.0 alpha (0.2.0 plus the Wet output). Mac tests and the device test (`tools/jp.py test-device jaysbasement`) pass, performance measured. The author's listening (2026-12-18): very good with
Economy off, good with Economy on when playing above about the low A.
