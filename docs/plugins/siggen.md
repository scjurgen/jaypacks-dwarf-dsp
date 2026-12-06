# siggen: test signal source

`plugins/siggen/` (`jp::SigGenPedal`), bundle `jaypacks-siggen.lv2`, URI
`https://github.com/scjurgen/jaypacks-dwarf-dsp/plugins/siggen`. No audio input, one audio
output, a MIDI input and a MIDI output (SysEx, below). Part of the test plugins (`docs/test-plugins.md`).

## Inputs

| Port | Range | Default | Meaning |
|---|---|---|---|
| `waveform` | menu 0..7 | 6 (log sweep) | silence, sine, square, saw, white noise, impulses, log sweep, step |
| `frequency` | 1 to 20000 Hz | 1000 | Tone, square, saw and impulse frequency; start of the sweep; the step comes after one period of it |
| `level` | -120 to 0 dBFS | -20 | Peak level of every waveform |
| `sweepEnd` | 1 to 20000 Hz | 20000 | End of the sweep (below `frequency` sweeps down) |
| `sweepTime` | 0.1 to 60 s | 5 | Duration of one sweep; what follows depends on `sweepMode` |
| `on` | toggle | 1 | Off writes silence; switching from off to on restarts the waveform |
| `restart` | 0 to 16777215 | 0 | Any new value restarts the waveform |
| `sweepMode` | menu 0..1 | 0 (continuous) | continuous: the sweep starts again after `sweepTime`; one shot: one sweep, then silence until the next restart |

The default waveform is the sweep because it is the one waveform every frequency and sweep
port acts on (the generic host test requires each control to change the output); scripts
always set the waveform they need.

## Outputs

| Port | Meaning |
|---|---|
| `restartId` | The last `restart` value applied |
| `rms` | Output RMS of the last complete second in dBFS (-240 until the first second ends and for silence) |

## MIDI (SysEx)

Optional: with nothing connected to the MIDI ports the plugin behaves as before. The messages are the ones of
`docs/midi-sysex.md` (`lv2/JpSysex.h`; Python: `tools/sysex.py`), at most 127 bytes each.

| Direction | Message | When |
|---|---|---|
| out | Start (34 bytes): restart id, waveform, sweep mode, level, frequency, sweep end, sweep time | At every restart while on (restart port, command, `on` from 0 to 1, activation), at the first sample of the restarted waveform |
| out | Progress (27 bytes): restart id, samples since the restart, current frequency | Every 100 ms (4800 samples at 48 kHz) while on, at the sample it names; the frequency is the sweep's at that sample, else the set one |
| out | Sweep end (22 bytes): restart id, samples | Once, at the first silent sample of a one shot sweep; Progress stops until the next restart |
| out | Off (22 bytes): restart id, samples | When `on` goes from 1 to 0, at the first sample after the control changed |
| in | Restart (13 bytes): restart id | Restarts like a new value on the `restart` port: the same id as the current one does nothing, and the id shows on `restartId`. Ids above 16777215 do not fit the port and are ignored |

Nothing else is accepted: channel messages, other SysEx, the probe's test messages, damaged or cut messages and the
status messages themselves are ignored, so a controller on the same MIDI connection cannot disturb a measurement. A
message that does not fit the host's output buffer is lost. The Dwarf's DIN jack drops SysEx (`docs/device.md`), so the
stream needs a USB MIDI device on the Dwarf; inside the device it was tested with the probe (`tools/device_tests/test_siggen.py`),
and the Recorder reads it on the Mac with `--midi` (`documentation/Recorder/README.md`).

## Waveforms

Every waveform is computed per sample from a phase accumulator in double, a sample count and a
seeded `jp::Random`, so the output does not depend on the host's block size, and a restart
(a new `restart` value, or `on` switched from off to on) repeats it exactly: phase 0, the
sweep at its start, the noise from the same seed. A measurement that switches `on` gets the
waveform from its start; with `sweepMode` one shot it gets exactly one sweep.

| Waveform | Sample at phase p |
|---|---|
| sine | `level sin(2 pi p)`, starts at 0 and rises |
| square | `+level` for p < 0.5, `-level` after (not band limited) |
| saw | `2 level p - level` (not band limited) |
| white noise | `level (2 u - 1)`, u uniform, 2^24 steps; RMS `level / sqrt(3)` |
| impulses | `level` on the first sample of each period, else 0 |
| log sweep | sine with frequency `f0 (f1 / f0)^(k / N)` at sample k of N = `sweepTime fs`; then again from phase 0 (continuous) or 0 until the next restart (one shot) |
| step | 0 for one period of `frequency`, then `level` |

A frequency change keeps the phase. Level and on/off act at the next sample without
smoothing: a test source must not add ramps of its own.

## Techniques

| Technique | Where |
|---|---|
| Phase accumulator in double, one sample count, waveforms computed per sample (no wavetables, not band limited) | `plugins/siggen/SigGenPedal.h` |
| Exponential (log) sweep: frequency `f0 (f1 / f0)^(k / N)` from the sample count k (one `exp` per sample while sweeping), phase accumulated per sample | `plugins/siggen/SigGenPedal.h` |
| Uniform white noise from a seeded xoshiro256** (24-bit floats), repeatable after a restart | `dsp/Numbers/Random.h` |
| Restart by counter or by switching on: resets phase, sweep and seed, so a measurement can be repeated exactly | `plugins/siggen/SigGenPedal.h` |
| Output RMS over whole seconds (sum of squares in double), reported in dBFS with a -240 floor | `plugins/siggen/SigGenPedal.h` |
| Status messages written at the sample where they happen (the call offset of `MidiOutput`), no allocation: a 127 byte buffer on the stack, 10 messages a second | `plugins/siggen/SigGenPedal.h`, `lv2/JpSysex.h` |

Common to every plugin (the LV2 adapter, `lv2/Lv2Adapter.h`): any host block size,
flush-to-zero for denormal floats while `run()` executes (`lv2/FlushDenormals.h`), NaN
control values ignored (bit-pattern test, safe under `-ffast-math`), no allocation, locks or
I/O in `run()`.

## Performance on the Dwarf

<!-- perf:begin -->
| Settings | CPU (points of mod-ui's DSP load) | Range over the cycles |
|---|---|---|
| defaults | 2.1 | 2.1 to 2.1 |

Memory: the plugin allocates 0.4 kB when it is created (at 48 kHz, peak 0.4 kB, nothing while it runs; counted by its memory probe on 2026-12-06); the binary is 18 kB. Xruns while processing: 0.

Measured 2026-12-06 with tools/jp.py perf: plugin 0.2.0, commit d28f0c2+changes, MOD OS v1.13.5.3315, jackd 48000 Hz, 256 frames; input MIDI notes from the ALSA sequencer (see the settings); median of 3 cycles of 6 s with and without the plugin.
<!-- perf:end -->

## Tests

`tests/unit/Plugins/SigGenPedal_test.cpp` (level and frequency of the sine, square, saw and impulse
timing, step, noise statistics and repetition, restart, sweep frequency over time and
repetition, on/off, on restarting every waveform, the one-shot sweep, RMS, block size
independence; `SigGenMidi` tests with a rig that cuts the block at the input events as the adapter does: Start with
the settings, Progress at the sample it names for block sizes 1 to 4096 and the frequency of the sweep, the sweep end
once, Off and Start on switching, the restart port, the Restart command at its frame, everything else ignored, no
output connected), the generic host tests (which skip `sweepMode`: it acts only after a whole sweep),
`tests/host/TestPlugins_test.cpp` (with the one-shot sweep through the LV2 binary), `tests/host/SigGenMidi_test.cpp`
(the status messages in the host's output sequence and the command in the input) and the device test
`tools/device_tests/test_siggen.py` (`tools/jp.py test-device siggen`; needs the probe installed: siggen -> probe,
commands from the ALSA sequencer, exactly 11 events and 299 bytes for a one second one shot sweep).
