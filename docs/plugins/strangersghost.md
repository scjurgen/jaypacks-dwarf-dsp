# strangersghost: diffused FDN reverb with an aux input

`plugins/strangersghost/` (`jp::StrangersGhostPedal`), bundle `jaypacks-strangersghost.lv2`, URI
`https://github.com/scjurgen/jaypacks-dwarf-dsp/plugins/strangersghost`. Three inputs (In L, In R, Aux), stereo out.
It is the reverb of eigenghost (`docs/plugins/eigenghost.md`) without the pitch-shifting lines, plus an input that
goes into the reverb only: whatever should be reverberated but not heard dry is patched there, for example a pitch
shifter, delays or a distorted copy of the signal.

![strangersghost pedal face in mod-ui](images/strangersghost.png)

## How it works

```mermaid
flowchart TB
    input([in L, in R]) --> feed["reverb feed (mono)"] --> send["Reverb In"] --> predelay["pre-delay"] --> diffuser["6 Schroeder allpasses"] --> scale["x 1/4"] --> lines["16 delay lines"]
    aux([aux]) --> level["aux level, Reverb In"]
    level -- Pre-delay --> predelay
    level -- Diffuser --> diffuser
    level -- Tank --> scale
    lines --> processing["lines 0-1 lowpass (damping), 2-3 highpass (low cut), 4-5 vibrato (0.5 Hz)"]
    processing --> matrix["Hadamard 16 x 16"] --> gain["gain per line"] --> lines
    lines --> taps["taps L/R"] --> width["width"] --> wet["wet"] --> output([out L, out R])
    input -- dry, per side --> output
```

- **One core.** Both reverbs are `plugins/ghostparts/GhostReverb.h`, so everything said for eigenghost about the
  pre-delay, the diffuser, the tank, damping, modulation, stereo, size changes and Input / Reverb feed holds here.
  Lines 6 and 7, which shift the pitch there, are plain delay lines here.
- **Reverb In.** A switch for the footswitches, on by default. Off closes the reverb's input, the feed and the aux
  alike (ramped in 20 ms): nothing new enters, what is in the reverb rings out and the dry signal stays.
- **Aux.** Mono. It never appears in the dry signal, and Input and Reverb feed do not act on it. At Aux level 0 dB it
  enters as loud as the feed; at -60 dB it is muted.
- **Aux into.** Pre-delay: treated like the feed. Diffuser: no pre-delay, for material whose timing is set already
  (delays). Tank: neither pre-delay nor diffusion, sparse and sharp echoes that are some 7 dB higher and take longer to
  become dense. A change crossfades in 20 ms; what is already in the pre-delay or the diffuser rings out.
- **No cascade by itself.** A pitch shifter in front of the aux shifts once; the tail does not keep climbing as
  eigenghost's does, unless the reverb's output is patched back through the shifter into the aux.

Charts: `documentation/StrangersGhost/` (the aux) and `documentation/Eigenghost/` (the reverb).

## Techniques

Those of eigenghost without the pitch shifting (`docs/plugins/eigenghost.md`, "Techniques"), and the aux as three
smoothed gains into the signal path.

## Controls

| Control | Range | Default | Notes |
|---|---|---|---|
| Decay | 0.2 to 30 s | 3 | On the pedal face; time to fall by 60 dB |
| Dry | -60 to +6 dB | 0 | On the pedal face; -60 mutes |
| Wet | -60 to +6 dB | -30 | On the pedal face; -60 mutes |
| Size | 1 to 40 m | 12 | On the pedal face; the shortest line |
| Pre-delay | 0 to 200 ms | 20 | Delay of the reverb against the dry signal |
| Diffusion | 0 to 100 % | 60 | Allpass gain up to 0.75 |
| Diffuser size | 0.3 to 5 m | 1.3 | Shortest diffuser stage; the longest is 3 times as long |
| Size spread | 1 to 4 | 3 | Longest line as a multiple of Size (at most 0.5 s) |
| Bulge | -1 to 1 | 0.6 | How the line lengths are spread |
| Damping | 200 to 20000 Hz | 3000 | Lowpass in two lines |
| Low cut | 10 to 500 Hz | 20 | Highpass in two lines |
| Mod depth | 0 to 20 cents | 4 | Peak pitch deviation of the two modulated lines (0.5 Hz) |
| Width | 0 to 150 % | 100 | 0: mono wet signal |
| Input | Mono, Stereo | Mono | Mono: the left input for both sides |
| Reverb feed | Left+Right, Left, Right | Left+Right | What the reverb gets in Stereo; no effect in Mono |
| Aux level | -60 to +12 dB | 0 | -60 mutes |
| Aux into | Pre-delay, Diffuser, Tank | Pre-delay | Where the aux enters |
| Reverb In | off, on | on | Off: nothing new enters the reverb (aux included), the tail rings out; for a footswitch |

Presets: "Hall", "Plate" and "Small room", with eigenghost's values. None of them sets Input, Reverb feed or the aux
controls.

## Using it

Suggestions, not measurements:

- On the Dwarf, a guitar on In L and an external return on Aux use both physical inputs. An effect on the board can
  feed the aux without a physical input.
- To reverberate the aux only and keep the guitar dry: Input Stereo, Reverb feed Right and nothing on In R. The dry
  signal is then on the left output only.
- With pitch shifters or delays, set their own dry signal to zero: the aux should carry the effect only.

**Ducking:** with Dry -60 dB, send both outputs through [Jays VCA](jaysvca.md), steered by Jays Comp's Reduction CV, and the reverb steps back while you play.

## Silence gate

As eigenghost: all inputs (the aux too) and both outputs at or below -80 dBFS for the hold time stop the processing,
and the first louder sample on any input starts it again. While stopped, In L goes to the left output and In R to the
right one; the aux goes nowhere.

## Performance on the Dwarf

<!-- perf:begin -->
| Settings | CPU (points of mod-ui's DSP load) | Range over the cycles |
|---|---|---|
| defaults | 9.2 | 9.1 to 9.2 |
| preset Hall | 9.3 | 9.1 to 9.7 |
| preset Plate | 8.8 | 8.8 to 9.1 |
| preset Small room | 9.0 | 8.9 to 9.3 |
| silent input, defaults | 1.0 | 0.9 to 1.3 |

Memory: the plugin allocates 1610 kB when it is created (at 48 kHz, peak 1610 kB, nothing while it runs; counted by its memory probe on 2026-12-24); the binary is 62 kB. Xruns while processing: 0.

Measured 2026-12-24 with tools/jp.py perf: plugin 0.1.0, commit f7c248c+changes, MOD OS v1.13.5.3315, jackd 48000 Hz, 128 frames; input siggen white noise at -12 dBFS; median of 3 cycles of 6 s with and without the plugin.
<!-- perf:end -->
