"""Shared steps of the device tests of the Jays Twin split (test_jaystwinpreamp.py, test_jaysspringtank.py,
test_jaystwincab.py): a bench of siggen, the plugin under test and one meter per output (meter, meterR), each
meter reading its output against siggen's signal; the expected values come from the plugin's program of the Mac
test build (<plugin>_expected, tests/host/TwinSplitExpected.h), which runs the pedal itself with the meter's
analysis.

The plugin plays on the audio outputs too (a single output on both, two outputs left and right), so that a dropout
can be heard; --mute stops that. Standard library only.
"""

import argparse
import json
import math
import subprocess
import sys
import time

import devicetest
from devicetest import FLOOR_DB, REPO_DIR, SILENCE, SINE, URI_BASE, WHITE_NOISE, modui

sys.path.insert(0, str(REPO_DIR / "generator"))
import jpgen  # noqa: E402

SAMPLE_RATE = 48000.0
BANDS_HZ = [63, 125, 250, 500, 1000, 2000, 4000, 8000]
# smoothers (20 ms) snap to the target once less than 1e-7 is left: about 0.34 s after a full jump; the filters'
# tails need a little longer
SETTLE = 1.0
NOISE_DB = -76.0
TRANSFER_WINDOW = 4.0
LEVEL_WINDOW = 2.0
# largest sample step while a control jumps every 50 ms, against the largest steady one (as test_jaystwin.py)
ZIPPER_FACTOR = 1.3
# the meter's window of one reading of a jump check: 20 jumps of 50 ms
JUMP_WINDOW = 1.0
CPU_WINDOW = 5.0


def controls(plugin):
    """The plugin's control ranges and defaults from its blueprint."""
    desc = jpgen.validate(jpgen.load(REPO_DIR / "plugins" / plugin / f"{plugin}.json"))
    return ({port["symbol"]: jpgen.control_range(port) for port in desc["ports-control"]},
            {port["symbol"]: port["default"] for port in desc["ports-control"]})


def describe(settings):
    return ", ".join(f"{k} {v}" for k, v in settings.items()) or "defaults"


class Band:
    """A group of the meter's bands checked against the Mac with one tolerance and one coherence floor."""

    def __init__(self, name, indices, tolerance_db, coherence):
        self.name, self.indices, self.tolerance_db, self.coherence = name, list(indices), tolerance_db, coherence


class Bench:
    """The graph of one test: siggen -> plugin -> meters (and the audio outputs unless muted). inputs and outputs
    are the plugin's audio port symbols; siggen feeds every input, one meter reads each output (meter, meterR)."""

    def __init__(self, plugin, inputs, outputs, audible):
        self.plugin = plugin
        self.prefix = f"test_{plugin}"
        self.inputs = list(inputs)
        self.outputs = list(outputs)
        self.meters = ["meter", "meterR"][:len(self.outputs)]
        self.audible = audible
        self.expected_tool = REPO_DIR / "build-tests" / "tests" / "host" / f"{plugin}_expected"
        self.ranges, self.defaults = controls(plugin)
        self.check = devicetest.Check(self.prefix)
        self.graph = None
        self.baseline_cpu = None
        # xruns that a step saw inside its own jack_capture recordings: the recorder's, not the plugin's
        self.recording_xruns = 0
        # the jump check's window and the wait before each of its readings; a plugin with only 20 ms smoothers lowers
        # the wait, one whose level varies over more than a second raises the window
        self.jump_window = JUMP_WINDOW
        self.jump_settle = SETTLE

    # --- helpers

    def expected(self, mode, *args, settings=None, options=()):
        """The Mac's values: {"bandGainDb": [[...] per output]} or {"levelDb": [... per output]}."""
        if not self.expected_tool.exists():
            subprocess.run(["cmake", "--build", str(REPO_DIR / "build-tests"), "--target", self.expected_tool.name],
                           check=True, capture_output=True)
        command = [str(self.expected_tool), *options, mode, str(SAMPLE_RATE), *[str(a) for a in args]]
        command += [f"{k}={v}" for k, v in (settings or {}).items()]
        return json.loads(subprocess.run(command, check=True, capture_output=True, text=True).stdout)

    def set(self, values):
        self.graph.set(self.plugin, values)

    def measure(self, window):
        """One window on every meter, started together."""
        ids = [self.graph.start_measure(meter) for meter in self.meters]
        for measure_id, meter in zip(ids, self.meters):
            self.graph.wait_result(measure_id, window, meter)

    def set_window(self, window):
        for meter in self.meters:
            self.graph.set(meter, {"window": window})

    def side(self, meter):
        return "" if len(self.meters) == 1 else f"{self.outputs[self.meters.index(meter)]}: "

    def no_bad_samples(self, what):
        for meter in self.meters:
            self.check.near(f"{what}: {self.side(meter)}non-finite samples", self.graph.out(meter, "nonFinite"), 0.0,
                            0.0)
            self.check.near(f"{what}: {self.side(meter)}denormal samples", self.graph.out(meter, "denormals"), 0.0,
                            0.0)

    def levels_db(self):
        """RMS of each output minus RMS of the input, per meter (None where a reading is missing)."""
        values = []
        for meter in self.meters:
            rms, reference = self.graph.out(meter, "rms"), self.graph.out(meter, "refRms")
            values.append(None if rms is None or reference is None else rms - reference)
        return values

    def wire_outputs(self, source):
        """The audio outputs of the plugin (or another instance) to the Dwarf's outputs, unless muted."""
        if not self.audible:
            return
        outputs = self.outputs if source == self.plugin else ["outL", "outR"]
        if len(outputs) == 1:
            modui.connect(f"{source}/{outputs[0]}", "playback_1")
            modui.connect(f"{source}/{outputs[0]}", "playback_2")
        else:
            modui.connect(f"{source}/{outputs[0]}", "playback_1")
            modui.connect(f"{source}/{outputs[1]}", "playback_2")

    # --- steps

    def check_cpu(self, measured=True):
        """Adds the plugin to the graph; with measured the mean CPU before and after (siggen and the meters run in
        both). Returns the time from which the graph only processes (no more plugins added)."""
        self.graph.set("siggen", {"waveform": WHITE_NOISE, "level": -12, "on": 1})
        start = time.monotonic()
        if measured:
            self.graph.reader.poll(CPU_WINDOW)
        before, _ = devicetest.stats_from_log(self.graph.reader.log, since=start)
        modui.add_plugin(self.plugin, URI_BASE + self.plugin, x=350, y=200)
        for port in self.inputs:
            modui.connect("siggen/out", f"{self.plugin}/{port}")
        for port, meter in zip(self.outputs, self.meters):
            modui.connect(f"{self.plugin}/{port}", f"{meter}/signal")
        self.wire_outputs(self.plugin)
        self.set(self.defaults)
        self.graph.reader.poll(1.0)
        start = time.monotonic()
        if not measured:
            return start
        self.graph.reader.poll(CPU_WINDOW)
        after, _ = devicetest.stats_from_log(self.graph.reader.log, since=start)
        if not before or not after:
            self.check.record(False, "no stats messages for the CPU comparison")
            return start
        self.baseline_cpu = sum(before) / len(before)
        mean_after = sum(after) / len(after)
        self.check.info(f"cpu without {self.plugin} {self.baseline_cpu:.1f} %, with {self.plugin} (defaults) "
                        f"{mean_after:.1f} %")
        self.check.cpu(self.plugin, mean_after - self.baseline_cpu)
        return start

    def check_exact(self, cases, outputs=None):
        """Settings (None: bypass on) under which the outputs (symbols; default every output) must equal the input
        exactly, then bypass off."""
        meters = [m for m, o in zip(self.meters, self.outputs) if outputs is None or o in outputs]
        window = 1.0
        self.graph.set("siggen", {"waveform": WHITE_NOISE, "level": -12, "on": 1})
        self.set_window(window)
        for settings in cases:
            self.set(dict(self.defaults, **(settings or {})))
            self.graph.bypass(self.plugin, settings is None)
            self.graph.reader.poll(SETTLE)
            self.measure(window)
            what = "bypass on" if settings is None else describe(settings)
            for meter in meters:
                self.check.near(f"{what}: {self.side(meter)}diff peak dB (output = input)",
                                self.graph.out(meter, "diffPeak"), FLOOR_DB, 0.0)
        self.graph.bypass(self.plugin, False)
        self.set(self.defaults)
        self.graph.reader.poll(SETTLE)
        self.measure(window)
        for meter in meters:
            self.check.above(f"bypass off: {self.side(meter)}diff peak dB", self.graph.out(meter, "diffPeak"), -40.0)

    def check_transfer(self, settings_list, bands, reported=()):
        """Band gains of white noise at NOISE_DB against the Mac, per output; reported: band indices only shown."""
        self.graph.set("siggen", {"waveform": WHITE_NOISE, "level": NOISE_DB})
        self.set_window(TRANSFER_WINDOW)
        for settings in settings_list:
            mac = self.expected("transfer", SETTLE, TRANSFER_WINDOW, NOISE_DB, settings=settings)["bandGainDb"]
            self.set(dict(self.defaults, **settings))
            self.graph.reader.poll(SETTLE)
            self.measure(TRANSFER_WINDOW)
            for output, meter in enumerate(self.meters):
                gains = [self.graph.out(meter, f"band{k + 1}Gain") for k in range(len(BANDS_HZ))]
                coherences = [self.graph.out(meter, f"band{k + 1}Coherence") for k in range(len(BANDS_HZ))]
                what = f"{describe(settings)}: {self.side(meter)}"
                self.check.info(f"{what}band gains dB (coherence) "
                                + ", ".join(f"{hz} Hz {g:.2f} ({c:.4f}, Mac {r:.2f})"
                                            for hz, g, c, r in zip(BANDS_HZ, gains, coherences, mac[output])
                                            if g is not None and c is not None))
                for band in bands:
                    values = [(gains[k], coherences[k], mac[output][k]) for k in band.indices]
                    complete = all(g is not None and c is not None for g, c, _ in values)
                    worst = max(abs(g - r) for g, _, r in values) if complete else None
                    lowest = min(c for _, c, _ in values) if complete else None
                    self.check.below(f"{what}{band.name}: worst band gain - Mac dB", worst, band.tolerance_db)
                    self.check.above(f"{what}{band.name}: lowest band coherence", lowest, band.coherence)
                for k in reported:
                    if gains[k] is not None and coherences[k] is not None:
                        self.check.info(f"{what}{BANDS_HZ[k]} Hz (reported only): {gains[k] - mac[output][k]:+.2f} dB "
                                        f"from the Mac, coherence {coherences[k]:.4f}")
        self.set(self.defaults)

    def check_levels(self, cases, tolerance_db, clear=0.0, settle=SETTLE):
        """Level of a sine at -12 dBFS (cases: (settings, frequency)) against the Mac, per output. With clear > 0
        the input is silent for that long first (a reverb's tank empties) and the Mac starts from silence too."""
        self.set_window(LEVEL_WINDOW)
        for settings, frequency in cases:
            mac = self.expected("level", settle, LEVEL_WINDOW, frequency, -12, settings=settings)["levelDb"]
            if clear > 0.0:
                self.graph.set("siggen", {"waveform": SILENCE})
                self.set(dict(self.defaults, **settings))
                self.graph.reader.poll(clear)
                self.graph.set("siggen", {"waveform": SINE, "frequency": frequency, "level": -12})
            else:
                self.graph.set("siggen", {"waveform": SINE, "frequency": frequency, "level": -12})
                self.set(dict(self.defaults, **settings))
            self.graph.reader.poll(settle)
            self.measure(LEVEL_WINDOW)
            for output, (meter, level) in enumerate(zip(self.meters, self.levels_db())):
                self.check.near(f"{describe(settings)}: {self.side(meter)}level of a {frequency} Hz sine - input dB "
                                f"(Mac {mac[output]:.3f})", level, mac[output], tolerance_db)
        self.set(self.defaults)

    def check_jumps(self, controls, factor=ZIPPER_FACTOR):
        """controls: (symbol, low, high); the control jumps between low and high every 50 ms on a 237 Hz sine; the
        largest sample step may be factor times the largest steady one."""
        window = self.jump_window
        self.graph.set("siggen", {"waveform": SINE, "frequency": 237, "level": -12})
        self.set_window(window)
        for symbol, low, high in controls:
            steady = []
            for value in (low, (low + high) / 2, high):
                self.set(dict(self.defaults, **{symbol: value}))
                self.graph.reader.poll(self.jump_settle)
                self.measure(window)
                steady.append([self.graph.out(meter, "maxStep") for meter in self.meters])
            if any(None in values for values in steady):
                self.check.record(False, f"{symbol}: no steady step readings")
                continue
            self.set(dict(self.defaults, **{symbol: low}))
            self.graph.reader.poll(self.jump_settle)
            ids = [self.graph.start_measure(meter) for meter in self.meters]
            high_next = True
            jumps = 0
            end = time.monotonic() + window + 5.0
            while self.graph.out(self.meters[0], "resultId") != ids[0] and time.monotonic() < end:
                self.set({symbol: high if high_next else low})
                high_next = not high_next
                jumps += 1
                self.graph.reader.poll(0.05)
            for measure_id, meter in zip(ids, self.meters):
                self.graph.wait_result(measure_id, window, meter)
            for output, meter in enumerate(self.meters):
                jumping = self.graph.out(meter, "maxStep")
                largest = max(values[output] for values in steady)
                self.check.info(f"{symbol}: {self.side(meter)}largest sample step steady at {low}, "
                                f"{(low + high) / 2:g}, {high}: "
                                + ", ".join(f"{values[output]:.3f}" for values in steady)
                                + f" dB; jumping ({jumps} jumps) {jumping} dB")
                self.check.below(f"{symbol} jumping {low} <-> {high} every 50 ms: {self.side(meter)}"
                                 "largest sample step dB", jumping, largest + 20.0 * math.log10(factor))
            self.no_bad_samples(f"{symbol} jumps")
        self.set(self.defaults)

    def check_extremes(self, peak_limit_db, loud):
        """Every control at its minimum and at its maximum (white noise at -12 dBFS), then silence after noise with
        the settings loud: no non-finite and no denormal samples, peaks below peak_limit_db (one number, or one per
        output)."""
        limits = peak_limit_db if isinstance(peak_limit_db, (list, tuple)) else [peak_limit_db] * len(self.meters)
        window = 2.0
        self.graph.set("siggen", {"waveform": WHITE_NOISE, "level": -12})
        self.set_window(window)
        for side, pick in (("minimum", 0), ("maximum", 1)):
            self.set({symbol: limits[pick] for symbol, limits in self.ranges.items()})
            self.graph.reader.poll(SETTLE)
            self.measure(window)
            self.no_bad_samples(f"every control at its {side}")
            for meter, limit in zip(self.meters, limits):
                peak = self.graph.out(meter, "peak")
                self.check.below(f"every control at its {side}: {self.side(meter)}peak dB", peak, limit)
        self.set(dict(self.defaults, **loud))
        self.graph.reader.poll(SETTLE)
        self.graph.set("siggen", {"waveform": SILENCE})
        self.graph.reader.poll(1.0)
        self.measure(window)
        self.no_bad_samples(f"silence after noise at {describe(loud)}")
        self.set(self.defaults)

    def check_addressing(self, knobs, footswitch_label, footswitch_port=":bypass", second=None):
        """knobs: (symbol, steps) for knob 1, 2, ...; footswitch B -> bypass (or another port, e.g. "hold"), and
        footswitch C -> second (port, label) if given. A switch port keeps its default value. Confirmed by mod-ui's
        hw_map messages to a new client."""
        for number, (symbol, steps) in enumerate(knobs, start=1):
            low, high = self.ranges[symbol]
            modui.address(f"/graph/{self.plugin}/{symbol}", f"/hmi/knob{number}", symbol.capitalize(), low, high,
                          self.defaults[symbol], steps)
        switches = [("B", "/hmi/footswitch1", footswitch_port, footswitch_label)]
        if second:
            switches.append(("C", "/hmi/footswitch2", *second))
        for _, actuator, port, label in switches:
            modui.address(f"/graph/{self.plugin}/{port}", actuator, label, 0.0, 1.0, self.defaults.get(port, 0.0), 33)
        fresh = modui.WebSocket()  # a new client gets the whole state, hw_map messages included
        try:
            maps = {modui.parse_hw_map(message) for message in fresh.drain(2.0)}
        finally:
            fresh.close()
        for number, (symbol, _) in enumerate(knobs, start=1):
            self.check.record((self.plugin, symbol, f"/hmi/knob{number}") in maps,
                              f"hw_map: knob {number} -> {self.plugin} {symbol}")
        for name, actuator, port, _ in switches:
            self.check.record((self.plugin, port, actuator) in maps,
                              f"hw_map: footswitch {name} -> {self.plugin} {port.lstrip(':')}")

    def cpu_of_graph(self, what):
        """Mean CPU over one window minus the baseline of check_cpu (siggen and the meters alone)."""
        start = time.monotonic()
        self.graph.reader.poll(CPU_WINDOW)
        values, _ = devicetest.stats_from_log(self.graph.reader.log, since=start)
        if not values:
            self.check.record(False, f"{what}: no stats messages for the CPU")
            return
        mean = sum(values) / len(values)
        if self.baseline_cpu is None:
            self.check.info(f"cpu {what}: {mean:.1f} % (no baseline in a partial run)")
            return
        self.check.info(f"cpu {what}: {mean:.1f} %")
        self.check.cpu(what, mean - self.baseline_cpu)

    # --- the run

    def run(self, steps, selected, restore, left_loaded):
        """steps: (name, function) in order, after the cpu step (which adds the plugin, so it always runs)."""
        missing = devicetest.missing_plugins(["siggen", "meter", self.plugin])
        if missing:
            print(f"{self.prefix}: not installed: {missing} (tools/jp.py test-device {self.plugin} deploys them)")
            return 1
        with modui.preserved_pedalboard(restore) as board:
            print(f"{self.prefix}: pedalboard before the test: {board or '(none)'}")
            cursor = devicetest.journal_cursor()
            modui.reset()
            modui.add_plugin("siggen", URI_BASE + "siggen", x=50, y=200)
            for number, meter in enumerate(self.meters):
                modui.add_plugin(meter, URI_BASE + "meter", x=650, y=100 + 300 * number)
                modui.connect("siggen/out", f"{meter}/reference")
            self.graph = devicetest.Graph()
            start = time.monotonic()
            try:
                self.graph.reader.poll(1.0)
                full = len(selected) == len(steps)
                print(f"{self.prefix}: {'cpu' if full else 'setup'} ...", flush=True)
                processing = self.check_cpu(measured=full)
                for name, step in steps:
                    if name not in selected:
                        continue
                    print(f"{self.prefix}: {name} ...", flush=True)
                    try:
                        step()
                    except modui.DeviceError as error:
                        self.check.record(False, f"{name}: {error}")
                print(f"{self.prefix}: wrap up ...", flush=True)
                self.graph.reader.poll(1.0)
            finally:
                log = self.graph.save_log(f"{self.prefix}.log", start)
                self.graph.close()
            _, xruns = devicetest.stats_from_log(self.graph.reader.log)
            _, processing_xruns = devicetest.stats_from_log(self.graph.reader.log, since=processing)
            if xruns and processing_xruns:
                self.check.info(f"xruns over the whole run {xruns[0]} -> {xruns[-1]} (graph changes included)")
                recorded = (f", {self.recording_xruns} of them during jack_capture recordings"
                            if self.recording_xruns else "")
                self.check.record(processing_xruns[-1] - processing_xruns[0] <= self.recording_xruns,
                                  f"xruns while processing {processing_xruns[0]} -> {processing_xruns[-1]}{recorded} "
                                  "(graph changes inside steps included; expected no other)")
            else:
                self.check.record(False, "no stats messages: xruns unknown")
            lines = devicetest.journal_lines(cursor)
            problems = devicetest.journal_problems(lines)
            self.check.record(not problems,
                              f"jack2 journal: {len(problems)} problem lines among {len(lines)} during the run")
            for line in problems[:10]:
                self.check.info(f"journal: {line}")
        self.check.info(f"raw messages: {log}")
        if len(selected) < len(steps):
            self.check.info(f"partial run, steps: {', '.join(selected)}, no CPU comparison (the full run is without "
                            "--steps)")
        self.check.info("previous pedalboard restored" if restore else left_loaded)
        return self.check.report(self.prefix)


def main(doc, make, argv=None):
    """Command line of the three tests. make(audible) returns (bench, steps, text for the board left loaded)."""
    parser = argparse.ArgumentParser(description=doc.split("\n\n")[0])
    parser.add_argument("--restore", action="store_true", help="reload the previous pedalboard afterwards")
    parser.add_argument("--steps", help="run only these steps (comma separated; cpu always runs)")
    parser.add_argument("--mute", action="store_true", help="do not connect the plugin to the audio outputs")
    args = parser.parse_args(argv)
    bench, steps, left_loaded = make(not args.mute)
    try:
        selected = devicetest.select_steps(args.steps, [name for name, _ in steps])
    except ValueError as error:
        parser.error(str(error))
    return bench.run(steps, selected, args.restore, left_loaded)
