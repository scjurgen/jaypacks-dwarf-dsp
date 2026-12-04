# Recorder: measuring through the Dwarf's outputs

`recorder.py` uses the MOD Dwarf as the generator and a USB audio interface on the Mac as the
recorder: JP Signal Gen (siggen) plays one log sweep on the Dwarf's outputs, the Mac records
them, and `sweep_analysis.py` turns the recording into the frequency response of the chain,
optionally with the harmonics or the SNR, as csv or chart in `generated/`. The IR mode and the
documented first measurement follow: `docs/roadmap.md`, section "Recorder".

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
5. Analyses the recording and writes `generated/<YYYY-MM-DD-HH-MM-SS>.csv` or `.png`, named
   by the start of the recording (the folder is gitignored), and prints the gain at 1 kHz.

The graph stays loaded so it can be looked at in the web UI; `--restore` reloads the
pedalboard that was loaded before.

## Usage

```
.venv/bin/python3 documentation/Recorder/recorder.py [--stereo | --mono] [--samplerate HZ]
    [--fmin HZ] [--fmax HZ] [--sweeptime SECONDS] [--format csv|level|spectrogram]
    [--distortionmode SNR|harmonics-N] [--outfile FILE.wav] [--restore]
```

| Option | Default | Meaning |
|---|---|---|
| `--stereo`, `--mono` | `--stereo` | Inputs 1 and 2, or input 1 only |
| `--samplerate` | 48000 | Recording rate of the interface in Hz (the Dwarf always runs at 48 kHz) |
| `--fmin`, `--fmax` | 10, 20000 | Sweep range in Hz, within siggen's 1 to 20000 Hz, fmax below half the recording rate |
| `--sweeptime` | 10 | Duration of the sweep in s, within siggen's 0.1 to 60 s |
| `--format` | csv | `csv`, `level` (chart of the level, PNG) or `spectrogram` (chart of the raw recording, PNG) |
| `--distortionmode` | none | `harmonics-N` (N from 2 to 9): columns `h2_db` to `hN_db`; `SNR`: column `snr_db`; for `csv` and `level` (a second panel) |
| `--outfile` | none | Raw recording as a 32-bit float WAV file |
| `--restore` | off | Reload the previous pedalboard afterwards |

Example (2026-12-04, defaults, Dwarf outputs into the UMC202HD): the sweep arrives about 30 ms
after the pre-roll (the websocket), lasts the sweep time, peaks at -12.7 dBFS on both inputs,
and is followed by silence at the noise floor (about -74 dBFS RMS); only one sweep is in the
recording.

## Output

- **csv**: `frequency_hz` at 24 points per octave from fmin to fmax, `level_db` (the gain of
  the chain relative to its gain at 1 kHz, or at fmin or fmax when 1 kHz is outside the sweep;
  stereo: `level_db_l`, `level_db_r`), then the `--distortionmode` columns. `hN_db` is harmonic
  N of a fundamental at the row's frequency relative to that fundamental, both at the output;
  the cell is empty where N f lies above fmax. `snr_db` is the SNR of the measurement (below).
- **level**: the level curves, the gain at 1 kHz in the legend; with `--distortionmode` a
  second panel with the harmonics over the fundamental's frequency or the SNR.
- **spectrogram**: the raw recording per input, Hann window of 4096 samples, hop 512, dBFS
  (-140 to 0) over time and log frequency; shows hum, tones and the harmonics as lines above
  the sweep.

## Analysis

`sweep_analysis.py`, after A. Farina (2000), `docs/references.md` section 2:

- The recording is divided by the spectrum of the ideal sweep (the continuous sweep that
  siggen samples, synthesised at the recording rate), regularised outside [fmin, fmax] by a
  raised cosine over one octave. The impulse response has the linear IR at the lag where the
  sweep starts and the IR of harmonic n earlier by T ln(n) / ln(fmax / fmin).
- Each IR gets its own window; the windows split the time axis between neighbouring IRs, the
  part before an IR up to 100 ms (the band edges ring before the IR as well), the linear IR
  0.5 s after its peak. The spectrum of a window is read as the mean power within 1/48 octave
  of each point.
- Harmonic n is read at n f in the n-th IR and divided by the linear response at f: an
  exponential sweep and its harmonics spend the same time per hertz, so no further correction
  is needed.
- SNR: the linear response against the deconvolved output in a window of the same length that
  holds no IR. It is the SNR of the measurement, which grows with the sweep time and level
  (white noise gives a slope of -3 dB per octave, the sweep's power density falls with 1 / f).

Checked by `test_sweep_analysis.py` on siggen's own sweep algorithm (48 kHz, 20 Hz to 20 kHz
in 2 s, pre-roll and tail as recorded): a flat chain with gain and delay within 0.01 dB from
1.5 fmin to 0.9 fmax and the delay to the sample; a three-tap FIR and a one-pole highpass at
30 Hz against their closed forms within 0.02 dB; the harmonics of x + 0.3 x^2 + 0.8 x^3
within 0.05 dB of the closed form, H4 and H5 more than 40 dB below H3; H2 of x + 0.3 x^2
within 0.02 dB up to 0.95 fmax; the SNR 6 dB lower for twice the noise and falling 3 dB per
octave; a recording at 96 kHz as flat as at 48 kHz.

Limits: below about 1.5 fmin the response shows the edge of the sweep (the first points fall
by up to 1 dB); a regularisation that jumps at fmin instead of the raised cosine lost up to
1.3 dB below 2 fmin, 1.1 dB at 2 fmin and 0.2 dB at 4 fmin (sweep from 20 Hz). siggen's sweep is not the
synchronized sweep of Novak et al. (2015), so the harmonic IRs carry a constant phase
rotation; only their magnitudes are used.

## Files

| File | Content |
|---|---|
| `recorder.py` | Command line, device setup and control, capture, WAV writer, level report, output files and charts |
| `sweep_analysis.py` | Ideal sweep, deconvolution, windows, response, harmonics, SNR, csv |
| `test_recorder.py`, `test_sweep_analysis.py` | Tests without hardware (ctest `documentation.recorder`, venv Python) |
