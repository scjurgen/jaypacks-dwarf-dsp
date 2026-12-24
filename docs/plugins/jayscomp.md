# jayscomp: a guitar compressor with side chain and CV outputs

`plugins/jayscomp/` (`jp::JaysCompPedal`), bundle `jaypacks-jayscomp.lv2`, URI
`https://github.com/scjurgen/jaypacks-dwarf-dsp/plugins/jayscomp`, display name "Jays Comp". Mono in, mono out, with a
second audio input as a side chain and two control voltage outputs: the detector's envelope and the gain reduction.

![jayscomp pedal face in mod-ui](images/jayscomp.png)

**Status:** 0.1.0 alpha. Mac tests pass, device test passes (`tools/jp.py test-device jayscomp`), performance
measured and listened to on the Dwarf.

## How it works

```mermaid
flowchart TB
    input([in]) --> gain["x gain"] --> makeup["x auto gain"] --> blend["blend with the dry input"] --> level["level"] --> output([out])
    input --> blend
    input --> source{"Detector"}
    key([side chain]) --> source
    source --> lowcut["low cut"] --> detector["1 ms RMS, attack and release"] --> curve["threshold, ratio, knee"] --> gain
    detector --> env([Envelope CV])
    curve --> red([Reduction CV, GR meter])
```

- **Detector.** The mean square of the key over 1 ms, its root into a peak follower; Attack and Release are the times
  that follower needs to move by 12 dB. The window is short on purpose: with the 20 ms of the bass compressor in Jays
  Bman the pick of a guitar escapes the same 4 dB at any attack setting, with 1 ms the Attack knob moves it from
  1.1 dB (0.5 ms) to 4.4 dB (30 ms). Measured on the 54 notes of a 7 string recording, with the sustain reduced by
  6 dB (`documentation/JaysComp/`).
- **Low notes.** The short window costs some distortion of low notes: an 82 Hz sine at -12 dBFS (threshold -30 dB,
  ratio 4, release 200 ms) has harmonics at -54 dB and 0.06 dB of gain ripple; at release 20 ms -38 dB and 0.4 dB. A
  longer release is the remedy on low notes.
- **Curve.** Feed-forward, hard or soft knee (0 to 18 dB wide, 6 dB by default) after Giannoulis, Massberg and Reiss.
- **Side chain.** Detector switches what drives the compression, the input or the Side Chain input, with a 20 ms
  crossfade. The gain is always applied to the input. With nothing connected to Side Chain the key is silence: nothing
  is compressed and both CVs are 0 V. For ducking switch Auto Gain off, or the ducked signal is louder than the dry one
  between the hits.
- **Low Cut.** A second order highpass (12 dB per octave, 20 to 500 Hz) in front of the detector only; at 20 Hz it is
  off. At 150 Hz a sine at 82 Hz is reduced by 4.5 dB instead of 12.5 dB at the defaults; 1 kHz is unchanged.
- **Auto Gain.** A fixed makeup: what a signal at -24 dB detector level loses at the current Threshold, Ratio and Knee
  (4.5 dB at the defaults). It does not follow the playing, so it cannot pump. On the 7 string recording the RMS level
  stays within 0.3 dB of the dry signal at the defaults and at threshold -40 dB, ratio 8.
- **Blend and Level.** Blend mixes the dry input with the compressed signal (parallel compression); there is no
  latency, so both are in phase. Level scales the mix. At Blend 0 and Level 0 dB the output is the input bit for bit.
- **Smoothing.** Threshold, ratio (as its reciprocal), knee, blend, level, the two switches and the low cut frequency
  per sample over 20 ms; attack and release are coefficients of the detector and change at once. The output does not
  depend on how the host splits the audio into blocks.
- **Latency.** None. **Memory.** No buffers; see the table below. The plugin cannot be silence gated (CV outputs), so
  it computes during silence too.

## Control voltage outputs and the meter

| Port | 0 V | 10 V |
|---|---|---|
| Envelope | detector level of -60 dB or less | 0 dB |
| Reduction | no gain reduction | 30 dB or more |

Both belong to the key (the input, or the side chain), after the Low Cut. They are valid at ratio 1, where nothing is
compressed, so the plugin also serves as an envelope follower. They do not depend on Blend, Level or Auto Gain. In
decibels the Envelope is linear: 1 V is 6 dB.

The Dwarf has no CV jacks, so the two outputs are cabled to other plugins in the pedalboard. mod-ui can also register a
CV output as an addressing source and map a control of another plugin to it. The device test does this through the web
UI's own calls: a signal generator's level mapped from -60 to 0 dB onto Envelope follows the detector within 0.5 dB.

**Bypass:** mod-host does not run a bypassed plugin. The audio passes, and the two CV outputs hold their last values
until bypass is off again, as does a control mapped to them.

The **GR** meter on the face shows the gain reduction from 0 to 30 dB. It follows a rise at once and falls by 60 dB
per second. The same value is the control output Gain Reduction (`docs/plugin-json.md`, `meter`).

## Controls

| Control | Range | Default | Notes |
|---|---|---|---|
| Threshold | -60 to 0 dB | -30 | On the pedal face (upper row) |
| Ratio | 1 to 20 | 4 | On the pedal face (upper row); 1 = no compression |
| Attack | 0.5 to 100 ms | 10 | On the pedal face (upper row); time to move 12 dB |
| Release | 20 to 2000 ms | 200 | On the pedal face (lower row); time to fall 12 dB |
| Blend | 0 to 100 % | 100 | On the pedal face (lower row); 100 = compressed only |
| Level | -24 to +24 dB | 0 | On the pedal face (lower row) |
| Knee | 0 to 18 dB | 6 | Settings only |
| Auto Gain | off, on | on | Settings only |
| Low Cut | 20 to 500 Hz | 20 (off) | Settings only; detector only |
| Detector | Input, Side Chain | Input | Settings only |

No presets.

## Using it

Suggestions, not measurements:

- Threshold first: turn it down until the GR meter moves with the loud notes. Ratio 4 is firm, 2 is gentle.
- Attack: 1 to 3 ms catches the pick, 10 to 30 ms lets it through and compresses what follows.
- Release: 100 to 400 ms for playing; short releases on low strings distort.
- Blend around 50 % keeps the attack of the dry guitar and lifts the sustain.
- Ducking: the other source to Side Chain, Detector to Side Chain, Auto Gain off.
- Ducking a delay or reverb: the Reduction output to [Jays VCA](jaysvca.md), which sits behind the wet signal of the effect.
- Auto-wah: the Envelope output to the Cutoff CV of [Jays Wah](jayswah.md).

## Performance on the Dwarf

<!-- perf:begin -->
| Settings | CPU (points of mod-ui's DSP load) | Range over the cycles |
|---|---|---|
| defaults | 9.7 | 9.6 to 9.9 |
| silent input, defaults | 2.4 | 2.3 to 2.5 |

Memory: the plugin allocates 0.6 kB when it is created (at 48 kHz, peak 0.6 kB, nothing while it runs; counted by its memory probe on 2026-12-24); the binary is 18 kB. Xruns while processing: 0.

Measured 2026-12-24 with tools/jp.py perf: plugin 0.1.0, commit f7c248c+changes, MOD OS v1.13.5.3315, jackd 48000 Hz, 128 frames; input siggen white noise at -12 dBFS; median of 3 cycles of 6 s with and without the plugin.
<!-- perf:end -->

## Tests

`tests/unit/Plugins/JaysCompPedal_test.cpp` (the pedal: exact dry signal, the curve, auto gain, blend, the side chain,
both CVs, the meter's fall, the low cut, block size and in place, no step when knobs and switches jump),
`tests/unit/Dynamics/Compressor_test.cpp` (the shared block: the knee, the window of zero, the gain for a key),
`tests/host/JaysComp_test.cpp` (through the binary: port order, TTL defaults, the binary equals the pedal, the Detector
switch, the Reduction output) and the generic host tests. On the device `tools/jp.py test-device jayscomp`
(`jayscomp_expected`: bypass and Blend 0 exact; inputs and all three outputs recorded and rebuilt on the Mac by the
pedal, the audio within -128 dB and the CVs within 0.00001 V, with the side chain too; the reported reduction against
the CV; the CVs in bypass; a control of another plugin mapped to Envelope; knob jumps, extremes, addressing, xruns).

## Sources

1. D. Giannoulis, M. Massberg and J. D. Reiss, "Digital Dynamic Range Compressor Design - A Tutorial and Analysis",
   JAES 60(6), 399-408, 2012 (the gain computer and the soft knee),
   https://www.aes.org/e-lib/browse.cfm?elib=16354.
2. R. Bristow-Johnson, Audio EQ Cookbook, https://webaudio.github.io/Audio-EQ-Cookbook/audio-eq-cookbook.html (the
   highpass).
3. mod-ui, `html/js/modgui.js` (how a pedal face's script gets the values of the monitored outputs),
   https://github.com/mod-audio/mod-ui/blob/master/html/js/modgui.js.
4. AbacDsp, `src/includes/Analysis/EnvelopeFollower.h` and the compressor, https://github.com/scjurgen/AbacDsp
   (provenance in `docs/references.md`).

Full source list with archive links: `docs/references.md`, section 2.
