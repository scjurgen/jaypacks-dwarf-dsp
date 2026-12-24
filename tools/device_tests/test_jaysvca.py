#!/usr/bin/env python3
"""Device integration test of jaysvca on the Dwarf.

Needs siggen, meter, lab and jaysvca installed (tools/jp.py test-device jaysvca deploys them). Empties the graph; siggen feeds both inputs, the meters read the outputs
against siggen, and the outputs go to the audio outputs unless --mute. The CV comes from a lab (its Voltages script: a
steady voltage, or a ramp). Then:
  - cpu: mean mod-ui CPU with the plugin against the same graph before it was added (reported only),
  - exact: bypass, and the defaults with no CV cable, pass the input bit for bit,
  - render: inputs, CV and outputs recorded on the device with jack_capture; the pedal on the Mac (jaysvca_expected)
    makes the same from the recorded inputs and CV, with several settings,
  - duck: the level of the output against the CV voltage: with the defaults -3 dB per volt,
  - jumps: knobs and settings jumping every 50 ms, no click,
  - extremes: every control at its minimum and at its maximum: finite, no denormals,
  - addressing: knobs 1 to 3 -> start, mid, end, footswitch B -> bypass, confirmed by mod-ui's hw_map,
  - no xruns but those allowed for by devicetest.judge_xruns() (recordings, graph changes), no problem lines in the
    jack2 journal,
then leaves the board loaded with the addressing (with --restore: reloads the previous pedalboard).

Usage:
  test_jaysvca.py [--restore] [--steps LIST] [--mute]
"""

import math
import sys

import twinsplit
from cvbench import CvBench
from devicetest import FLOOR_DB, SINE, URI_BASE, WHITE_NOISE, modui

PEAK_LIMIT_DB = 13.0
# the gain has no memory beyond its smoother: shorter recordings and waits than the bench's
RECORD_SECONDS = 1.5
SKIP = 24000
RECORD_SETTLE = 0.5
JUMP_SETTLE = 0.5
# a second siggen, the other input of the render step
SECOND = "second"
# the gain has no memory beyond its smoother: device and Mac agree to the rounding
RESIDUAL_DB = -100.0
RENDER_CASES = [
    {},
    {"start": 6, "mid": -3, "end": -48, "smooth": 30},
    {"start": -60, "mid": -15, "end": 0, "cvStart": 2, "cvEnd": 8},
    {"mid": 0, "cvStart": 10, "cvEnd": 0},
]


def check_exact(bench):
    window = 1.0
    bench.disconnect_cv()
    bench.graph.set("siggen", {"waveform": WHITE_NOISE, "level": -12, "on": 1})
    bench.set_window(window)
    for what, bypassed in (("bypass on", True), ("no CV cable, defaults", False)):
        bench.graph.bypass(bench.plugin, bypassed)
        bench.graph.reader.poll(twinsplit.SETTLE)
        bench.measure(window)
        for meter in bench.meters:
            bench.check.near(f"{what}: {bench.side(meter)}diff peak dB (output = input)",
                             bench.graph.out(meter, "diffPeak"), FLOOR_DB, 0.0)
    bench.connect_cv()


def check_render(bench):
    # the two channels get different signals, the CV is a ramp: it moves all the time
    modui.add_plugin(SECOND, URI_BASE + "siggen", x=50, y=700)
    bench.graph.set(SECOND, {"waveform": WHITE_NOISE, "level": -12, "on": 1})
    modui.disconnect("siggen/out", "jaysvca/inR")
    modui.connect(f"{SECOND}/out", "jaysvca/inR")
    bench.move_cv(True)
    bench.graph.set("siggen", {"waveform": SINE, "frequency": 237, "level": -12, "on": 1})
    for settings in RENDER_CASES:
        bench.set(dict(bench.defaults, **settings))
        bench.compare(twinsplit.describe(settings), settings, RESIDUAL_DB)
    modui.remove_plugin(SECOND)
    modui.connect("siggen/out", "jaysvca/inR")
    bench.move_cv(False)
    bench.set(bench.defaults)


def check_duck(bench):
    bench.graph.set("siggen", {"waveform": SINE, "frequency": 1000, "level": -12, "on": 1})
    bench.set(bench.defaults)
    bench.set_window(twinsplit.LEVEL_WINDOW)
    for wanted in (0, 2, 5, 8):
        bench.drive(wanted)
        bench.graph.reader.poll(2.0)
        fed, _ = bench.capture()
        volts = math.fsum(fed[-1]) / len(fed[-1])
        bench.measure(twinsplit.LEVEL_WINDOW)
        for output, change in zip(bench.outputs, bench.levels_db()):
            bench.check.near(f"CV {volts:.3f} V: {output} level - input dB", change, -3.0 * volts,
                             0.3)


def check_jumps(bench):
    bench.drive(7)
    bench.graph.reader.poll(2.0)
    bench.check_jumps([("start", -60, 12), ("mid", -60, 12), ("end", -60, 12), ("smooth", 1, 2000),
                       ("cvStart", 0, 4), ("cvEnd", 6, 10)])


def make(audible):
    bench = CvBench("jaysvca", ["inL", "inR"], ["outL", "outR"], "cv", audible)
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
        ("exact", with_source(lambda: check_exact(bench))),
        ("render", with_source(lambda: check_render(bench))),
        ("duck", with_source(lambda: check_duck(bench))),
        ("jumps", with_source(lambda: check_jumps(bench))),
        ("extremes", with_source(lambda: bench.check_extremes(PEAK_LIMIT_DB, {"start": 12, "smooth": 2000}))),
        ("addressing", with_source(lambda: bench.check_addressing([("start", 73), ("mid", 73), ("end", 73)],
                                                                  "Jays VCA"))),
    ]
    return bench, steps, "test board left loaded (knobs 1 to 3 = start, mid, end, footswitch B = bypass)"


if __name__ == "__main__":
    sys.exit(twinsplit.main(__doc__, make))
