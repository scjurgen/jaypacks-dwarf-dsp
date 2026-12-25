# jayswah: a resonant filter swept by a control voltage or a MIDI controller

`plugins/jayswah/` (`jp::JaysWahPedal`), bundle `jaypacks-jayswah.lv2`, URI
`https://github.com/scjurgen/jaypacks-dwarf-dsp/plugins/jayswah`, display name "Jays Wah". Mono in, mono out, with one
control voltage input. An auto-wah (envelope filter) with the Envelope output of [Jays Comp](jayscomp.md), or a wah
under a MIDI controller. It has no envelope follower of its own and no foot treadle.

![jayswah pedal face in mod-ui](images/jayswah.png)

**Status:** 0.1.0 alpha. Mac tests pass, device test passes (`tools/jp.py test-device jayswah`), performance measured
on the Dwarf; listening is open.

## How it works

```mermaid
flowchart TB
    cv([Cutoff CV]) --> position{"Control"}
    sweep["Sweep 0 to 127"] --> position
    position --> taper["Taper: Start to Stop"] --> filter["4 pole resonant filter"]
    input([In]) --> filter --> comp["resonance compensation"] --> level["Level"] --> output([Out])
```

- **Position.** Control picks where the position from Start to Stop comes from. CV: CV at Start is 0, CV at Stop is 1,
  clamped outside. Sweep: the Sweep control, where 0, 64 and 127 are the start, the middle and the end. A change of
  Control crossfades over 20 ms.
- **Frequencies.** Start and Stop are the frequencies of the resonance peak, 50 to 8000 Hz; Stop below Start sweeps
  downwards. The defaults, 300 to 2500 Hz, reach a little below the published range of a classic wah (350 Hz to
  2.5 kHz [1]).
- **Taper.** How the frequency moves between the ends (`dsp/Numbers/Taper.h`): Linear, Square and Square Root bend the
  way in Hz; Log (the default), Log Slow Start, Log Fast Start and Log S move in equal frequency ratios.
- **Filter.** The pole mixing filter of `dsp/Filters/PoleMixingBandpassFilter.h` [2]: four one pole stages with band
  pass feedback and a saturated loop. Filter Type picks the mix: Lowpass, Highpass, Bandpass (the default, the wah),
  Notch or Phaser, all four pole. A change crossfades over 20 ms. Resonance 100 % is the edge of self oscillation;
  the CV never changes it.
- **Compensation.** A fixed gain per type and resonance keeps the loudness about where it is without resonance. It was
  measured on guitar recordings and does not follow the signal.
- **Meter.** The Sweep bar on the face is the control output Sweep Position, 0 to 100 %: the position from the CV or
  from Sweep, before the taper, empty at Start and full at Stop (also when Stop is below Start). It rises at once and
  takes half a second to fall from full to empty, as the reduction meter of Jays Comp does, so a short opening is seen.
  It stands still while the pedal is bypassed, as mod-host does not run a bypassed plugin.
- **Latency.** None. No buffers.

The charts are in `documentation/JaysWah/`.

## Controls

| Control | Range | Default | Notes |
|---|---|---|---|
| Start | 50 to 8000 Hz | 300 | On the pedal face |
| Stop | 50 to 8000 Hz | 2500 | On the pedal face |
| Resonance | 0 to 100 % | 70 | On the pedal face |
| Sweep | 0 to 127 | 0 | On the pedal face; used with Control Sweep |
| Level | -24 to +24 dB | 0 | On the pedal face |
| Control | CV, Sweep | CV | Settings only |
| Taper | Linear, Log, Log Slow Start, Log Fast Start, Log S, Square, Square Root | Log | Settings only |
| Filter Type | Lowpass, Highpass, Bandpass, Notch, Phaser | Bandpass | Settings only |
| CV at Start | 0 to 10 V | 3 | Settings only |
| CV at Stop | 0 to 10 V | 7 | Settings only |

No presets.

## Using it

**Auto-wah.** Cable the guitar into Jays Comp and into Jays Wah, and Jays Comp's Envelope output to Cutoff CV. Jays
Comp's Envelope is the level of its detector, 1 V per 6 dB with 10 V at 0 dB: with guitar recordings at -12 dBFS peak
it moves between 3.0 and 6.7 V while notes sound (median 5.5 V), hence the defaults of 3 and 7 V. A quieter or louder
guitar wants other values: raise CV at Start if the filter does not close between notes, lower CV at Stop if it never
opens. The Sweep meter shows it: the hardest hits should just fill the bar, and it should empty between notes. Jays
Comp's Attack and Release set how the filter opens and closes. The Reduction output works too and is at
0 V below the threshold.

**MIDI controller.** Set Control to Sweep and assign the controller to Sweep with mod-ui's MIDI learn: 0 is Start,
127 is Stop.

**Bypass:** mod-host does not run a bypassed plugin.

## Limits

- The bandpass peak is within 3.3 % of the frequency asked for at resonance 70 % (50 to 8000 Hz), and up to 11 % above
  it at resonance 30 % near 8 kHz. Lowpass, highpass, notch and phaser are mixes of the same stages: at high
  frequencies their corners and notches sit above the value (the notch at about 3.2 kHz for 2500 Hz).
- The frequencies are fitted at 48 kHz.
- With the compensation the level of a guitar stays within 1.1 dB over the resonance range. On bright material the
  compensation is too much: on white noise Highpass drops by 9 dB and Phaser by 7 dB at resonance 100 %.
- The filter's loop saturates, so a loud input is coloured even without resonance.
- When the plugin starts it does not know the CV yet: it begins at the 0 V position and glides over in a few ms.

## Performance on the Dwarf

<!-- perf:begin -->
| Settings | CPU (points of mod-ui's DSP load) | Range over the cycles |
|---|---|---|
| defaults | 2.0 | 1.9 to 2.2 |
| silent input, defaults | 1.9 | 1.8 to 2.1 |

Memory: the plugin allocates 0.7 kB when it is created (at 48 kHz, peak 0.7 kB, nothing while it runs; counted by its memory probe on 2026-12-25); the binary is 22 kB. Xruns while processing: 0.

Measured 2026-12-25 with tools/jp.py perf: plugin 0.1.0, commit a1beeec+changes, MOD OS v1.13.5.3315, jackd 48000 Hz, 128 frames; input siggen white noise at -12 dBFS; median of 3 cycles of 6 s with and without the plugin.
<!-- perf:end -->

## Tests

`tests/unit/Plugins/JaysWahPedal_test.cpp` (the sweep by CV and by Sweep, taper, both directions, the bandpass peak,
the compensation and the level over resonance, no click when type or source switch, block size and reset, the meter's
position and fall),
`tests/unit/Numbers/Taper_test.cpp`, `tests/unit/Filters/PoleMixingFilter_test.cpp` (the 4 pole notch),
`tests/host/JaysWah_test.cpp` (through the binary: port order, TTL defaults, the binary equals the pedal, the CV input,
Sweep, the Control switch and the Sweep Position output) and the generic host tests. On the device `tools/jp.py test-device jayswah`
(`jayswah_expected`: bypass exact; input, CV and output recorded and rebuilt on the Mac for every filter type; a CC
assigned by MIDI learn and played into the Dwarf; knob jumps, extremes, addressing, xruns).

## Sources

1. Effects Database, Dunlop Cry Baby GCB95, technical specifications (low and high end of the sweep),
   https://www.effectsdatabase.com/model/dunlop/crybaby/gcb95.
2. AbacDsp, `src/includes/Filters/PoleMixingFilter.h`, https://github.com/scjurgen/AbacDsp (provenance in
   `docs/references.md`).

Full source list with archive links: `docs/references.md`, section 2.
