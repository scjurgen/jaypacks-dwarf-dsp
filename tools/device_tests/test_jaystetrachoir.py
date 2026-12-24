#!/usr/bin/env python3
"""Device integration test of jaystetrachoir on the Dwarf.

Needs siggen, meter and jaystetrachoir installed (tools/jp.py test-device jaystetrachoir deploys them) and the Mac
test build for the expected values (build-tests, target jaystetrachoir_expected). Empties the graph and builds
  siggen/out -> jaystetrachoir/in, jaystetrachoir/outL -> meter/signal, jaystetrachoir/outR -> meterR/signal,
  siggen/out -> meter/reference and meterR/reference
(and the outputs to the audio outputs unless --mute), then checks with the meters' readings (twinsplit.py,
voiceshift.py):
  - cpu: mean mod-ui CPU with the plugin at its defaults against the same graph before it was added (reported
    only),
  - exact: bypass on gives exactly the input, off does not,
  - pitch: a voice alone, hard left, a sine on a note of the key: the fitted sine at the note of the interval has the
    input's level within 0.2 dB and stands 30 dB above the rest, the right output is silent; with Just at the ratio,
  - hold: a note outside the scale keeps the shift of the note before,
  - silent: every voice and the dry signal off give exactly nothing,
  - levels: a 440 Hz sine at -12 dBFS against the pedal on the Mac (jaystetrachoir_expected level), within 0.1 dB,
  - jumps: interval, key, level, pan, switch of voice 1 and dry between their ends every 50 ms on a 237 Hz sine:
    largest sample step at most 1.3 times the largest steady one,
  - extremes: every control at its minimum and at its maximum, and silence after noise: no non-finite and no
    denormal samples,
  - addressing: knobs 1 to 3 -> interval of voices 1 to 3, footswitch B -> bypass, confirmed by mod-ui's hw_map
    messages,
  - no xruns but those allowed for by devicetest.judge_xruns() (recordings, graph changes), no problem lines in the
    jack2 journal,
then leaves the board loaded with the addressing (with --restore: reloads the previous pedalboard). Raw messages
go to build-dwarf/scratch/test_jaystetrachoir.log.

Usage:
  test_jaystetrachoir.py [--restore] [--steps LIST] [--mute]
"""

import math
import sys

import twinsplit
import voiceshift
from devicetest import SINE
from twinsplit import Bench

UNISON = 7


def hz(note):
    return 440.0 * 2.0 ** ((note - 69) / 12.0)


# (what, voice, scale steps, played note, semitones expected, further settings), C major unless set otherwise
PITCH_CASES = [
    ("third above C4", 1, 2, 60, 4, {}),
    ("third above D4", 1, 2, 62, 3, {}),
    ("fifth above B3", 2, 4, 59, 6, {}),
    ("octave below G4", 3, -7, 67, -12, {}),
    ("fourth below C4", 4, -3, 60, -5, {}),
    ("third above C4 in C minor", 1, 2, 60, 3, {"scale": 1}),
    ("third above C4 in Bb major", 1, 2, 60, 3, {"key": 10}),
    ("just third above C4", 1, 2, 60, 12.0 * math.log2(5.0 / 4.0), {"just": 1}),
    ("third above A4, economy", 1, 2, 69, 3, {"economy": 1}),
]
SILENT = {"dry": -60, "on1": 0, "on2": 0, "on3": 0, "on4": 0}
# no voice near another or near the input: beating would make the level depend on when the window starts
LEVEL_CASES = [
    {},
    {"dry": -60},
    {"on3": 0},
    {"interval1": 5, "interval2": 14, "economy": 1},
    {"delay1": 250, "delay2": 500, "wet3": -60},
    {"just": 1},
    {"key": 5, "scale": 2, "on4": 1},
]
JUMPS = [("interval1", 0, 14), ("key", 0, 11), ("wet1", -60, 0), ("pan1", -100, 100), ("on1", 0, 1), ("dry", -60, 0)]


def measure_voice(bench, what, voice, note, semitones, settings):
    """The voice alone while the note sounds: the fitted sine at the shifted frequency."""
    window = 2.0
    left, right = bench.meters
    shifted = hz(note) * 2.0 ** (semitones / 12.0)
    bench.graph.set(left, {"toneHz": shifted})
    bench.set(dict(bench.defaults, **voiceshift.alone(4, voice), **settings))
    bench.graph.reader.poll(twinsplit.SETTLE)
    bench.measure(window)
    level = bench.graph.out(left, "toneLevel")
    residual = bench.graph.out(left, "toneResidual")
    bench.check.near(f"{what}: level of the sine at {shifted:.2f} Hz dB", level, -12.0, voiceshift.PITCH_TOLERANCE_DB)
    below = None if level is None or residual is None else level - residual
    bench.check.above(f"{what}: sine above the rest dB", below, voiceshift.RESIDUAL_BELOW_DB)
    bench.check.below(f"{what}: right output peak dB (panned left)", bench.graph.out(right, "peak"),
                      voiceshift.SILENT_DB)


def play(bench, note):
    bench.graph.set("siggen", {"waveform": SINE, "frequency": hz(note), "level": -12, "on": 1})


def check_pitch(bench):
    bench.set_window(2.0)
    for what, voice, steps, note, semitones, extra in PITCH_CASES:
        play(bench, note)
        measure_voice(bench, what, voice, note, semitones, dict(extra, **{f"interval{voice}": UNISON + steps}))
    bench.set(bench.defaults)


def check_hold(bench):
    """D4 gets a minor third; C#4 is not in C major and keeps it."""
    bench.set_window(2.0)
    settings = {"interval1": UNISON + 2}
    play(bench, 62)
    measure_voice(bench, "D4", 1, 62, 3, settings)
    play(bench, 61)
    measure_voice(bench, "C#4 after D4 keeps the shift", 1, 61, 3, settings)
    bench.set(bench.defaults)


def make(audible):
    bench = Bench("jaystetrachoir", ["in"], ["outL", "outR"], audible)
    steps = [
        ("exact", lambda: bench.check_exact([None])),
        ("pitch", lambda: check_pitch(bench)),
        ("hold", lambda: check_hold(bench)),
        ("silent", lambda: voiceshift.check_silent(bench, SILENT)),
        ("levels", lambda: bench.check_levels([(settings, 440) for settings in LEVEL_CASES],
                                              voiceshift.LEVEL_TOLERANCE_DB)),
        ("jumps", lambda: bench.check_jumps(JUMPS)),
        ("extremes", lambda: bench.check_extremes(voiceshift.PEAK_LIMIT_DB, {"dry": 0, "wet1": 12})),
        ("addressing", lambda: bench.check_addressing([("interval1", 15), ("interval2", 15), ("interval3", 15)],
                                                      "Jays Tetrachoir")),
    ]
    return bench, steps, ("test board left loaded (knobs 1 to 3 = interval of voices 1 to 3, footswitch B = bypass)")


if __name__ == "__main__":
    sys.exit(twinsplit.main(__doc__, make))
