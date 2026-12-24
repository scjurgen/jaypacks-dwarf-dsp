#!/usr/bin/env python3
"""Device integration test of rotormotor on the Dwarf.

Needs siggen, meter and rotormotor installed (tools/jp.py test-device rotormotor deploys them). Empties the graph and
adds the motor; its two CV outputs are recorded on the device with jack_capture:
  - cpu: mean mod-ui CPU with the plugin against the same graph before it was added (reported only),
  - speeds: stop holds the angle; slow and fast turn at the knobs' rates within 0.5 %, between 0 and 10 V,
  - ramp: from slow to fast: never backwards, never faster than fast, no jump; again with Ramp Curve 1 (step curve),
  - aligned: Stop Mode aligned rests each rotor at its stop angle,
  - extremes: every control at its minimum and at its maximum: finite, between 0 and 10 V,
  - addressing: knobs 1 to 3 -> speed, horn fast, drum fast, footswitch B -> bypass, confirmed by mod-ui's hw_map,
  - no xruns but those allowed for by devicetest.judge_xruns() (recordings, graph changes), no problem lines in the
    jack2 journal,
then leaves the board loaded with the addressing (with --restore: reloads the previous pedalboard).

Usage:
  test_rotormotor.py [--restore] [--steps LIST] [--mute]
"""

import math
import sys

import rotor
import twinsplit

# the drum takes accel 6 s / brake 7 s over its full range
RAMP_SECONDS = 9.0
RATE_TOLERANCE = 0.005
ROTORS = (("hornPhase", "horn"), ("drumPhase", "drum"))


def record(bench, seconds=rotor.RECORD_SECONDS):
    ports = rotor.jack_ports()
    return rotor.record([rotor.port_named(ports, symbol) for symbol, _ in ROTORS], seconds)


def check_range(bench, what, channels):
    for (_, name), cv in zip(ROTORS, channels):
        ok = all(math.isfinite(v) and 0.0 <= v <= rotor.VOLTS_PER_TURN for v in cv)
        bench.check.record(ok, f"{what}: {name} CV {min(cv):.4f} .. {max(cv):.4f} V (expected within 0 .. 10)")


def check_speeds(bench):
    values = bench.defaults
    for speed, keys in ((1, ("hornSlow", "drumSlow")), (2, ("hornFast", "drumFast")), (0, (None, None))):
        bench.set(dict(values, speed=speed))
        bench.graph.reader.poll(RAMP_SECONDS)
        channels = record(bench, 4)
        check_range(bench, f"speed {speed}", channels)
        for (_, name), key, cv in zip(ROTORS, keys, channels):
            mean, lowest, highest = rotor.rotor_hz(cv)
            expected = 0.0 if key is None else values[key]
            bench.check.near(f"speed {speed}: {name} Hz", round(mean, 5), expected, expected * RATE_TOLERANCE)
    bench.set(values)


def check_ramp(bench, curve=0):
    bench.set(dict(bench.defaults, speed=1, rampCurve=curve))
    bench.graph.reader.poll(RAMP_SECONDS)
    ports = rotor.jack_ports()
    bench.set({"speed": 2})
    channels = rotor.record([rotor.port_named(ports, symbol) for symbol, _ in ROTORS], 10)
    for (_, name), key, cv in zip(ROTORS, ("hornFast", "drumFast"), channels):
        _, lowest, highest = rotor.rotor_hz(cv)
        final = rotor.rotor_hz(cv[-48000:])[0]
        # a float CV near 10 V resolves about 1e-6 V: 0.005 Hz per sample
        what = f"ramp, curve {curve}: {name}"
        bench.check.above(f"{what} lowest Hz (not backwards)", lowest, -0.01)
        bench.check.below(f"{what} highest Hz (no jump)", highest, bench.defaults[key] + 0.01)
        bench.check.near(f"{what} final Hz", round(final, 5), bench.defaults[key],
                         bench.defaults[key] * RATE_TOLERANCE)
    bench.set(bench.defaults)


def check_aligned(bench):
    bench.set(dict(bench.defaults, speed=2))
    bench.graph.reader.poll(RAMP_SECONDS)
    bench.set({"stopMode": 1, "hornStopAngle": 90, "drumStopAngle": 180})
    bench.set({"speed": 0})
    bench.graph.reader.poll(2 * RAMP_SECONDS)
    for (_, name), volts, cv in zip(ROTORS, (2.5, 5.0), record(bench, 1)):
        bench.check.near(f"aligned stop: {name} lowest V", round(min(cv), 4), volts, 0.001)
        bench.check.near(f"aligned stop: {name} highest V", round(max(cv), 4), volts, 0.001)
    bench.set(bench.defaults)


def check_extremes(bench):
    for side, pick in (("minimum", 0), ("maximum", 1)):
        bench.set({symbol: limits[pick] for symbol, limits in bench.ranges.items()})
        bench.graph.reader.poll(2.0)
        check_range(bench, f"every control at its {side}", record(bench, 1))
    bench.set(bench.defaults)


def make(audible):
    bench = twinsplit.Bench("rotormotor", [], [], False)
    steps = [
        ("speeds", lambda: check_speeds(bench)),
        ("ramp", lambda: check_ramp(bench)),
        ("curve", lambda: check_ramp(bench, 1)),
        ("aligned", lambda: check_aligned(bench)),
        ("extremes", lambda: check_extremes(bench)),
        ("addressing", lambda: bench.check_addressing([("speed", 3), ("hornFast", 131), ("drumFast", 91)],
                                                      "JP Rotor Motor")),
    ]
    return bench, steps, "test board left loaded (knobs 1 to 3 = speed, horn fast, drum fast, footswitch B = bypass)"


if __name__ == "__main__":
    sys.exit(twinsplit.main(__doc__, make))
