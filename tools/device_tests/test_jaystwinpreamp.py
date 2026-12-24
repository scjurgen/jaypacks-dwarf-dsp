#!/usr/bin/env python3
"""Device integration test of jaystwinpreamp on the Dwarf (Jays Twin split, step 5).

Needs siggen, meter and jaystwinpreamp installed (tools/jp.py test-device jaystwinpreamp deploys them) and the Mac
test build for the expected values (build-tests, target jaystwinpreamp_expected). Empties the graph and builds
  siggen/out -> jaystwinpreamp/in, jaystwinpreamp/out -> meter/signal, siggen/out -> meter/reference
(and jaystwinpreamp/out to both audio outputs unless --mute), then checks with the meter's readings
(twinsplit.py):
  - cpu: mean mod-ui CPU with the plugin at its defaults against the same graph before it was added (reported
    only: performance is statistics, no ceiling),
  - exact: bypass on gives exactly the input, off does not,
  - transfer: band gains of white noise at -76 dBFS (where the stages are linear) for six settings against the
    pedal on the Mac with the meter's analysis (jaystwinpreamp_expected transfer), within 0.1 dB in every band
    (no cabinet here: the low bands are as coherent as the others),
  - levels: a 237 Hz sine at -12 dBFS at gain 0, 3, 5, 10 and 11, and Level -30 and +12, against the Mac
    (jaystwinpreamp_expected level), within 0.05 dB,
  - jumps: treble 0 <-> 10, gain 0 <-> 11 and level -30 <-> 12 every 50 ms: largest sample step at most 1.3 times
    the largest steady one,
  - extremes: every control at its minimum and at its maximum, and silence after noise at gain 11, bass 10: no
    non-finite and no denormal samples (the peak at the maximum is about +31 dBFS: gain 11 and Level +12),
  - addressing: knob 1 -> gain, knob 2 -> treble, knob 3 -> level, footswitch B -> bypass, confirmed by mod-ui's
    hw_map messages,
  - no xruns but those allowed for by devicetest.judge_xruns() (recordings, graph changes), no problem lines in the
    jack2 journal,
then leaves the board loaded with the addressing (with --restore: reloads the previous pedalboard). Raw messages
go to build-dwarf/scratch/test_jaystwinpreamp.log.

Usage:
  test_jaystwinpreamp.py [--restore] [--steps LIST] [--mute]
"""

import sys

import twinsplit
from twinsplit import Band, Bench

TRANSFER_SETTINGS = [
    {},
    {"bass": 10, "mid": 0, "treble": 0},
    {"bass": 0, "mid": 10, "treble": 0, "level": -6},
    {"treble": 10, "bright": 1, "gain": 2},
    {"gain": 11, "bass": 7, "mid": 2, "treble": 7},
    {"gain": 0, "bass": 0, "mid": 0, "treble": 0},
]
TRANSFER_BANDS = [Band("63 Hz to 8 kHz", range(8), 0.1, 0.999)]
LEVEL_CASES = [({"gain": gain}, 237) for gain in (0, 3, 5, 10, 11)] + [({"level": -30}, 237), ({"level": 12}, 237)]
LEVEL_TOLERANCE_DB = 0.05
# at every maximum: gain 11 (+19 dBFS peak on a chord, documentation/JaysTwin) and Level +12
PEAK_LIMIT_DB = 40.0


def make(audible):
    bench = Bench("jaystwinpreamp", ["in"], ["out"], audible)
    steps = [
        ("exact", lambda: bench.check_exact([None])),
        ("transfer", lambda: bench.check_transfer(TRANSFER_SETTINGS, TRANSFER_BANDS)),
        ("levels", lambda: bench.check_levels(LEVEL_CASES, LEVEL_TOLERANCE_DB)),
        ("jumps", lambda: bench.check_jumps([("treble", 0, 10), ("gain", 0, 11), ("level", -30, 12)])),
        ("extremes", lambda: bench.check_extremes(PEAK_LIMIT_DB, {"gain": 11, "bass": 10})),
        ("addressing", lambda: bench.check_addressing([("gain", 111), ("treble", 101), ("level", 85)],
                                                      "Jays TwinPreamp")),
    ]
    return bench, steps, ("test board left loaded (knob 1 = gain, knob 2 = treble, knob 3 = level, "
                          "footswitch B = bypass)")


if __name__ == "__main__":
    sys.exit(twinsplit.main(__doc__, make))
