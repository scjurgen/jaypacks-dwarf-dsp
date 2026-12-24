#!/usr/bin/env python3
"""Device integration test of jaystwincab on the Dwarf (Jays Twin split, step 5), and of the stereo graph of the
three plugins of the split.

Needs siggen, meter and jaystwincab installed (tools/jp.py test-device jaystwincab deploys them), for the step
stereo also jaystwinpreamp and jaysspringtank (their own device tests deploy them, or tools/jp.py deploy), and the
Mac test build for the expected values (build-tests, target jaystwincab_expected). Empties the graph and builds
  siggen/out -> jaystwincab/inL and /inR, jaystwincab/outL -> meter/signal, jaystwincab/outR -> meterR/signal,
  siggen/out -> meter/reference and meterR/reference
(and the two outputs to the audio outputs unless --mute), then checks with the meters' readings (twinsplit.py):
  - cpu: mean mod-ui CPU with the plugin at its defaults against the same graph before it was added (reported
    only),
  - exact: bypass on gives exactly the input on both outputs, off does not,
  - transfer: band gains of white noise at -76 dBFS on both inputs for six settings (Spread 0, 1 and 2, both
    cabinets, a level) against the pedal on the Mac with the meter's analysis (jaystwincab_expected transfer), per
    side: within 0.1 dB from 250 Hz up, within 0.5 dB at 125 Hz, 63 Hz reported only (the cabinet's steep low cut
    and the phase inverter's highpass, as test_jaystwin.py),
  - levels: a 237 Hz sine at -12 dBFS, per side, for six settings against the Mac, within 0.05 dB,
  - jumps: level -30 <-> 12 and spread 0 <-> 2 every 50 ms: largest sample step at most 1.3 times the largest
    steady one (a Spread jump exchanges the cabinet's coefficients at once: 1.21 times in the Mac host test),
  - extremes: every control at its minimum and at its maximum, and silence after noise at Level +12: no
    non-finite and no denormal samples, peaks below +20 dBFS,
  - addressing: knob 1 -> level, knob 2 -> spread, footswitch B -> bypass, confirmed by mod-ui's hw_map messages,
  - stereo: the stereo amp of the plugin pages,
      siggen/out -> jaystwinpreamp -> tankL (Length -3 %) -> jaystwincab/inL
                                   -> tankR (Length +3 %) -> jaystwincab/inR,
    the level of a 237 Hz sine at -12 dBFS on both sides at Reverb 0 and at Reverb 2 (decay 1.2 s, after 6 s of
    silence) against the same graph on the Mac (jaystwincab_expected --chain), and the CPU of the whole graph
    (reported only) with both tanks at High and at Econ,
  - no xruns but those allowed for by devicetest.judge_xruns() (recordings, graph changes), no problem lines in the
    jack2 journal,
then leaves the stereo graph loaded for playing: the Dwarf's input 1 into Jays TwinPreamp, siggen silent, the cab's
outputs on the audio outputs (with --restore: reloads the previous pedalboard). Raw messages go to
build-dwarf/scratch/test_jaystwincab.log.

Usage:
  test_jaystwincab.py [--restore] [--steps LIST] [--mute]
"""

import sys

import devicetest
import twinsplit
from devicetest import SILENCE, SINE, URI_BASE, modui
from twinsplit import Band, Bench

TRANSFER_SETTINGS = [
    {},
    {"spread": 0},
    {"spread": 2},
    {"cabinet": 1},
    {"cabinet": 1, "spread": 2},
    {"level": -6},
]
TRANSFER_BANDS = [Band("125 Hz", [1], 0.5, 0.98), Band("250 Hz to 8 kHz", range(2, 8), 0.1, 0.999)]
LEVEL_CASES = [({}, 237), ({"spread": 0}, 237), ({"spread": 2}, 237), ({"cabinet": 1}, 237), ({"level": -30}, 237),
               ({"level": 12}, 237)]
LEVEL_TOLERANCE_DB = 0.05
PEAK_LIMIT_DB = 20.0

# the stereo graph: the instances and their settings (the Mac program names them preamp, tankL, tankR, cab)
PREAMP, TANK_L, TANK_R, CAB = "jaystwinpreamp", "tankL", "tankR", "jaystwincab"
MAC_NAMES = {PREAMP: "preamp", TANK_L: "tankL", TANK_R: "tankR", CAB: "cab"}
LENGTHS = {TANK_L: -3, TANK_R: 3}
STEREO_CASES = [
    ("Reverb 0", {TANK_L: {"reverb": 0}, TANK_R: {"reverb": 0}}, 0.0, 0.05),
    ("Reverb 2, decay 1.2 s", {TANK_L: {"decay": 1.2}, TANK_R: {"decay": 1.2}}, 6.0, 0.1),
]
STEREO_FILL = 2.0


def stereo_settings(case):
    """Every instance's settings for a case: the Lengths of the pair, then the case."""
    settings = {TANK_L: {"length": LENGTHS[TANK_L]}, TANK_R: {"length": LENGTHS[TANK_R]}}
    for instance, values in case.items():
        settings.setdefault(instance, {}).update(values)
    return settings


def check_stereo(bench):
    missing = devicetest.missing_plugins([PREAMP, "jaysspringtank"])
    if missing:
        bench.check.record(False, f"stereo: not installed: {missing} (tools/jp.py deploy {' '.join(missing)})")
        return
    graph = bench.graph
    for port in bench.inputs:
        modui.disconnect("siggen/out", f"{CAB}/{port}")
    modui.add_plugin(PREAMP, URI_BASE + PREAMP, x=200, y=200)
    modui.add_plugin(TANK_L, URI_BASE + "jaysspringtank", x=350, y=50)
    modui.add_plugin(TANK_R, URI_BASE + "jaysspringtank", x=350, y=400)
    modui.connect("siggen/out", f"{PREAMP}/in")
    modui.connect(f"{PREAMP}/out", f"{TANK_L}/in")
    modui.connect(f"{PREAMP}/out", f"{TANK_R}/in")
    modui.connect(f"{TANK_L}/out", f"{CAB}/inL")
    modui.connect(f"{TANK_R}/out", f"{CAB}/inR")
    bench.set(bench.defaults)
    _, tank_defaults = twinsplit.controls("jaysspringtank")
    bench.set_window(twinsplit.LEVEL_WINDOW)
    for name, case, clear, tolerance in STEREO_CASES:
        settings = stereo_settings(case)
        mac_settings = {f"{MAC_NAMES[i]}.{s}": v for i, values in settings.items() for s, v in values.items()}
        mac = bench.expected("level", STEREO_FILL, twinsplit.LEVEL_WINDOW, 237, -12, settings=mac_settings,
                             options=["--chain"])["levelDb"]
        if clear > 0.0:
            graph.set("siggen", {"waveform": SILENCE})
        for instance in (TANK_L, TANK_R):
            graph.set(instance, dict(tank_defaults, **settings.get(instance, {})))
        graph.reader.poll(max(clear, twinsplit.SETTLE))
        graph.set("siggen", {"waveform": SINE, "frequency": 237, "level": -12})
        graph.reader.poll(STEREO_FILL)
        bench.measure(twinsplit.LEVEL_WINDOW)
        for output, (meter, level) in enumerate(zip(bench.meters, bench.levels_db())):
            bench.check.near(f"stereo graph, {name}: {bench.side(meter)}level of a 237 Hz sine - input dB "
                             f"(Mac {mac[output]:.3f})", level, mac[output], tolerance)
    graph.set("siggen", {"waveform": twinsplit.WHITE_NOISE, "level": -12})
    for instance in (TANK_L, TANK_R):
        graph.set(instance, dict(tank_defaults, length=LENGTHS[instance]))
    graph.reader.poll(twinsplit.SETTLE)
    bench.cpu_of_graph("Complete Twin Reverb Stereo Graph (both tanks High, defaults)")
    for instance in (TANK_L, TANK_R):
        graph.set(instance, {"quality": 1})
    graph.reader.poll(twinsplit.SETTLE)
    bench.cpu_of_graph("Complete Twin Reverb Stereo Graph (both tanks Econ)")
    for instance in (TANK_L, TANK_R):
        graph.set(instance, dict(tank_defaults, length=LENGTHS[instance]))
    graph.set("siggen", {"waveform": SILENCE, "on": 0})
    modui.connect("capture_1", f"{PREAMP}/in")
    if not bench.audible:
        modui.connect(f"{CAB}/outL", "playback_1")
        modui.connect(f"{CAB}/outR", "playback_2")


def make(audible):
    bench = Bench("jaystwincab", ["inL", "inR"], ["outL", "outR"], audible)
    steps = [
        ("exact", lambda: bench.check_exact([None])),
        ("transfer", lambda: bench.check_transfer(TRANSFER_SETTINGS, TRANSFER_BANDS, reported=[0])),
        ("levels", lambda: bench.check_levels(LEVEL_CASES, LEVEL_TOLERANCE_DB)),
        ("jumps", lambda: bench.check_jumps([("level", -30, 12), ("spread", 0, 2)])),
        ("extremes", lambda: bench.check_extremes(PEAK_LIMIT_DB, {"level": 12})),
        ("addressing", lambda: bench.check_addressing([("level", 85), ("spread", 201)], "Jays TwinCab")),
        ("stereo", lambda: check_stereo(bench)),
    ]
    return bench, steps, ("stereo graph left loaded for playing (input 1 -> Jays TwinPreamp -> two SpringTanks, "
                          "Length -3 % and +3 % -> Jays TwinCab -> outputs 1 and 2; knob 1 = cab level, knob 2 = "
                          "spread, footswitch B = cab bypass); without the step stereo, the test board")


if __name__ == "__main__":
    sys.exit(twinsplit.main(__doc__, make))
