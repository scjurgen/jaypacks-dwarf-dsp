#!/usr/bin/env python3
"""Device integration test of jaysbasement on the Dwarf.

Needs siggen, meter and jaysbasement installed (tools/jp.py test-device jaysbasement deploys them) and the Mac test build for the
expected values (build-tests, target jaysbasement_expected). Empties the graph and builds
  siggen/out -> jaysbasement/in, jaysbasement/outL -> meter/signal, jaysbasement/outR -> meterR/signal,
  siggen/out -> meter/reference and meterR/reference
(and the outputs to the audio outputs unless --mute), then checks with the meters' readings (twinsplit.py,
voiceshift.py):
  - cpu: mean mod-ui CPU with the plugin at its defaults against the same graph before it was added (reported
    only),
  - exact: bypass on gives exactly the input, off does not,
  - pitch: a voice alone, hard left: the fitted sine at the shifted frequency has the input's level within 0.2 dB
    and stands 30 dB above the rest, the right output is silent,
  - silent: every voice and the dry signal off give exactly nothing,
  - levels: a 440 Hz sine at -12 dBFS against the pedal on the Mac (jaysbasement_expected level), within 0.1 dB,
  - jumps: pitch, wet, pan and dry between their ends every 50 ms on a 237 Hz sine: largest sample step at most 1.3 times the largest steady one,
  - extremes: every control at its minimum and at its maximum, and silence after noise: no non-finite and no
    denormal samples,
  - addressing: knob 1 -> pitch, knob 2 -> delay, knob 3 -> wet, footswitch B -> bypass, confirmed by mod-ui's hw_map messages,
  - no xruns but those allowed for by devicetest.judge_xruns() (recordings, graph changes), no problem lines in the
    jack2 journal,
then leaves the board loaded with the addressing (with --restore: reloads the previous pedalboard). Raw messages
go to build-dwarf/scratch/test_jaysbasement.log.

Usage:
  test_jaysbasement.py [--restore] [--steps LIST] [--mute]
"""

import sys

import twinsplit
import voiceshift
from twinsplit import Bench

# (voice, semitones, input Hz, further settings)
PITCH_CASES = [(1, st, 440, {}) for st in (-12, -7, -5, -0.1, 7, 12)] + [(1, -12, 440, {"economy": 1})]
SILENT = {"dry": -60, "wet1": -60}
LEVEL_CASES = [
    {},
    {"dry": 0},
    {"pitch1": -7, "dry": 0, "pan1": 50},
    {"pitch1": -5, "wet1": -6, "delay1": 250},
    {"pitch1": 7, "economy": 1},
]
JUMPS = [("pitch1", -12, 0), ("wet1", -60, 0), ("pan1", -100, 100), ("dry", -60, 0)]


def make(audible):
    bench = Bench("jaysbasement", ["in"], ["outL", "outR"], audible)
    steps = voiceshift.steps(bench, 1, PITCH_CASES, SILENT, LEVEL_CASES, JUMPS,
                             [("pitch1", 101), ("delay1", 101), ("wet1", 73)], "Jays Basement")
    return bench, steps, "test board left loaded (knob 1 = pitch, knob 2 = delay, knob 3 = wet, footswitch B = bypass)"


if __name__ == "__main__":
    sys.exit(twinsplit.main(__doc__, make))
