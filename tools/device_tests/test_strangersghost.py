#!/usr/bin/env python3
"""Device integration test of strangersghost on the Dwarf: the aux input and what the plugin adds to the graph.

The reverb itself is eigenghost's code (test_eigenghost.py measures it). Needs siggen, meter and strangersghost
installed (tools/jp.py test-device strangersghost deploys them) and the Mac test build for the expected levels
(build-tests, target strangersghost_expected). Empties the graph and builds siggen -> strangersghost's three inputs,
one meter per output against siggen's signal (and the outputs to the audio outputs unless --mute), then checks:
  - CPU added by the plugin (reported only),
  - wet at its minimum and bypass give exactly the input, bypass off does not,
  - with the aux alone connected: the dry signal is silent, the wet level of noise at each of the three entry points
    matches the Mac (strangersghost_expected), Aux level at -60 dB is silent, -6 dB is 6 dB below 0 dB,
  - changes of the entry point, every control at its minimum and at its maximum, and silence after noise give no
    non-finite and no denormal samples,
  - knob 1 -> wet, knob 2 -> decay and footswitch B -> bypass addressed,
  - xruns unchanged while the graph processes, no problem lines in the jack2 journal,
then leaves the board loaded (with --restore: reloads the previous pedalboard).

Usage:
  test_strangersghost.py [--restore] [--mute]
"""

import json
import subprocess
import sys
import time

import devicetest
from devicetest import SILENCE, URI_BASE, WHITE_NOISE, modui
from twinsplit import Bench

PLUGIN = "strangersghost"
PREFIX = f"test_{PLUGIN}"
AUX_POINTS = ["Pre-delay", "Diffuser", "Tank"]
SETTLE_SECONDS = 6.0
LEVEL_WINDOW = 6.0
# the wet level of noise over 6 s scatters by about 0.1 dB between noise sequences
LEVEL_TOLERANCE_DB = 0.3
SILENT_DB = -120.0


def check_aux(bench):
    """The aux alone: In L and In R unplugged."""
    graph, check = bench.graph, bench.check
    for port in ("in", "inR"):
        modui.disconnect("siggen/out", f"{PLUGIN}/{port}")
    try:
        graph.set("siggen", {"waveform": WHITE_NOISE, "level": -12, "on": 1})
        bench.set_window(LEVEL_WINDOW)
        mac = bench.aux_levels()
        for point, name in enumerate(AUX_POINTS):
            bench.set(dict(bench.defaults, wet=-60, auxInto=point))
            graph.reader.poll(SETTLE_SECONDS)
            bench.measure(LEVEL_WINDOW)
            check.below(f"aux into {name}, wet muted: rms dB (never in the dry signal)", graph.out("meter", "rms"),
                        SILENT_DB)
            bench.set(dict(bench.defaults, dry=-60, wet=0, auxInto=point))
            graph.reader.poll(SETTLE_SECONDS)
            bench.measure(LEVEL_WINDOW)
            level = bench.levels_db()[0]
            check.near(f"aux into {name}: wet level of noise - input dB (Mac {mac[point]:.3f})", level, mac[point],
                       LEVEL_TOLERANCE_DB)
            bench.no_bad_samples(f"noise on the aux into {name}")
            bench.set({"auxLevel": -6})
            graph.reader.poll(SETTLE_SECONDS)
            bench.measure(LEVEL_WINDOW)
            less = bench.levels_db()[0]
            fall = None if level is None or less is None else less - level
            check.near(f"aux into {name}: aux level -6 dB changes the wet level by dB", fall, -6.0,
                       LEVEL_TOLERANCE_DB)
        bench.set({"auxLevel": -60})
        graph.reader.poll(SETTLE_SECONDS)
        bench.measure(LEVEL_WINDOW)
        check.below("aux level -60 dB: wet rms dB (muted)", graph.out("meter", "rms"), SILENT_DB)
    finally:
        for port in ("in", "inR"):
            modui.connect("siggen/out", f"{PLUGIN}/{port}")
        bench.set(bench.defaults)


def check_changes_and_extremes(bench):
    graph, check = bench.graph, bench.check
    window = 2.0
    graph.set("siggen", {"waveform": WHITE_NOISE, "level": -12, "on": 1})
    bench.set_window(window)
    measure_id = graph.start_measure()
    index = 0
    end = time.monotonic() + window + 5.0
    while graph.out("meter", "resultId") != measure_id and time.monotonic() < end:
        bench.set({"auxInto": index % len(AUX_POINTS)})
        index += 1
        graph.reader.poll(0.1)
    graph.wait_result(measure_id, window)
    bench.no_bad_samples("changes of the entry point every 100 ms")
    for side, pick in (("minimum", 0), ("maximum", 1)):
        bench.set({symbol: limits[pick] for symbol, limits in bench.ranges.items()})
        graph.reader.poll(2.0)
        bench.measure(window)
        bench.no_bad_samples(f"every control at its {side}")
        check.info(f"every control at its {side}: peak {graph.out('meter', 'peak')} dB")
    bench.set(dict(bench.defaults, decay=30))
    graph.reader.poll(2.0)
    graph.set("siggen", {"waveform": SILENCE})
    graph.reader.poll(1.0)
    bench.measure(window)
    bench.no_bad_samples("silence after noise at decay 30 s")
    bench.set(bench.defaults)


def check_addressing(check):
    modui.address(f"/graph/{PLUGIN}/wet", "/hmi/knob1", "Wet", -60.0, 6.0, -30.0, 67)
    modui.address(f"/graph/{PLUGIN}/decay", "/hmi/knob2", "Decay", 0.2, 30.0, 3.0, 101)
    modui.address(f"/graph/{PLUGIN}/:bypass", "/hmi/footswitch1", "Strangers Ghost", 0.0, 1.0, 0.0, 33)
    fresh = modui.WebSocket()  # a new client gets the whole state, hw_map messages included
    try:
        maps = {modui.parse_hw_map(message) for message in fresh.drain(2.0)}
    finally:
        fresh.close()
    check.record((PLUGIN, "wet", "/hmi/knob1") in maps, "hw_map: knob 1 -> wet")
    check.record((PLUGIN, "decay", "/hmi/knob2") in maps, "hw_map: knob 2 -> decay")
    check.record((PLUGIN, ":bypass", "/hmi/footswitch1") in maps, "hw_map: footswitch B -> bypass")


class GhostBench(Bench):
    def aux_levels(self):
        """The Mac's wet level of noise on the aux per entry point, dB."""
        if not self.expected_tool.exists():
            subprocess.run(["cmake", "--build", str(devicetest.REPO_DIR / "build-tests"), "--target",
                            self.expected_tool.name], check=True, capture_output=True)
        command = [str(self.expected_tool), "48000", str(SETTLE_SECONDS), str(LEVEL_WINDOW)]
        return json.loads(subprocess.run(command, check=True, capture_output=True, text=True).stdout)["levelDb"]


def run(restore, audible):
    missing = devicetest.missing_plugins(["siggen", "meter", PLUGIN])
    if missing:
        print(f"{PREFIX}: not installed: {missing} (tools/jp.py test-device {PLUGIN} deploys them)")
        return 1
    bench = GhostBench(PLUGIN, ["in", "inR", "aux"], ["outL", "outR"], audible)
    check = bench.check
    with modui.preserved_pedalboard(restore) as board:
        print(f"{PREFIX}: pedalboard before the test: {board or '(none)'}")
        cursor = devicetest.journal_cursor()
        modui.reset()
        modui.add_plugin("siggen", URI_BASE + "siggen", x=50, y=200)
        modui.add_plugin("meter", URI_BASE + "meter", x=650, y=100)
        modui.add_plugin("meterR", URI_BASE + "meter", x=650, y=400)
        modui.connect("siggen/out", "meter/reference")
        modui.connect("siggen/out", "meterR/reference")
        bench.graph = graph = devicetest.Graph()
        start = time.monotonic()
        try:
            graph.reader.poll(1.0)
            print(f"{PREFIX}: cpu ...", flush=True)
            processing = bench.check_cpu()
            steps = [
                ("exact outputs", lambda: bench.check_exact([{"wet": -60}, None])),
                ("aux", lambda: check_aux(bench)),
                ("changes and extremes", lambda: check_changes_and_extremes(bench)),
                ("addressing", lambda: check_addressing(check)),
            ]
            for name, step in steps:
                print(f"{PREFIX}: {name} ...", flush=True)
                try:
                    step()
                except modui.DeviceError as error:
                    check.record(False, f"{name}: {error}")
            print(f"{PREFIX}: wrap up ...", flush=True)
            graph.reader.poll(1.0)
        finally:
            log = graph.save_log(f"{PREFIX}.log", start)
            graph.close()
        _, xruns = devicetest.stats_from_log(graph.reader.log)
        _, processing_xruns = devicetest.stats_from_log(graph.reader.log, since=processing)
        if xruns and processing_xruns:
            check.info(f"xruns over the whole run {xruns[0]} -> {xruns[-1]} (graph changes included)")
            check.record(processing_xruns[-1] == processing_xruns[0],
                         f"xruns while processing {processing_xruns[0]} -> {processing_xruns[-1]} (expected unchanged)")
        else:
            check.record(False, "no stats messages: xruns unknown")
        lines = devicetest.journal_lines(cursor)
        problems = devicetest.journal_problems(lines)
        check.record(not problems, f"jack2 journal: {len(problems)} problem lines among {len(lines)} during the run")
        for line in problems[:10]:
            check.info(f"journal: {line}")
    check.info(f"raw messages: {log}")
    check.info("previous pedalboard restored" if restore else "test board left loaded")
    return check.report(PREFIX)


if __name__ == "__main__":
    sys.exit(run("--restore" in sys.argv[1:], "--mute" not in sys.argv[1:]))
