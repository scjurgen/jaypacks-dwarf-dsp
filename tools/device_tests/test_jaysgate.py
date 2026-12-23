#!/usr/bin/env python3
"""Device integration test of jaysgate on the Dwarf.

Needs siggen, meter and jaysgate installed (tools/jp.py test-device jaysgate deploys them). Empties the graph and builds
  siggen/out -> jaysgate/in, jaysgate/out -> meter/signal, siggen/out -> meter/reference
(and jaysgate/out to both audio outputs unless --mute), then checks with the meter's readings (twinsplit.py):
  - cpu: mean mod-ui CPU with the plugin at its defaults against the same graph before it was added (reported
    only),
  - exact: a gate shut by its threshold gives digital silence, bypassed it gives exactly the input,
  - threshold: sines above the threshold pass bit for bit, sines below it give digital silence, at the default and
    around -40 dBFS,
  - hysteresis: raised 5 dB above the level, an open gate stays open (it closes 6 dB lower) and a shut one stays shut,
  - release: the output recorded on the device while the threshold is raised above a steady sine: the level falls
    by 60 dB per release time and ends at exact zero,
  - extremes: every control at its minimum and at its maximum, and silence after noise: no non-finite and no
    denormal samples,
  - addressing: knobs 1 and 2 -> threshold, release, footswitch B -> bypass, confirmed by mod-ui's hw_map messages,
  - xruns unchanged while the graph processes, apart from those inside the recording, no problem lines in the jack2
    journal,
then leaves the board loaded with the addressing (with --restore: reloads the previous pedalboard). Raw messages
go to build-dwarf/scratch/test_jaysgate.log.

Usage:
  test_jaysgate.py [--restore] [--steps LIST] [--mute]
"""

import math
import subprocess
import sys

import devicetest
import rotor
import twinsplit
from devicetest import FLOOR_DB, SCRATCH, SINE, WHITE_NOISE, modui
from twinsplit import Bench

WINDOW = 1.0
# noise at -12 dBFS passes unchanged or not at all
PEAK_LIMIT_DB = 0.0
SHUT = {"threshold": -20, "release": 20}
RELEASE_MS = 1000
RECORD_SECONDS = 4
SAMPLE_RATE = 48000
REMOTE_WAV = "/tmp/jaysgate_capture.wav"
# the fit of the release takes the part between these levels under the steady one
FIT_DB = (-54.0, -6.0)
SLOPE_TOLERANCE = 1.0


def feed(bench, waveform, level, settings):
    """A new signal and new settings, then one reading."""
    bench.graph.set("siggen", {"waveform": waveform, "frequency": 237, "level": level, "on": 1})
    bench.set(dict(bench.defaults, **settings))
    bench.graph.reader.poll(twinsplit.SETTLE)
    bench.measure(WINDOW)


def passes(bench, what):
    bench.check.near(f"{what}: passes, diff peak dB (output = input)", bench.graph.out("meter", "diffPeak"), FLOOR_DB,
                     0.0)


def silent(bench, what):
    bench.check.near(f"{what}: shut, output peak dB", bench.graph.out("meter", "peak"), FLOOR_DB, 0.0)


def check_exact(bench):
    bench.set_window(WINDOW)
    feed(bench, WHITE_NOISE, -30, SHUT)
    silent(bench, "noise at -30 dBFS, threshold -20")
    bench.graph.bypass(bench.plugin, True)
    bench.graph.reader.poll(twinsplit.SETTLE)
    bench.measure(WINDOW)
    passes(bench, "the same, bypassed")
    bench.graph.bypass(bench.plugin, False)


def check_threshold(bench):
    bench.set_window(WINDOW)
    # the gate starts shut for every case: an open one would hold on through the hysteresis
    for level, threshold, open_expected in ((-64, -70, True), (-76, -70, False), (-40, -45, True), (-40, -35, False),
                                            (-85, -90, True)):
        what = f"sine at {level} dBFS, threshold {threshold}"
        feed(bench, SINE, -100, SHUT)
        feed(bench, SINE, level, {"threshold": threshold, "release": 20})
        (passes if open_expected else silent)(bench, what)


def check_hysteresis(bench):
    bench.set_window(WINDOW)
    feed(bench, SINE, -100, SHUT)
    feed(bench, SINE, -40, {"threshold": -45, "release": 20})
    passes(bench, "sine at -40 dBFS, threshold -45")
    feed(bench, SINE, -40, {"threshold": -35, "release": 20})
    passes(bench, "threshold raised to -35 while open")
    feed(bench, SINE, -40, {"threshold": -30, "release": 20})
    silent(bench, "threshold raised to -30")
    feed(bench, SINE, -40, {"threshold": -35, "release": 20})
    silent(bench, "threshold back to -35 while shut")


def record_closing(bench):
    """The plugin's output while the threshold goes above a steady sine."""
    feed(bench, SINE, -30, {"threshold": -60, "release": RELEASE_MS})
    ports = rotor.jack_ports()
    source = ports[rotor.port_named(ports, "signal")][0]
    before = devicetest.last_xruns(bench.graph.reader)
    modui.ssh(f"rm -f {REMOTE_WAV}; (nohup jack_capture --format wav -b FLOAT -d {RECORD_SECONDS} -c 1 -p '{source}' "
              f"{REMOTE_WAV} >/dev/null 2>&1 &); sleep 0.8")
    bench.set({"threshold": -20})
    bench.graph.reader.poll(RECORD_SECONDS + 0.5)
    bench.recording_xruns += devicetest.next_xruns(bench.graph.reader) - before
    SCRATCH.mkdir(parents=True, exist_ok=True)
    local = SCRATCH / "jaysgate_capture.wav"
    subprocess.run(["scp", "-O", "-q", *modui.SSH_OPTS, f"root@{modui.HOST}:{REMOTE_WAV}", str(local)], check=True,
                   capture_output=True, timeout=120)
    modui.ssh(f"rm -f {REMOTE_WAV}")
    return rotor.parse_float_wav(local.read_bytes(), 1)[0]


def check_release(bench):
    recorded = record_closing(bench)
    block = SAMPLE_RATE // 100
    levels = []
    for at in range(0, len(recorded) - block + 1, block):
        peak = max(abs(x) for x in recorded[at:at + block])
        levels.append(20.0 * math.log10(peak) + 30.0 if peak > 0.0 else FLOOR_DB)
    points = [(number * block / SAMPLE_RATE, level) for number, level in enumerate(levels)
              if FIT_DB[0] <= level <= FIT_DB[1]]
    if len(points) < 10:
        bench.check.record(False, f"release: only {len(points)} points between {FIT_DB[0]} and {FIT_DB[1]} dB")
        return
    mean_t = sum(t for t, _ in points) / len(points)
    mean_db = sum(db for _, db in points) / len(points)
    slope = (sum((t - mean_t) * (db - mean_db) for t, db in points) / sum((t - mean_t) ** 2 for t, _ in points))
    bench.check.near(f"release {RELEASE_MS} ms: fall in dB per second", slope, -60000.0 / RELEASE_MS, SLOPE_TOLERANCE)
    bench.check.near("release: steady level before closing - input dB", levels[0], 0.0, 0.05)
    bench.check.record(all(x == 0.0 for x in recorded[-block * 10:]), "release: the last 100 ms are exactly zero")
    bench.set(bench.defaults)


def make(audible):
    bench = Bench("jaysgate", ["in"], ["out"], audible)
    steps = [
        ("exact", lambda: check_exact(bench)),
        ("threshold", lambda: check_threshold(bench)),
        ("hysteresis", lambda: check_hysteresis(bench)),
        ("release", lambda: check_release(bench)),
        ("extremes", lambda: bench.check_extremes(PEAK_LIMIT_DB, {"threshold": -90, "release": 4000})),
        ("addressing", lambda: bench.check_addressing([("threshold", 71), ("release", 101)], "Jays Gate")),
    ]
    return bench, steps, "test board left loaded (knob 1 = threshold, knob 2 = release, footswitch B = bypass)"


if __name__ == "__main__":
    sys.exit(twinsplit.main(__doc__, make))
