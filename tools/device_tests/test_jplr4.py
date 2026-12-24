#!/usr/bin/env python3
"""Device integration test of jplr4 on the Dwarf.

Needs siggen, meter and jplr4 installed (tools/jp.py test-device jplr4 deploys them) and the Mac test build for the
expected values (build-tests, target jplr4_expected). Empties the graph and builds
  siggen/out -> jplr4/in, jplr4/low -> meter/signal, jplr4/high -> meterR/signal,
  siggen/out -> meter/reference and meterR/reference
(and the outputs to the audio outputs unless --mute), then checks with the meters' readings (twinsplit.py):
  - cpu: mean mod-ui CPU with the plugin at its defaults against the same graph before it was added (reported
    only),
  - levels: sines at -12 dBFS against the pedal on the Mac (jplr4_expected level), within 0.1 dB,
  - sum: high also into the low meter (jack adds them): flat at the cutoff in both slopes, cancelled with Invert High
    and with one side late by half a period, flat again with both late,
  - off: both levels at -60 give silence,
  - jumps: every control between its ends every 50 ms on a 237 Hz sine: largest sample step at most 1.3 times the
    largest steady one,
  - extremes: every control at its minimum and at its maximum, and silence after noise: no non-finite and no
    denormal samples,
  - addressing: knobs 1 to 3 -> cutoff, low, high, footswitch B -> bypass, confirmed by mod-ui's hw_map messages,
  - no xruns but those allowed for by devicetest.judge_xruns() (recordings, graph changes), no problem lines in the
    jack2 journal,
then leaves the board loaded with the addressing (with --restore: reloads the previous pedalboard). Raw messages
go to build-dwarf/scratch/test_jplr4.log.

Usage:
  test_jplr4.py [--restore] [--steps LIST] [--mute]
"""

import sys

import twinsplit
from devicetest import SINE, modui
from twinsplit import Bench

LEVEL_TOLERANCE_DB = 0.1
# white noise at -12 dBFS, levels at +12 dB: the filters' peaks come on top of 0 dBFS
PEAK_LIMIT_DB = 6.0
SILENT_DB = -200.0
CANCELLED_DB = -40.0
LEVEL_CASES = [
    ({}, 100),
    ({}, 500),
    ({}, 2000),
    ({"slope": 0}, 100),
    ({"slope": 0}, 2000),
    ({"cutoff": 2000}, 1000),
    ({"lowLevel": 6, "highLevel": -6}, 500),
    ({"lowDelay": 7, "highDelay": 3}, 500),
]


def check_sum(bench):
    """Low and high added on the low meter. 500 Hz at the cutoff: 1 ms is half a period."""
    cases = [({}, 0.0), ({"slope": 0}, 0.0), ({"invertHigh": 1}, None), ({"lowDelay": 1}, None),
             ({"highDelay": 1}, None), ({"lowDelay": 1, "highDelay": 1}, 0.0)]
    source, sink = f"{bench.plugin}/high", f"{bench.meters[0]}/signal"
    modui.connect(source, sink)
    try:
        bench.set_window(twinsplit.LEVEL_WINDOW)
        bench.graph.set("siggen", {"waveform": SINE, "frequency": 500, "level": -12, "on": 1})
        for settings, level in cases:
            bench.set(dict(bench.defaults, **settings))
            bench.graph.reader.poll(twinsplit.SETTLE)
            bench.measure(twinsplit.LEVEL_WINDOW)
            what = f"sum at 500 Hz, {twinsplit.describe(settings)}: level - input dB"
            if level is None:
                bench.check.below(what, bench.levels_db()[0], CANCELLED_DB)
            else:
                bench.check.near(what, bench.levels_db()[0], level, LEVEL_TOLERANCE_DB)
    finally:
        modui.disconnect(source, sink)
        bench.set(bench.defaults)


def check_off(bench):
    bench.set_window(twinsplit.LEVEL_WINDOW)
    bench.graph.set("siggen", {"waveform": SINE, "frequency": 500, "level": -12, "on": 1})
    bench.set(dict(bench.defaults, lowLevel=-60, highLevel=-60))
    bench.graph.reader.poll(twinsplit.SETTLE)
    bench.measure(twinsplit.LEVEL_WINDOW)
    for meter in bench.meters:
        bench.check.below(f"levels -60: {bench.side(meter)}peak dB", bench.graph.out(meter, "peak"), SILENT_DB)
    bench.set(bench.defaults)


def make(audible):
    bench = Bench("jplr4", ["in"], ["low", "high"], audible)
    jumps = [(symbol, *bench.ranges[symbol]) for symbol in bench.ranges]
    steps = [
        ("levels", lambda: bench.check_levels(LEVEL_CASES, LEVEL_TOLERANCE_DB)),
        ("sum", lambda: check_sum(bench)),
        ("off", lambda: check_off(bench)),
        ("jumps", lambda: bench.check_jumps(jumps)),
        ("extremes", lambda: bench.check_extremes(PEAK_LIMIT_DB, {"lowLevel": 12, "highLevel": 12, "lowDelay": 50})),
        ("addressing", lambda: bench.check_addressing([("cutoff", 101), ("lowLevel", 73), ("highLevel", 73)],
                                                      "JP LR4")),
    ]
    return bench, steps, "test board left loaded (knobs 1 to 3 = cutoff, low, high, footswitch B = bypass)"


if __name__ == "__main__":
    sys.exit(twinsplit.main(__doc__, make))
