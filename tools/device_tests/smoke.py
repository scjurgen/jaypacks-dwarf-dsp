#!/usr/bin/env python3
"""Smoke test of plugins on the Dwarf (tools/jp.py test-device --quick): is a plugin broken? Not: does it sound right
(that is its own device test, test_<plugin>.py).

Needs siggen, meter and the plugins installed. Empties the graph; siggen feeds every audio input of a plugin (a plugin
without one that takes MIDI gets a held note instead), a meter reads each audio output. The ports and controls come
from the plugin's blueprint. Per plugin:
  - it loads into the graph,
  - at the defaults at least one output is not silent, and no output has non-finite or denormal samples,
  - with audio in and out: bypassed, the first output is the input bit for bit,
  - with every control at its maximum: still no non-finite or denormal samples,
  - no new xruns while it processes, no problem lines in the jack2 journal.
A plugin without audio outputs is only loaded and checked for xruns and the journal. The plugins also play on the
audio outputs unless --mute. Leaves siggen and the meters loaded (with --restore: reloads the previous pedalboard).

Usage:
  smoke.py <plugin>... [--restore] [--mute]
"""

import argparse
import sys
import time
import urllib.error

import devicetest
import twinsplit
from devicetest import FLOOR_DB, REPO_DIR, SILENCE, URI_BASE, WHITE_NOISE, modui

DUT = "dut"
# more audio outputs than any plugin has
METERS = ("meter", "meterR", "meter3")
NOISE_DBFS = -12
WINDOW = 0.5
# wait after the graph or the settings have changed, before a reading
SETTLE = 1.0
BYPASS_SETTLE = 0.5
# an output below this (RMS, dBFS) is silent
SILENT_DB = -90.0
# settings a plugin needs to be heard with noise at its input, where its defaults are silent
SETTINGS = {}
NOTE_ON = [0x90, 48, 100]
NOTE_OFF = [0x80, 48, 0]


def blueprint(name):
    jpgen = twinsplit.jpgen
    return jpgen.validate(jpgen.load(REPO_DIR / "plugins" / name / f"{name}.json"))


def wiring(desc):
    """(audio input symbols, audio output symbols, whether a held note is its signal)."""
    inputs = [port["symbol"] for port in desc.get("audio-ports-in", [])]
    outputs = [port["symbol"] for port in desc.get("audio-ports-out", [])]
    return inputs, outputs, bool(desc.get("midi-in")) and not inputs


def maxima(desc):
    """Every control at its maximum, except those the host fills (tempo, transport)."""
    return {port["symbol"]: twinsplit.jpgen.control_range(port)[1]
            for port in desc["ports-control"] if "designation" not in port}


def judge(check, what, readings, need_sound):
    """readings: (output symbol, non-finite samples, denormal samples, RMS in dB) per output, None for a missing
    value. With need_sound at least one output must not be silent."""
    for output, non_finite, denormals, _ in readings:
        check.record(non_finite == 0.0 and denormals == 0.0,
                     f"{what}: {output}: non-finite {non_finite}, denormal {denormals} samples (expected 0)")
    if need_sound:
        levels = [rms for _, _, _, rms in readings if rms is not None]
        loudest = max(levels) if levels else None
        check.above(f"{what}: loudest output RMS dB (not silent)", loudest, SILENT_DB)


class Smoke:
    def __init__(self, graph, audible):
        self.graph = graph
        self.audible = audible

    def measure(self, meters):
        ids = [self.graph.start_measure(meter) for meter in meters]
        for measure_id, meter in zip(ids, meters):
            self.graph.wait_result(measure_id, WINDOW, meter)

    def readings(self, outputs):
        meters = METERS[:len(outputs)]
        self.measure(meters)
        return [(output, *(self.graph.out(meter, symbol) for symbol in ("nonFinite", "denormals", "rms")))
                for output, meter in zip(outputs, meters)]

    def wire(self, inputs, outputs, note):
        for port in inputs:
            modui.connect("siggen/out", f"{DUT}/{port}")
        for port, meter in zip(outputs, METERS):
            modui.connect(f"{DUT}/{port}", f"{meter}/signal")
        if outputs and self.audible:
            modui.connect(f"{DUT}/{outputs[0]}", "playback_1")
            modui.connect(f"{DUT}/{outputs[min(1, len(outputs) - 1)]}", "playback_2")
        if note:
            modui.connect("midi_merger_out", f"{DUT}/midiIn")

    def checks(self, check, desc):
        inputs, outputs, note = wiring(desc)
        self.wire(inputs, outputs, note)
        if desc["name"] in SETTINGS:
            self.graph.set(DUT, SETTINGS[desc["name"]])
        self.graph.set("siggen", {"waveform": WHITE_NOISE if inputs else SILENCE, "level": NOISE_DBFS, "on": 1})
        if note:
            modui.midi_send([(0, NOTE_ON)])
        try:
            self.graph.reader.poll(SETTLE)
            xruns = devicetest.last_xruns(self.graph.reader)
            if outputs:
                judge(check, "defaults", self.readings(outputs), need_sound=True)
                if inputs:
                    self.graph.bypass(DUT, True)
                    self.graph.reader.poll(BYPASS_SETTLE)
                    self.measure(METERS[:1])
                    check.near("bypass on: diff peak dB (output = input)", self.graph.out(METERS[0], "diffPeak"),
                               FLOOR_DB, 0.0)
                    self.graph.bypass(DUT, False)
                self.graph.set(DUT, maxima(desc))
                self.graph.reader.poll(SETTLE)
                judge(check, "every control at its maximum", self.readings(outputs), need_sound=False)
            else:
                self.graph.reader.poll(SETTLE)
            after = devicetest.next_xruns(self.graph.reader)
            check.record(after == xruns, f"xruns while processing {xruns} -> {after} (expected unchanged)")
        finally:
            if note:
                modui.midi_send([(0, NOTE_OFF)])

    def plugin(self, name):
        """The checks of one plugin, which is removed from the graph again."""
        check = devicetest.Check()
        desc = blueprint(name)
        try:
            cursor = devicetest.journal_cursor()
            modui.add_plugin(DUT, URI_BASE + name, x=350, y=200)
            try:
                self.checks(check, desc)
            finally:
                modui.remove_plugin(DUT)
            problems = devicetest.journal_problems(devicetest.journal_lines(cursor))
            check.record(not problems, f"jack2 journal: {len(problems)} problem lines")
            for line in problems[:5]:
                check.info(f"journal: {line}")
        except (modui.DeviceError, urllib.error.URLError, OSError) as error:
            check.record(False, str(error))
        return check


def run(names, restore, audible):
    missing = devicetest.missing_plugins(["siggen", "meter", *names])
    if missing:
        print(f"smoke: not installed: {missing} (tools/jp.py test-device --quick deploys them)")
        return 1
    failed = []
    with modui.preserved_pedalboard(restore) as board:
        print(f"smoke: pedalboard before the test: {board or '(none)'}")
        modui.reset()
        modui.add_plugin("siggen", URI_BASE + "siggen", x=50, y=200)
        for number, meter in enumerate(METERS):
            modui.add_plugin(meter, URI_BASE + "meter", x=650, y=100 + 250 * number)
            modui.connect("siggen/out", f"{meter}/reference")
        graph = devicetest.Graph()
        started = time.monotonic()
        try:
            for meter in METERS:
                graph.set(meter, {"window": WINDOW})
            graph.reader.poll(SETTLE)
            smoke = Smoke(graph, audible)
            for name in names:
                start = time.monotonic()
                print(f"smoke: {name} ...", flush=True)
                check = smoke.plugin(name)
                ran = sum(1 for line in check.lines if not line.startswith("info "))
                print(f"smoke: {name:18s} {'FAILED' if check.failed else 'ok'}  {time.monotonic() - start:5.1f} s  "
                      f"{ran - check.failed} ok, {check.failed} failed", flush=True)
                for line in check.lines:
                    if check.failed and not line.startswith("ok"):
                        print(f"smoke:   {line}")
                if check.failed:
                    failed.append(name)
        finally:
            log = graph.save_log("smoke.log", started)
            graph.close()
    print(f"smoke: raw messages: {log}")
    print(f"smoke: {f'FAILED: ' + ', '.join(failed) if failed else f'all {len(names)} passed'}")
    return 1 if failed else 0


def main(argv=None):
    parser = argparse.ArgumentParser(description=__doc__.split("\n\n")[0])
    parser.add_argument("plugins", nargs="+")
    parser.add_argument("--restore", action="store_true", help="reload the previous pedalboard afterwards")
    parser.add_argument("--mute", action="store_true", help="do not connect the plugins to the audio outputs")
    args = parser.parse_args(argv)
    return run(args.plugins, args.restore, not args.mute)


if __name__ == "__main__":
    sys.exit(main())
