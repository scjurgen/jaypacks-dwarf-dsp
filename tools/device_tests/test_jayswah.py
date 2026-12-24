#!/usr/bin/env python3
"""Device integration test of jayswah on the Dwarf.

Needs siggen, meter, lab and jayswah installed (tools/jp.py test-device jayswah deploys them). Empties the graph; siggen feeds the input, the meter reads Out against
siggen, and Out goes to the audio outputs unless --mute. The CV comes from a lab (its Voltages script). Then:
  - cpu: mean mod-ui CPU with the plugin against the same graph before it was added (reported only),
  - exact: bypass passes the input bit for bit,
  - render: input, CV and output recorded on the device with jack_capture; the pedal on the Mac (jayswah_expected)
    makes the same from the recorded input and CV, for every filter type, several tapers, three CV voltages and
    Control Sweep,
  - cc: Sweep assigned to a MIDI controller by MIDI learn, controller values 0, 64 and 127 played into the Dwarf's
    MIDI input: the port takes them, and the output is the Mac's at that Sweep,
  - jumps: knobs and settings jumping every 50 ms, no click,
  - extremes: every control at its minimum and at its maximum: finite, no denormals,
  - addressing: knobs 1 to 3 -> start, stop, resonance, footswitch B -> bypass, confirmed by mod-ui's hw_map,
  - no xruns but those allowed for by devicetest.judge_xruns() (recordings, graph changes), no problem lines in the
    jack2 journal,
then leaves the board loaded with the addressing (with --restore: reloads the previous pedalboard).

Usage:
  test_jayswah.py [--restore] [--steps LIST] [--mute]
"""

import sys
import time

import twinsplit
from cvbench import CvBench
from devicetest import SINE, WHITE_NOISE, modui

PEAK_LIMIT_DB = 30.0
# the filter's float smoothers stop a hair short of their targets, from whichever side they came, and the Mac's pedal
# starts on them: up to -65 dB of difference at low cutoffs (the same on the Mac between a pedal that started at a
# setting and one that moved there)
RESIDUAL_DB = -55.0
# (CV in volts, settings): below, inside and above the sweep of the defaults (3 to 7 V)
RENDER_CASES = [
    (5, {}),
    (2, {}),
    (8, {}),
    (5, {"type": 0, "taper": 0, "resonance": 40}),
    (5, {"type": 1, "taper": 2, "start": 200, "stop": 4000}),
    (5, {"type": 3, "taper": 3, "resonance": 90, "level": -6}),
    (5, {"type": 4, "taper": 4, "resonance": 95, "start": 3000, "stop": 150}),
]
SWEEP_CASES = [{"source": 1, "sweep": 64}, {"source": 1, "sweep": 127, "taper": 6, "type": 0}]
CC = 11
# the wah has no memory beyond its 20 ms smoothers and its filter: shorter recordings and waits than the bench's
RECORD_SECONDS = 1.5
SKIP = 24000
RECORD_SETTLE = 0.5
JUMP_SETTLE = 0.5


def check_render(bench):
    bench.graph.set("siggen", {"waveform": WHITE_NOISE, "level": -18, "on": 1})
    for volts, settings in RENDER_CASES:
        bench.drive(volts)
        bench.set(dict(bench.defaults, **settings))
        bench.compare(f"CV {volts} V, {twinsplit.describe(settings)}", settings, RESIDUAL_DB)
    # the CV moving through the sweep
    bench.move_cv(True)
    bench.set(bench.defaults)
    bench.compare("CV ramp", {}, RESIDUAL_DB)
    bench.move_cv(False)
    for settings in SWEEP_CASES:
        bench.set(dict(bench.defaults, **settings))
        bench.compare(twinsplit.describe(settings), settings, RESIDUAL_DB)
    bench.set(bench.defaults)


def reported(bench, symbol, since):
    """The last value mod-ui sent for a control since a time, None if none."""
    values = [message.split()[-1] for stamp, message in bench.graph.reader.log
              if stamp >= since and message.startswith(f"param_set /graph/{bench.plugin} {symbol} ")]
    return float(values[-1]) if values else None


def check_cc(bench):
    bench.graph.set("siggen", {"waveform": WHITE_NOISE, "level": -18, "on": 1})
    bench.set(dict(bench.defaults, source=1))
    path = f"/graph/{bench.plugin}/sweep"
    modui.address(path, "/midi-learn", "Sweep", 0.0, 127.0, 0.0, 128)
    try:
        bench.graph.reader.poll(1.0)
        since = time.monotonic()
        modui.midi_send([(0, [0xB0, CC, 1])])
        bench.graph.reader.poll(1.0)
        learned = any(message.startswith(f"midi_map {path.rsplit('/', 1)[0]} sweep 0 {CC} ")
                      for stamp, message in bench.graph.reader.log if stamp >= since)
        bench.check.record(learned, f"MIDI learn: CC {CC} on channel 1 -> Sweep")
        for value in (0, 64, 127):
            since = time.monotonic()
            modui.midi_send([(0, [0xB0, CC, value])])
            bench.graph.reader.poll(1.0)
            bench.check.near(f"CC {CC} value {value}: the Sweep port", reported(bench, "sweep", since), value, 0.0)
            bench.compare(f"CC {CC} value {value}", {"source": 1, "sweep": value}, RESIDUAL_DB)
    finally:
        modui.address(path, "null", "Sweep", 0.0, 127.0, 0.0, 128)
        bench.set(bench.defaults)


def check_jumps(bench):
    bench.drive(5)
    bench.graph.reader.poll(2.0)
    # stop: a range whose resonance does not cross the 237 Hz of the test tone, else the output grows louder than at
    # any of the steady settings it is compared with
    bench.check_jumps([("start", 50, 8000), ("stop", 1000, 8000), ("resonance", 0, 100), ("level", -24, 24),
                       ("type", 0, 4), ("taper", 0, 6), ("source", 0, 1), ("cvStart", 0, 4)])
    bench.defaults["source"] = 1
    try:
        bench.check_jumps([("sweep", 0, 127)])
    finally:
        bench.defaults["source"] = 0
        bench.set(bench.defaults)


def make(audible):
    bench = CvBench("jayswah", ["in"], ["out"], "cvCutoff", audible)
    bench.record_seconds, bench.skip, bench.record_settle = RECORD_SECONDS, SKIP, RECORD_SETTLE
    bench.jump_settle = JUMP_SETTLE
    added = []

    def with_source(step):
        def run():
            if not added:
                bench.add_source()
                added.append(True)
            step()
        return run

    steps = [
        ("exact", with_source(lambda: bench.check_exact([None]))),
        ("render", with_source(lambda: check_render(bench))),
        ("cc", with_source(lambda: check_cc(bench))),
        ("jumps", with_source(lambda: check_jumps(bench))),
        ("extremes", with_source(lambda: bench.check_extremes(PEAK_LIMIT_DB, {"resonance": 100, "level": 12}))),
        ("addressing", with_source(lambda: bench.check_addressing([("start", 101), ("stop", 101), ("resonance", 101)],
                                                                  "Jays Wah"))),
    ]
    return bench, steps, "test board left loaded (knobs 1 to 3 = start, stop, resonance, footswitch B = bypass)"


if __name__ == "__main__":
    sys.exit(twinsplit.main(__doc__, make))
