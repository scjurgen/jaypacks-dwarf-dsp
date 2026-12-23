#!/usr/bin/env python3
"""Device integration test of dissanova on the Dwarf (`docs/plans/dissanova.md`, Dissanova step 9).

Needs siggen, meter and dissanova installed (tools/jp.py test-device dissanova deploys them) and the Mac test build for
the expected values (build-tests, target dissanova_expected: a sine through the engine, measured with the blocks of the
meter). Empties the graph and builds
  siggen/out -> dissanova/in -> dissanova/out -> meter/signal
  siggen/out ---------------------------------> meter/reference
(nothing goes to the audio outputs), then checks with the meter's readings. The plugin has no running state without a
script, so the checks that need a fixed carrier write a user script that holds it over ssh and select it (Script =
User 1, loaded within the 0.5 s the plugin polls the file):
  - CPU: mean mod-ui CPU with dissanova running at its defaults (Classic) against the same graph before it was added
    (reported, not judged: performance is statistics only),
  - siggen's level is a peak (the reference RMS of a sine is 3 dB lower),
  - mix 0 gives exactly the reference; bypass on gives exactly the reference, off does not,
  - the lines of a sine at 1 kHz times a carrier (the level of the fitted sine at each line, against the Mac): Odd sine
    (700 and 1300 Hz, and nothing at 1000 and 300 Hz), Odd square, Full saw, Pulse at duty 20 %, the offset at 0.5,
  - the knobs of the first script: X puts the carrier on 20 Hz x 250^(X / 100) (the lines at 1000 +- carrier at X 25, 50 and
    75) and Y is the shape (a square at Y 100),
  - scripts: a user script written over ssh and selected is loaded (script status 1) and sounds like the Mac; a broken
    edit leaves it playing (status 3), a removed file gives status 2, selecting the first script gives status 1 again,
  - played notes: siggen is the player; a user script that puts the carrier on twice the pitch OnNewPitch reports (the
    commands of the hook are applied at the next block) makes a played A3 and then a played E3 sound like the carrier
    held at 440 and 330 Hz, and so does the factory script Interval at its ratio 2 and, for a played A3 at its ratio
    3/2, a carrier at 330 Hz (lines at 110 and 550 Hz, none at the pitch): the YIN detector, the worker and the carrier
    on the device,
  - the factory script Gate (X 55, Y 30) switches a 1 kHz sine at 3.5 Hz: the RMS against the Mac,
  - every factory script, and every control at its minimum and maximum, give no non-finite and no denormal samples, a
    peak below 20 dB, script status ok and nothing late or dropped,
  - knob 1 -> mix and footswitch B -> bypass addressed, confirmed by mod-ui's hw_map messages,
  - xruns unchanged while the graph processes (from 1 s after dissanova joined it to the end; an xrun while plugins
    are added is reported, not failed), no problem lines in the jack2 journal,
then leaves the board loaded with the addressing (with --restore: reloads the previous pedalboard). Raw messages go to
build-dwarf/scratch/test_dissanova.log.

Usage:
  test_dissanova.py [--restore] [--window SECONDS]
"""

import argparse
import json
import subprocess
import sys
import time

import devicetest
from devicetest import FLOOR_DB, REPO_DIR, SILENCE, SINE, URI_BASE, WHITE_NOISE, modui

sys.path.insert(0, str(REPO_DIR / "generator"))
import jpgen  # noqa: E402

PREFIX = "test_dissanova"
EXPECTED_TOOL = REPO_DIR / "build-tests" / "tests" / "host" / "dissanova_expected"
DISSANOVA_JSON = REPO_DIR / "plugins" / "dissanova" / "dissanova.json"
# the meter's level of the fitted sine and the Mac's agree to a few hundredths of a dB for a stationary line; the lines
# of a pulse or of a gate over a window that is not a whole number of cycles need more room
LINE_TOLERANCE_DB = 0.3
ABSENT_DB = -60.0  # a line that the Mac says is not there (below -100 dBFS) must be below this
# dissanova's smoothers (20 ms) snap to the target once less than 1e-7 is left: about 0.34 s after a full jump
SETTLE_EXACT = 1.0
SCRIPT_USER = 9  # the Script port: 0 to 8 the plugin's, 9 = user-1
FACTORY_SCRIPTS = range(9)
INTERVAL = 2
GATE = 8
TEST_SCRIPT = "/data/jaypacks/scripts/dissanova/user-1.lua"
RELOAD_WAIT = 1.4  # the plugin looks at the file twice a second
INPUT_DB = -12.0
INPUT_HZ = 1000.0


def expected(seconds, input_hz, family, shape, offset, carrier, tones, input_db=INPUT_DB):
    """{"rmsDb": ..., "tonesDb": [...]} from the C++ engine on the Mac."""
    if not EXPECTED_TOOL.exists():
        subprocess.run(["cmake", "--build", str(REPO_DIR / "build-tests"), "--target", "dissanova_expected"],
                       check=True, capture_output=True)
    command = [str(EXPECTED_TOOL), str(seconds), str(input_hz), str(input_db), str(family), str(shape), str(offset),
               str(carrier), *map(str, tones)]
    return json.loads(subprocess.run(command, check=True, capture_output=True, text=True).stdout)


def dissanova_controls():
    desc = jpgen.validate(jpgen.load(DISSANOVA_JSON))
    return {port["symbol"]: jpgen.control_range(port) for port in desc["ports-control"]}, \
        {port["symbol"]: port["default"] for port in desc["ports-control"]}


def carrier_script(hz, family=0, shape=0, offset=0, extra=""):
    """A user script that holds a carrier: the frequency in Hz, the family (0 Odd ... 3 Noise), the shape in percent and
    the offset."""
    return (f"function OnStart()\n    SetFamily({family})\n    SetShape({shape}, {{ glide = 0 }})\n"
            f"    SetDCOffset({offset}, {{ glide = 0 }})\n    SetFrequency({hz}, {{ glide = 0 }})\n{extra}end\n")


def write_remote(path, text):
    folder = path.rsplit("/", 1)[0]
    subprocess.run(["ssh", *modui.SSH_OPTS, f"root@{modui.HOST}", f"mkdir -p {folder} && cat > {path}"], input=text,
                   text=True, check=True, timeout=30)


def read_remote(path):
    try:
        return modui.ssh(f"cat {path} 2>/dev/null; true")
    except modui.DeviceError:
        return ""


def hold(graph, text, wait=RELOAD_WAIT):
    """Writes the user script, selects it and waits until the plugin has loaded it."""
    write_remote(TEST_SCRIPT, text)
    graph.set("dissanova", {"script": SCRIPT_USER})
    graph.reader.poll(wait)


def no_bad_samples(check, graph, what):
    check.near(f"{what}: non-finite samples", graph.out("meter", "nonFinite"), 0.0, 0.0)
    check.near(f"{what}: denormal samples", graph.out("meter", "denormals"), 0.0, 0.0)


def check_lines(graph, check, what, tones, want, window, tolerance=LINE_TOLERANCE_DB):
    """The meter's level of a fitted sine at each tone against the Mac's (want["tonesDb"]); a line the Mac does not have
    must not be there."""
    graph.set("meter", {"window": window})
    for hz, level in zip(tones, want["tonesDb"]):
        graph.set("meter", {"toneHz": hz})
        graph.measure(window)
        got = graph.out("meter", "toneLevel")
        if level > -100.0:
            check.near(f"{what}: line at {hz} Hz, dBFS", got, level, tolerance)
        else:
            check.below(f"{what}: no line at {hz} Hz, dBFS", got, ABSENT_DB)
    no_bad_samples(check, graph, what)


BAND_TOLERANCE_DB = 0.5  # a band is 2.9 Hz wide (Hann blocks of 16384): the line of a carrier set from a detected pitch is
# within a fraction of a hertz of the line of the exact pitch, which a fitted sine of 2 s (0.5 Hz) would not forgive


def check_bands(graph, check, what, tones, want, window):
    """The meter's band levels at the tones against the Mac's levels of the lines at the exact frequencies; a line the Mac
    does not have must not be there. For a carrier that follows a detected pitch (a few tenths of a hertz off the exact
    pitch), where check_lines()'s fitted sine would miss the line."""
    graph.set("meter", {"window": window})
    graph.set("meter", {f"band{k + 1}Hz": hz for k, hz in enumerate(tones)})
    graph.measure(window)
    for k, (hz, level) in enumerate(zip(tones, want["tonesDb"])):
        got = graph.out("meter", f"band{k + 1}Level")
        if level > -100.0:
            check.near(f"{what}: band at {hz} Hz, dBFS", got, level, BAND_TOLERANCE_DB)
        else:
            check.below(f"{what}: no line in the band at {hz} Hz, dBFS", got, ABSENT_DB)
    no_bad_samples(check, graph, what)


def check_levels(graph, check, window):
    graph.set("siggen", {"waveform": SINE, "frequency": INPUT_HZ, "level": INPUT_DB, "on": 1})
    graph.set("meter", {"window": window})
    graph.set("dissanova", {"mix": 0})
    graph.reader.poll(SETTLE_EXACT)
    graph.measure(window)
    check.near("siggen's level is a peak: the reference rms of its sine, dB", graph.out("meter", "refRms"),
               INPUT_DB - 3.0103, 0.05)


def check_mix_and_bypass(graph, check, window):
    graph.set("siggen", {"waveform": WHITE_NOISE, "level": -6, "on": 1})
    graph.set("meter", {"window": window})
    graph.set("dissanova", {"mix": 0})
    graph.reader.poll(SETTLE_EXACT)
    graph.measure(window)
    check.near("mix 0: diff peak dB (output = reference)", graph.out("meter", "diffPeak"), FLOOR_DB, 0.0)
    graph.set("dissanova", {"mix": 100})
    graph.bypass("dissanova", True)
    graph.reader.poll(SETTLE_EXACT)
    graph.measure(window)
    check.near("bypass on: diff peak dB (output = reference)", graph.out("meter", "diffPeak"), FLOOR_DB, 0.0)
    graph.bypass("dissanova", False)
    graph.reader.poll(0.3)
    graph.measure(window)
    check.above("bypass off, ring modulator: diff peak dB", graph.out("meter", "diffPeak"), -20.0)


def check_carrier(graph, check, window):
    graph.set("siggen", {"waveform": SINE, "frequency": INPUT_HZ, "level": INPUT_DB})
    graph.set("dissanova", {"mix": 100})
    cases = [
        ("Odd sine, carrier 300 Hz", 300, 0, 0, 0, [700, 1300, 1000, 300]),
        ("Odd square, carrier 300 Hz", 300, 0, 100, 0, [700, 1300, 1900, 100, 1000]),
        ("Full saw, carrier 300 Hz", 300, 1, 100, 0, [700, 1300, 400, 1600]),
        ("Pulse duty 20 %, carrier 300 Hz", 300, 2, 50, 0, [700, 1300, 400, 1600, 100, 1900]),
        ("Odd sine, offset 0.5, carrier 300 Hz", 300, 0, 0, 0.5, [700, 1300, 1000]),
    ]
    for what, hz, family, shape, offset, tones in cases:
        hold(graph, carrier_script(hz, family, shape, offset))
        check.near(f"{what}: script status", graph.out("dissanova", "scriptStatus"), 1.0, 0.0)
        graph.reader.poll(SETTLE_EXACT)
        want = expected(window, INPUT_HZ, family, shape, offset, hz, tones)
        check_lines(graph, check, what, tones, want, window)
        graph.measure(window)
        check.near(f"{what}: rms dB", graph.out("meter", "rms"), want["rmsDb"], LINE_TOLERANCE_DB)


def check_knobs(graph, check, defaults, window):
    graph.set("siggen", {"waveform": SINE, "frequency": INPUT_HZ, "level": INPUT_DB})
    graph.set("dissanova", dict(defaults, mix=100, script=0))
    for x, y in ((25, 0), (50, 0), (75, 0), (50, 100)):
        carrier = 20.0 * 250.0 ** (x / 100.0)
        shape = float(y)
        tones = [abs(INPUT_HZ - carrier), INPUT_HZ + carrier]  # a difference line below 0 Hz folds back up
        if y == 100:
            tones += [INPUT_HZ + 3.0 * carrier, abs(INPUT_HZ - 3.0 * carrier)]
        graph.set("dissanova", {"x": x, "y": y})
        graph.reader.poll(SETTLE_EXACT)
        want = expected(window, INPUT_HZ, 0, shape, 0, carrier, [round(t, 3) for t in tones])
        check_lines(graph, check, f"Classic X {x} Y {y} (carrier {carrier:.2f} Hz)", [round(t, 3) for t in tones], want, window)
    graph.set("dissanova", defaults)


def check_script(graph, check, defaults, window):
    saved = read_remote(TEST_SCRIPT)
    try:
        graph.set("siggen", {"waveform": SINE, "frequency": INPUT_HZ, "level": INPUT_DB})
        graph.set("meter", {"window": window})
        graph.set("dissanova", dict(defaults, mix=100))
        hold(graph, carrier_script(300))
        graph.reader.poll(SETTLE_EXACT)
        graph.measure(window)
        want = expected(window, INPUT_HZ, 0, 0, 0, 300, [700, 1300])
        check.near("script status of a user script", graph.out("dissanova", "scriptStatus"), 1.0, 0.0)
        check.near("a user script holding 300 Hz: rms dB against the Mac", graph.out("meter", "rms"), want["rmsDb"],
                   LINE_TOLERANCE_DB)
        playing = graph.out("meter", "rms")
        write_remote(TEST_SCRIPT, "function OnStart(  -- oops")
        graph.reader.poll(RELOAD_WAIT)
        check.near("script status of a broken file (3: compile error)", graph.out("dissanova", "scriptStatus"), 3.0, 0.0)
        graph.measure(window)
        check.near("the old script keeps playing: rms dB", graph.out("meter", "rms"), playing, 0.1)
        modui.ssh(f"rm -f {TEST_SCRIPT}")
        graph.reader.poll(RELOAD_WAIT)
        check.near("script status when the file is removed (2: file missing)", graph.out("dissanova", "scriptStatus"), 2.0, 0.0)
        graph.set("dissanova", {"script": 0})
        graph.reader.poll(SETTLE_EXACT)
        check.near("script status with the first script (1: ok)", graph.out("dissanova", "scriptStatus"), 1.0, 0.0)
    finally:
        if saved:
            write_remote(TEST_SCRIPT, saved)
        else:
            modui.ssh(f"rm -f {TEST_SCRIPT}; true")
        graph.set("dissanova", {"script": 0})


FOLLOW_SCRIPT = ("function OnNewPitch(note, hz, pitch, periodicity, level)\n"
                 "    SetFrequency(2 * hz, { glide = 0 })\nend\n")


def check_played_notes(graph, check, defaults, window):
    saved = read_remote(TEST_SCRIPT)
    try:
        graph.set("dissanova", dict(defaults, mix=100))
        graph.set("siggen", {"waveform": SINE, "level": INPUT_DB})
        # the user script: the carrier on twice the played pitch, an A3 (220 Hz) and then an E3 (165 Hz). The YIN detector
        # of the plugin is within 0.1 cent there and within 1 cent at 440 Hz (documentation/YinPitch/), and the lines of
        # the product follow its error twice over: a higher note would push them out of a band
        graph.set("siggen", {"frequency": 220})
        hold(graph, FOLLOW_SCRIPT, RELOAD_WAIT + 0.5)
        check.near("script status of a script with OnNewPitch", graph.out("dissanova", "scriptStatus"), 1.0, 0.0)
        graph.reader.poll(1.0)
        want = expected(window, 220, 0, 0, 0, 440, [220, 660, 440])
        check_bands(graph, check, "a played A3, carrier at twice the pitch", [220, 660, 440], want, window)
        graph.set("siggen", {"frequency": 165})
        graph.reader.poll(1.0)
        want = expected(window, 165, 0, 0, 0, 330, [165, 495, 330])
        check_bands(graph, check, "then a played E3", [165, 495, 330], want, window)
        graph.set("siggen", {"waveform": SILENCE})
        graph.reader.poll(0.5)
        check.near("script status after silence", graph.out("dissanova", "scriptStatus"), 1.0, 0.0)

        # the factory script Interval at its ratio 2 (X in the fourth zone), then at 3/2 (the third)
        graph.set("siggen", {"waveform": SINE, "frequency": 220})
        graph.set("dissanova", {"script": INTERVAL, "x": 43.75, "y": 0})
        graph.reader.poll(1.5)
        want = expected(window, 220, 0, 0, 0, 440, [220, 660, 440])
        check_bands(graph, check, "Interval, ratio 2, a played A3", [220, 660, 440], want, window)
        graph.set("dissanova", {"x": 31.25})  # ratio 3/2: a carrier at 330 Hz, no line at the pitch itself
        graph.reader.poll(1.0)
        want = expected(window, 220, 0, 0, 0, 330, [110, 550, 220])
        check_bands(graph, check, "Interval, ratio 3/2, a played A3", [110, 550, 220], want, window)
        check.near("script status of Interval", graph.out("dissanova", "scriptStatus"), 1.0, 0.0)
        graph.set("siggen", {"waveform": SILENCE})
    finally:
        if saved:
            write_remote(TEST_SCRIPT, saved)
        else:
            modui.ssh(f"rm -f {TEST_SCRIPT}; true")
        graph.set("dissanova", {"script": 0})
        graph.set("siggen", {"frequency": 1000})


def check_gate(graph, check):
    window = 8.0  # 30 cycles of the gate: the start phase of the window moves the rms by a few hundredths of a dB
    rate = 3.5  # X 55 is a cycle of 2 steps, 7 steps per second at 105 bpm and 1/16
    graph.set("siggen", {"waveform": SINE, "frequency": INPUT_HZ, "level": INPUT_DB, "on": 1})
    graph.set("meter", {"window": window})
    graph.set("dissanova", {"mix": 100, "script": GATE, "x": 55, "y": 30})
    graph.reader.poll(1.5)
    graph.measure(window)
    want = expected(window, INPUT_HZ, 2, 30, 1, rate, [])
    check.near("Gate (X 55, Y 30) switches a 1 kHz sine: rms dB against the Mac", graph.out("meter", "rms"),
               want["rmsDb"], 0.3)
    check.info(f"Gate: rms {graph.out('meter', 'rms')} dB, the Mac {want['rmsDb']:.3f} dB (rate {rate:.2f} Hz)")
    no_bad_samples(check, graph, "Gate")
    check.near("Gate: script status", graph.out("dissanova", "scriptStatus"), 1.0, 0.0)
    graph.set("dissanova", {"script": 0})
    graph.set("siggen", {"waveform": SILENCE})


def check_scripts_and_extremes(graph, check, ranges, defaults, window):
    graph.set("siggen", {"waveform": WHITE_NOISE, "level": -12})
    graph.set("meter", {"window": window})
    graph.set("dissanova", dict(defaults, tempo=240, mix=100))
    for script in FACTORY_SCRIPTS:
        graph.set("dissanova", {"script": script})
        graph.reader.poll(0.8)
        graph.measure(window)
        no_bad_samples(check, graph, f"factory script {script}")
        check.below(f"factory script {script}: peak dB", graph.out("meter", "peak"), 20.0)
        check.near(f"factory script {script}: script status", graph.out("dissanova", "scriptStatus"), 1.0, 0.0)
        check.near(f"factory script {script}: commands applied late", graph.out("dissanova", "late"), 0.0, 0.0)
        check.near(f"factory script {script}: events and commands dropped", graph.out("dissanova", "dropped"), 0.0, 0.0)
        check.info(f"factory script {script}: rms {graph.out('meter', 'rms')} dB, peak {graph.out('meter', 'peak')} dB")
    graph.set("dissanova", {"script": 0})
    for side, pick in (("minimum", 0), ("maximum", 1)):
        graph.set("dissanova", {symbol: limits[pick] for symbol, limits in ranges.items()
                                if symbol not in ("script", "sync", "transport", "hostTempo")})
        graph.reader.poll(0.3)
        graph.measure(window)
        no_bad_samples(check, graph, f"every control at its {side}")
        check.info(f"every control at its {side}: peak {graph.out('meter', 'peak')} dB")
    graph.set("dissanova", defaults)
    graph.set("siggen", {"waveform": SILENCE})
    graph.reader.poll(0.5)
    graph.measure(window)
    no_bad_samples(check, graph, "silence")
    check.below("silence in, a ring modulator out: peak dB", graph.out("meter", "peak"), -200.0)


def check_cpu(graph, check, baseline_window, defaults):
    """Mean CPU before and after dissanova joins the graph (siggen and meter run in both). Returns the time from which
    the graph only processes (no more plugins added)."""
    graph.set("siggen", {"waveform": WHITE_NOISE, "level": -12})
    start = time.monotonic()
    graph.reader.poll(baseline_window)
    before, _ = devicetest.stats_from_log(graph.reader.log, since=start)
    modui.add_plugin("dissanova", URI_BASE + "dissanova", x=350, y=200)
    modui.connect("siggen/out", "dissanova/in")
    modui.connect("dissanova/out", "meter/signal")
    graph.set("dissanova", defaults)
    graph.reader.poll(1.0)
    start = time.monotonic()
    graph.reader.poll(baseline_window)
    after, _ = devicetest.stats_from_log(graph.reader.log, since=start)
    if not before or not after:
        check.record(False, "no stats messages for the CPU comparison")
        return start
    mean_before = sum(before) / len(before)
    mean_after = sum(after) / len(after)
    # statistics only: no ceiling (the figure moves with the device's baseline; tools/jp.py perf measures it properly)
    check.info(f"cpu without dissanova {mean_before:.1f} %, with dissanova (Classic, defaults) {mean_after:.1f} %")
    check.cpu("dissanova", mean_after - mean_before)
    return start


def check_addressing(graph, check):
    modui.address("/graph/dissanova/mix", "/hmi/knob1", "Mix", 0.0, 100.0, 100.0, 201)
    modui.address("/graph/dissanova/:bypass", "/hmi/footswitch1", "Dissanova", 0.0, 1.0, 0.0, 33)
    fresh = modui.WebSocket()  # a new client gets the whole state, hw_map messages included
    try:
        maps = {modui.parse_hw_map(message) for message in fresh.drain(2.0)}
    finally:
        fresh.close()
    check.record(("dissanova", "mix", "/hmi/knob1") in maps, "hw_map: knob 1 -> dissanova mix")
    check.record(("dissanova", ":bypass", "/hmi/footswitch1") in maps, "hw_map: footswitch B -> dissanova bypass")


def run(restore, window):
    missing = devicetest.missing_plugins(["siggen", "meter", "dissanova"])
    if missing:
        print(f"{PREFIX}: not installed: {missing} (tools/jp.py test-device dissanova deploys them)")
        return 1
    ranges, defaults = dissanova_controls()
    check = devicetest.Check(PREFIX)
    with modui.preserved_pedalboard(restore) as board:
        print(f"{PREFIX}: pedalboard before the test: {board or '(none)'}")
        cursor = devicetest.journal_cursor()
        modui.reset()
        modui.add_plugin("siggen", URI_BASE + "siggen", x=50, y=200)
        modui.add_plugin("meter", URI_BASE + "meter", x=650, y=200)
        modui.connect("siggen/out", "meter/reference")
        graph = devicetest.Graph()
        start = time.monotonic()
        try:
            graph.reader.poll(1.0)
            print(f"{PREFIX}: cpu ...", flush=True)
            processing = check_cpu(graph, check, 5.0, defaults)
            steps = [
                ("levels", lambda: check_levels(graph, check, 1.0)),
                ("mix and bypass", lambda: check_mix_and_bypass(graph, check, 1.0)),
                ("carrier lines", lambda: check_carrier(graph, check, window)),
                ("knobs of the first script", lambda: check_knobs(graph, check, defaults, window)),
                ("scripts", lambda: check_script(graph, check, defaults, window)),
                ("played notes", lambda: check_played_notes(graph, check, defaults, window)),
                ("gate", lambda: check_gate(graph, check)),
                ("factory scripts and extremes", lambda: check_scripts_and_extremes(graph, check, ranges, defaults, 2.0)),
                ("addressing", lambda: check_addressing(graph, check)),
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
    check.info("previous pedalboard restored" if restore else "test board left loaded (knob 1 = mix, footswitch B = bypass)")
    return check.report(PREFIX)


def main(argv=None):
    parser = argparse.ArgumentParser(description=__doc__.split("\n\n")[0])
    parser.add_argument("--restore", action="store_true", help="reload the previous pedalboard afterwards")
    parser.add_argument("--window", type=float, default=2.0, help="meter window per line measurement in seconds")
    args = parser.parse_args(argv)
    return run(args.restore, args.window)


if __name__ == "__main__":
    sys.exit(main())
