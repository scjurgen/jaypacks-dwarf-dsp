# jayscopycat: hold delay for solo playing

`plugins/jayscopycat/` (`jp::JaysCopycatPedal`), bundle `jaypacks-jayscopycat.lv2`. Mono in, stereo out. A delay that can
hold what you played, layer new playing over it, let the repeats age like a tape or stay exact, and take any effect
(an octave down, say) into the loop through a send and return. Not finished: see Status.

![jayscopycat pedal face in mod-ui](images/jayscopycat.png)

## How it works

```mermaid
flowchart TB
    input([in, mono]) --> dif["input diffuser<br/>Diffusion"]
    dif --> fg["feed gain<br/>live: 1, 0 with Echo In off<br/>held: Feed, 0 with Feed In off"]
    fg --> sum(("+"))
    sum --> guard["level guard<br/>soft limit, clamp when frozen"]
    guard --> line["delay line, up to 8 s<br/>Time, note value or bars"]
    line --> rep{"Repeats"}
    rep -- "1:1" --> rp(["repeat"])
    rep -- "Analog" --> age["highpass, lowpass, saturation<br/>Age"] --> rp
    rp --> send(["Send out"])
    rp --> fx{"Loop FX"}
    retin(["Return in"]) --> fx
    fx -- "None: repeat" --> ld(["loop signal"])
    fx -- "Serial: Return replaces the repeat" --> ld
    fx -- "Parallel: repeat plus Return" --> ld
    ld --> fb["feedback gain<br/>Feedback, 1 while held"] --> sum
    ld --> wet["wet, width"]
    wet --> mix["Mix, constant power"]
    input -- "dry" --> mix
    mix --> output([out L, out R])
```

Hold is a state, not a saved setting. While it is on, the feedback gain is 1 and the feed gain is the Feed setting;
the Feedback and Feed knobs keep their values and take over again on release, whatever was switched in between. Both
gains ramp (20 ms), so engaging and releasing do not click.

```mermaid
stateDiagram-v2
    [*] --> Playing
    Playing --> Held: Hold on
    Held --> Playing: Hold off
    state Playing {
        [*] --> p1
        p1: feed gain 1 (Echo In off gives 0), feedback gain = Feedback
    }
    state Held {
        [*] --> Layering
        Layering: feed gain = Feed, feedback gain 1
        Layering --> Frozen: Feed = 0
        Frozen --> Layering: Feed above 0
        Frozen: input ignored, clamp at full scale
    }
```

**Echo In** and **Feed In** are switches for the feet, both on by default; they act on what enters the loop, not on the
dry signal or on what is already in the loop. **Echo In** off (Hold off) closes the echo's input: the repeats die away by
Feedback and new playing is heard dry only; at Feedback 100 they stay. **Feed In** off (Hold on) is Feed 0: the held
loop is frozen; on again, the Feed knob counts. Each ramps in 20 ms. Echo In does nothing while held, Feed In nothing
while not held, so both can be left in any position when Hold changes.

**Feed** is the live input level while held. 0 freezes the loop: nothing new enters and the material repeats as it is.
Above 0 the new playing layers over it, and the level guard keeps the sum bounded. The guard is transparent below half
of full scale; in the frozen state it only clamps, so a loud hold is not worn down on every pass.

**Repeats** decides what a pass costs. `1:1` returns the sample unchanged, so a held loop (Pitch off) repeats bit for
bit for as long as it runs. `Analog` puts a highpass, a lowpass and a soft saturation in the return path, all set by
Age; what each pass takes away follows from the filter responses, so a held loop ages in a way that can be predicted.

**Loop FX** is a send and return, as on an amplifier: the plugin has a mono `Send` output (the repeat, after the Age
stage, in every mode) and a mono `Return` input, and you patch any effect between them in mod-ui, for example Jays
Basement at -12. There is no pitch stage in the plugin itself.
- `None`: the Return is ignored. The loop is sample exact and does not depend on anything outside.
- `Serial`: the Return replaces the repeat on its way to the feedback gain, so the effect sits in the loop and every
  pass goes through it again (a shifter at -12 gives an octave cascade). One JACK period (128 frames on the Dwarf)
  and the effect's own latency are added to the loop, so the loop is longer than Time by an amount the plugin does not
  know; it is not compensated.
- `Parallel`: the Return is added to the loop next to the repeat. The loop keeps its exact length and only the injected
  signal arrives late. What you inject can feed back on itself and run away; the level guard bounds it, at the price of
  its soft clipping. Time and Feedback decide how fast it builds up.

A Return with nothing patched is silence: with `Serial` that empties the loop, so the default is `None`.

**Time** is in milliseconds, in note values at the board tempo, or in bars: the Dwarf's beats per bar times the tempo,
so a held loop can be exactly one or more bars of the board's meter. A bar count that does not fit in 8 s falls back
to the longest one that does (at 60 bpm in 4/4 a bar is 4 s, so 4 and 8 bars play as 2).

## Controls

Face (six knobs; Hold, Echo In, Feed In, Repeats, Loop FX, Sync, Note, Beats per bar, Bars and Width are settings in
mod-ui, the tempo and beats per bar come from the board):

| Control | Range | Default | What it does |
|---|---|---|---|
| Time | 20 ms to 8 s, or a note value or bars | 500 ms | the loop length |
| Feedback | 0 to 100 % | 40 | how much of each repeat returns; ignored while held |
| Feed | 0 to 100 % | 0 | live input level into the loop while held |
| Diffusion | 0 to 100 % | 0 | how much of the input goes through four allpass sections: 0 is the plain signal, not delayed; held material is not smeared again |
| Age | 0 to 100 % | 50 | how much each Analog pass takes away; no effect with Repeats 1:1 |
| Mix | 0 to 100 % | 50 | dry against wet, constant power |

Switches and settings (reachable in mod-ui, assignable to the footswitches and knobs of the Dwarf):

| Control | Values | Default |
|---|---|---|
| Hold | on, off | off |
| Echo In | on, off (off: nothing enters the echo while Hold is off) | on |
| Feed In | on, off (off: nothing enters the held loop) | on |
| Repeats | 1:1, Analog | 1:1 |
| Loop FX | None, Serial, Parallel | None |
| Sync | ms, note value, bars | ms |
| Note | 1/32 triplet to 2/1 | 1/4 |
| Tempo | 40 to 300 bpm (the board tempo) | 120 |
| Beats per bar | 1 to 16 (the board's) | 4 |
| Bars | 1/2, 1, 2, 4, 8 (cut to what fits in 8 s) | 1 |
| Width | 0 to 100 % | 100 |

Ports: In (mono), Return (mono), Out L, Out R, Send (mono). Stereo: the wet is decorrelated, and Width scales how far
left and right differ; at 0 both outputs carry the same wet. No MIDI. No wobble.

Three switches for the feet (Hold, Echo In, Feed In) are more than the two footswitches of the Dwarf: use a second
addressing page or an external footswitch unit.

**Ducking:** send the wet alone (the `Send` output without the Loop FX, or Mix 100 %) through [Jays VCA](jaysvca.md), steered by Jays Comp's Reduction CV, and the echoes step back while you play.

## Presets

Made up, for the author to adjust. None of them sets Hold or the tempo; all leave Feed at 0.

| Preset | Time | Feedback | Diffusion | Age | Mix | Repeats | Width |
|---|---|---|---|---|---|---|---|
| Hold and play | 2000 ms | 40 | 0 | 0 | 70 | 1:1 | 100 |
| Tape echo | 380 ms | 45 | 10 | 60 | 40 | Analog | 80 |
| Worn tape | 600 ms | 60 | 0 | 90 | 45 | Analog | 60 |
| Quarter note | 1/4 | 35 | 0 | 30 | 40 | Analog | 100 |
| Dotted eighth | 1/8 D | 40 | 20 | 20 | 35 | Analog | 100 |
| Wash | 1200 ms | 70 | 80 | 40 | 55 | Analog | 100 |

Charts and the numbers behind them (the Analog pass against its transfer function, ageing, the guard, diffusion, the
stereo wet, Time, Serial and Parallel, the two switches): `documentation/JaysCopycat/`.

## Limits

- The loop is at most 8 s (1.5 MB per channel at 48 kHz).
- With Loop FX Serial the loop is longer than Time by one JACK period (128 frames, 2.7 ms, on the Dwarf as it is set up)
  plus the latency of the patched effect: Jays Basement at 0 semitones adds 1280 samples (27 ms), measured on the Dwarf
  (`docs/device.md`). The plugin does not compensate it.
- With Loop FX Parallel a runaway is possible; the level guard bounds the level, it does not prevent the build-up.
- The Dwarf accepts a cable from Send back into the Return of the same plugin (`docs/device.md`).
- Bypassed (the host's bypass copies input i to output i), only Out L carries the input: Out R gets the Return, which is
  silent unless patched (device test, 2026-12-21).

## Tests

Unit tests (`tests/unit/Plugins/JaysCopycatPedal_test.cpp`, `HoldLoop_test.cpp`, `TapeRepeat_test.cpp`), host tests through
the built bundle (`tests/host/JaysCopycat_test.cpp`, the generic tests, the silence gate) and charts against theory
(`documentation/JaysCopycat/`). Device test `tools/jp.py test-device jayscopycat` (`docs/testing.md`, L3): Mix 0 is the
input bit for bit; the level of a sine in each output against the pedal on the Mac (`jayscopycat_expected`, within 0.1 dB:
1:1 and Analog repeats, feedback, Age, diffusion, the stereo wet); a held 1:1 loop of noise repeats bit for bit over 18
passes and an Analog one at Age 100 loses 12.3 dB; Sync Bars follows the board's beats per bar and tempo to the sample;
Parallel with the Return unpatched keeps the loop length to the sample, and a cable from Send to Return in Serial makes
it one JACK period (128 samples) longer; with noise playing, Echo In off keeps the repeats bit for bit and takes nothing
new in, as Feed In off does to a held loop; knob jumps, extremes and the addressing of three knobs, Echo In on footswitch
B and Feed In on footswitch C.

## Performance on the Dwarf

<!-- perf:begin -->
| Settings | CPU (points of mod-ui's DSP load) | Range over the cycles |
|---|---|---|
| defaults | 5.0 | 4.8 to 5.2 |
| preset Hold and play | 4.8 | 4.8 to 5.0 |
| preset Tape echo | 5.6 | 5.5 to 5.7 |
| preset Worn tape | 5.7 | 5.7 to 5.7 |
| preset Quarter note | 5.6 | 5.5 to 5.7 |
| preset Dotted eighth | 5.8 | 5.5 to 6.0 |
| preset Wash | 5.5 | 5.5 to 5.8 |
| defaults, Repeats Analog | 5.5 | 5.5 to 5.6 |
| defaults, Analog, Diffusion 100, Hold on, Feed 50 | 5.6 | 5.4 to 5.6 |
| defaults, Loop FX Serial, Return unpatched | 5.0 | 4.8 to 5.0 |
| defaults, Loop FX Parallel, Return unpatched | 5.0 | 5.0 to 5.0 |
| silent input, defaults | 1.0 | 0.8 to 1.1 |

Memory: the plugin allocates 1568 kB when it is created (at 48 kHz, peak 3068 kB, nothing while it runs; counted by its memory probe on 2026-12-24); the binary is 46 kB. Xruns while processing: 0.

Measured 2026-12-24 with tools/jp.py perf: plugin 0.1.0, commit f7c248c+changes, MOD OS v1.13.5.3315, jackd 48000 Hz, 128 frames; input siggen white noise at -12 dBFS; median of 3 cycles of 6 s with and without the plugin.
<!-- perf:end -->

## Status

0.1.0 alpha. The loop (`dsp/Delays/HoldLoop.h`), the analog return stage (`dsp/Filters/TapeRepeat.h`), the pedal and the
JSON have unit, host and silence gate tests on the Mac and a device test and performance measurement on the Dwarf; the
numbers are in `docs/roadmap.md`, section Jays Copycat. Listened to on the Dwarf by the author (2026-12-21): very good, works as expected.
