# Recorder: measuring through the Dwarf's outputs

`recorder.py` uses the MOD Dwarf as the generator and a USB audio interface on the Mac as the
recorder: JP Signal Gen (siggen) plays one log sweep on the Dwarf's outputs, the Mac records
them, and `sweep_analysis.py` turns the recording into the frequency response of the chain,
optionally with the harmonics or the SNR (sweep mode), or into its impulse response (IR mode),
as csv or chart in `generated/`. The first measurement, the Dwarf through an FM3 and a mixer
into the interface, is below ("Chain check").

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
  -12 dBFS peaks well below 0 dBFS. Every device between the Dwarf and the interface is part
  of the measured chain.
- The repository venv (`dev-scripts/dev-venv.sh`: numpy, sounddevice).

## What it does

1. Empties the current graph (the device tests do the same), adds siggen as `recsig`, connects
   it to `playback_1` and `playback_2`, and sets a one-shot log sweep from fmin to fmax in the
   sweep time at -12 dBFS, switched off.
2. Starts the recording, switches siggen on after a pre-roll of 0.5 s (the sweep starts at
   fmin), and records until 1.5 s after the sweep.
3. Reports the peak per input and warns above -1 dBFS (close to clipping) and below -60 dBFS
   (no signal).
4. With `--outfile`, writes the raw recording as a WAV file in 32-bit float (in IR mode also
   the impulse response, `FILE-ir.wav`).
5. Analyses the recording and writes `generated/<YYYY-MM-DD-HH-MM-SS>.csv` or `.png`, named
   by the start of the recording (the folder is gitignored), and prints the gain at 1 kHz.
   With `--name` the output is named after the recording instead and a document collects the
   runs (below, "Named recordings").

The graph stays loaded so it can be looked at in the web UI; `--restore` reloads the
pedalboard that was loaded before.

## Usage

```
.venv/bin/python3 documentation/Recorder/recorder.py [--stereo | --mono] [--samplerate HZ]
    [--fmin HZ] [--fmax HZ] [--sweeptime SECONDS] [--mode sweep|ir] [--format csv|level|spectrogram]
    [--distortionmode SNR|harmonics-N] [--outfile FILE.wav] [--name NAME] [--midi PORT]
    [--restore]
```

| Option | Default | Meaning |
|---|---|---|
| `--stereo`, `--mono` | `--stereo` | Inputs 1 and 2, or input 1 only |
| `--samplerate` | 48000 | Recording rate of the interface in Hz (the Dwarf always runs at 48 kHz) |
| `--fmin`, `--fmax` | 10, 20000 | Sweep range in Hz, within siggen's 1 to 20000 Hz, fmax below half the recording rate |
| `--sweeptime` | 10 | Duration of the sweep in s, within siggen's 0.1 to 60 s |
| `--mode` | sweep | `sweep`: the response over frequency; `ir`: the impulse response |
| `--format` | csv | `csv`, `level` (chart of the level, PNG) or `spectrogram` (chart of the raw recording, PNG) |
| `--distortionmode` | none | `harmonics-N` (N from 2 to 9): columns `h2_db` to `hN_db`; `SNR`: column `snr_db`; sweep mode, for `csv` and `level` (a second panel) |
| `--outfile` | none | Raw recording as a 32-bit float WAV file; in IR mode also the IR as `FILE-ir.wav` (32-bit float, the recording rate) |
| `--name` | none | Name of the recording (printable ASCII): output and document in `generated/<slug>/` instead of the timestamp name (below) |
| `--midi` | none | Also record siggen's SysEx status messages on the Mac MIDI input port whose name contains this text (siggen 0.2.0; needs a USB MIDI interface on the Dwarf, below) |
| `--restore` | off | Reload the previous pedalboard afterwards |

## Output

Sweep mode:

- **csv**: `frequency_hz` at 24 points per octave from fmin to fmax, `level_db` (the gain of
  the chain relative to its gain at 1 kHz, or at fmin or fmax when 1 kHz is outside the sweep;
  stereo: `level_db_l`, `level_db_r`), then the `--distortionmode` columns. `hN_db` is harmonic
  N of a fundamental at the row's frequency relative to that fundamental, both at the output;
  the cell is empty where N f lies above fmax. `snr_db` is the SNR of the measurement (below).
- **level**: the level curves, the gain at 1 kHz in the legend; with `--distortionmode` a
  second panel with the harmonics over the fundamental's frequency or the SNR.
- **spectrogram**: the raw recording per input, Hann window of 4096 samples, hop 2048, dBFS
  (-140 to 0) over time and log frequency; shows hum, tones and the harmonics as lines above
  the sweep.

IR mode:

- **csv**: `time_s` (0 at the peak) and `amplitude` (`amplitude_l`, `amplitude_r`), one row
  per sample.
- **level**: the IR from 5 ms before to 20 ms after the peak, and its level in dB over the
  whole length.
- **spectrogram**: as in sweep mode.

The IR is the linear one (the harmonic IRs before it are cut off), in units of the chain's gain
(a flat chain with gain g gives a band-limited impulse of g). It begins up to 100 ms before the
peak (half the gap to the harmonic 2 IR when that is shorter) and ends at the last lag at which
the whole sweep overlaps the recording, so its length after the peak is the tail of 1.5 s minus
the delay of the chain and the websocket (about 1.47 s); both channels share the time reference
and keep their relative delay.

### Named recordings

`--name` names a recording, for example a cabinet in the chain:

```
.venv/bin/python3 documentation/Recorder/recorder.py --name "2x12 '59 Tweed Dbl 57-R A" --format level
.venv/bin/python3 documentation/Recorder/recorder.py --name "2x12 '59 Tweed Dbl 57-R A" --mode ir \
    --outfile "documentation/Recorder/generated/2x12-59-Tweed-Dbl-57-R-A/2x12-59-Tweed-Dbl-57-R-A.wav"
```

- The slug is the name with every run of characters other than letters, digits, `.` and `_`
  replaced by one `-` (`2x12-59-Tweed-Dbl-57-R-A`); names that differ only there share it.
- The output goes to `generated/<slug>/<slug>-<mode>.csv` or `<slug>-<mode>-<format>.png`
  (`-sweep.csv`, `-sweep-level.png`, `-ir.csv`, `-ir-level.png`, ...); a rerun with the same
  mode and format replaces the file.
- The document `generated/<slug>/<slug>.md` has one section per output file: time of the
  recording, mode, format and distortion mode, sweep settings, peak per input and the level
  warnings, the gain at 1 kHz (sweep mode) or the IR's length and peak (IR mode), the
  `--outfile` WAV files (linked when they lie in the document's folder), and the chart
  embedded or the csv linked. A rerun replaces its section
  in place, the others stay.
- `--outfile` is independent of `--name`: the WAV files go where it says.

## MIDI status: `--midi`

siggen 0.2.0 reports its start, its progress every 100 ms, the end of the sweep and its switching off as SysEx
messages (`docs/midi-sysex.md`). With `--midi PORT` the recorder connects siggen's MIDI output to the Dwarf's MIDI
output (`midi_broadcaster_in`, which feeds every enabled MIDI device) and records these messages on the Mac input
port whose name contains `PORT`, next to the audio.

```mermaid
flowchart LR
    siggen["Dwarf: siggen"] -- "audio" --> out["outputs 1 and 2"] --> umc["UMC202HD"]
    siggen -- "SysEx" --> usb["USB MIDI interface on the Dwarf"] -- "DIN cable" --> mac["Mac MIDI interface"]
    umc --> rec["recorder.py"]
    mac --> rec
```

- Needs a USB MIDI interface on the Dwarf's USB host port (enabled in mod-ui), its MIDI out cabled to a MIDI input
  of the Mac. The Dwarf's DIN jack cannot be used: mod-ttymidi drops SysEx (`docs/device.md`, MIDI, SysEx). The
  Mac port is found by the name, as the audio device is (`.venv/bin/python3 -c "import rtmidi;
  print(rtmidi.MidiIn().get_ports())"` lists them).
- Compared with the recording: the sweep's onset is where the louder input first comes within 40 dB of its peak (its
  end likewise). The latency of a message is its arrival minus that onset minus the time its sample count stands for
  (siggen counts at the Dwarf's 48 kHz); positive is later than the audio. Reported: Start, the mean, standard
  deviation and extremes of the Progress messages, and the Sweep end. The standard deviation is the jitter of the
  whole path (siggen's block timing, USB, the DIN cable, CoreMIDI); the mean also holds the audio interface's input
  buffer and the wire time of the messages (Start 34 bytes about 11 ms on a DIN cable, Progress 27 bytes about 9 ms),
  so it is a latency to compare between setups, not an absolute figure.
- Warnings, in the console and the document: a missing or a doubled Start or Sweep end, Progress messages missing
  (by their sample counts), a pause of more than 150 ms between two of them, a Sweep end that is not at the sweep
  length, and a Start whose settings differ from what the recorder set.
- The messages go to `<output name>-midi.csv` next to the other output (arrival, type, restart id, samples,
  frequency, latency); with `--name` the document section lists the port, the counts, the latencies, the warnings
  and links the csv.
- Not measured yet on the real hardware (no USB MIDI interface on the Dwarf so far); the comparison is tested on
  synthetic recordings and messages (`test_recorder.py`).

## Chain check: the Dwarf through an FM3 and a mixer into the UMC202HD

Measured 2026-12-04: the Dwarf's output 1 into the input of a Fractal Audio FM3 with a neutral
patch, the FM3's stereo outputs through a mixer into the UMC202HD's inputs 1 and 2 (the Dwarf's
output 2 not cabled); siggen at -12 dBFS, the recorder's defaults (10 Hz to 20 kHz in 10 s,
stereo, 48 kHz), all gains as found. What it shows is the whole chain siggen -> Dwarf DAC and
output stage -> FM3 -> mixer -> UMC input stage and ADC; it does not tell the devices apart.
Both inputs carry the same Dwarf output, so their differences come after the FM3's input: its
two outputs, the mixer's channels or the UMC's inputs.

```
.venv/bin/python3 documentation/Recorder/recorder.py --format level --distortionmode harmonics-5
.venv/bin/python3 documentation/Recorder/recorder.py --format level --distortionmode SNR
.venv/bin/python3 documentation/Recorder/recorder.py --mode ir --format level
.venv/bin/python3 documentation/Recorder/recorder.py --format spectrogram
```

The numbers come from csv runs with the same settings (`--distortionmode harmonics-5`, twice;
`--distortionmode SNR`; `--samplerate 96000 --distortionmode harmonics-5`).

![level and harmonics](rec_level_harmonics.png)

`rec_level_harmonics.png`: the level relative to 1 kHz and the harmonics 2 to 5 relative to
the fundamental.

- Gain at 1 kHz -0.75 dB (input 1) and -0.79 dB (input 2): siggen's -12 dBFS arrive at
  -12.7 dBFS.
- Level relative to 1 kHz:

  | Input | 10 Hz | 15 Hz | 20 Hz | 30 Hz | 100 Hz | 5 kHz | 10 kHz | 15 kHz |
  |---|---|---|---|---|---|---|---|---|
  | 1 | -2.90 | -0.90 | -0.70 | -0.53 | -0.30 | -0.09 | -0.28 | -0.47 |
  | 2 | -2.66 | -0.65 | -0.45 | -0.29 | -0.13 | +0.01 | -0.07 | -0.20 |

  From 30 Hz to 12 kHz input 1 stays within -0.53 to 0 dB, input 2 within -0.28 to +0.01 dB;
  from 100 Hz to 5 kHz within 0.3 and 0.12 dB. Input 1 falls 0.2 to 0.3 dB more at both ends
  than input 2 (a difference of the two channels after the FM3's input). The fall at 10 Hz is
  the coupling of the chain; the drop to -1.9 and -1.6 dB at exactly 20 kHz is the end of the
  sweep (the analysis holds up to 0.9 fmax, see below), not the chain.
- H2 is flat over frequency at -45.1 dB (input 1) and -48.1 dB (input 2), about 0.56 % and
  0.39 %, far above H3 to H5 (medians -78 to -87 dB). A second harmonic that does not depend on
  frequency points to a level-dependent stage; that it differs by 3 dB between the inputs puts
  at least part of it after the split into two channels (FM3 outputs, mixer, UMC inputs). The
  measurement cannot tell more. The peaks of H3 to H5 up to -58 dB between 2.5 and 4 kHz are
  the tone at 12.37 kHz in the noise floor read as harmonic 5, 4 and 3, and the H3 peak near
  17 Hz is the mains hum at 50 Hz: not distortion.

![level and SNR](rec_level_snr.png)

`rec_level_snr.png`: the SNR of the measurement (10 s sweep at -12 dBFS): median 84 dB from
100 Hz to 5 kHz, 47 to 49 dB at 50 Hz (mains hum, 56 dB above the noise floor at 1 to 8 kHz,
with 100 and 150 Hz) and 54 dB around 10 kHz, where the noise floor carries tones at about
10.16, 11.06 and 12.37 kHz (16 to 32 dB above it; the band from 12 to 13 kHz lies 16 dB
above it as a whole). Hum and tones can come from any device of the chain. Noise spectrum: the
1.2 s after the sweep of the IR recording.

![impulse response](rec_ir.png)

`rec_ir.png`: the impulse response, 75645 samples, the peak 4800 samples in (100 ms) at
-9.5 dB (input 1) and -9.4 dB (input 2); the ringing around it is the band edge at 20 kHz and
the converters' filters, the tail falls to the noise at about -100 dB.

![spectrogram](rec_spectrogram.png)

`rec_spectrogram.png`: the raw recording. The sweep starts about 30 ms after the pre-roll of
0.5 s (the websocket), lasts the sweep time, and is followed by silence at the noise floor
(about -74 dBFS RMS): one sweep only. The second and third harmonics run as fainter lines
above it; steady lines are mains hum (50 Hz and its multiples) and the tone at 12.37 kHz.

Repeatability and rate: two runs differ by at most 0.011 dB from 15 Hz to 20 kHz (the csv
rounds to 0.001 dB); at 96 kHz the level is within 0.04 dB of 48 kHz from 30 Hz to 12 kHz and the
harmonics within 0.5 dB (H2 -45.2 and -48.1 dB).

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
- IR mode: the linear IR with the same window before the peak, to the end of the valid lags.
- SNR: the linear response against the deconvolved output in a window of the same length that
  holds no IR. It is the SNR of the measurement, which grows with the sweep time and level
  (white noise gives a slope of -3 dB per octave, the sweep's power density falls with 1 / f).

Checked by `test_sweep_analysis.py` on siggen's own sweep algorithm (48 kHz, 20 Hz to 20 kHz
in 2 s, pre-roll and tail as recorded): a flat chain with gain and delay within 0.01 dB from
1.5 fmin to 0.9 fmax and the delay to the sample; a three-tap FIR and a one-pole highpass at
30 Hz against their closed forms within 0.02 dB; the harmonics of x + 0.3 x^2 + 0.8 x^3
within 0.05 dB of the closed form, H4 and H5 more than 40 dB below H3; H2 of x + 0.3 x^2
within 0.02 dB up to 0.95 fmax; the SNR 6 dB lower for twice the noise and falling 3 dB per
octave; a recording at 96 kHz as flat as at 48 kHz; the IR of a four-tap FIR chain with its
spectrum within 0.02 dB of the closed form, its peak at the returned index and its length to
the last valid lag; a stereo IR that keeps a delay of 10 samples between the channels.

Limits: below about 1.5 fmin the response shows the edge of the sweep (the first points fall
by up to 1 dB); a regularisation that jumps at fmin instead of the raised cosine lost up to
1.3 dB below 2 fmin, 1.1 dB at 2 fmin and 0.2 dB at 4 fmin (sweep from 20 Hz). siggen's sweep is not the
synchronized sweep of Novak et al. (2015), so the harmonic IRs carry a constant phase
rotation; only their magnitudes are used.

## Files

| File | Content |
|---|---|
| `recorder.py` | Command line, device setup and control, capture, WAV writer, level report, output files and charts, the MIDI status capture and its comparison with the audio (`--midi`) |
| `sweep_analysis.py` | Ideal sweep, deconvolution, windows, response, harmonics, SNR, impulse response, csv |
| `test_recorder.py`, `test_sweep_analysis.py` | Tests without hardware (ctest `documentation.recorder`, venv Python) |
| `rec_level_harmonics.png`, `rec_level_snr.png`, `rec_ir.png`, `rec_spectrogram.png` | The charts of the chain check, copied from `generated/` |
