"""Shared bench of the device tests of the plugins with a CV input (test_jaysvca.py, test_jayswah.py): the twin split
bench with a CV source (a lab "source" with its Voltages script, whose CV outputs feed the plugin), recordings
of the plugin's inputs, CV and outputs on the device, and the same made from the recorded inputs by the pedal on the
Mac (<plugin>_expected). Standard library only.
"""

import array
import math
import subprocess

import devicetest
import rotor
import twinsplit
from devicetest import REPO_DIR, SCRATCH, URI_BASE, modui

# the recording starts in the middle of the signal, the pedal on the Mac at rest: after this time they agree
SKIP = 72000
RECORD_SECONDS = 3
# the CV ramp takes 4 s: a recording of a moving CV is this long whatever the bench's record_seconds
RAMP_SECONDS = 3
# wait after a setting has changed, before the recording
RECORD_SETTLE = 2.0
SOURCE = "source"
# the source's outputs: a constant voltage (its X knob) and a ramp from 0 to 10 V that starts again every 4 s
STEADY = "cv1"
MOVING = "cv3"
VOLTAGES_SCRIPT = 1


class CvBench(twinsplit.Bench):
    """cv_port: the plugin's CV input symbol. A plugin that settles quickly lowers record_seconds, skip (samples at
    the start of a recording that are not compared) and record_settle."""

    def __init__(self, plugin, inputs, outputs, cv_port, audible):
        super().__init__(plugin, inputs, outputs, audible)
        self.cv_port = cv_port
        self.cv_output = STEADY
        self.record_seconds = RECORD_SECONDS
        self.skip = SKIP
        self.record_settle = RECORD_SETTLE

    def add_source(self):
        """The CV source: source -> the plugin's CV input. Call once, after the cpu step."""
        missing = devicetest.missing_plugins(["lab"])
        if missing:
            raise modui.DeviceError("lab is not installed (tools/jp.py deploy lab)")
        modui.add_plugin(SOURCE, URI_BASE + "lab", x=200, y=500)
        self.graph.set(SOURCE, {"script": VOLTAGES_SCRIPT})
        self.connect_cv()
        self.graph.reader.poll(2.0)

    def connect_cv(self):
        modui.connect(f"{SOURCE}/{self.cv_output}", f"{self.plugin}/{self.cv_port}")

    def disconnect_cv(self):
        modui.disconnect(f"{SOURCE}/{self.cv_output}", f"{self.plugin}/{self.cv_port}")

    def move_cv(self, moving):
        """The CV from the ramp (True) or from the steady voltage."""
        self.disconnect_cv()
        self.cv_output = MOVING if moving else STEADY
        self.connect_cv()

    def drive(self, volts):
        """The steady voltage."""
        self.graph.set(SOURCE, {"x": 10.0 * volts})

    def capture(self):
        """(inputs..., CV, outputs...) recorded on the device in the same cycles; an unconnected input is silence."""
        ports = rotor.jack_ports()
        client = rotor.port_named(ports, self.cv_port).split(":", 1)[0]
        taken = [ports[f"{client}:{symbol}"] for symbol in [*self.inputs, self.cv_port]]
        sources = [connected[0] for connected in taken if connected]
        names = list(dict.fromkeys(sources + [f"{client}:{symbol}" for symbol in self.outputs]))
        seconds = RAMP_SECONDS if self.cv_output == MOVING else self.record_seconds
        before = devicetest.last_xruns(self.graph.reader)
        channels = dict(zip(names, rotor.record(names, seconds)))
        self.recording_xruns += devicetest.next_xruns(self.graph.reader) - before
        silent = array.array("f", bytes(4 * len(next(iter(channels.values())))))
        fed = [channels[connected[0]] if connected else silent for connected in taken]
        return fed, [channels[f"{client}:{symbol}"] for symbol in self.outputs]

    def mac(self, fed, settings):
        """The outputs of the pedal on the Mac for the recorded inputs and CV."""
        if not self.expected_tool.exists():
            subprocess.run(["cmake", "--build", str(REPO_DIR / "build-tests"), "--target", self.expected_tool.name],
                           check=True, capture_output=True)
        SCRATCH.mkdir(parents=True, exist_ok=True)
        given, made = SCRATCH / f"{self.plugin}_in.f32", SCRATCH / f"{self.plugin}_out.f32"
        frames = array.array("f", bytes(4 * len(fed) * len(fed[0])))
        for k, channel in enumerate(fed):
            frames[k::len(fed)] = channel
        given.write_bytes(frames.tobytes())
        subprocess.run([str(self.expected_tool), str(given), str(made), *[f"{k}={v}" for k, v in settings.items()]],
                       check=True, capture_output=True)
        samples = array.array("f")
        samples.frombytes(made.read_bytes())
        return [samples[k::len(self.outputs)] for k in range(len(self.outputs))]

    def compare(self, what, settings, residual_db):
        """Records and checks the device's outputs against the Mac's; returns the mean CV in volts."""
        self.graph.reader.poll(self.record_settle)
        fed, outputs = self.capture()
        expected = self.mac(fed, dict(self.defaults, **settings))
        for symbol, device, mac in zip(self.outputs, outputs, expected):
            error = math.fsum((d - m) ** 2 for d, m in zip(device[self.skip:], mac[self.skip:]))
            power = math.fsum(m * m for m in mac[self.skip:])
            residual = None if power == 0.0 else 10.0 * math.log10(error / power + 1e-30)
            self.check.below(f"{what}: {symbol}, device - Mac dB", residual, residual_db)
        cv = fed[-1][self.skip:]
        self.check.info(f"{what}: CV {min(cv):.3f} .. {max(cv):.3f} V")
        return math.fsum(cv) / len(cv)
