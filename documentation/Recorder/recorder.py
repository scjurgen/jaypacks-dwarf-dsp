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
silent (the gains of the Dwarf's output and of the interface's input are set by hand).
--outfile keeps the raw recording as a 32-bit float WAV file.

The graph stays loaded afterwards so it can be looked at in the web UI; --restore reloads the
pedalboard that was loaded before. Needs siggen 0.1.1 or later on the device
(tools/jp.py deploy siggen) and the repository venv (dev-scripts/dev-venv.sh: numpy,
sounddevice).

Usage:
  .venv/bin/python3 documentation/Recorder/recorder.py [--stereo | --mono] [--samplerate HZ]
      [--fmin HZ] [--fmax HZ] [--sweeptime SECONDS] [--outfile FILE.wav] [--restore]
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
import modui  # noqa: E402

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
    print("graph left loaded" if not args.restore else "previous pedalboard restored")
    return 0


if __name__ == "__main__":
    sys.exit(main())
