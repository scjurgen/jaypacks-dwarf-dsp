#!/usr/bin/env python3
"""Device integration test of khansvoice on the Dwarf.

Needs siggen, meter and khansvoice installed (tools/jp.py test-device khansvoice deploys them) and the Mac test build for the
expected values (build-tests, target khansvoice_expected). Empties the graph and builds
  siggen/out -> khansvoice/in, khansvoice/outL -> meter/signal, khansvoice/outR -> meterR/signal,
  siggen/out -> meter/reference and meterR/reference
(and the outputs to the audio outputs unless --mute), then checks with the meters' readings (twinsplit.py,
voiceshift.py):
  - cpu: mean mod-ui CPU with the plugin at its defaults against the same graph before it was added (reported
    only),
  - exact: bypass on gives exactly the input, off does not,
  - pitch: a voice alone, hard left: the fitted sine at the shifted frequency has the input's level within 0.2 dB
    and stands 30 dB above the rest, the right output is silent,
  - silent: every voice and the dry signal off give exactly nothing,
  - levels: a 440 Hz sine at -12 dBFS against the pedal on the Mac (khansvoice_expected level), within 0.1 dB,
  - jumps: pitch, level, pan, switch of voice 1 and dry between their ends every 50 ms on a 237 Hz sine: largest sample step at most 1.3 times the largest steady one,
  - extremes: every control at its minimum and at its maximum, and silence after noise: no non-finite and no
    denormal samples,
  - addressing: knobs 1 to 3 -> pitch of voices 1 to 3, footswitch B -> bypass, confirmed by mod-ui's hw_map messages,
  - no xruns but those allowed for by devicetest.judge_xruns() (recordings, graph changes), no problem lines in the
    jack2 journal,
then leaves the board loaded with the addressing (with --restore: reloads the previous pedalboard). Raw messages
go to build-dwarf/scratch/test_khansvoice.log.

Usage:
  test_khansvoice.py [--restore] [--steps LIST] [--mute]
"""

import sys

import twinsplit
import voiceshift
from twinsplit import Bench

# (voice, semitones, input Hz, further settings): every voice alone
PITCH_CASES = [(1, -12, 440, {}), (2, -5, 440, {}), (3, 7, 440, {}), (4, 12, 440, {}), (4, -10, 440, {"economy": 1})]
SILENT = {"dry": -60, "on1": 0, "on2": 0, "on3": 0, "on4": 0}
# no voice near another or near the input: beating would make the level depend on when the window starts
LEVEL_CASES = [
    {},
    {"dry": -60},
    {"on4": 0},
    {"on3": 0, "on4": 0},
    {"pitch1": -2, "pitch4": -12, "economy": 1},
    {"delay1": 250, "delay2": 500, "wet3": -60},
    {"pitch1": 12, "pitch2": -12, "on3": 0, "on4": 0, "dry": 0},
]
JUMPS = [("pitch1", -12, 0), ("wet1", -60, 0), ("pan1", -100, 100), ("on1", 0, 1), ("dry", -60, 0)]


def make(audible):
    bench = Bench("khansvoice", ["in"], ["outL", "outR"], audible)
    steps = voiceshift.steps(bench, 4, PITCH_CASES, SILENT, LEVEL_CASES, JUMPS,
                             [("pitch1", 101), ("pitch2", 101), ("pitch3", 101)], "Khans Voice")
    return bench, steps, ("test board left loaded (knobs 1 to 3 = pitch of voices 1 to 3, footswitch B = bypass)")


if __name__ == "__main__":
    sys.exit(twinsplit.main(__doc__, make))
