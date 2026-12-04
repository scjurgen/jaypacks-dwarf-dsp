# Recorder: measuring through the Dwarf's outputs

`recorder.py` uses the MOD Dwarf as the generator and a USB audio interface on the Mac as the
recorder: JP Signal Gen (siggen) plays one log sweep on the Dwarf's outputs, the Mac records
them, and the program reports the levels and keeps the recording. The analysis (frequency
response and impulse response by deconvolution, distortion and SNR columns, csv and charts in
`generated/`) is being added: `docs/roadmap.md`, section "Recorder".

Kind: measurement. It needs the hardware, so it is not part of `dev-scripts/dev-docs-plots.sh`.

## Setup

```mermaid
flowchart LR
    mac["Mac: recorder.py"] -- "USB network: mod-ui websocket" --> siggen["Dwarf: siggen (recsig)"]
    siggen --> out["Dwarf outputs 1 and 2"]
    out -- cables --> umc["UMC202HD inputs 1 and 2"]
    umc -- USB audio --> mac
```

- The Dwarf on USB (mod-ui at `DWARF_HOST`, default `192.168.51.1`), siggen 0.1.1 or later
  installed (`tools/jp.py deploy siggen`): the recorder needs its one-shot sweep and its
  restart on switching On (`docs/plugins/siggen.md`).
- The Dwarf's outputs 1 and 2 into the inputs 1 and 2 of a Behringer UMC202HD (the input
  device is found by the name "UMC202HD"); the input gains set by hand so that a sweep at
  -12 dBFS peaks well below 0 dBFS.
- The repository venv (`dev-scripts/dev-venv.sh`: numpy, sounddevice).

## What it does

1. Empties the current graph (the device tests do the same), adds siggen as `recsig`, connects
   it to `playback_1` and `playback_2`, and sets a one-shot log sweep from fmin to fmax in the
   sweep time at -12 dBFS, switched off.
2. Starts the recording, switches siggen on after a pre-roll of 0.5 s (the sweep starts at
   fmin), and records until 1.5 s after the sweep.
3. Reports the peak per input and warns above -1 dBFS (close to clipping) and below -60 dBFS
   (no signal).
4. With `--outfile`, writes the raw recording as a WAV file in 32-bit float.

The graph stays loaded so it can be looked at in the web UI; `--restore` reloads the
pedalboard that was loaded before.

## Usage

```
.venv/bin/python3 documentation/Recorder/recorder.py [--stereo | --mono] [--samplerate HZ]
    [--fmin HZ] [--fmax HZ] [--sweeptime SECONDS] [--outfile FILE.wav] [--restore]
```

| Option | Default | Meaning |
|---|---|---|
| `--stereo`, `--mono` | `--stereo` | Inputs 1 and 2, or input 1 only |
| `--samplerate` | 48000 | Recording rate of the interface in Hz (the Dwarf always runs at 48 kHz) |
| `--fmin`, `--fmax` | 10, 20000 | Sweep range in Hz, within siggen's 1 to 20000 Hz, fmax below half the recording rate |
| `--sweeptime` | 10 | Duration of the sweep in s, within siggen's 0.1 to 60 s |
| `--outfile` | none | Raw recording as a 32-bit float WAV file |
| `--restore` | off | Reload the previous pedalboard afterwards |

Example (2026-12-04, defaults, Dwarf outputs into the UMC202HD): the sweep arrives about 30 ms
after the pre-roll (the websocket), lasts the sweep time, peaks at -12.7 dBFS on both inputs,
and is followed by silence at the noise floor (about -74 dBFS RMS); only one sweep is in the
recording.

## Files

| File | Content |
|---|---|
| `recorder.py` | Command line, device setup and control, capture, WAV writer, level report |
| `test_recorder.py` | Tests without hardware: command line, WAV round trip, levels (ctest `documentation.recorder`, venv Python) |
