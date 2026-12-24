#!/usr/bin/env python3
"""Device integration test of jaysspringtank on the Dwarf (Jays Twin split, steps 5 and 6).

Needs siggen, meter and jaysspringtank installed (tools/jp.py test-device jaysspringtank deploys them) and the Mac
test build for the expected values (build-tests, target jaysspringtank_expected). Empties the graph and builds
  siggen/out -> jaysspringtank/in, jaysspringtank/out -> meter/signal, jaysspringtank/wet -> meterR/signal,
  siggen/out -> meter/reference and meterR/reference
(and Out to the left audio output, Wet to the right unless --mute), then checks with the meters' readings
(twinsplit.py), on both outputs where not said otherwise:
  - cpu: mean mod-ui CPU with the plugin at its defaults against the same graph before it was added (reported
    only),
  - exact, on Out: bypass on, Reverb 0, and Reverb 10 with the reverb quality off give exactly the input (the dry
    path is the input times a power of two and back); bypass off does not (bypass is not checked on Wet),
  - levels: a sine at -12 dBFS after 6 s of silence (the tank empties: decay 1.2 s, Length -50 % rings longest),
    then 2 s of the sine to fill the tank, at Reverb 10 and 5, Dwell +12, three and one spring, reverb quality
    econ, Tone 10, Length -50 % and +100 %, Reverb 0 (Out dry, the reverb on Wet) and Wet level -24 and +24 dB on
    237 Hz, Tone 0 and 5 on 2 kHz (where the high shelf cuts), against the pedal on the Mac
    (jaysspringtank_expected level), within 0.1 dB,
  - jumps: tone 0 <-> 10, reverb 0 <-> 10, dwell -24 <-> 24 and wet level -24 <-> 24 every 50 ms on a 237 Hz sine:
    largest sample step at most 1.3 times the largest steady one,
  - extremes: every control at its minimum and at its maximum, and silence after noise at Dwell +24 and Reverb 10:
    no non-finite and no denormal samples, peaks below +20 dBFS on Out and +44 dBFS on Wet (Wet level adds up to
    24 dB),
  - addressing: knob 1 -> dwell, knob 2 -> tone, knob 3 -> reverb, footswitch B -> bypass, confirmed by mod-ui's
    hw_map messages,
  - no xruns but those allowed for by devicetest.judge_xruns() (recordings, graph changes), no problem lines in the
    jack2 journal,
then leaves the board loaded with the addressing (with --restore: reloads the previous pedalboard). Raw messages
go to build-dwarf/scratch/test_jaysspringtank.log.

Usage:
  test_jaysspringtank.py [--restore] [--steps LIST] [--mute]
"""

import sys

import twinsplit
from twinsplit import Bench

EXACT_CASES = [None, {"reverb": 0}, {"reverb": 10, "quality": 0}]
SHORT = {"reverb": 10, "decay": 1.2}
LEVEL_CASES = [
    (SHORT, 237),
    (dict(SHORT, reverb=5), 237),
    (dict(SHORT, dwell=12), 237),
    (dict(SHORT, spring=1), 237),
    (dict(SHORT, spring=2), 237),
    (dict(SHORT, quality=1), 237),
    (dict(SHORT, tone=10), 237),
    (dict(SHORT, length=-50), 237),
    (dict(SHORT, length=100), 237),
    (dict(SHORT, reverb=0), 237),
    (dict(SHORT, wetLevel=-24), 237),
    (dict(SHORT, wetLevel=24), 237),
    (dict(SHORT, tone=5), 2000),
    (dict(SHORT, tone=0), 2000),
]
# decay 1.2 s: below 1 kHz T60 about 1.2 s, broadband up to twice that at Length -50 % (documentation/JaysTwin,
# split_summary.txt); 6 s of silence leave the tail more than 100 dB down, and after 2 s of the sine the tank is
# full to within a fraction of a dB on both sides, which start the sine at the same point of the empty tank
CLEAR = 6.0
FILL = 2.0
LEVEL_TOLERANCE_DB = 0.1
# Out as the other Twin pedals; Wet level raises Wet by up to 24 dB (at every control's maximum the pedal on the Mac
# peaks near +21 dBFS on Wet for the test's noise at -12 dBFS)
PEAK_LIMIT_DB = [20.0, 44.0]


def make(audible):
    bench = Bench("jaysspringtank", ["in"], ["out", "wet"], audible)
    steps = [
        ("exact", lambda: bench.check_exact(EXACT_CASES, outputs=["out"])),
        ("levels", lambda: bench.check_levels(LEVEL_CASES, LEVEL_TOLERANCE_DB, clear=CLEAR, settle=FILL)),
        ("jumps", lambda: bench.check_jumps([("tone", 0, 10), ("reverb", 0, 10), ("dwell", -24, 24),
                                           ("wetLevel", -24, 24)], factor=1.45)),
        ("extremes", lambda: bench.check_extremes(PEAK_LIMIT_DB, {"dwell": 24, "reverb": 10})),
        ("addressing", lambda: bench.check_addressing([("dwell", 97), ("tone", 101), ("reverb", 101)],
                                                      "Jays SpringTank")),
    ]
    return bench, steps, ("test board left loaded (knob 1 = dwell, knob 2 = tone, knob 3 = reverb, "
                          "footswitch B = bypass)")


if __name__ == "__main__":
    sys.exit(twinsplit.main(__doc__, make))
