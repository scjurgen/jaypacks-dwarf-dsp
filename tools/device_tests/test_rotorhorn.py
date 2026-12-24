#!/usr/bin/env python3
"""Device integration test of rotorhorn on the Dwarf.

Needs siggen, meter, rotormotor and rotorhorn installed (tools/jp.py test-device rotorhorn deploys them) and the Mac
test build for the expected values (build-tests, target rotor_expected). Empties the graph and builds
  siggen/out -> rotorhorn/in, rotorhorn/outL -> meter/signal, rotorhorn/outR -> meterR/signal
(and the outputs to the audio outputs unless --mute), then:
  - cpu: mean mod-ui CPU with the plugin at its defaults against the same graph before it was added (reported
    only),
  - render: rotormotor at fast on the Phase input; input, CV and outputs recorded with jack_capture and the outputs
    rebuilt by the pedal on the Mac from the recorded input and CV: difference below -80 dB, so the CV also arrives
    in the same cycle,
  - unplugged: the same without a CV cable (the rotor at the front); the render cases include the angle filter and
    the reflections,
  - off: Level -60 gives silence,
  - jumps: every control between its ends every 50 ms on a 237 Hz sine: largest sample step at most 1.3 times the
    largest steady one,
  - extremes: every control at its minimum and at its maximum, and silence after noise: no non-finite and no
    denormal samples,
  - addressing: knobs 1 to 3, footswitch B -> bypass, confirmed by mod-ui's hw_map messages,
  - no xruns but those allowed for by devicetest.judge_xruns() (recordings, graph changes), no problem lines in the
    jack2 journal,
then leaves the board loaded with the addressing (with --restore: reloads the previous pedalboard).

Usage:
  test_rotorhorn.py [--restore] [--steps LIST] [--mute]
"""

import sys

import rotor
import twinsplit

CASES = [
    {},
    {"radius": 0.3, "depth": 1, "micAngle": 180, "crosstalk": 0},
    {"radius": 0.05, "micAngle": 0, "crosstalk": 1, "level": -6},
    {"angleFilter": 1},
    {"reflections": 1},
    {"radius": 0.3, "depth": 1, "angleFilter": 0.5, "reflections": 1, "crosstalk": 0},
]
LOUD = {"level": 12, "depth": 1, "crosstalk": 1, "angleFilter": 1, "reflections": 1}
KNOBS = [("radius", 26), ("depth", 101), ("micAngle", 181)]


def make(audible):
    return rotor.make("rotorhorn", "horn", "JP Rotor Horn", CASES, KNOBS, LOUD, audible)


if __name__ == "__main__":
    sys.exit(twinsplit.main(__doc__, make))
