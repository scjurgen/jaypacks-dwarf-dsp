"""Shared steps of the device tests of the voice pitch shifters (test_jaysbasement.py, test_khansvoice.py), on the
bench of twinsplit.py: siggen, the plugin and one meter per output. Standard library only.
"""

import twinsplit
from devicetest import FLOOR_DB, SINE

# amplitude of the fitted sine against the input's, for a voice alone at 0 dB, hard left
PITCH_TOLERANCE_DB = 0.2
# what is left beside the shifted sine, below the sine (at least 40 dB on the Mac, documentation/PhaseVocoder/)
RESIDUAL_BELOW_DB = 30.0
LEVEL_TOLERANCE_DB = 0.1
# the voice pans and the dry signal mutes at these values
MUTE_DB = -60
SILENT_DB = -100.0
# every control at its maximum is loud (dry and every voice at +12 dB); the limit only catches a runaway
PEAK_LIMIT_DB = 36.0


def alone(voices, voice):
    """Settings under which only this voice (1 based) sounds: 0 dB, hard left, no dry signal."""
    settings = {"dry": MUTE_DB, f"wet{voice}": 0, f"pan{voice}": -100}
    if voices > 1:
        settings.update({f"on{n}": int(n == voice) for n in range(1, voices + 1)})
    return settings


def check_pitch(bench, voices, cases):
    """cases: (voice, semitones, input Hz, settings over alone()); the fitted sine at the shifted frequency."""
    window = 2.0
    bench.set_window(window)
    left, right = bench.meters
    for voice, semitones, frequency, extra in cases:
        shifted = frequency * 2.0 ** (semitones / 12.0)
        bench.graph.set("siggen", {"waveform": SINE, "frequency": frequency, "level": -12, "on": 1})
        bench.graph.set(left, {"toneHz": shifted})
        settings = dict(alone(voices, voice), **{f"pitch{voice}": semitones}, **extra)
        bench.set(dict(bench.defaults, **settings))
        bench.graph.reader.poll(twinsplit.SETTLE)
        bench.measure(window)
        what = f"voice {voice}, {semitones} st of {frequency} Hz{', economy' if extra.get('economy') else ''}"
        level = bench.graph.out(left, "toneLevel")
        residual = bench.graph.out(left, "toneResidual")
        bench.check.near(f"{what}: level of the sine at {shifted:.2f} Hz dB", level, -12.0, PITCH_TOLERANCE_DB)
        below = None if level is None or residual is None else level - residual
        bench.check.above(f"{what}: sine above the rest dB", below, RESIDUAL_BELOW_DB)
        other = bench.graph.out(right, "peak")
        bench.check.below(f"{what}: right output peak dB (panned left)", other, SILENT_DB)
    bench.set(bench.defaults)


def check_silent(bench, settings):
    """Every voice and the dry signal off: nothing comes out."""
    window = 1.0
    bench.graph.set("siggen", {"waveform": SINE, "frequency": 440, "level": -12, "on": 1})
    bench.set_window(window)
    bench.set(dict(bench.defaults, **settings))
    bench.graph.reader.poll(twinsplit.SETTLE)
    bench.measure(window)
    for meter in bench.meters:
        bench.check.near(f"{twinsplit.describe(settings)}: {bench.side(meter)}peak dB", bench.graph.out(meter, "peak"),
                         FLOOR_DB, 0.0)
    bench.set(bench.defaults)


def steps(bench, voices, pitch_cases, silent, level_cases, jumps, knobs, label):
    return [
        ("exact", lambda: bench.check_exact([None])),
        ("pitch", lambda: check_pitch(bench, voices, pitch_cases)),
        ("silent", lambda: check_silent(bench, silent)),
        ("levels", lambda: bench.check_levels([(settings, 440) for settings in level_cases], LEVEL_TOLERANCE_DB)),
        ("jumps", lambda: bench.check_jumps(jumps)),
        ("extremes", lambda: bench.check_extremes(PEAK_LIMIT_DB, {"dry": 0, "wet1": 12})),
        ("addressing", lambda: bench.check_addressing(knobs, label)),
    ]
