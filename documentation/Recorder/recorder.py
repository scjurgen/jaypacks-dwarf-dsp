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
generated/<YYYY-MM-DD-HH-MM-SS>.csv or .png, named by the start of the recording:
  csv          frequency_hz, level_db (0 dB at 1 kHz; _l and _r for stereo) and the columns
               of --distortionmode: h2_db .. hN_db (harmonic n of a fundamental at the row's
               frequency relative to the fundamental, empty where n f > fmax) or snr_db
  level        the level over frequency, with a second panel for --distortionmode
  spectrogram  the raw recording over time and frequency
--outfile keeps the raw recording as a 32-bit float WAV file.

The graph stays loaded afterwards so it can be looked at in the web UI; --restore reloads the
pedalboard that was loaded before. Needs siggen 0.1.1 or later on the device
(tools/jp.py deploy siggen) and the repository venv (dev-scripts/dev-venv.sh: numpy,
sounddevice).

Usage:
  .venv/bin/python3 documentation/Recorder/recorder.py [--stereo | --mono] [--samplerate HZ]
      [--fmin HZ] [--fmax HZ] [--sweeptime SECONDS] [--format csv|level|spectrogram]
      [--distortionmode SNR|harmonics-N] [--outfile FILE.wav] [--restore]
"""

import argparse
import datetime
import json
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

SIGGEN_URI = "https://github.com/scjurgen/jaypacks-dwarf-dsp/plugins/siggen"
INSTANCE = "recsig"
# siggen's menus (plugins/siggen/siggen.json)
LOG_SWEEP = 6
ONE_SHOT = 1
# siggen's port ranges
FREQUENCY_RANGE = (1.0, 20000.0)
SWEEP_TIME_RANGE = (0.1, 60.0)

LEVEL_DB = -12.0
PREROLL_S = 0.5
TAIL_S = 1.5
# time for mod-ui to apply the settings before the recording starts
SETTLE_S = 0.3
INPUT_DEVICE = "UMC202HD"
CLIP_WARNING_DB = -1.0
SILENT_DB = -60.0
GENERATED = Path(__file__).resolve().parent / "generated"
FORMATS = ("csv", "level", "spectrogram")
# figures as in documentation/ (about 900 pixels per column at 150 dpi)
DPI = 150
PANEL_SIZE = (6.0, 3.0)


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
    parser.add_argument("--format", choices=FORMATS, default="csv", help="output (default csv)")
    parser.add_argument("--distortionmode", help="SNR or harmonics-N (N 2 to 9): columns added to the csv "
                        "and a panel to the level plot")
    parser.add_argument("--outfile", type=Path, help="write the raw recording to this WAV file (32-bit float)")
    parser.add_argument("--restore", action="store_true", help="reload the previous pedalboard afterwards")
    args = parser.parse_args(argv)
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


def check_siggen():
    """siggen must be installed with the sweepMode port (0.1.1 or later)."""
    if not modui.plugin_installed(SIGGEN_URI):
        raise SystemExit("siggen is not installed on the device: tools/jp.py deploy siggen")
    info = json.loads(modui.http_get("/effect/get?" + urllib.parse.urlencode({"uri": SIGGEN_URI})))
    symbols = [port["symbol"] for port in info["ports"]["control"]["input"]]
    if "sweepMode" not in symbols:
        raise SystemExit(f"siggen {info.get('version', '?')} on the device has no sweepMode: "
                         "tools/jp.py build-dwarf siggen && tools/jp.py deploy siggen")


def setup_graph(ws, args):
    """Empty graph, siggen to both outputs, a one-shot sweep, switched off."""
    modui.reset()
    modui.add_plugin(INSTANCE, SIGGEN_URI, x=300, y=200)
    modui.connect(f"{INSTANCE}/out", "playback_1")
    modui.connect(f"{INSTANCE}/out", "playback_2")
    settings = {"on": 0, "waveform": LOG_SWEEP, "frequency": args.fmin, "sweepEnd": args.fmax,
                "sweepTime": args.sweeptime, "sweepMode": ONE_SHOT, "level": LEVEL_DB}
    for symbol, value in settings.items():
        ws.param_set(INSTANCE, symbol, value)
    ws.drain(SETTLE_S)


def record(ws, args):
    """Record pre-roll, sweep and tail; siggen is switched on after the pre-roll. Returns the
    samples (frames x channels, float32) and the local start time."""
    import sounddevice as sd
    device = find_input_device(sd, INPUT_DEVICE)
    frames = int(round((PREROLL_S + args.sweeptime + TAIL_S) * args.samplerate))
    started = datetime.datetime.now()
    samples = sd.rec(frames, samplerate=args.samplerate, channels=args.channels, dtype="float32", device=device)
    time.sleep(PREROLL_S)
    ws.param_set(INSTANCE, "on", 1)
    sd.wait()
    ws.param_set(INSTANCE, "on", 0)
    return samples, started


def output_path(started, extension, folder=GENERATED):
    """generated/<YYYY-MM-DD-HH-MM-SS>.<extension>, the folder created when missing."""
    folder.mkdir(parents=True, exist_ok=True)
    return folder / f"{started:%Y-%m-%d-%H-%M-%S}.{extension}"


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
    """The raw recording: power over time and log frequency (Hann 4096, hop 512), dBFS."""
    import matplotlib
    matplotlib.use("Agg")
    import matplotlib.pyplot as plt
    data = np.asarray(samples, dtype=np.float64)
    if data.ndim == 1:
        data = data[:, np.newaxis]
    size, hop = 4096, 512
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


def write_output(samples, started, args, folder=GENERATED):
    """Analyse (csv, level) or plot (spectrogram) and write generated/<start>.<ext>; returns the
    path and the gains at the reference per channel (None for the spectrogram)."""
    if args.format == "spectrogram":
        path = output_path(started, "png", folder)
        plot_spectrogram(path, samples, args)
        return path, None
    amplitude = 10.0 ** (LEVEL_DB / 20.0)
    points, columns, gains = sweep_analysis.analyse(samples, args.fmin, args.fmax, args.sweeptime,
                                                    args.samplerate, amplitude, args.harmonics, args.snr)
    if args.format == "csv":
        path = output_path(started, "csv", folder)
        sweep_analysis.write_csv(path, points, columns)
    else:
        path = output_path(started, "png", folder)
        plot_level(path, points, columns, gains, args)
    return path, gains


def main(argv=None):
    args = parse_args(argv)
    check_siggen()
    with modui.preserved_pedalboard(args.restore):
        ws = modui.WebSocket()
        try:
            setup_graph(ws, args)
            samples, started = record(ws, args)
        finally:
            ws.close()
    channels = "stereo" if args.channels == 2 else "mono"
    print(f"recorded {started:%Y-%m-%d %H:%M:%S}: {len(samples)} frames, {channels}, {args.samplerate} Hz, "
          f"sweep {args.fmin:g} to {args.fmax:g} Hz in {args.sweeptime:g} s at {LEVEL_DB:g} dBFS")
    peaks = peak_db(samples)
    print("peak per input: " + ", ".join(f"{peak:.1f} dBFS" for peak in peaks))
    for warning in level_warnings(peaks):
        print("warning: " + warning)
    if args.outfile:
        write_wav_float32(args.outfile, samples, args.samplerate)
        print(f"wrote {args.outfile}")
    path, gains = write_output(samples, started, args)
    if gains is not None:
        reference = sweep_analysis.reference_frequency(args.fmin, args.fmax)
        print(f"gain at {reference:g} Hz: " + ", ".join(f"{gain:+.2f} dB" for gain in gains))
    print(f"wrote {path}")
    print("graph left loaded" if not args.restore else "previous pedalboard restored")
    return 0


if __name__ == "__main__":
    sys.exit(main())
