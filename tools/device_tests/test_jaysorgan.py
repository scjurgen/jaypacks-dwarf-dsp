
#!/usr/bin/env python3
"""Device integration test of jaysorgan on the Dwarf (docs/testing.md).

Needs meter and jaysorgan installed (tools/jp.py test-device jaysorgan deploys them) and the Mac test build for the
expected values (build-tests, target jaysorgan_expected: the same pedal class). Empties the graph and builds
  jaysorgan/out -> meter/signal, mod-ui's MIDI input (mod-midi-merger) -> jaysorgan/midiIn
(and to the audio outputs, unless --mute), plays MIDI the way a USB controller does and checks with the meter:
  - cpu: mean mod-ui CPU of the idle organ and of 10 notes (reported; the full figures: tools/jp.py perf),
  - silence before a note and after its release,
  - tones: level and pitch of notes in the three areas and of the factory scripts at rest against the Mac, the volume,
    the sustain pedal,
  - percussion: the peak of a strike against the Mac, and that it is gone afterwards,
  - mpe: pressure and Y move the drawbars; with MPE on only those of their own channel; the bend of a finger is
    ignored or moves its key in semitones,
  - scripts: the bundle ships every script of the menu, a user script is loaded, reloaded after an edit, a broken one is
    rejected and the sound stays, program change selects it and the Script setting follows (slot 8
    only; a script that is there is saved and restored),
  - extremes: every control at its minimum and maximum and every script in turn with 8 notes held: no non-finite and no
    denormal samples,
  - no xruns but those allowed for by devicetest.judge_xruns(), no problem lines in the jack2 journal,
then leaves the organ on the audio outputs with knob 1 = Colour, knob 2 = Shape, knob 3 = Vol (with --restore: reloads
the previous pedalboard). Raw messages go to build-dwarf/scratch/test_jaysorgan.log.

Usage:
  test_jaysorgan.py [--restore] [--mute] [--steps LIST]
"""

import argparse
import json
import subprocess
import sys
import tempfile
import time
from pathlib import Path

import devicetest
from devicetest import FLOOR_DB, REPO_DIR, URI_BASE, modui

sys.path.insert(0, str(REPO_DIR / "generator"))
import jpgen  # noqa: E402

PREFIX = "test_jaysorgan"
ORGAN = "jaysorgan"
EXPECTED_TOOL = REPO_DIR / "build-tests" / "tests" / "host" / "jaysorgan_expected"
BLUEPRINT = REPO_DIR / "plugins" / ORGAN / f"{ORGAN}.json"
STEPS = ("cpu", "silence", "tones", "percussion", "mpe", "scripts", "extremes")
SETTLE = 1.0
WINDOW = 1.0
CPU_WINDOW = 4.0
RELOAD_WAIT = 1.2
LEVEL_TOLERANCE_DB = 0.1
NOTE_ON, NOTE_OFF, CONTROL_CHANGE, PROGRAM_CHANGE, CHANNEL_PRESSURE, PITCH_BEND = 0x90, 0x80, 0xB0, 0xC0, 0xD0, 0xE0
CHORD = [36 + 4 * i for i in range(10)]
# scripts that move by themselves: their level depends on the moment
MOVING = ("Slow drift", "Drawbar steps")
USER_FOLDER = f"/data/jaypacks/scripts/{ORGAN}"
BUNDLE_FOLDER = f"/root/.lv2/jaypacks-{ORGAN}.lv2"
TEST_SLOT = "user-8"
SILENT_DRAWBARS = "SetClick({level = 0})\nSetDrawbars(Area.Upper, {d1 = 0, d2 = 0, d3 = 0})\n"
audible = True  # --mute stops that


def blueprint():
    desc = jpgen.validate(jpgen.load(BLUEPRINT))
    ports = desc["ports-control"]
    menu = next(port for port in ports if port["symbol"] == "script")["listitems"]
    return {port["symbol"]: jpgen.control_range(port) for port in ports}, \
        {port["symbol"]: port["default"] for port in ports}, menu


def file_of(entry):
    return entry.lower().replace(" ", "-")


def expected(controls, messages, settle=SETTLE, window=WINDOW, script=None):
    """The meter's readings of the pedal on the Mac; script: the text of the user slot under test."""
    command = [str(EXPECTED_TOOL), "48000", str(settle), str(window)] + [f"{k}={v}" for k, v in controls.items()]
    command.append("midi=" + ",".join(":".join(str(byte) for byte in message) for message in messages))
    with tempfile.TemporaryDirectory() as folder:
        if script is not None:
            (Path(folder) / f"{TEST_SLOT}.lua").write_text(script)
        result = subprocess.run(command + [f"userdir={folder}"], check=True, capture_output=True, text=True)
    return json.loads(result.stdout)


def send(messages, start_ms=20):
    modui.midi_send([(start_ms + 5 * i, list(message)) for i, message in enumerate(messages)])


def notes_off(graph):
    modui.midi_send([(5, [CONTROL_CHANGE | channel, 123, 0]) for channel in range(3)]
                    + [(15, [CHANNEL_PRESSURE | channel, 0]) for channel in range(3)]
                    + [(25, [CONTROL_CHANGE | channel, 74, 0]) for channel in range(3)]
                    + [(30, [CONTROL_CHANGE | channel, 2, 0]) for channel in range(3)]
                    + [(35, [PITCH_BEND | channel, 0, 64]) for channel in range(3)])
    graph.reader.poll(0.3)


def wire():
    modui.add_plugin(ORGAN, URI_BASE + ORGAN, x=350, y=200)
    modui.connect(f"{ORGAN}/out", "meter/signal")
    modui.connect("midi_merger_out", f"{ORGAN}/midiIn")
    if audible:
        modui.connect(f"{ORGAN}/out", "playback_1")
        modui.connect(f"{ORGAN}/out", "playback_2")


def fresh_organ(graph):
    modui.remove_plugin(ORGAN)
    graph.reader.poll(0.5)
    wire()
    graph.reader.poll(1.0)


def read_meter(graph, window=WINDOW):
    graph.measure(window)
    return {name: graph.out("meter", name) for name in ("peak", "rms", "frequency", "nonFinite", "denormals")}


def no_bad_samples(check, device, what):
    check.near(f"{what}: non-finite and denormal samples", device["nonFinite"] + device["denormals"], 0.0, 0.0)


def compare(graph, check, label, controls, messages, script=None, frequency=False):
    """Plays the messages with these controls over the defaults and compares level (and pitch) with the Mac."""
    graph.set(ORGAN, controls)
    graph.reader.poll(0.4)
    send(messages)
    graph.reader.poll(SETTLE)
    device = read_meter(graph)
    mac = expected(controls, messages, script=script)
    check.near(f"{label}: rms (dB)", device["rms"], mac["rms"], LEVEL_TOLERANCE_DB)
    if frequency:
        check.near(f"{label}: frequency (Hz)", device["frequency"], mac["frequency"], 0.05)
    no_bad_samples(check, device, label)
    notes_off(graph)
    return device["rms"]


def mean_cpu(graph, seconds=CPU_WINDOW):
    start = time.monotonic()
    graph.reader.poll(seconds)
    stats, _ = devicetest.stats_from_log(graph.reader.log, since=start)
    return sum(stats) / len(stats) if stats else float("nan")


def check_cpu(graph, check, defaults, menu):
    before = mean_cpu(graph)
    wire()
    graph.reader.poll(1.5)
    idle = mean_cpu(graph)
    graph.set(ORGAN, dict(defaults, script=menu.index("Full organ")))
    send([(NOTE_ON, note, 100) for note in CHORD])
    graph.reader.poll(1.0)
    chord = mean_cpu(graph)
    check.cpu("the idle organ", idle - before)
    check.cpu("10 notes of Full organ", chord - before)
    check.record(idle == idle and chord == chord, "stats messages for the CPU came")
    notes_off(graph)
    graph.set(ORGAN, defaults)


def check_silence(graph, check):
    graph.reader.poll(0.5)
    check.near("peak before a note (dB)", read_meter(graph)["peak"], FLOOR_DB, 0.0)
    send([(NOTE_ON, 69, 100)])
    graph.reader.poll(0.5)
    check.above("peak of a note (dB)", read_meter(graph)["peak"], -40.0)
    send([(NOTE_OFF, 69, 0)])
    graph.reader.poll(0.5)
    check.near("peak after its release (dB)", read_meter(graph)["peak"], FLOOR_DB, 0.0)


def check_tones(graph, check, defaults, menu):
    single = dict(defaults, user1=0, user2=100, user3=0, user4=0, user5=0)
    level = compare(graph, check, "8' alone, A4", single, [(NOTE_ON, 69, 100)], frequency=True)
    quiet = compare(graph, check, "the same at Vol -20 dB", dict(single, vol=-20), [(NOTE_ON, 69, 100)])
    check.near("what Vol -20 dB takes away (dB)", level - quiet, 20.0, 0.1)
    for area, note in (("pedal", 28), ("lower", 50), ("upper", 84)):
        compare(graph, check, f"Drawbars, {area} area", defaults, [(NOTE_ON, note, 100)])
    for index, name in enumerate(menu):
        if name.startswith("User ") or name in MOVING:
            continue
        # percussion and click are over after the settling time but for the slowest: Bell touch and Odd intervals
        settled = dict(defaults, script=index)
        if name in ("Bell touch", "Odd intervals", "Swell in"):
            settled["user1" if name == "Swell in" else "user3"] = 0
        compare(graph, check, f"{name}, two notes", settled, [(NOTE_ON, 50, 100), (NOTE_ON, 67, 100)])
    graph.set(ORGAN, single)
    graph.reader.poll(0.4)
    send([(CONTROL_CHANGE, 64, 127), (NOTE_ON, 69, 100), (NOTE_OFF, 69, 0)])
    graph.reader.poll(0.5)
    check.near("released under the sustain pedal: rms (dB)", read_meter(graph)["rms"], level, LEVEL_TOLERANCE_DB)
    send([(CONTROL_CHANGE, 64, 0)])
    graph.reader.poll(0.5)
    check.near("after the pedal lifts: peak (dB)", read_meter(graph)["peak"], FLOOR_DB, 0.0)
    graph.set(ORGAN, defaults)


def check_percussion(graph, check, defaults, menu):
    text = SILENT_DRAWBARS + "SetPercussion({on = true, harmonic = 19, ms = 310})\n"
    settings = dict(defaults, script=menu.index("User 8"))
    write_remote(text)
    graph.set(ORGAN, settings)
    graph.reader.poll(RELOAD_WAIT)
    graph.set("meter", {"window": 3.0})
    measure_id = graph.start_measure()
    send([(NOTE_ON, 69, 100)], start_ms=300)
    graph.wait_result(measure_id, 3.0)
    mac = expected(settings, [(NOTE_ON, 69, 100)], settle=0, window=3.0, script=text)
    check.near("peak of the 3rd harmonic percussion (dB)", graph.out("meter", "peak"), mac["peak"], 0.2)
    graph.set("meter", {"window": WINDOW})
    check.near("peak when it has decayed, the key still held (dB)", read_meter(graph)["peak"], FLOOR_DB, 0.0)
    notes_off(graph)
    graph.set(ORGAN, defaults)


def check_mpe(graph, check, defaults, menu):
    script = menu.index("Four corners")
    rest = dict(defaults, script=script)
    held = [(NOTE_ON | 1, 64, 100), (NOTE_ON | 2, 71, 100)]
    pressed = held + [(CHANNEL_PRESSURE | 1, 127), (CONTROL_CHANGE | 2, 74, 127)]
    compare(graph, check, "Four corners at rest, MPE off", rest, held)
    both = compare(graph, check, "with pressure and Y, MPE off", rest, pressed)
    graph.set(ORGAN, {"mpe": 1})
    own = compare(graph, check, "with pressure and Y, MPE on", dict(rest, mpe=1), pressed)
    check.record(abs(both - own) > 0.3, f"MPE keeps them with their fingers: {both:.2f} dB off, {own:.2f} dB on")
    slid = dict(defaults, user1=0, user2=100, user3=0, user4=0, user5=0, mpe=1, mpeBend=1, bendRange=24)
    bend = 8192 + 8191 // 24
    compare(graph, check, "G#4 slid up to A4, bend range 24", slid,
            [(NOTE_ON | 1, 68, 100), (PITCH_BEND | 1, bend & 0x7F, bend >> 7)], frequency=True)
    compare(graph, check, "G#4 up to A4 with the pitch wheel, no MPE", dict(slid, mpe=0),
            [(NOTE_ON, 68, 100), (PITCH_BEND, bend & 0x7F, bend >> 7)], frequency=True)
    compare(graph, check, "G4 stepped up to A4 with CC 2, no MPE", dict(slid, mpe=0, bendRange=12),
            [(NOTE_ON, 67, 100), (CONTROL_CHANGE, 2, 127)], frequency=True)
    compare(graph, check, "an MPE finger with Bend mode off: G#4", dict(slid, mpeBend=0),
            [(NOTE_ON | 1, 68, 100), (PITCH_BEND | 1, bend & 0x7F, bend >> 7)], frequency=True)
    graph.set(ORGAN, defaults)


def write_remote(text):
    path = f"{USER_FOLDER}/{TEST_SLOT}.lua"
    subprocess.run(["ssh", *modui.SSH_OPTS, f"root@{modui.HOST}", f"mkdir -p {USER_FOLDER} && cat > {path}"],
                   input=text, text=True, check=True, timeout=30)


def read_remote(suffix):
    return modui.ssh(f"cat {USER_FOLDER}/{TEST_SLOT}{suffix} 2>/dev/null; true")


def program_change(graph, program):
    """Sends a program change on channel 1; returns the values the plugin had the host set the Script setting to."""
    since = time.monotonic()
    modui.midi_send([(20, [PROGRAM_CHANGE, program])])
    graph.reader.poll(RELOAD_WAIT)
    prefix = f"param_set /graph/{ORGAN} script "
    return [float(message.split()[-1]) for arrival, message in graph.reader.log
            if arrival >= since and message.startswith(prefix)]


def check_scripts(graph, check, defaults, menu):
    listing = modui.ssh(f"ls {BUNDLE_FOLDER}/scripts 2>&1; true").split()
    factory = [entry for entry in menu if not entry.startswith("User ")]
    missing = [entry for entry in factory if f"{file_of(entry)}.lua" not in listing]
    check.record(not missing, f"the bundle ships the {len(factory)} factory scripts (missing: {missing})")
    check.record({"organ.lua", "API.md", "constants.lua", "AGENTS.md"} <= set(listing), "and library and documents")
    settings = dict(defaults, script=menu.index("User 8"))
    levels = {}
    for position in (8, 4):
        text = SILENT_DRAWBARS + f"SetDrawbars(Area.Upper, {{d3 = {position}}})\n"
        write_remote(text)
        graph.reader.poll(RELOAD_WAIT)
        levels[position] = compare(graph, check, f"user script with 8' at {position}", settings, [(NOTE_ON, 69, 100)],
                                   script=text)
        check.near("its script status", graph.out(ORGAN, "scriptStatus"), 1.0, 0.0)
    graph.set(ORGAN, dict(settings, script=0))
    graph.reader.poll(0.5)
    user = menu.index("User 8")
    shown = program_change(graph, user)
    check.record(shown == [user], f"program change {user} sets Script to User 8 in mod-ui (param_set {shown})")
    send([(NOTE_ON, 69, 100)])
    graph.reader.poll(0.5)
    check.near("the user script sounds: rms (dB)", read_meter(graph)["rms"], levels[4], LEVEL_TOLERANCE_DB)
    notes_off(graph)
    shown = program_change(graph, len(menu))
    check.record(shown == [], f"program change {len(menu)} changes nothing (param_set {shown})")
    shown = program_change(graph, 0)
    check.record(shown == [0], f"program change 0 sets Script to {menu[0]} (param_set {shown})")
    program_change(graph, user)
    check.near("the edit was reloaded: four steps (dB)", levels[8] - levels[4], 12.0, 0.2)
    write_remote("SetDrawbars(Area.Upper, {d3 = \n")
    graph.reader.poll(RELOAD_WAIT)
    check.near("script status of a broken file", graph.out(ORGAN, "scriptStatus"), 3.0, 0.0)
    check.record(f"{TEST_SLOT}.lua" in read_remote(".log") or "user-8" in read_remote(".log"), "the log names the file")
    send([(NOTE_ON, 69, 100)])
    graph.reader.poll(0.5)
    check.near("the sound stays: rms (dB)", read_meter(graph)["rms"], levels[4], LEVEL_TOLERANCE_DB)
    notes_off(graph)
    graph.set(ORGAN, defaults)


def check_extremes(graph, check, ranges, defaults, menu):
    graph.set(ORGAN, defaults)
    send([(NOTE_ON | (i % 3), note, 100) for i, note in enumerate(CHORD[:8])])
    send([(CHANNEL_PRESSURE | 1, 127), (CONTROL_CHANGE | 2, 74, 127)])
    graph.reader.poll(0.5)
    graph.set("meter", {"window": 0.5})
    for symbol, bounds in ranges.items():
        if symbol == "script":
            continue
        for value in bounds:
            graph.set(ORGAN, {symbol: value})
            graph.reader.poll(0.2)
            no_bad_samples(check, read_meter(graph, 0.5), f"{symbol} = {value}")
        graph.set(ORGAN, {symbol: defaults[symbol]})
    for index, name in enumerate(menu):
        if not name.startswith("User "):
            graph.set(ORGAN, {"script": index})
            graph.reader.poll(0.3)
            no_bad_samples(check, read_meter(graph, 0.5), f"script {name}")
            check.near(f"script {name}: status", graph.out(ORGAN, "scriptStatus"), 1.0, 0.0)
    check.near("events and commands dropped", graph.out(ORGAN, "dropped"), 0.0, 0.0)
    graph.set("meter", {"window": WINDOW})
    notes_off(graph)
    graph.set(ORGAN, defaults)


def check_addressing(check):
    knobs = (("user1", "Colour", 0.0, 100.0, 50.0), ("user2", "Shape", 0.0, 100.0, 50.0),
             ("vol", "Vol", -40.0, 12.0, 0.0))
    for i, (symbol, label, low, high, value) in enumerate(knobs):
        modui.address(f"/graph/{ORGAN}/{symbol}", f"/hmi/knob{i + 1}", label, low, high, value, 101)
    fresh = modui.WebSocket()  # a new client gets the whole state, hw_map messages included
    try:
        maps = {modui.parse_hw_map(message) for message in fresh.drain(2.0)}
    finally:
        fresh.close()
    for i, (symbol, *_) in enumerate(knobs):
        check.record((ORGAN, symbol, f"/hmi/knob{i + 1}") in maps, f"hw_map: knob {i + 1} -> {symbol}")


def run(restore, selected):
    missing = devicetest.missing_plugins(["meter", ORGAN])
    if missing:
        print(f"{PREFIX}: not installed: {missing} (tools/jp.py test-device {ORGAN} deploys them)")
        return 1
    subprocess.run(["cmake", "--build", str(REPO_DIR / "build-tests"), "--target", "jaysorgan_expected"], check=True,
                   capture_output=True)
    ranges, defaults, menu = blueprint()
    check = devicetest.Check(PREFIX)
    saved = {suffix: read_remote(suffix) for suffix in (".lua", ".log")}
    with modui.preserved_pedalboard(restore) as board:
        print(f"{PREFIX}: pedalboard before the test: {board or '(none)'}")
        cursor = devicetest.journal_cursor()
        modui.reset()
        modui.add_plugin("meter", URI_BASE + "meter", x=650, y=200)
        graph = devicetest.Graph()
        start = time.monotonic()
        processing = start
        step_starts = []
        try:
            graph.set("meter", {"window": WINDOW})
            graph.reader.poll(1.0)
            if "cpu" in selected:
                print(f"{PREFIX}: cpu ...", flush=True)
                check_cpu(graph, check, defaults, menu)
            else:  # the cpu step is the one that adds the organ to the graph
                wire()
                graph.reader.poll(1.5)
            processing = time.monotonic()
            steps = {
                "silence": lambda: check_silence(graph, check),
                "tones": lambda: check_tones(graph, check, defaults, menu),
                "percussion": lambda: check_percussion(graph, check, defaults, menu),
                "mpe": lambda: check_mpe(graph, check, defaults, menu),
                "scripts": lambda: check_scripts(graph, check, defaults, menu),
                "extremes": lambda: check_extremes(graph, check, ranges, defaults, menu),
            }
            for name in (name for name in selected if name != "cpu"):
                print(f"{PREFIX}: {name} ...", flush=True)
                step_starts.append((time.monotonic(), name))
                try:
                    steps[name]()
                except modui.DeviceError as error:
                    check.record(False, f"{name}: {error}")
            print(f"{PREFIX}: wrap up ...", flush=True)
            graph.reader.poll(1.0)
        finally:
            log = graph.save_log(f"{PREFIX}.log", start)
            graph.close()
            if saved[".lua"]:
                write_remote(saved[".lua"])
            else:
                modui.ssh(f"rm -f {USER_FOLDER}/{TEST_SLOT}.lua {USER_FOLDER}/{TEST_SLOT}.log; true")
        devicetest.judge_xruns(check, graph.reader.log, processing, steps=step_starts)
        lines = devicetest.journal_lines(cursor)
        problems = devicetest.journal_problems(lines)
        check.record(not problems, f"jack2 journal: {len(problems)} problem lines among {len(lines)} during the run")
        for line in problems[:10]:
            check.info(f"journal: {line}")
        # the board for playing: a fresh organ on the audio outputs and the hardware knobs
        try:
            modui.remove_plugin(ORGAN)
            wire()
            if not audible:
                modui.connect(f"{ORGAN}/out", "playback_1")
                modui.connect(f"{ORGAN}/out", "playback_2")
            check_addressing(check)
        except modui.DeviceError as error:
            check.record(False, f"board for playing: {error}")
    check.info(f"raw messages: {log}")
    if len(selected) < len(STEPS):
        check.info(f"partial run, steps: {', '.join(selected)} (the full run is without --steps)")
    check.info("previous pedalboard restored" if restore
               else "board left loaded for playing (knob 1 = Colour, knob 2 = Shape, knob 3 = Vol)")
    return check.report(PREFIX)


def main(argv=None):
    global audible
    parser = argparse.ArgumentParser(description=__doc__.split("\n\n")[0])
    parser.add_argument("--restore", action="store_true", help="reload the previous pedalboard afterwards")
    parser.add_argument("--steps", help=f"run only these steps, comma separated: {', '.join(STEPS)}")
    parser.add_argument("--mute", action="store_true", help="do not connect the organ to the audio outputs")
    args = parser.parse_args(argv)
    audible = not args.mute
    try:
        selected = devicetest.select_steps(args.steps, STEPS)
    except ValueError as error:
        parser.error(str(error))
    return run(args.restore, selected)


if __name__ == "__main__":
    sys.exit(main())
