#!/usr/bin/env python3
"""Device integration test of jayschorus on the Dwarf.

Needs siggen, meter and jayschorus installed (tools/jp.py test-device jayschorus deploys them) and the Mac test build
for the expected values (build-tests, target jayschorus_expected). Empties the graph and builds
  siggen/out -> jayschorus/inL and inR, jayschorus/outL -> meter/signal, jayschorus/outR -> meterR/signal,
  siggen/out -> meter/reference and meterR/reference
(and the outputs to the audio outputs unless --mute), then checks with the meters' readings (twinsplit.py):
  - cpu: mean mod-ui CPU with the plugin at its defaults against the same graph before it was added (reported
    only),
  - exact: Depth 0, and bypass on, give exactly the input on both sides; bypass off does not,
  - levels: sines at -12 dBFS at Speed 10 (the window holds whole periods of the LFO, so its phase does not matter)
    against the pedal on the Mac (jayschorus_expected level), within 0.1 dB,
  - mono: with the right input unplugged, Input Stereo gives the Mac's levels for a silent right input and Input Mono
    those for the same signal on both,
  - jumps: speed, depth and input between their ends every 50 ms on a 237 Hz sine: largest sample step at most 1.3
    times the largest steady one,
  - extremes: every control at its minimum and at its maximum, and silence after noise: no non-finite and no
    denormal samples,
  - addressing: knobs 1 to 3 -> speed, depth, input, footswitch B -> bypass, confirmed by mod-ui's hw_map messages,
  - no xruns but those allowed for by devicetest.judge_xruns() (recordings, graph changes), no problem lines in the
    jack2 journal,
then leaves the board loaded with the addressing (with --restore: reloads the previous pedalboard). Raw messages
go to build-dwarf/scratch/test_jayschorus.log.

Usage:
  test_jayschorus.py [--restore] [--steps LIST] [--mute]
"""

import sys

import twinsplit
from devicetest import SINE, modui
from twinsplit import Bench

LEVEL_TOLERANCE_DB = 0.1
# noise at -12 dBFS; the dry signal and both delayed ones add up to 9 dB more
PEAK_LIMIT_DB = 6.0
# speed 10 is 4 Hz: the level window holds 8 periods
FAST = {"speed": 10}
LEVEL_CASES = [
    ({"speed": 10}, 237),
    ({"speed": 10, "depth": 10}, 237),
    ({"speed": 10, "depth": 1}, 237),
    ({"speed": 10}, 1000),
    ({"speed": 10}, 5000),
]


def check_mono(bench):
    """The right input unplugged: the Input switch decides what the right side gets."""
    bench.set_window(twinsplit.LEVEL_WINDOW)
    modui.disconnect("siggen/out", f"{bench.plugin}/inR")
    try:
        for value, options, name in ((0, ["--left-only"], "Stereo"), (1, [], "Mono")):
            settings = dict(FAST, input=value)
            mac = bench.expected("level", twinsplit.SETTLE, twinsplit.LEVEL_WINDOW, 237, -12,
                                 settings=dict(FAST, input=0) if value == 1 else settings, options=options)["levelDb"]
            bench.graph.set("siggen", {"waveform": SINE, "frequency": 237, "level": -12, "on": 1})
            bench.set(dict(bench.defaults, **settings))
            bench.graph.reader.poll(twinsplit.SETTLE)
            bench.measure(twinsplit.LEVEL_WINDOW)
            for output, (meter, level) in enumerate(zip(bench.meters, bench.levels_db())):
                bench.check.near(f"right input unplugged, {name}: {bench.side(meter)}level of a 237 Hz sine - input "
                                 f"dB (Mac {mac[output]:.3f})", level, mac[output], LEVEL_TOLERANCE_DB)
    finally:
        modui.connect("siggen/out", f"{bench.plugin}/inR")
        bench.set(bench.defaults)


def make(audible):
    bench = Bench("jayschorus", ["inL", "inR"], ["outL", "outR"], audible)
    steps = [
        ("exact", lambda: bench.check_exact([{"depth": 0}, None])),
        ("levels", lambda: bench.check_levels(LEVEL_CASES, LEVEL_TOLERANCE_DB)),
        ("mono", lambda: check_mono(bench)),
        ("jumps", lambda: bench.check_jumps([("speed", 0, 10), ("depth", 0, 10), ("input", 0, 1)])),
        ("extremes", lambda: bench.check_extremes(PEAK_LIMIT_DB, {"depth": 10, "speed": 10})),
        ("addressing", lambda: bench.check_addressing([("speed", 101), ("depth", 101), ("input", 2)],
                                                      "Jays Chorus")),
    ]
    return bench, steps, ("test board left loaded (knobs 1 to 3 = speed, depth, input, footswitch B = bypass)")


if __name__ == "__main__":
    sys.exit(twinsplit.main(__doc__, make))
