#!/usr/bin/env python3
"""Record a log sweep of JP Signal Gen (siggen) on the MOD Dwarf through a USB audio interface.

The Dwarf is the generator: the program empties the current graph, puts siggen in it as
instance `recsig`, connects it to both audio outputs and sets a one-shot log sweep from fmin
to fmax in sweeptime at -12 dBFS, switched off. The Mac records the Dwarf's outputs through
the interface whose name contains "UMC202HD" (inputs 1 and 2, or input 1 with --mono):
recording starts, after a pre-roll of 0.5 s siggen is switched on (which starts the sweep at
fmin, siggen 0.1.1), and the recording ends 1.5 s after the sweep. The device is controlled
through mod-ui's websocket over the USB network (tools/modui.py, DWARF_HOST).

The program reports the peak level per channel and warns when it is close to clipping or
silent (the gains of the Dwarf's output and of the interface's input are set by hand), then
analyses the sweep (sweep_analysis.py: deconvolution) and writes the result to
generated/<YYYY-MM-DD-HH-MM-SS>.csv or .png, named by the start of the recording. Sweep mode
(the default):
  csv          frequency_hz, level_db (0 dB at 1 kHz; _l and _r for stereo) and the columns
               of --distortionmode: h2_db .. hN_db (harmonic n of a fundamental at the row's
               frequency relative to the fundamental, empty where n f > fmax) or snr_db
  level        the level over frequency, with a second panel for --distortionmode
  spectrogram  the raw recording over time and frequency
IR mode (--mode ir), the linear impulse response of the chain:
  csv          time_s (0 at the peak), amplitude (_l and _r for stereo)
  level        the IR around its peak and its level in dB over the whole length
  spectrogram  as in sweep mode
--outfile keeps the raw recording as a 32-bit float WAV file; in IR mode the IR goes to a
second file next to it, FILE-ir.wav.

--name names the recording instead of the timestamp: the output goes to
generated/<slug>/<slug>-<mode>.csv or <slug>-<mode>-<format>.png (slug: the name with every run
of characters other than letters, digits, '.' and '_' replaced by one '-'), and the document
generated/<slug>/<slug>.md gets one section per output file (time, settings, levels, results,
the chart or a link to the csv, the WAV files). A rerun replaces its file and its section.

--midi PORT also records siggen's SysEx status stream (docs/midi-sysex.md, siggen 0.2.0) on the
Mac MIDI input port whose name contains PORT: siggen's MIDI output goes to the Dwarf's MIDI output
(mod-midi-broadcaster), so a USB MIDI interface on the Dwarf, cabled to a MIDI input of the Mac, carries
it (the DIN jack drops SysEx, docs/device.md). The messages are compared with the recording: the
latency of Start, every Progress and the Sweep end against the sweep's onset in the audio (mean,
standard deviation, extremes), missing and misplaced messages as warnings, all of it in the document
section and the messages in a csv file next to the output (<output>-midi.csv).

The graph stays loaded afterwards so it can be looked at in the web UI; --restore reloads the
pedalboard that was loaded before. Needs siggen 0.1.1 or later on the device (0.2.0 for --midi;
tools/jp.py deploy siggen) and the repository venv (dev-scripts/dev-venv.sh: numpy, sounddevice,
python-rtmidi).

Usage:
  .venv/bin/python3 documentation/Recorder/recorder.py [--stereo | --mono] [--samplerate HZ]
      [--fmin HZ] [--fmax HZ] [--sweeptime SECONDS] [--mode sweep|ir] [--format csv|level|spectrogram]
      [--distortionmode SNR|harmonics-N] [--outfile FILE.wav] [--name NAME] [--midi PORT] [--restore]
"""

import argparse
import datetime
import json
import math
import re
import struct
import sys
import time
import urllib.parse
from pathlib import Path

import numpy as np

sys.path.insert(0, str(Path(__file__).resolve().parent.parent.parent / "tools"))
sys.path.insert(0, str(Path(__file__).resolve().parent))
import modui  # noqa: E402
import sweep_analysis  # noqa: E402
import sysex  # noqa: E402

SIGGEN_URI = "https://github.com/scjurgen/jaypacks-dwarf-dsp/plugins/siggen"
INSTANCE = "recsig"
# siggen's menus (plugins/siggen/siggen.json)
LOG_SWEEP = 6
ONE_SHOT = 1
# siggen's port ranges
FREQUENCY_RANGE = (1.0, 20000.0)
SWEEP_TIME_RANGE = (0.1, 60.0)

LEVEL_DB = -12.0
# siggen counts the samples in its messages at the rate of the Dwarf's jackd, which the recording rate need not equal
DWARF_RATE = 48000.0
# siggen's progress message every 100 ms
PROGRESS_STEP_S = 0.1
# the sweep starts and ends where the louder channel crosses this level below its peak
EDGE_DB = -40.0
# a longer pause between two Progress messages is reported
GAP_WARNING_S = 0.15
# time after switching siggen off for its Off message to arrive
MIDI_SETTLE_S = 0.3
# the restart id siggen has: the recorder never sets it
RESTART_ID = 0
MESSAGE_NAMES = {sysex.Start: "Start", sysex.Progress: "Progress", sysex.SweepEnd: "Sweep end", sysex.Off: "Off"}
PREROLL_S = 0.5
TAIL_S = 1.5
# time for mod-ui to apply the settings before the recording starts
SETTLE_S = 0.3
INPUT_DEVICE = "UMC202HD"
CLIP_WARNING_DB = -1.0
SILENT_DB = -60.0
GENERATED = Path(__file__).resolve().parent / "generated"
MODES = ("sweep", "ir")
FORMATS = ("csv", "level", "spectrogram")
# the IR chart's zoom around the peak
IR_ZOOM_S = (-0.005, 0.02)
# 1200 x 600 pixels per panel at 150 dpi
DPI = 150
PANEL_SIZE = (8.0, 4.0)


def slug(name):
    """File name of a recording's name: every run of characters other than letters, digits, '.'
    and '_' becomes one '-', none at the ends."""
    return re.sub(r"[^A-Za-z0-9._]+", "-", name).strip("-")


def parse_args(argv=None):
    parser = argparse.ArgumentParser(description=__doc__.split("\n\n")[0])
    channels = parser.add_mutually_exclusive_group()
    channels.add_argument("--stereo", dest="channels", action="store_const", const=2,
                          help="record inputs 1 and 2 (default)")
    channels.add_argument("--mono", dest="channels", action="store_const", const=1, help="record input 1 only")
    parser.set_defaults(channels=2)
    parser.add_argument("--samplerate", type=int, default=48000, help="recording rate in Hz (default 48000)")
    parser.add_argument("--fmin", type=float, default=10.0, help="start of the sweep in Hz (default 10)")
    parser.add_argument("--fmax", type=float, default=20000.0, help="end of the sweep in Hz (default 20000)")
    parser.add_argument("--sweeptime", type=float, default=10.0, help="duration of the sweep in s (default 10)")
    parser.add_argument("--mode", choices=MODES, default="sweep",
                        help="sweep: response over frequency; ir: impulse response (default sweep)")
    parser.add_argument("--format", choices=FORMATS, default="csv", help="output (default csv)")
    parser.add_argument("--distortionmode", help="SNR or harmonics-N (N 2 to 9): columns added to the csv "
                        "and a panel to the level plot")
    parser.add_argument("--outfile", type=Path, help="write the raw recording to this WAV file (32-bit float); "
                        "in IR mode also the IR to FILE-ir.wav")
    parser.add_argument("--name", help="name of the recording (printable ASCII): output files named after "
                        "its slug in generated/<slug>/ instead of the timestamp, with a document <slug>.md")
    parser.add_argument("--midi", metavar="PORT", help="also record siggen's SysEx status messages on the Mac MIDI "
                        "input port whose name contains PORT (siggen 0.2.0; a USB MIDI interface on the Dwarf)")
    parser.add_argument("--restore", action="store_true", help="reload the previous pedalboard afterwards")
    args = parser.parse_args(argv)
    args.slug = None
    if args.name is not None:
        if not (args.name.isascii() and args.name.isprintable()):
            parser.error("--name must be printable ASCII")
        args.slug = slug(args.name)
        if not args.slug.strip("."):
            parser.error(f"--name '{args.name}' gives no file name")
    low, high = FREQUENCY_RANGE
    if not low <= args.fmin < args.fmax <= high:
        parser.error(f"need {low:g} <= fmin < fmax <= {high:g} Hz (siggen's range)")
    if args.fmax >= args.samplerate / 2:
        parser.error(f"fmax {args.fmax:g} Hz is not below half the sample rate {args.samplerate} Hz")
    low, high = SWEEP_TIME_RANGE
    if not low <= args.sweeptime <= high:
        parser.error(f"need {low:g} <= sweeptime <= {high:g} s (siggen's range)")
    args.harmonics, args.snr = 0, False
    if args.distortionmode is not None:
        if args.mode == "ir":
            parser.error("--distortionmode applies to sweep mode")
        if args.format == "spectrogram":
            parser.error("--distortionmode applies to csv and level")
        try:
            mode, count = sweep_analysis.parse_distortion_mode(args.distortionmode)
        except ValueError as error:
            parser.error(str(error))
        args.harmonics, args.snr = (count, False) if mode == "harmonics" else (0, True)
    return args


def write_wav_float32(path, samples, samplerate):
    """Write frames x channels samples as a WAV file in IEEE float, 32 bit (format tag 3, with
    the fact chunk that non-PCM formats carry)."""
    data = np.ascontiguousarray(samples, dtype="<f4")
    if data.ndim == 1:
        data = data[:, np.newaxis]
    frames, channels = data.shape
    block_align = 4 * channels
    payload = data.tobytes()
    fmt = struct.pack("<HHIIHHH", 3, channels, samplerate, samplerate * block_align, block_align, 32, 0)
    fact = struct.pack("<I", frames)
    chunks = (b"fmt " + struct.pack("<I", len(fmt)) + fmt + b"fact" + struct.pack("<I", len(fact)) + fact +
              b"data" + struct.pack("<I", len(payload)) + payload)
    Path(path).write_bytes(b"RIFF" + struct.pack("<I", 4 + len(chunks)) + b"WAVE" + chunks)


def peak_db(samples):
    """Peak level per channel in dBFS (-inf for silence)."""
    data = np.asarray(samples, dtype=np.float64)
    if data.ndim == 1:
        data = data[:, np.newaxis]
    with np.errstate(divide="ignore"):
        return list(20.0 * np.log10(np.max(np.abs(data), axis=0)))


def level_warnings(peaks):
    """Warnings for channels close to clipping or without signal."""
    warnings = []
    for channel, peak in enumerate(peaks, start=1):
        if peak > CLIP_WARNING_DB:
            warnings.append(f"input {channel}: peak {peak:.1f} dBFS, close to clipping: lower the input gain")
        elif peak < SILENT_DB:
            warnings.append(f"input {channel}: peak {peak:.1f} dBFS, no signal: check the cable and the gain")
    return warnings


def find_input_device(sd, name):
    """Index of the first input device whose name contains `name`."""
    for index, device in enumerate(sd.query_devices()):
        if name in device["name"] and device["max_input_channels"] > 0:
            return index
    raise SystemExit(f"no input device with '{name}' in its name; found: "
                     + ", ".join(device["name"] for device in sd.query_devices()))


def check_siggen(midi=False):
    """siggen must be installed with the sweepMode port (0.1.1 or later), with midi also the MIDI output (0.2.0)."""
    if not modui.plugin_installed(SIGGEN_URI):
        raise SystemExit("siggen is not installed on the device: tools/jp.py deploy siggen")
    info = json.loads(modui.http_get("/effect/get?" + urllib.parse.urlencode({"uri": SIGGEN_URI})))
    symbols = [port["symbol"] for port in info["ports"]["control"]["input"]]
    if "sweepMode" not in symbols:
        raise SystemExit(f"siggen {info.get('version', '?')} on the device has no sweepMode: "
                         "tools/jp.py build-dwarf siggen && tools/jp.py deploy siggen")
    outputs = [port["symbol"] for port in info["ports"].get("midi", {}).get("output", [])]
    if midi and "midiOut" not in outputs:
        raise SystemExit(f"siggen {info.get('version', '?')} on the device has no MIDI output (--midi needs 0.2.0): "
                         "tools/jp.py build-dwarf siggen && tools/jp.py deploy siggen")


def setup_graph(ws, args):
    """Empty graph, siggen to both outputs (with --midi its MIDI output to the Dwarf's MIDI output), a one-shot
    sweep, switched off."""
    modui.reset()
    modui.add_plugin(INSTANCE, SIGGEN_URI, x=300, y=200)
    modui.connect(f"{INSTANCE}/out", "playback_1")
    modui.connect(f"{INSTANCE}/out", "playback_2")
    if args.midi:
        modui.connect(f"{INSTANCE}/midiOut", "midi_broadcaster_in")
    settings = {"on": 0, "waveform": LOG_SWEEP, "frequency": args.fmin, "sweepEnd": args.fmax,
                "sweepTime": args.sweeptime, "sweepMode": ONE_SHOT, "level": LEVEL_DB}
    for symbol, value in settings.items():
        ws.param_set(INSTANCE, symbol, value)
    ws.drain(SETTLE_S)


def record(ws, args, capture=None):
    """Record pre-roll, sweep and tail; siggen is switched on after the pre-roll. Returns the
    samples (frames x channels, float32) and the local start time. A MidiCapture is marked at the start
    of the recording and keeps running until siggen's Off message has had time to arrive."""
    import sounddevice as sd
    device = find_input_device(sd, INPUT_DEVICE)
    frames = int(round((PREROLL_S + args.sweeptime + TAIL_S) * args.samplerate))
    started = datetime.datetime.now()
    samples = sd.rec(frames, samplerate=args.samplerate, channels=args.channels, dtype="float32", device=device)
    if capture is not None:
        capture.mark_start()
    time.sleep(PREROLL_S)
    ws.param_set(INSTANCE, "on", 1)
    sd.wait()
    ws.param_set(INSTANCE, "on", 0)
    if capture is not None:
        time.sleep(MIDI_SETTLE_S)
    return samples, started


class MidiCapture:
    """A Mac MIDI input port that keeps every message, SysEx included, with its arrival time
    (time.monotonic()); mark_start() forgets what came before and notes the start of the recording."""

    def __init__(self, name):
        import rtmidi
        self.midi = rtmidi.MidiIn()
        index = find_midi_port(self.midi.get_ports(), name)
        if index is None:
            ports = self.midi.get_ports()
            self.midi.delete()
            raise SystemExit(f"no MIDI input port with '{name}' in its name; found: " + (", ".join(ports) or "none"))
        self.port = self.midi.get_ports()[index]
        self.midi.ignore_types(sysex=False, timing=True, active_sense=True)
        self.midi.set_callback(self.arrived)
        self.midi.open_port(index)
        self.messages = []
        self.start = time.monotonic()

    def arrived(self, event, _data=None):
        self.messages.append((time.monotonic(), list(event[0])))

    def mark_start(self):
        self.messages.clear()
        self.start = time.monotonic()

    def close(self):
        self.midi.cancel_callback()
        self.midi.close_port()
        self.midi.delete()


def find_midi_port(ports, name):
    """Index of the first MIDI port whose name contains `name`, None if there is none."""
    for index, port in enumerate(ports):
        if name in port:
            return index
    return None


def sweep_edges(samples, samplerate, threshold_db=EDGE_DB):
    """(onset, end) of the sweep in seconds from the start of the recording: the first sample of the louder channel
    that reaches threshold_db below its peak and the one after the last. None for silence."""
    channels = samples.reshape(len(samples), -1)
    magnitude = np.abs(channels[:, int(np.argmax(np.max(np.abs(channels), axis=0)))])
    peak = float(magnitude.max()) if len(magnitude) else 0.0
    if peak == 0.0:
        return None
    above = np.flatnonzero(magnitude >= peak * 10.0 ** (threshold_db / 20.0))
    return above[0] / samplerate, (above[-1] + 1) / samplerate


def midi_events(raw, start):
    """The status messages of siggen in raw, [(time.monotonic() of the arrival, bytes)]: [(seconds after start,
    message)], messages that arrived before start and everything that is not one of siggen's messages left out."""
    events = []
    for arrival, data in raw:
        message = sysex.parse(data)
        if message is not None and arrival >= start and type(message) in MESSAGE_NAMES:
            events.append((arrival - start, message))
    return events


def latency_ms(arrival, message, onset):
    """How much later than the audio a message arrived, in ms: its arrival minus the sweep's onset in the recording
    minus the time that its sample count stands for (a Start has none: the sweep begins with it)."""
    return 1000.0 * (arrival - onset - getattr(message, "samples", 0) / DWARF_RATE)


def midi_report(events, edges, args):
    """What the status messages say against the recording and the settings: (lines, warnings), both text. edges is
    sweep_edges() of the recording."""
    count = {name: 0 for name in MESSAGE_NAMES.values()}
    for _, message in events:
        count[MESSAGE_NAMES[type(message)]] += 1
    length = int(round(args.sweeptime * DWARF_RATE))
    step = int(round(PROGRESS_STEP_S * DWARF_RATE))
    expected = (length - 1) // step
    lines = [f"Messages: {count['Start']} Start, {count['Progress']} Progress (expected {expected}), "
             f"{count['Sweep end']} Sweep end, {count['Off']} Off"]
    warnings = []
    starts = [(t, m) for t, m in events if isinstance(m, sysex.Start)]
    progress = [(t, m) for t, m in events if isinstance(m, sysex.Progress)]
    ends = [(t, m) for t, m in events if isinstance(m, sysex.SweepEnd)]
    if len(starts) != 1:
        warnings.append(f"{len(starts)} Start messages (expected 1)")
    if len(ends) != 1:
        warnings.append(f"{len(ends)} Sweep end messages (expected 1)")
    got = [m.samples for _, m in progress]
    wanted = [step * k for k in range(1, expected + 1)]
    if got != wanted:
        missing = [samples for samples in wanted if samples not in got]
        warnings.append(f"Progress messages missing at samples {missing[:5]}{' ...' if len(missing) > 5 else ''}"
                        if missing else f"Progress samples not as expected: {got[:5]}")
    for (before, _), (after, later) in zip(progress, progress[1:]):
        if after - before > GAP_WARNING_S:
            warnings.append(f"{1000 * (after - before):.0f} ms between two Progress messages before sample "
                            f"{later.samples}")
            break
    if ends and abs(ends[0][1].samples - length) > 1:
        warnings.append(f"Sweep end at sample {ends[0][1].samples} (expected {length})")
    if starts:
        start = starts[0][1]
        wanted_fields = (RESTART_ID, LOG_SWEEP, ONE_SHOT, LEVEL_DB, args.fmin, args.fmax, args.sweeptime)
        found_fields = (start.restart_id, start.waveform, start.sweep_mode, start.level, start.frequency,
                        start.sweep_end, start.sweep_time)
        if not all(math.isclose(a, b, rel_tol=1e-6, abs_tol=1e-9) for a, b in zip(found_fields, wanted_fields)):
            warnings.append(f"Start says {found_fields}, the settings are {wanted_fields} (restart id, waveform, "
                            "sweep mode, level, frequency, sweep end, sweep time)")
    if edges is None:
        lines.append("Audio: no sweep found in the recording, no latencies")
        return lines, warnings
    onset, end = edges
    lines.append(f"Audio: sweep from {onset:.3f} s to {end:.3f} s of the recording (where the louder input is "
                 f"within {-EDGE_DB:g} dB of its peak)")
    parts = []
    if starts:
        parts.append(f"Start {latency_ms(starts[0][0], starts[0][1], onset):+.1f} ms")
    if progress:
        values = np.array([latency_ms(t, m, onset) for t, m in progress])
        parts.append(f"Progress mean {values.mean():+.1f} ms, standard deviation {values.std():.1f} ms, "
                     f"min {values.min():+.1f} ms, max {values.max():+.1f} ms")
    if ends:
        parts.append(f"Sweep end {latency_ms(ends[0][0], ends[0][1], onset):+.1f} ms")
    if parts:
        lines.append("Latency of the messages behind the audio (arrival minus sweep onset minus samples / "
                     f"{DWARF_RATE:g}; the audio interface's buffer, a few ms, is in the offset, not in the "
                     "standard deviation): " + "; ".join(parts))
    return lines, warnings


def write_midi_csv(path, events, edges):
    """Every status message: arrival_s (after the start of the recording), type, restart_id, samples, frequency_hz,
    latency_ms (empty where there is none)."""
    onset = None if edges is None else edges[0]
    rows = ["arrival_s,type,restart_id,samples,frequency_hz,latency_ms"]
    for arrival, message in events:
        frequency = getattr(message, "frequency", None)
        samples = getattr(message, "samples", 0 if isinstance(message, sysex.Start) else None)
        latency = None if onset is None or isinstance(message, sysex.Off) else latency_ms(arrival, message, onset)
        rows.append(",".join(["%.6f" % arrival, MESSAGE_NAMES[type(message)], str(message.restart_id),
                              "" if samples is None else str(samples), "" if frequency is None else "%g" % frequency,
                              "" if latency is None else "%.3f" % latency]))
    Path(path).write_text("\n".join(rows) + "\n", encoding="ascii")


def midi_csv_path(path):
    """The csv of the status messages next to an output file: <output name without extension>-midi.csv."""
    return path.with_name(path.stem + "-midi.csv")


def output_path(started, args, extension, folder=GENERATED):
    """generated/<YYYY-MM-DD-HH-MM-SS>.<extension>, or with --name
    generated/<slug>/<slug>-<mode>[-<format>].<extension> (no format for csv); the folder
    created when missing."""
    if args.slug is None:
        folder.mkdir(parents=True, exist_ok=True)
        return folder / f"{started:%Y-%m-%d-%H-%M-%S}.{extension}"
    folder = folder / args.slug
    folder.mkdir(parents=True, exist_ok=True)
    kind = args.mode if args.format == "csv" else f"{args.mode}-{args.format}"
    return folder / f"{args.slug}-{kind}.{extension}"


def document_path(args, folder=GENERATED):
    """generated/<slug>/<slug>.md, the document of a named recording."""
    return folder / args.slug / f"{args.slug}.md"


def gain_summary(gains, args):
    reference = sweep_analysis.reference_frequency(args.fmin, args.fmax)
    return f"gain at {reference:g} Hz: " + ", ".join(f"{gain:+.2f} dB" for gain in gains)


def ir_summary(response, peak_index, samplerate):
    return (f"impulse response: {len(response)} samples, peak at sample {peak_index} "
            f"({1000.0 * peak_index / samplerate:.1f} ms), "
            + ", ".join(f"{20 * np.log10(np.max(np.abs(response[:, c]))):+.2f} dB peak"
                        for c in range(response.shape[1])))


def wav_reference(wav, folder):
    """A WAV file in the document: a link when it lies in the document's folder, else the path
    as given."""
    try:
        relative = Path(wav).resolve().relative_to(Path(folder).resolve()).as_posix()
    except ValueError:
        return f"`{wav}`"
    return f"[{relative}]({relative})"


def document_section(args, started, path, peaks, gains, ir, wavs, midi=None):
    """The document's section for one output file: time, settings, levels, results, the chart
    embedded or the csv linked. midi: (port, lines, warnings, csv path) of --midi."""
    channels = "stereo" if args.channels == 2 else "mono"
    lines = [f"## {path.name}", "",
             f"- Recorded: {started:%Y-%m-%d %H:%M:%S}",
             f"- Mode: {args.mode}, format: {args.format}"
             + (f", distortion mode: {args.distortionmode}" if args.distortionmode else ""),
             f"- Sweep: {args.fmin:g} to {args.fmax:g} Hz in {args.sweeptime:g} s at {LEVEL_DB:g} dBFS, "
             f"{args.samplerate} Hz, {channels}",
             "- Peak per input: " + ", ".join(f"{peak:.1f} dBFS" for peak in peaks)]
    lines += [f"- Warning: {warning}" for warning in level_warnings(peaks)]
    if gains is not None:
        summary = gain_summary(gains, args)
        lines.append(f"- {summary[0].upper()}{summary[1:]}")
    if ir is not None:
        summary = ir_summary(ir[0], ir[1], args.samplerate)
        lines.append(f"- {summary[0].upper()}{summary[1:]}")
    lines += [f"- WAV: {wav_reference(wav, path.parent)}" for wav in wavs]
    if midi is not None:
        port, midi_lines, midi_warnings, midi_csv = midi
        lines += [f"- MIDI port: {port}"] + [f"- {line}" for line in midi_lines]
        lines += [f"- Warning: {warning}" for warning in midi_warnings]
        lines.append(f"- MIDI messages: {wav_reference(midi_csv, path.parent)}")
    lines += ["", f"![{path.stem}]({path.name})" if path.suffix == ".png" else f"[{path.name}]({path.name})", ""]
    return "\n".join(lines)


def write_document(path, name, section):
    """Write the section into the document at path (created with the title when missing): a
    section with the same heading is replaced in place, a new one appended."""
    heading = section.split("\n", 1)[0]
    if path.exists():
        parts = re.split(r"(?m)^(?=## )", path.read_text(encoding="ascii"))
        head, sections = parts[0], parts[1:]
    else:
        head = (f"# {name}\n\nRecordings of `documentation/Recorder/recorder.py --name`, one section per "
                "output file; a rerun replaces its section.\n")
        sections = []
    keys = [part.split("\n", 1)[0] for part in sections]
    if heading in keys:
        sections[keys.index(heading)] = section
    else:
        sections.append(section)
    text = head.rstrip("\n") + "\n\n" + "\n".join(part.rstrip("\n") + "\n" for part in sections)
    path.write_text(text, encoding="ascii")


def channel_names(count):
    return ["input 1"] if count == 1 else ["input 1 (L)", "input 2 (R)"]


def plot_level(path, points, columns, gains, args):
    """Level over frequency (0 dB at the reference), a second panel for the distortion columns."""
    import matplotlib
    matplotlib.use("Agg")
    import matplotlib.pyplot as plt
    rows = 2 if args.harmonics or args.snr else 1
    fig, axes = plt.subplots(rows, 1, figsize=(PANEL_SIZE[0], PANEL_SIZE[1] * rows), squeeze=False)
    names = channel_names(len(gains))
    suffixes = [""] if len(gains) == 1 else ["_l", "_r"]
    reference = sweep_analysis.reference_frequency(args.fmin, args.fmax)
    ax = axes[0][0]
    for name, suffix, gain in zip(names, suffixes, gains):
        ax.semilogx(points, columns["level_db" + suffix], label=f"{name}, {gain:+.2f} dB at {reference:g} Hz")
    low, high = ax.get_ylim()
    middle = (low + high) / 2
    ax.set_ylim(min(low, middle - 1.0), max(high, middle + 1.0))
    ax.set_ylabel(f"level re {reference:g} Hz [dB]")
    ax.set_title(f"sweep {args.fmin:g} to {args.fmax:g} Hz, {args.sweeptime:g} s, {LEVEL_DB:g} dBFS, "
                 f"{args.samplerate} Hz")
    if rows == 2:
        ax = axes[1][0]
        styles = ["-", "--"]
        for name, suffix, style in zip(names, suffixes, styles):
            if args.snr:
                ax.semilogx(points, columns["snr_db" + suffix], style, label=f"SNR, {name}")
            for n in range(2, args.harmonics + 1):
                ax.semilogx(points, columns[f"h{n}_db" + suffix], style, color=f"C{n - 2}",
                            label=f"H{n}" + (f", {name}" if len(names) > 1 else ""))
        ax.set_ylabel("SNR [dB]" if args.snr else "harmonic re fundamental [dB]")
    for row in axes:
        row[0].set_xlim(args.fmin, args.fmax)
        row[0].grid(True, which="both", alpha=0.3)
        row[0].legend(fontsize="small")
    axes[-1][0].set_xlabel("frequency [Hz]" + (" (fundamental)" if args.harmonics else ""))
    fig.tight_layout()
    fig.savefig(path, dpi=DPI)
    plt.close(fig)


def plot_spectrogram(path, samples, args):
    """The raw recording: power over time and log frequency (Hann 4096, hop 2048), dBFS."""
    import matplotlib
    matplotlib.use("Agg")
    import matplotlib.pyplot as plt
    data = np.asarray(samples, dtype=np.float64)
    if data.ndim == 1:
        data = data[:, np.newaxis]
    size, hop = 4096, 2048
    window = np.hanning(size)
    scale = 2.0 / np.sum(window)
    names = channel_names(data.shape[1])
    fig, axes = plt.subplots(data.shape[1], 1, figsize=(PANEL_SIZE[0], PANEL_SIZE[1] * data.shape[1]),
                             squeeze=False)
    freqs = np.fft.rfftfreq(size, 1.0 / args.samplerate)
    for channel, name in enumerate(names):
        frames = np.lib.stride_tricks.sliding_window_view(data[:, channel], size)[::hop]
        with np.errstate(divide="ignore"):
            level = 20.0 * np.log10(np.abs(np.fft.rfft(frames * window, axis=1)) * scale)
        times = (np.arange(len(frames)) * hop + size / 2) / args.samplerate
        ax = axes[channel][0]
        mesh = ax.pcolormesh(times, freqs[1:], level[:, 1:].T, shading="nearest", vmin=-140.0, vmax=0.0)
        ax.set_yscale("log")
        ax.set_ylim(max(args.fmin / 2, freqs[1]), args.samplerate / 2)
        ax.set_ylabel("frequency [Hz]")
        ax.set_title(name)
        fig.colorbar(mesh, ax=ax, label="dBFS")
    axes[-1][0].set_xlabel("time [s]")
    fig.tight_layout()
    fig.savefig(path, dpi=DPI)
    plt.close(fig)


def ir_wav_path(outfile):
    """FILE.wav -> FILE-ir.wav, next to it."""
    return outfile.with_name(outfile.stem + "-ir" + (outfile.suffix or ".wav"))


def plot_ir(path, ir, peak_index, args):
    """The IR around its peak (IR_ZOOM_S) and its level in dB over the whole length."""
    import matplotlib
    matplotlib.use("Agg")
    import matplotlib.pyplot as plt
    times = (np.arange(len(ir)) - peak_index) / args.samplerate
    fig, axes = plt.subplots(2, 1, figsize=(PANEL_SIZE[0], PANEL_SIZE[1] * 2))
    zoom = (times >= IR_ZOOM_S[0]) & (times <= IR_ZOOM_S[1])
    for channel, name in enumerate(channel_names(ir.shape[1])):
        axes[0].plot(times[zoom] * 1000.0, ir[zoom, channel], label=name)
        with np.errstate(divide="ignore"):
            axes[1].plot(times, 20.0 * np.log10(np.abs(ir[:, channel])), label=name, linewidth=0.6)
    axes[0].set_xlabel("time re peak [ms]")
    axes[0].set_ylabel("amplitude")
    axes[0].set_title(f"impulse response, sweep {args.fmin:g} to {args.fmax:g} Hz, {args.sweeptime:g} s, "
                      f"{args.samplerate} Hz")
    peak_db_value = 20.0 * np.log10(np.max(np.abs(ir)))
    axes[1].set_ylim(peak_db_value - 140.0, peak_db_value + 5.0)
    axes[1].set_xlabel("time re peak [s]")
    axes[1].set_ylabel("level [dB]")
    for ax in axes:
        ax.grid(True, alpha=0.3)
        ax.legend(fontsize="small")
    fig.tight_layout()
    fig.savefig(path, dpi=DPI)
    plt.close(fig)


def write_output(samples, started, args, folder=GENERATED):
    """Analyse and write the output (output_path). Returns the path, the gains at the reference
    per channel (sweep mode with csv or level, else None) and the IR with its peak index (IR
    mode, else None)."""
    amplitude = 10.0 ** (LEVEL_DB / 20.0)
    if args.format == "spectrogram":
        path = output_path(started, args, "png", folder)
        plot_spectrogram(path, samples, args)
        ir = sweep_analysis.impulse_response(samples, args.fmin, args.fmax, args.sweeptime, args.samplerate,
                                             amplitude) if args.mode == "ir" else None
        return path, None, ir
    if args.mode == "ir":
        ir, peak_index = sweep_analysis.impulse_response(samples, args.fmin, args.fmax, args.sweeptime,
                                                         args.samplerate, amplitude)
        if args.format == "csv":
            path = output_path(started, args, "csv", folder)
            sweep_analysis.write_ir_csv(path, ir, args.samplerate, peak_index)
        else:
            path = output_path(started, args, "png", folder)
            plot_ir(path, ir, peak_index, args)
        return path, None, (ir, peak_index)
    points, columns, gains = sweep_analysis.analyse(samples, args.fmin, args.fmax, args.sweeptime,
                                                    args.samplerate, amplitude, args.harmonics, args.snr)
    if args.format == "csv":
        path = output_path(started, args, "csv", folder)
        sweep_analysis.write_csv(path, points, columns)
    else:
        path = output_path(started, args, "png", folder)
        plot_level(path, points, columns, gains, args)
    return path, gains, None


def main(argv=None):
    args = parse_args(argv)
    check_siggen(args.midi is not None)
    capture = MidiCapture(args.midi) if args.midi is not None else None
    try:
        with modui.preserved_pedalboard(args.restore):
            ws = modui.WebSocket()
            try:
                setup_graph(ws, args)
                samples, started = record(ws, args, capture)
            finally:
                ws.close()
    finally:
        if capture is not None:
            capture.close()
    channels = "stereo" if args.channels == 2 else "mono"
    print(f"recorded {started:%Y-%m-%d %H:%M:%S}: {len(samples)} frames, {channels}, {args.samplerate} Hz, "
          f"sweep {args.fmin:g} to {args.fmax:g} Hz in {args.sweeptime:g} s at {LEVEL_DB:g} dBFS")
    peaks = peak_db(samples)
    print("peak per input: " + ", ".join(f"{peak:.1f} dBFS" for peak in peaks))
    for warning in level_warnings(peaks):
        print("warning: " + warning)
    wavs = []
    if args.outfile:
        write_wav_float32(args.outfile, samples, args.samplerate)
        wavs.append(args.outfile)
        print(f"wrote {args.outfile}")
    path, gains, ir = write_output(samples, started, args)
    if gains is not None:
        print(gain_summary(gains, args))
    print(f"wrote {path}")
    if ir is not None:
        response, peak_index = ir
        print(ir_summary(response, peak_index, args.samplerate))
        if args.outfile:
            ir_path = ir_wav_path(args.outfile)
            write_wav_float32(ir_path, response, args.samplerate)
            wavs.append(ir_path)
            print(f"wrote {ir_path}")
    midi = None
    if capture is not None:
        events = midi_events(capture.messages, capture.start)
        edges = sweep_edges(samples, args.samplerate)
        lines, warnings = midi_report(events, edges, args)
        csv_path = midi_csv_path(path)
        write_midi_csv(csv_path, events, edges)
        for line in lines:
            print(line)
        for warning in warnings:
            print("warning: " + warning)
        print(f"wrote {csv_path}")
        midi = (capture.port, lines, warnings, csv_path)
    if args.slug is not None:
        document = document_path(args)
        write_document(document, args.name, document_section(args, started, path, peaks, gains, ir, wavs, midi))
        print(f"wrote {document}")
    print("graph left loaded" if not args.restore else "previous pedalboard restored")
    return 0


if __name__ == "__main__":
    sys.exit(main())
