"""Shared bench of the device tests of the plugins with a CV input (test_jaysvca.py, test_jayswah.py): the twin split
bench with a CV source (a second siggen "driver" into Jays Comp "comp", whose CV output feeds the plugin), recordings
of the plugin's inputs, CV and outputs on the device, and the same made from the recorded inputs by the pedal on the
Mac (<plugin>_expected). Standard library only.
"""

import array
import math
import subprocess
import time

import devicetest
import rotor
import twinsplit
from devicetest import REPO_DIR, SCRATCH, SINE, URI_BASE, modui

# the recording starts in the middle of the signal, the pedal on the Mac at rest: after this time they agree
SKIP = 72000
RECORD_SECONDS = 3
# mod-ui sends "stats <cpu> <xruns>" about once a second
XRUN_WAIT = 1.5
DRIVER = "driver"
COMP = "comp"


class CvBench(twinsplit.Bench):
    """cv_port: the plugin's CV input symbol; cv_output: the Jays Comp output that drives it."""

    def __init__(self, plugin, inputs, outputs, cv_port, cv_output, audible):
        super().__init__(plugin, inputs, outputs, audible)
        self.cv_port = cv_port
        self.cv_output = cv_output

    def add_driver(self):
        """The CV source: driver -> comp -> the plugin's CV input. Call once, after the cpu step."""
        missing = devicetest.missing_plugins(["jayscomp"])
        if missing:
            raise modui.DeviceError("jayscomp is not installed (tools/jp.py deploy jayscomp)")
        modui.add_plugin(DRIVER, URI_BASE + "siggen", x=50, y=700)
        modui.add_plugin(COMP, URI_BASE + "jayscomp", x=200, y=500)
        modui.connect(f"{DRIVER}/out", f"{COMP}/in")
        self.connect_cv()
        self.graph.reader.poll(1.0)

    def connect_cv(self):
        modui.connect(f"{COMP}/{self.cv_output}", f"{self.plugin}/{self.cv_port}")

    def disconnect_cv(self):
        modui.disconnect(f"{COMP}/{self.cv_output}", f"{self.plugin}/{self.cv_port}")

    def drive(self, level_db, waveform=SINE, frequency=200):
        """What the CV source hears: its level sets the voltage."""
        self.graph.set(DRIVER, {"waveform": waveform, "frequency": frequency, "level": level_db, "on": 1})

    def xruns(self):
        """The device's xrun count, from a stats message that arrives now."""
        start = time.monotonic()
        self.graph.reader.poll(XRUN_WAIT)
        _, counts = devicetest.stats_from_log(self.graph.reader.log, since=start)
        if not counts:
            raise modui.DeviceError("no stats message: xruns unknown")
        return counts[-1]

    def capture(self):
        """(inputs..., CV, outputs...) recorded on the device in the same cycles; an unconnected input is silence."""
        ports = rotor.jack_ports()
        client = rotor.port_named(ports, self.cv_port).split(":", 1)[0]
        taken = [ports[f"{client}:{symbol}"] for symbol in [*self.inputs, self.cv_port]]
        sources = [connected[0] for connected in taken if connected]
        names = list(dict.fromkeys(sources + [f"{client}:{symbol}" for symbol in self.outputs]))
        before = self.xruns()
        channels = dict(zip(names, rotor.record(names, RECORD_SECONDS)))
        self.recording_xruns += self.xruns() - before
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
        self.graph.reader.poll(2.0)
        fed, outputs = self.capture()
        expected = self.mac(fed, dict(self.defaults, **settings))
        for symbol, device, mac in zip(self.outputs, outputs, expected):
            error = math.fsum((d - m) ** 2 for d, m in zip(device[SKIP:], mac[SKIP:]))
            power = math.fsum(m * m for m in mac[SKIP:])
            residual = None if power == 0.0 else 10.0 * math.log10(error / power + 1e-30)
            self.check.below(f"{what}: {symbol}, device - Mac dB", residual, residual_db)
        cv = fed[-1][SKIP:]
        self.check.info(f"{what}: CV {min(cv):.3f} .. {max(cv):.3f} V")
        return math.fsum(cv) / len(cv)
