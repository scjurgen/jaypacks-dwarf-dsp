#!/usr/bin/env python3
"""Device integration test of chronochroma on the Dwarf (`docs/plans/chronochroma.md`, Chronochroma step 5; MIDI: Chronochroma MIDI step 6).

Needs siggen, meter and chronochroma installed (tools/jp.py test-device chronochroma deploys them)
and the Mac test build for the expected module levels (build-tests, target chronochroma_expected).
Empties the graph and builds
  siggen/out -> chronochroma/in, chronochroma/outL -> meter/signal, siggen/out -> meter/reference
  chronochroma/outR -> meterR/signal, chronochroma/outL -> meterR/reference
  mod-ui's MIDI input (mod-midi-merger) -> chronochroma/midiIn
(nothing goes to the audio outputs; MIDI is played into the Dwarf through the ALSA sequencer,
tools/device_tests/alsa_midi_send.py), then checks with the meters' readings:
  - CPU: mod-ui's CPU with chronochroma at its defaults against the same graph before it was added (reported, no
    ceiling: tools/jp.py perf measures the plugin alone),
  - Mix 0 gives exactly the input; bypass on gives exactly the input, off does not,
  - tap arrival on its exact sample at the board tempo, which the test sets through mod-ui (transport-bpm 120 and 90):
    tap 1 alone at 1/4, hard left, wet only, so the left output is the input delayed by the tap; two sines whose
    periods divide that delay leave no difference to the input only if the delay is exactly the note value
    (100 and 202 Hz at 120 bpm, 150 and 151.5 Hz at 90 bpm: a delay that fits both is a multiple of 24000 and
    32000 samples), a tempo the tap does not follow leaves a large difference,
  - the level of white noise through tap 1 with each module (Off, Filter, Ring, Comb, Comb Odd at A4, Amount 50 %)
    against the pedal on the Mac (chronochroma_expected),
  - every control at its minimum and at its maximum, every module at Amount 100 % with feedback 100 % on the default
    tap times, module changes every 100 ms and silence after noise give no non-finite and no denormal samples,
  - MIDI, with a constant input through tap 1 on Ring at Amount 0 (the left output is then the carrier, at the tap's
    pitch): a note-on alone leaves the tap at A4, its note-off tunes it (E4) and sets its level by the velocity
    (64 against 127: -5.95 dB); a chord of two puts its second note on tap 2 (tap 2 hard left, tap 1 hard right);
    CC 17 (Amount) turns the carrier from sine to square (crest factor 3.01 to 1.50 dB, the band-limited square of
    the wavetable at A4, measured on the Mac), CC 19 (Pan) moves tap 1 off the
    left output and the port takes over again once its value changes; CC 120 (All Sound Off) ends feedback repeats
    at once; whether a bypass clears them too (mod-host sends CC 120 to a bypassed plugin's MIDI input) is reported,
  - knob 1 -> feedback, knob 2 -> mix and footswitch B -> bypass addressed, confirmed by mod-ui's hw_map messages,
  - xruns unchanged while the graph processes, no problem lines in the jack2 journal,
then leaves the board loaded with the addressing (with --restore: reloads the previous pedalboard). Raw messages go
to build-dwarf/scratch/test_chronochroma.log.

Usage:
  test_chronochroma.py [--restore]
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

PREFIX = "test_chronochroma"
SAMPLE_RATE = 48000.0
EXPECTED_TOOL = REPO_DIR / "build-tests" / "tests" / "host" / "chronochroma_expected"
CHRONOCHROMA_JSON = REPO_DIR / "plugins" / "chronochroma" / "chronochroma.json"
# smoothers (20 ms) snap to the target once less than 1e-7 is left: about 0.34 s after a full jump
SETTLE_EXACT = 1.0
MODULES = ["Off", "Filter", "Ring", "Comb", "Comb Odd"]
MODULE_NOTE, MODULE_OCTAVE, MODULE_AMOUNT = 9, 3, 50  # A4, 50 %
LEVEL_SETTLE = 2.0
LEVEL_WINDOW = 6.0
# the level of noise over 6 s scatters between noise sequences; a comb passes narrow bands, so it scatters more
LEVEL_TOLERANCE_DB = {"Off": 0.05, "Filter": 0.3, "Ring": 0.3, "Comb": 0.5, "Comb Odd": 0.5}
TIME_QUARTER = 10  # 1/4 on a tap's Time (an index into the note values, 0 is 1/32 T)
TIME_EIGHTH = 7
TIME_SIXTEENTH = 4
STEP = 7.0  # siggen: 0 for one period of its frequency, then the level (a constant input)
NOTE_ON, NOTE_OFF, CONTROL_CHANGE = 0x90, 0x80, 0xB0
E4, C4, G4 = 64, 60, 67
FREQUENCY_TOLERANCE = 0.005  # relative, the meter's zero-crossing count over its window
VELOCITY_DB = 20.0 * __import__("math").log10(64.0 / 127.0)
# (board tempo, sines whose periods divide the 1/4 delay at that tempo)
ARRIVALS = [(120, (100.0, 202.0)), (90, (150.0, 151.5))]
EXACT_LIMIT_DB = -90.0
MISMATCH_DB = -40.0


def expected_levels():
    """{module: level of noise through tap 1 relative to the input in dB} from the pedal on the Mac."""
    if not EXPECTED_TOOL.exists():
        subprocess.run(["cmake", "--build", str(REPO_DIR / "build-tests"), "--target", "chronochroma_expected"],
                       check=True, capture_output=True)
    text = subprocess.run([str(EXPECTED_TOOL), str(SAMPLE_RATE), str(LEVEL_SETTLE), str(LEVEL_WINDOW),
                           str(MODULE_NOTE), str(MODULE_OCTAVE), str(MODULE_AMOUNT)],
                          check=True, capture_output=True, text=True).stdout
    return json.loads(text)["moduleLevelDb"]


def chronochroma_controls():
    desc = jpgen.validate(jpgen.load(CHRONOCHROMA_JSON))
    return {port["symbol"]: jpgen.control_range(port) for port in desc["ports-control"]}, \
        {port["symbol"]: port["default"] for port in desc["ports-control"]}


def tap1_alone(defaults, time_value, **extra):
    """Tap 1 alone (the others at level 0), level 100 %, hard left (the left output is the tap), feedback 0, wet
    only."""
    values = dict(defaults, mix=100, feedback=0, t1Time=time_value, t1Level=100, t1Pan=-100, t2Level=0, t3Level=0,
                  t4Level=0)
    values.update(extra)
    return values


def board_tempo(graph, bpm):
    graph.ws.send(f"transport-bpm {bpm}")
    graph.reader.poll(0.3)


def no_bad_samples(check, graph, what):
    check.near(f"{what}: non-finite samples", graph.out("meter", "nonFinite"), 0.0, 0.0)
    check.near(f"{what}: denormal samples", graph.out("meter", "denormals"), 0.0, 0.0)


def check_exact(graph, check, defaults):
    window = 1.0
    graph.set("siggen", {"waveform": WHITE_NOISE, "level": -12, "on": 1})
    graph.set("meter", {"window": window})
    graph.set("chronochroma", dict(defaults, mix=0, feedback=100))
    graph.reader.poll(SETTLE_EXACT)
    graph.measure(window)
    check.near("mix 0: left diff peak dB (output = input)", graph.out("meter", "diffPeak"), FLOOR_DB, 0.0)
    graph.set("chronochroma", defaults)
    graph.bypass("chronochroma", True)
    graph.reader.poll(SETTLE_EXACT)
    graph.measure(window)
    check.near("bypass on: left diff peak dB (output = input)", graph.out("meter", "diffPeak"), FLOOR_DB, 0.0)
    graph.bypass("chronochroma", False)
    graph.reader.poll(SETTLE_EXACT)
    graph.measure(window)
    check.above("bypass off: left diff peak dB", graph.out("meter", "diffPeak"), -40.0)


def check_arrivals(graph, check, defaults):
    window = 1.0
    graph.set("meter", {"window": window})
    graph.set("chronochroma", tap1_alone(defaults, TIME_QUARTER))
    for bpm, frequencies in ARRIVALS:
        board_tempo(graph, bpm)
        delay = round(60.0 / bpm * SAMPLE_RATE)
        for hz in frequencies:
            graph.set("siggen", {"waveform": SINE, "frequency": hz, "level": -6})
            graph.reader.poll(delay / SAMPLE_RATE + 0.5)
            graph.measure(window)
            check.below(f"board tempo {bpm}: tap 1/4 ({delay} samples) over {hz} Hz, diff peak dB (exact delay)",
                        graph.out("meter", "diffPeak"), EXACT_LIMIT_DB)
    # the sines of 90 bpm against a delay of 120 bpm: the tap must have moved with the tempo
    board_tempo(graph, 120)
    graph.set("siggen", {"waveform": SINE, "frequency": 151.5, "level": -6})
    graph.reader.poll(1.0)
    graph.measure(window)
    check.above("board tempo back to 120: 151.5 Hz no longer fits, diff peak dB", graph.out("meter", "diffPeak"),
                MISMATCH_DB)
    graph.set("chronochroma", defaults)


def check_module_levels(graph, check, defaults, expected):
    graph.set("siggen", {"waveform": WHITE_NOISE, "level": -12})
    graph.set("meter", {"window": LEVEL_WINDOW})
    for module, name in enumerate(MODULES):
        graph.set("chronochroma", tap1_alone(defaults, TIME_EIGHTH, t1Module=module, t1Note=MODULE_NOTE,
                                             t1Octave=MODULE_OCTAVE, t1Amount=MODULE_AMOUNT))
        graph.reader.poll(LEVEL_SETTLE)
        graph.measure(LEVEL_WINDOW)
        rms = graph.out("meter", "rms")
        reference = graph.out("meter", "refRms")
        level = None if rms is None or reference is None else rms - reference
        check.near(f"{name} at A4, Amount 50 %: level of noise - input dB (Mac {expected[name]:.3f})", level,
                   expected[name], LEVEL_TOLERANCE_DB[name])
        no_bad_samples(check, graph, f"noise through {name}")
    graph.set("chronochroma", defaults)


def check_changes_and_extremes(graph, check, ranges, defaults):
    window = 2.0
    graph.set("siggen", {"waveform": WHITE_NOISE, "level": -12})
    graph.set("meter", {"window": window})
    graph.set("chronochroma", tap1_alone(defaults, TIME_EIGHTH))
    graph.reader.poll(1.0)
    measure_id = graph.start_measure()
    index = 0
    end = time.monotonic() + window + 5.0
    while graph.out("meter", "resultId") != measure_id and time.monotonic() < end:
        graph.set("chronochroma", {"t1Module": index % len(MODULES), "t1Octave": index % 9})
        index += 1
        graph.reader.poll(0.1)
    graph.wait_result(measure_id, window)
    no_bad_samples(check, graph, f"module and octave changes every 100 ms ({index} changes)")
    for side, pick in (("minimum", 0), ("maximum", 1)):
        graph.set("chronochroma", {symbol: limits[pick] for symbol, limits in ranges.items()})
        graph.reader.poll(2.0)
        graph.measure(window)
        no_bad_samples(check, graph, f"every control at its {side}")
        check.below(f"every control at its {side}: peak dB", graph.out("meter", "peak"), 20.0)
        check.info(f"every control at its {side}: peak {graph.out('meter', 'peak')} dB")
    # at their maximum every pan is hard right, so the left output (the meter) carries no tap: the modules at their
    # extremes again, on the default tap times and pans (tap 4 switched on), with feedback 100 % into the clamp
    graph.set("chronochroma", dict(defaults, feedback=100, t4Level=50, t1Module=1, t2Module=2, t3Module=3,
                                   t4Module=4, t1Amount=100, t2Amount=100, t3Amount=100, t4Amount=100, t1Octave=8,
                                   t2Octave=8, t3Octave=8, t4Octave=0, t1Note=11, t2Note=11, t3Note=11, t4Note=0))
    graph.reader.poll(2.0)
    graph.measure(window)
    no_bad_samples(check, graph, "every module at Amount 100 %, octave 9 (tap 4: C1), feedback 100 %")
    check.below("every module at Amount 100 %, feedback 100 %: peak dB", graph.out("meter", "peak"), 20.0)
    check.info(f"every module at Amount 100 %, feedback 100 %: peak {graph.out('meter', 'peak')} dB")
    graph.set("chronochroma", dict(defaults, feedback=100, t1Module=3, t2Module=4, t3Module=1, t1Amount=100,
                                   t2Amount=100, t3Amount=95))
    graph.reader.poll(2.0)
    graph.set("siggen", {"waveform": SILENCE})
    graph.reader.poll(1.0)
    graph.measure(window)
    no_bad_samples(check, graph, "silence after noise at feedback 100 % with combs and filter")
    graph.set("chronochroma", defaults)


def measure_left(graph, window, settle):
    graph.reader.poll(settle)
    graph.measure(window)
    return graph.out("meter", "frequency"), graph.out("meter", "rms")


def check_midi(graph, check, defaults):
    """Notes, control changes and All Sound Off through mod-ui's MIDI input (the ALSA sequencer, about 1 ms timing)."""
    window = 1.0
    graph.set("meter", {"window": window})
    graph.set("siggen", {"waveform": STEP, "frequency": 1000, "level": -6})
    ring = tap1_alone(defaults, TIME_SIXTEENTH, t1Module=2, t1Amount=0)
    graph.set("chronochroma", ring)
    frequency, _ = measure_left(graph, window, 1.0)
    check.near("ring at the default A4: frequency Hz", frequency, 440.0, 440.0 * FREQUENCY_TOLERANCE)
    modui.midi_send([(5, [NOTE_ON | 1, E4, 127])])
    frequency, _ = measure_left(graph, window, 0.3)
    check.near("note-on E4 alone (channel 2): the tap stays at A4, Hz", frequency, 440.0,
               440.0 * FREQUENCY_TOLERANCE)
    modui.midi_send([(5, [NOTE_OFF | 1, E4, 0])])
    frequency, loud = measure_left(graph, window, 0.3)
    check.near("note-off E4: the tap at E4, Hz", frequency, 329.628, 329.628 * FREQUENCY_TOLERANCE)
    modui.midi_send([(5, [NOTE_ON, E4, 64]), (30, [NOTE_OFF, E4, 0])])
    _, soft = measure_left(graph, window, 0.3)
    level = None if loud is None or soft is None else soft - loud
    check.near(f"velocity 64 against 127: level dB (theory {VELOCITY_DB:.2f})", level, VELOCITY_DB, 0.05)

    # a chord of two: C4 then G4, released; tap 2 (hard left) gets the second note, tap 1 (hard right) the first
    graph.set("chronochroma", dict(ring, t1Pan=100, t2Level=100, t2Pan=-100, t2Time=TIME_SIXTEENTH, t2Module=2,
                                   t2Amount=0))
    modui.midi_send([(5, [NOTE_ON, C4, 127]), (30, [NOTE_ON, G4, 127]), (300, [NOTE_OFF, C4, 0]),
                     (330, [NOTE_OFF, G4, 0])])
    frequency, _ = measure_left(graph, window, 0.3)
    check.near("chord C4, G4 released: tap 2 at the second note G4, Hz", frequency, 391.995,
               391.995 * FREQUENCY_TOLERANCE)

    # control changes on tap 1 (any channel)
    graph.set("chronochroma", ring)
    graph.reader.poll(0.5)
    graph.measure(window)
    sine_crest = graph.out("meter", "crest")
    modui.midi_send([(5, [CONTROL_CHANGE | 5, 17, 127])])
    graph.reader.poll(0.3)
    graph.measure(window)
    square_crest = graph.out("meter", "crest")
    check.near("ring at Amount 0 (sine): crest dB", sine_crest, 3.01, 0.1)
    check.near("CC 17 = 127 (Amount 100 %, band-limited square): crest dB (Mac 1.50)", square_crest, 1.50, 0.2)
    modui.midi_send([(5, [CONTROL_CHANGE | 9, 19, 127])])
    _, right = measure_left(graph, window, 0.3)
    check.below("CC 19 = 127 (tap 1 hard right): left output dB", right, -90.0)
    graph.set("chronochroma", {"t1Pan": -99})
    _, back = measure_left(graph, window, 0.3)
    check.above("t1Pan port moved to -99: the tap is back on the left, dB", back, -20.0)

    # All Sound Off ends the feedback repeats at once
    graph.set("chronochroma", tap1_alone(defaults, TIME_EIGHTH, feedback=90, fbTime=TIME_QUARTER))
    graph.set("siggen", {"waveform": WHITE_NOISE, "level": -12})
    graph.reader.poll(1.0)
    graph.set("siggen", {"waveform": SILENCE})
    graph.reader.poll(0.2)
    graph.measure(window)
    check.above("feedback 90 % after the input stops: repeats, peak dB", graph.out("meter", "peak"), -40.0)
    modui.midi_send([(5, [CONTROL_CHANGE, 120, 0])])
    graph.reader.poll(0.2)
    graph.measure(window)
    check.near("CC 120 (All Sound Off): silent, peak dB", graph.out("meter", "peak"), FLOOR_DB, 0.0)

    # a bypass: mod-host sends all sound off to the MIDI input of a bypassed plugin (docs/device.md); reported only
    graph.set("siggen", {"waveform": WHITE_NOISE, "level": -12})
    graph.reader.poll(1.0)
    graph.set("siggen", {"waveform": SILENCE})
    graph.reader.poll(0.2)
    graph.bypass("chronochroma", True)
    graph.reader.poll(0.3)
    graph.bypass("chronochroma", False)
    graph.reader.poll(0.2)
    graph.measure(window)
    peak = graph.out("meter", "peak")
    check.info(f"bypass on and off during feedback repeats: peak {peak} dB afterwards "
               f"({'cleared' if peak is not None and peak <= FLOOR_DB else 'the repeats go on'})")
    graph.set("chronochroma", defaults)


def check_cpu(graph, check, baseline_window, defaults):
    """Mean CPU before and after chronochroma joins the graph (siggen and the meters run in both). Returns the time
    from which the graph only processes (no more plugins added)."""
    graph.set("siggen", {"waveform": WHITE_NOISE, "level": -12})
    start = time.monotonic()
    graph.reader.poll(baseline_window)
    before, _ = devicetest.stats_from_log(graph.reader.log, since=start)
    modui.add_plugin("chronochroma", URI_BASE + "chronochroma", x=350, y=200)
    modui.connect("siggen/out", "chronochroma/in")
    modui.connect("chronochroma/outL", "meter/signal")
    modui.connect("chronochroma/outR", "meterR/signal")
    modui.connect("chronochroma/outL", "meterR/reference")
    modui.connect("midi_merger_out", "chronochroma/midiIn")
    graph.set("chronochroma", defaults)
    graph.reader.poll(1.0)
    start = time.monotonic()
    graph.reader.poll(baseline_window)
    after, _ = devicetest.stats_from_log(graph.reader.log, since=start)
    if not before or not after:
        check.record(False, "no stats messages for the CPU comparison")
        return start
    mean_before = sum(before) / len(before)
    mean_after = sum(after) / len(after)
    check.info(f"cpu without chronochroma {mean_before:.1f} %, with chronochroma (defaults) {mean_after:.1f} %")
    check.cpu("chronochroma", mean_after - mean_before)
    return start


def check_addressing(check):
    modui.address("/graph/chronochroma/feedback", "/hmi/knob1", "Feedback", 0.0, 100.0, 35.0, 101)
    modui.address("/graph/chronochroma/mix", "/hmi/knob2", "Mix", 0.0, 100.0, 50.0, 101)
    modui.address("/graph/chronochroma/:bypass", "/hmi/footswitch1", "Chronochroma", 0.0, 1.0, 0.0, 33)
    fresh = modui.WebSocket()  # a new client gets the whole state, hw_map messages included
    try:
        maps = {modui.parse_hw_map(message) for message in fresh.drain(2.0)}
    finally:
        fresh.close()
    check.record(("chronochroma", "feedback", "/hmi/knob1") in maps, "hw_map: knob 1 -> chronochroma feedback")
    check.record(("chronochroma", "mix", "/hmi/knob2") in maps, "hw_map: knob 2 -> chronochroma mix")
    check.record(("chronochroma", ":bypass", "/hmi/footswitch1") in maps, "hw_map: footswitch B -> chronochroma bypass")


def run(restore):
    missing = devicetest.missing_plugins(["siggen", "meter", "chronochroma"])
    if missing:
        print(f"{PREFIX}: not installed: {missing} (tools/jp.py test-device chronochroma deploys them)")
        return 1
    expected = expected_levels()
    ranges, defaults = chronochroma_controls()
    # the board sets the tempo: the port follows the board, not the value sent with the others
    defaults.pop("tempo")
    ranges.pop("tempo")
    check = devicetest.Check(PREFIX)
    with modui.preserved_pedalboard(restore) as board:
        print(f"{PREFIX}: pedalboard before the test: {board or '(none)'}")
        cursor = devicetest.journal_cursor()
        modui.reset()
        modui.add_plugin("siggen", URI_BASE + "siggen", x=50, y=200)
        modui.add_plugin("meter", URI_BASE + "meter", x=650, y=100)
        modui.add_plugin("meterR", URI_BASE + "meter", x=650, y=400)
        modui.connect("siggen/out", "meter/reference")
        graph = devicetest.Graph()
        start = time.monotonic()
        try:
            graph.reader.poll(1.0)
            board_tempo(graph, 120)
            print(f"{PREFIX}: cpu ...", flush=True)
            processing = check_cpu(graph, check, 5.0, defaults)
            steps = [
                ("exact outputs", lambda: check_exact(graph, check, defaults)),
                ("tap arrivals at the board tempo", lambda: check_arrivals(graph, check, defaults)),
                ("module levels", lambda: check_module_levels(graph, check, defaults, expected)),
                ("changes and extremes", lambda: check_changes_and_extremes(graph, check, ranges, defaults)),
                ("MIDI", lambda: check_midi(graph, check, defaults)),
                ("addressing", lambda: check_addressing(check)),
            ]
            for name, step in steps:
                print(f"{PREFIX}: {name} ...", flush=True)
                try:
                    step()
                except modui.DeviceError as error:
                    check.record(False, f"{name}: {error}")
            board_tempo(graph, 120)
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
    check.info("previous pedalboard restored" if restore
               else "test board left loaded (knob 1 = feedback, knob 2 = mix, footswitch B = bypass)")
    return check.report(PREFIX)


def main(argv=None):
    parser = argparse.ArgumentParser(description=__doc__.split("\n\n")[0])
    parser.add_argument("--restore", action="store_true", help="reload the previous pedalboard afterwards")
    args = parser.parse_args(argv)
    return run(args.restore)


if __name__ == "__main__":
    sys.exit(main())
