#!/usr/bin/env python3
"""Device integration test of rotary on the Dwarf.

Needs siggen, meter and rotary installed (tools/jp.py test-device rotary deploys them). Empties the graph and builds
  siggen/out -> rotary/in, rotary/outL -> meter/signal, rotary/outR -> meterR/signal
(and the outputs to the audio outputs unless --mute), then:
  - cpu: mean mod-ui CPU with the plugin at its defaults against the same graph before it was added (reported
    only),
  - turning: the rotors cannot be reproduced on the Mac (they start when Speed changes), so the output is measured:
    a 4 kHz tone through the horn and a 100 Hz tone through the drum, recorded with jack_capture; at Fast the level
    swings at the rotor speed (counted over 2 s, within +-2 of the setting), at Stop it stands still,
  - off: Level -60 gives silence,
  - jumps: every control but the crossover (its coefficients jump, see LinkwitzRileySplit) and the rotor settings
    between its ends every 50 ms on a 237 Hz sine: largest sample step at most 1.3 times the largest steady one,
  - extremes: every control at its minimum and at its maximum, and silence after noise: no non-finite and no
    denormal samples,
  - addressing: knobs 1 to 3, footswitch B -> bypass, confirmed by mod-ui's hw_map messages,
  - no xruns but those allowed for by devicetest.judge_xruns() (recordings, graph changes), no problem lines in the
    jack2 journal,
then leaves the board loaded with the addressing (with --restore: reloads the previous pedalboard). The sample-exact
check against the modular chain is the unit test tests/unit/Modulation/RotaryPedal_test.cpp.

Usage:
  test_rotary.py [--restore] [--steps LIST] [--mute]
"""

import sys

import rotor
import twinsplit
from devicetest import SINE
from twinsplit import Bench

PEAK_LIMIT_DB = 18.0
SILENT_DB = -200.0
# level swing in the recording, as the peak of 240-sample windows: moving above, standing still below
MOVING = 0.05
STILL = 0.01
WINDOW = 240
# the number of turns counted in 2 s may differ from the setting by this many
TURN_TOLERANCE = 2
# the rotor settings change speeds and ramps, not the sound at a sample: left out of the jumps with the crossover
NOT_JUMPED = {"crossover", "speed", "hornSlow", "hornFast", "drumSlow", "drumFast", "hornAccel", "hornBrake",
              "drumAccel", "drumBrake", "rampCurve", "switchDelay", "stopMode", "hornStopAngle", "drumStopAngle"}
KNOBS = [("radius", 26), ("hornDepth", 101), ("drumDepth", 101)]
LOUD = {"level": 12, "drumLevel": 12, "hornDepth": 1, "drumDepth": 1, "crosstalk": 1, "angleFilter": 1,
        "reflections": 1, "doppler": 0.75}


def envelope(samples):
    """The peak of each WINDOW samples after the first 0.1 s."""
    return [max(abs(v) for v in samples[i:i + WINDOW]) for i in range(4800, len(samples) - WINDOW, WINDOW)]


def turns(samples):
    """Rising crossings of the envelope's mean: the turns of the rotor over the recording."""
    peaks = envelope(samples)
    mean = sum(peaks) / len(peaks)
    return sum(1 for before, after in zip(peaks, peaks[1:]) if before < mean <= after)


def swing(samples):
    peaks = envelope(samples)
    return max(peaks) - min(peaks)


class RotaryBench(Bench):
    def __init__(self, audible):
        super().__init__("rotary", ["in"], ["outL", "outR"], audible)

    def record_left(self):
        self.graph.reader.poll(twinsplit.SETTLE)
        ports = rotor.jack_ports()
        return rotor.record([rotor.port_named(ports, "outL")])[0]

    def check_turning(self):
        tones = (("horn", 4000, {"hornDepth": 1, "drumDepth": 0, "crosstalk": 0}, "hornFast", 8.0),
                 ("drum", 100, {"hornDepth": 0, "drumDepth": 1, "crosstalk": 0}, "drumFast", 12.0))
        for name, hz, settings, fast, ramp in tones:
            self.graph.set("siggen", {"waveform": SINE, "frequency": hz, "level": -12, "on": 1})
            self.set(dict(self.defaults, speed=2, **settings))
            self.graph.reader.poll(ramp)
            count = turns(self.record_left())
            expected = rotor.RECORD_SECONDS * self.defaults[fast]
            self.check.near(f"{name} at fast: turns in {rotor.RECORD_SECONDS} s", float(count), expected,
                            float(TURN_TOLERANCE))
            self.set(dict(self.defaults, speed=0, **settings))
            self.graph.reader.poll(ramp)
            self.check.below(f"{name} at stop: level swing", swing(self.record_left()), STILL)
        self.set(self.defaults)

    def check_off(self):
        self.set_window(twinsplit.LEVEL_WINDOW)
        self.graph.set("siggen", {"waveform": SINE, "frequency": 500, "level": -12, "on": 1})
        self.set(dict(self.defaults, level=-60))
        self.graph.reader.poll(twinsplit.SETTLE)
        self.measure(twinsplit.LEVEL_WINDOW)
        for meter in self.meters:
            self.check.below(f"level -60: {self.side(meter)}peak dB", self.graph.out(meter, "peak"), SILENT_DB)
        self.set(self.defaults)


def make(audible):
    bench = RotaryBench(audible)
    jumps = [(symbol, *bench.ranges[symbol]) for symbol in bench.ranges if symbol not in NOT_JUMPED]
    steps = [
        ("turning", bench.check_turning),
        ("off", bench.check_off),
        ("jumps", lambda: bench.check_jumps(jumps)),
        ("extremes", lambda: bench.check_extremes(PEAK_LIMIT_DB, LOUD)),
        ("addressing", lambda: bench.check_addressing(KNOBS, "JP Rotary")),
    ]
    return bench, steps, "test board left loaded (knobs 1 to 3 = radius, horn depth, drum depth, footswitch B = bypass)"


if __name__ == "__main__":
    sys.exit(twinsplit.main(__doc__, make))
