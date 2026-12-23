#!/usr/bin/env python3
"""Device integration test of siggen's MIDI on the Dwarf (`docs/plans/midi-sysex.md`, "MIDI SysEx" step 5).

Needs siggen 0.2.0 and the probe 0.2.0 or later installed (tools/jp.py test-device siggen deploys siggen; the probe:
tools/jp.py deploy probe). Empties the graph and builds
  mod-ui's MIDI input (mod-midi-merger) -> siggen/midiIn
  siggen/midiOut -> probe/midiIn
(siggen has no audio input and its audio goes nowhere; commands are played into the Dwarf through the ALSA sequencer,
tools/device_tests/alsa_midi_send.py, the path that carries SysEx on the device, docs/device.md). The probe counts the
SysEx messages that siggen writes (its own test format does not match them, so they count as "bad": only the events,
the bytes and the length of the last one are used). Checks, with a one shot sweep of 1 s at 48 kHz, whose messages
are known exactly (docs/midi-sysex.md: Start 34 bytes, Progress 27 bytes at 4800 sample steps, Sweep end 22 bytes):
  - a restart through the restart port gives Start, 9 Progress and Sweep end: 11 events, 299 bytes, the last one of
    22 bytes, none dropped by the probe's MIDI output,
  - a note, a controller, a SysEx of the probe's test format, a SysEx of another manufacturer and a Progress message
    sent to siggen change nothing (no events, the restart id stays),
  - the Restart command (SysEx, id 5) restarts it: the same 11 events and 299 bytes and the restart id 5 on the port,
  - the Restart command with an id above 16777215 and the one with a damaged checksum are ignored,
  - xruns unchanged while the graph processes, no problem lines in the jack2 journal,
then leaves the board loaded (with --restore: reloads the previous pedalboard). Raw messages go to
build-dwarf/scratch/test_siggen.log.

Usage:
  test_siggen.py [--restore]
"""

import argparse
import sys
import time
from pathlib import Path

import devicetest
from devicetest import URI_BASE, modui

sys.path.insert(0, str(Path(__file__).resolve().parent.parent))
import sysex  # noqa: E402
import sysex_test_message  # noqa: E402

PREFIX = "test_siggen"
PLUGIN = "siggen"
PROBE = "probe"
SWEEP_SECONDS = 1.0
SWEEP_EVENTS = 11  # Start, 9 Progress (every 4800 samples), Sweep end
SWEEP_BYTES = 34 + 9 * 27 + 22
WAIT = SWEEP_SECONDS + 1.5
SETTLE = 0.8


def counters(graph):
    """The probe's SysEx counters as numbers; an output mod-ui never reported is 0."""
    return {name: graph.out(PROBE, name) or 0.0
            for name in ("sysexEvents", "sysexBytes", "sysexLength", "midiDropped")}


def difference(now, before):
    return {name: now[name] - before[name] for name in now}


def settled(graph, seconds):
    graph.reader.poll(seconds)
    return counters(graph)


def build_graph(graph):
    modui.add_plugin(PLUGIN, URI_BASE + PLUGIN)
    modui.add_plugin(PROBE, URI_BASE + PROBE, x=400)
    modui.connect("midi_merger_out", f"{PLUGIN}/midiIn")
    modui.connect(f"{PLUGIN}/midiOut", f"{PROBE}/midiIn")
    graph.set(PLUGIN, {"waveform": 6, "frequency": 100, "sweepEnd": 10000, "sweepTime": SWEEP_SECONDS,
                       "sweepMode": 1, "level": -30})
    settled(graph, WAIT)  # what the plugin was already sending ends with the one shot sweep


def check_restart_port(graph, check):
    before = settled(graph, 0.2)
    graph.set(PLUGIN, {"restart": 1})
    now = settled(graph, WAIT)
    delta = difference(now, before)
    check.record(delta["sysexEvents"] == SWEEP_EVENTS,
                 f"restart port: {delta['sysexEvents']:.0f} SysEx events (expected {SWEEP_EVENTS}: Start, 9 Progress, "
                 f"Sweep end)")
    check.record(delta["sysexBytes"] == SWEEP_BYTES, f"restart port: {delta['sysexBytes']:.0f} bytes (expected "
                                                      f"{SWEEP_BYTES})")
    check.record(now["sysexLength"] == 22,
                 f"the last message has {now['sysexLength']:.0f} bytes (expected 22: Sweep end)")
    check.record(now["midiDropped"] == 0, f"probe's MIDI output dropped {now['midiDropped']:.0f} messages")
    check.record(graph.out(PLUGIN, "restartId") == 1, f"restartId = {graph.out(PLUGIN, 'restartId')} (expected 1)")


def foreign_messages():
    damaged = sysex.to_bytes(sysex.Restart(3))
    damaged[-2] = (damaged[-2] + 1) & 0x7F
    return [
        ("note on", [0x90, 60, 100]),
        ("controller", [0xB0, 7, 127]),
        ("probe test message", sysex_test_message.make(1, 20)),
        ("other manufacturer", [0xF0, 0x7D, 0x01, 0x02, 0xF7]),
        ("Progress message", sysex.to_bytes(sysex.Progress(9, 1000, 440.0))),
        ("Restart with an id too large", sysex.to_bytes(sysex.Restart(16777216))),
        ("Restart with a damaged checksum", damaged),
    ]


def check_foreign(graph, check):
    before = settled(graph, 0.2)
    for name, message in foreign_messages():
        modui.midi_send([(0, message)])
        now = settled(graph, 0.5)
        delta = difference(now, before)
        check.record(delta["sysexEvents"] == 0 and graph.out(PLUGIN, "restartId") == 1,
                     f"{name}: {delta['sysexEvents']:.0f} events, restart id {graph.out(PLUGIN, 'restartId')} "
                     f"(expected none, 1)")


def check_restart_command(graph, check):
    before = settled(graph, 0.2)
    modui.midi_send([(0, sysex.to_bytes(sysex.Restart(5)))])
    now = settled(graph, WAIT)
    delta = difference(now, before)
    check.record(graph.out(PLUGIN, "restartId") == 5, f"restart id {graph.out(PLUGIN, 'restartId')} (expected 5)")
    check.record(delta["sysexEvents"] == SWEEP_EVENTS,
                 f"Restart command: {delta['sysexEvents']:.0f} SysEx events (expected {SWEEP_EVENTS})")
    check.record(delta["sysexBytes"] == SWEEP_BYTES, f"Restart command: {delta['sysexBytes']:.0f} bytes (expected "
                                                      f"{SWEEP_BYTES})")
    check.record(now["midiDropped"] == 0, f"probe's MIDI output dropped {now['midiDropped']:.0f} messages")


def run(restore):
    missing = devicetest.missing_plugins([PLUGIN, PROBE])
    if missing:
        print(f"{PREFIX}: not installed: {missing} (tools/jp.py test-device {PLUGIN} deploys {PLUGIN}, "
              f"tools/jp.py deploy {PROBE} the probe)")
        return 1
    check = devicetest.Check(PREFIX)
    with modui.preserved_pedalboard(restore) as board:
        print(f"{PREFIX}: pedalboard before the test: {board or '(none)'}")
        cursor = devicetest.journal_cursor()
        modui.reset()
        graph = devicetest.Graph()
        start = time.monotonic()
        processing = start
        try:
            graph.reader.poll(1.0)
            build_graph(graph)
            processing = time.monotonic()
            for name, step in (("restart port", check_restart_port), ("foreign messages", check_foreign),
                               ("restart command", check_restart_command)):
                print(f"{PREFIX}: {name} ...", flush=True)
                try:
                    step(graph, check)
                except modui.DeviceError as error:
                    check.record(False, f"{name}: {error}")
            print(f"{PREFIX}: wrap up ...", flush=True)
            graph.reader.poll(1.0)
        finally:
            log = graph.save_log(f"{PREFIX}.log", start)
            graph.close()
        _, processing_xruns = devicetest.stats_from_log(graph.reader.log, since=processing)
        if processing_xruns:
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
    check.info("previous pedalboard restored" if restore else "board left loaded (siggen -> probe, MIDI in -> siggen)")
    return check.report(PREFIX)


def main(argv=None):
    parser = argparse.ArgumentParser(description=__doc__.split("\n\n")[0])
    parser.add_argument("--restore", action="store_true", help="reload the previous pedalboard afterwards")
    args = parser.parse_args(argv)
    return run(args.restore)


if __name__ == "__main__":
    sys.exit(main())
