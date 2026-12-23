#!/usr/bin/env python3
"""Device integration test of lab on the Dwarf.

Needs siggen, meter and lab installed (tools/jp.py test-device lab deploys them). Empties the graph; siggen feeds both
inputs, the meters read the outputs against siggen, and the outputs go to the audio outputs unless --mute. Further lab
instances are the voltage source and the reader of the CV and MIDI steps. Then:
  - cpu: mean mod-ui CPU with the plugin against the same graph before it was added (reported only),
  - exact: the default script passes both inputs bit for bit, running and bypassed,
  - cv: the four CV outputs of the script Voltages recorded on the device with jack_capture: the knobs, the ramp and
    the sine against their formulas sample by sample; Restart starts the ramp again,
  - cvin: a voltage goes from lab to lab over two CV cables and arrives exactly; an unconnected input reads 0; a CV
    output also feeds an audio input,
  - midi: CV to MIDI in one instance, MIDI to CV in the next: controller and notes; a controller played into the
    Dwarf's MIDI input arrives, also through the hooks of the default script,
  - envelope: the level of a sine as voltage and gate,
  - tones: the levels of the sine and the noise the plugin makes itself,
  - user: a user script written over ssh runs, a graph with a mistake keeps the old one (status 3), a removed file
    reports (status 2),
  - extremes: every control at its minimum and at its maximum: finite, no denormals,
  - load: CPU with each factory script (reported only),
  - addressing: knobs 1 to 3 -> x, y, script, footswitch B -> bypass, confirmed by mod-ui's hw_map,
  - no xruns while the graph processes, apart from those inside the recordings, no problem lines in the jack2 journal,
then leaves the board loaded with the addressing (with --restore: reloads the previous pedalboard). A user-1.lua that
was on the device before is written back at the end.

Usage:
  test_lab.py [--restore] [--steps LIST] [--mute]
"""

import math
import subprocess
import sys

import rotor
import twinsplit
from devicetest import FLOOR_DB, SINE, URI_BASE, WHITE_NOISE, modui

USER_SCRIPT = "/data/jaypacks/scripts/lab/user-1.lua"
SCRIPTS = ["Thru", "Voltages", "Tones", "MIDI to CV", "CV to MIDI", "Envelope"]
THRU, VOLTAGES, TONES, MIDI_TO_CV, CV_TO_MIDI, ENVELOPE, USER_1 = range(7)
SOURCE = "labsource"
READER = "labreader"
RELOAD_WAIT = 2.5
READ_WAIT = 1.0
# a float ramp or sine against its formula, in volts
VOLTS = 1e-4
RECORD_SECONDS = 3
PEAK_LIMIT_DB = 13.0


def write_remote(text):
    subprocess.run(["ssh", *modui.SSH_OPTS, f"root@{modui.HOST}",
                    f"mkdir -p {USER_SCRIPT.rsplit('/', 1)[0]} && cat > {USER_SCRIPT}"], input=text, text=True,
                   check=True, timeout=30)


def read_remote():
    try:
        return modui.ssh(f"cat {USER_SCRIPT} 2>/dev/null; true")
    except modui.DeviceError:
        return ""


class LabBench(twinsplit.Bench):
    def __init__(self, audible):
        super().__init__("lab", ["in1", "in2"], ["out1", "out2"], audible)
        self.instances = []

    # --- helpers

    def add(self, instance, script, left, top, **values):
        """One more lab in the graph, at (left, top) in the web UI; values: its controls."""
        modui.add_plugin(instance, URI_BASE + "lab", x=left, y=top)
        self.instances.append(instance)
        self.graph.set(instance, dict(values, script=script))
        self.graph.reader.poll(RELOAD_WAIT)

    def drop(self):
        for instance in self.instances:
            modui.remove_plugin(instance)
        self.instances.clear()
        self.graph.reader.poll(1.0)

    def select(self, script, **values):
        self.set(dict(self.defaults, script=script, **values))
        self.graph.reader.poll(RELOAD_WAIT)
        self.status(SCRIPTS[script] if script < len(SCRIPTS) else "user-1")

    def status(self, what, expected=1.0, instance=None):
        self.check.near(f"{what}: script status", self.graph.out(instance or self.plugin, "scriptStatus"), expected,
                        0.0)

    def reads(self, what, expected, instance=None, tolerance=VOLTS):
        """expected: {number of a Read output: value}."""
        for number, value in expected.items():
            self.check.near(f"{what}: Read {number}", self.graph.out(instance or self.plugin, f"read{number}"), value,
                            tolerance)

    # --- steps

    def check_exact_steps(self):
        window = 1.0
        self.graph.set("siggen", {"waveform": WHITE_NOISE, "level": -12, "on": 1})
        self.set_window(window)
        for what, bypassed in (("default script", False), ("bypass on", True)):
            self.graph.bypass(self.plugin, bypassed)
            self.graph.reader.poll(twinsplit.SETTLE)
            self.measure(window)
            for meter in self.meters:
                self.check.near(f"{what}: {self.side(meter)}diff peak dB (output = input)",
                                self.graph.out(meter, "diffPeak"), FLOOR_DB, 0.0)
        self.graph.bypass(self.plugin, False)

    def check_cv(self):
        self.select(VOLTAGES, x=30, y=80)
        ports = rotor.jack_ports()
        names = [rotor.port_named(ports, f"cv{n}") for n in range(1, 5)]
        before = self.xruns()
        channels = rotor.record(names, RECORD_SECONDS)
        self.recording_xruns += self.xruns() - before
        for number, expected in ((1, 3.0), (2, 8.0)):
            values = channels[number - 1]
            self.check.near(f"CV {number}: lowest V", min(values), expected, VOLTS)
            self.check.near(f"CV {number}: highest V", max(values), expected, VOLTS)
        ramp = channels[2]
        step = 10.0 / (4.0 * twinsplit.SAMPLE_RATE)
        errors = [abs((b - a) - step) for a, b in zip(ramp, ramp[1:]) if b > a]
        self.check.below("CV 3: largest error of a step of the ramp, V", max(errors), VOLTS)
        self.check.below("CV 3: falls (the ramp starts again every 4 s)", sum(b <= a for a, b in zip(ramp, ramp[1:])),
                         2)
        sine = channels[3]
        turn = 2.0 * math.pi * 0.5 / twinsplit.SAMPLE_RATE
        # a sine around 5 V: x[n + 1] = 2 cos(w) x[n] - x[n - 1] + 5 (2 - 2 cos(w))
        residual = max(abs(c - 2.0 * math.cos(turn) * b + a - 5.0 * (2.0 - 2.0 * math.cos(turn)))
                       for a, b, c in zip(sine, sine[1:], sine[2:]))
        self.check.below("CV 4: largest residual against a sine of 0.5 Hz, V", residual, VOLTS)
        self.check.near("CV 4: lowest V", min(sine), 0.0, 0.05)
        self.check.near("CV 4: highest V", max(sine), 10.0, 0.05)
        self.set({"restart": 4711})
        self.graph.reader.poll(0.5)
        self.check.near("Restart id", self.graph.out(self.plugin, "restartId"), 4711.0, 0.0)
        self.check.below("ramp shortly after the restart, V", self.graph.out(self.plugin, "read3"), 4.0)

    def check_cvin(self):
        self.select(THRU)
        self.reads("CV inputs without a cable", {3: 0.0, 4: 0.0})
        self.add(SOURCE, VOLTAGES, 50, 600, x=25, y=70)
        self.add(READER, THRU, 650, 600)
        modui.connect(f"{SOURCE}/cv1", f"{self.plugin}/cvin1")
        modui.connect(f"{SOURCE}/cv2", f"{self.plugin}/cvin2")
        modui.connect(f"{self.plugin}/cv1", f"{READER}/cvin1")
        modui.connect(f"{self.plugin}/cv2", f"{READER}/cvin2")
        self.graph.reader.poll(READ_WAIT)
        self.reads("CV inputs from the source", {3: 2.5, 4: 7.0})
        self.reads("CV outputs read by the next instance", {3: 2.5, 4: 7.0}, READER)
        self.graph.bypass(self.plugin, True)
        self.graph.reader.poll(READ_WAIT)
        self.check.info(f"bypassed: the CV outputs read {self.graph.out(READER, 'read3')} V and "
                        f"{self.graph.out(READER, 'read4')} V downstream")
        self.graph.bypass(self.plugin, False)
        self.drop()
        # a CV output on an audio input: 1 V is full scale
        modui.disconnect(f"{self.plugin}/out1", "meter/signal")
        modui.connect(f"{self.plugin}/cv3", "meter/signal")
        self.set({"x": 10})
        self.set_window(1.0)
        self.graph.reader.poll(twinsplit.SETTLE)
        self.measure(1.0)
        self.check.near("CV 3 at 1 V into an audio input: peak dB", self.graph.out("meter", "peak"), 0.0, 0.01)
        modui.disconnect(f"{self.plugin}/cv3", "meter/signal")
        modui.connect(f"{self.plugin}/out1", "meter/signal")
        self.set(self.defaults)

    def check_midi(self):
        self.select(CV_TO_MIDI)
        self.add(SOURCE, VOLTAGES, 50, 600, x=50, y=0)
        self.add(READER, MIDI_TO_CV, 650, 600)
        modui.connect(f"{SOURCE}/cv1", f"{self.plugin}/cvin1")
        modui.connect(f"{SOURCE}/cv2", f"{self.plugin}/cvin2")
        modui.connect(f"{self.plugin}/midiOut", f"{READER}/midiIn")
        self.graph.reader.poll(READ_WAIT)
        # move the voltage once, so that the controller is sent with the reader listening
        self.graph.set(SOURCE, {"x": 0})
        self.graph.reader.poll(READ_WAIT)
        self.graph.set(SOURCE, {"x": 50})
        self.graph.reader.poll(READ_WAIT)
        self.reads("CV 5 V -> controller 1 -> CV", {4: 5.0}, READER)
        self.graph.set(SOURCE, {"y": 100})
        self.graph.reader.poll(READ_WAIT)
        # 5 V is note 120; the velocity 100 of CvNote, its centre at 64
        self.reads("gate on: pitch, gate and velocity", {1: 5.0, 2: 10.0, 3: 10.0 * (0.5 + 36.0 / 126.0)}, READER)
        self.graph.set(SOURCE, {"y": 0})
        self.graph.reader.poll(READ_WAIT)
        self.reads("gate off", {2: 0.0}, READER)
        modui.disconnect(f"{self.plugin}/midiOut", f"{READER}/midiIn")
        modui.connect("midi_merger_out", f"{READER}/midiIn")
        modui.midi_send([(0, [0xB0, 1, 127])])
        self.graph.reader.poll(READ_WAIT)
        self.reads("controller 127 from the Dwarf's MIDI input", {4: 10.0}, READER)
        modui.disconnect("midi_merger_out", f"{READER}/midiIn")
        self.select(THRU)
        modui.connect("midi_merger_out", f"{self.plugin}/midiIn")
        modui.connect(f"{self.plugin}/midiOut", f"{READER}/midiIn")
        modui.midi_send([(0, [0xB0, 1, 64])])
        self.graph.reader.poll(READ_WAIT)
        self.reads("controller 64 through the hooks of the default script", {4: 5.0}, READER)
        self.drop()

    def check_envelope(self):
        self.select(ENVELOPE, x=50, y=50)
        self.graph.set("siggen", {"waveform": SINE, "frequency": 1000, "level": -6, "on": 1})
        self.graph.reader.poll(READ_WAIT)
        volts = 10.0 * 10.0 ** (-6.0 / 20.0)
        self.reads("sine at -6 dB: level and gate", {1: volts}, tolerance=0.3)
        self.reads("sine at -6 dB: level and gate", {2: 10.0})
        self.graph.set("siggen", {"level": -60})
        self.graph.reader.poll(READ_WAIT)
        self.reads("sine at -60 dB: gate closed", {2: 0.0})

    def check_tones(self):
        window = 2.0
        self.graph.set("siggen", {"waveform": SINE, "frequency": 1000, "level": -12, "on": 1})
        self.select(TONES, x=50, y=80)
        self.set_window(window)
        self.measure(window)
        # Y 80 of -60 to 0 dB: -12 dB peak; a sine has its rms 3.01 dB below, uniform noise 4.77 dB
        for meter, output, rms in (("meter", "out1", -15.01), ("meterR", "out2", -16.77)):
            self.check.near(f"{output}: peak dB", self.graph.out(meter, "peak"), -12.0, 0.1)
            self.check.near(f"{output}: rms dB", self.graph.out(meter, "rms"), rms, 0.1)
        self.set({"y": 0})
        self.graph.reader.poll(twinsplit.SETTLE)
        self.measure(window)
        self.check.near("Y 0: out1 peak dB", self.graph.out("meter", "peak"), -60.0, 0.1)

    def check_user(self):
        write_remote('Constant("c", { value = 7 })\nConnect("c", "cv1")\nRead(1, "c")\n')
        self.select(USER_1)
        self.reads("user script", {1: 7.0})
        write_remote('Add("a")\nConnect("a", "a.a")\nRead(1, "a")\n')
        self.graph.reader.poll(RELOAD_WAIT)
        self.status("a graph with a cycle (3: error)", 3.0)
        self.reads("the old script keeps running", {1: 7.0})
        modui.ssh(f"rm -f {USER_SCRIPT}")
        self.graph.reader.poll(RELOAD_WAIT)
        self.status("the file removed (2: file missing)", 2.0)
        self.select(THRU)

    def check_extremes_steps(self):
        self.set(self.defaults)
        self.check_extremes(PEAK_LIMIT_DB, {"y": 100})

    def check_load(self):
        self.graph.set("siggen", {"waveform": WHITE_NOISE, "level": -12, "on": 1})
        for script, name in enumerate(SCRIPTS):
            self.select(script)
            self.cpu_of_graph(name)
        self.select(THRU)

    def check_addressing_steps(self):
        self.check_addressing([("x", 101), ("y", 101), ("script", 14)], "JP Lab")

    def xruns(self):
        """The device's xrun count, from a stats message that arrives now."""
        import time

        import devicetest
        start = time.monotonic()
        self.graph.reader.poll(1.5)
        _, counts = devicetest.stats_from_log(self.graph.reader.log, since=start)
        if not counts:
            raise modui.DeviceError("no stats message: xruns unknown")
        return counts[-1]


def make(audible):
    bench = LabBench(audible)

    def alone(step):
        """A step that fails leaves no second instance behind."""
        def run():
            try:
                step()
            finally:
                bench.drop()
        return run

    steps = [
        ("exact", bench.check_exact_steps),
        ("cv", bench.check_cv),
        ("cvin", alone(bench.check_cvin)),
        ("midi", alone(bench.check_midi)),
        ("envelope", bench.check_envelope),
        ("tones", bench.check_tones),
        ("user", bench.check_user),
        ("extremes", bench.check_extremes_steps),
        ("load", bench.check_load),
        ("addressing", bench.check_addressing_steps),
    ]
    return bench, steps, "test board left loaded (knobs 1 to 3 = X, Y, Script; footswitch B = bypass)"


if __name__ == "__main__":
    asks_help = "--help" in sys.argv or "-h" in sys.argv
    saved_script = "" if asks_help else read_remote()
    try:
        code = twinsplit.main(__doc__, make)
    finally:
        if saved_script:
            write_remote(saved_script)
        elif not asks_help:
            modui.ssh(f"rm -f {USER_SCRIPT}; true")
    sys.exit(code)
