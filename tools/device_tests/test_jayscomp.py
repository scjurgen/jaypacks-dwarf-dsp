#!/usr/bin/env python3
"""Device integration test of jayscomp on the Dwarf.

Needs siggen, meter and jayscomp installed (tools/jp.py test-device jayscomp deploys them). Empties the graph; siggen
feeds both inputs (In and Side Chain), the meter reads Out against siggen, and Out goes to the audio outputs unless
--mute. Then:
  - cpu: mean mod-ui CPU with the plugin against the same graph before it was added (reported only),
  - exact: bypass, and Blend 0 with Level 0, pass the input bit for bit,
  - render: inputs and all three outputs recorded on the device with jack_capture; the pedal on the Mac
    (jayscomp_expected) makes the same from the recorded inputs, with several settings,
  - sidechain: a second siggen at the Side Chain input drives the compression (Detector Side Chain), again compared
    with the Mac; with no cable there the output is the input and both CVs are 0 V,
  - meter: the reduction the plugin reports against the CV,
  - bypass: what the two CV outputs do while the plugin is bypassed (reported: mod-host does not run a bypassed
    plugin, so they hold their last block),
  - cv: the Envelope CV registered as an addressing source in mod-ui and the level of another siggen mapped to it,
  - jumps: knobs jumping every 50 ms, no click,
  - extremes: every control at its minimum and at its maximum: finite, no denormals,
  - addressing: knobs 1 to 3 -> threshold, ratio, level, footswitch B -> bypass, confirmed by mod-ui's hw_map,
  - no xruns while the graph processes, apart from those inside the recordings (jack_capture causes them with or
    without the plugin, measured 2026-12-22: 5 in 40 recordings either way), no problem lines in the jack2 journal,
then leaves the board loaded with the addressing (with --restore: reloads the previous pedalboard).

Usage:
  test_jayscomp.py [--restore] [--steps LIST] [--mute]
"""

import array
import math
import subprocess
import sys
import time

import devicetest
import rotor
import twinsplit
from devicetest import REPO_DIR, SCRATCH, SINE, URI_BASE, WHITE_NOISE, modui

PEAK_LIMIT_DB = 40.0
# the recording starts in the middle of the signal, the pedal on the Mac at rest: after this time the detectors agree
SKIP = 72000
RECORD_SECONDS = 3
# device against Mac, the difference relative to the Mac's output
RESIDUAL_DB = -80.0
CV_TOLERANCE_V = 0.01
# mod-ui sends "stats <cpu> <xruns>" about once a second
XRUN_WAIT = 1.5
SIDE = "side"
TARGET = "target"
CV_SOURCE = "/cv/graph/jayscomp/cvEnv"
RENDER_CASES = [
    {},
    {"threshold": -45, "ratio": 8, "knee": 12, "attack": 1, "release": 50, "level": -6},
    {"threshold": -40, "ratio": 20, "knee": 0, "blend": 50, "autoGain": 0, "lowCut": 300},
]
SIDE_CASE = {"source": 1, "threshold": -35, "ratio": 10, "attack": 2, "release": 60, "autoGain": 0}


def own_port(ports, symbol):
    """The plugin's JACK port with this symbol: siggen and the meter have an "out" too, only jayscomp has "key"."""
    client = rotor.port_named(ports, "key").split(":", 1)[0]
    return f"{client}:{symbol}"


class CompBench(twinsplit.Bench):
    def __init__(self, audible):
        super().__init__("jayscomp", ["in", "key"], ["out"], audible)

    def mac(self, source, key, settings):
        """(out, envelope, reduction) of the pedal on the Mac."""
        if not self.expected_tool.exists():
            subprocess.run(["cmake", "--build", str(REPO_DIR / "build-tests"), "--target", "jayscomp_expected"],
                           check=True, capture_output=True)
        SCRATCH.mkdir(parents=True, exist_ok=True)
        given, made = SCRATCH / "jayscomp_in.f32", SCRATCH / "jayscomp_out.f32"
        given.write_bytes(rotor.interleave(source, key).tobytes())
        subprocess.run([str(self.expected_tool), str(given), str(made), *[f"{k}={v}" for k, v in settings.items()]],
                       check=True, capture_output=True)
        samples = array.array("f")
        samples.frombytes(made.read_bytes())
        return samples[0::3], samples[1::3], samples[2::3]

    def xruns(self):
        """The device's xrun count, from a stats message that arrives now."""
        start = time.monotonic()
        self.graph.reader.poll(XRUN_WAIT)
        _, counts = devicetest.stats_from_log(self.graph.reader.log, since=start)
        if not counts:
            raise modui.DeviceError("no stats message: xruns unknown")
        return counts[-1]

    def capture(self):
        """(in, key, out, envelope, reduction) recorded on the device in the same cycles; an unconnected input is
        silence."""
        ports = rotor.jack_ports()
        inputs = [ports[own_port(ports, symbol)] for symbol in ("in", "key")]
        sources = [connected[0] for connected in inputs if connected]
        names = sources + [own_port(ports, symbol) for symbol in ("out", "cvEnv", "cvGain")]
        before = self.xruns()
        channels = rotor.record(names, RECORD_SECONDS)
        self.recording_xruns += self.xruns() - before
        silent = array.array("f", bytes(4 * len(channels[0])))
        fed = [channels.pop(0) if connected else silent for connected in inputs]
        return fed[0], fed[1], channels[0], channels[1], channels[2]

    def compare(self, what, settings):
        self.graph.reader.poll(2.0)
        source, key, out, envelope, reduction = self.capture()
        mac_out, mac_envelope, mac_reduction = self.mac(source, key, dict(self.defaults, **settings))
        error = math.fsum((d - m) ** 2 for d, m in zip(out[SKIP:], mac_out[SKIP:]))
        power = math.fsum(m * m for m in mac_out[SKIP:])
        residual = None if power == 0.0 else 10.0 * math.log10(error / power + 1e-30)
        self.check.below(f"{what}: out, device - Mac dB", residual, RESIDUAL_DB)
        for name, device, mac in (("envelope", envelope, mac_envelope), ("reduction", reduction, mac_reduction)):
            worst = max(abs(d - m) for d, m in zip(device[SKIP:], mac[SKIP:]))
            self.check.below(f"{what}: {name} CV, largest difference from the Mac V", worst, CV_TOLERANCE_V)
            self.check.info(f"{what}: {name} CV {min(device[SKIP:]):.3f} .. {max(device[SKIP:]):.3f} V")

    def check_render(self):
        self.graph.set("siggen", {"waveform": WHITE_NOISE, "level": -12, "on": 1})
        for settings in RENDER_CASES:
            self.set(dict(self.defaults, **settings))
            self.compare(twinsplit.describe(settings), settings)
        self.graph.set("siggen", {"waveform": SINE, "frequency": 82, "level": -6})
        self.set(self.defaults)
        self.compare("82 Hz sine, defaults", {})

    def check_sidechain(self):
        modui.add_plugin(SIDE, URI_BASE + "siggen", x=50, y=600)
        try:
            modui.disconnect("siggen/out", "jayscomp/key")
            modui.connect(f"{SIDE}/out", "jayscomp/key")
            self.graph.set("siggen", {"waveform": SINE, "frequency": 1000, "level": -40, "on": 1})
            self.graph.set(SIDE, {"waveform": SINE, "frequency": 200, "level": -6, "on": 1})
            self.set(dict(self.defaults, **SIDE_CASE))
            self.compare("side chain 200 Hz -6 dB, input 1 kHz -40 dB", SIDE_CASE)
            self.set_window(twinsplit.LEVEL_WINDOW)
            self.measure(twinsplit.LEVEL_WINDOW)
            self.check.below("side chain: level of the input's sine - input dB (ducked)", self.levels_db()[0], -15.0)
        finally:
            modui.remove_plugin(SIDE)
        # nothing at the Side Chain input
        self.set(dict(self.defaults, **SIDE_CASE))
        self.graph.reader.poll(2.0)
        source, _, out, envelope, reduction = self.capture()
        worst = max(abs(a - b) for a, b in zip(out, source))
        self.check.near("no side chain cable: largest difference of out and in", worst, 0.0, 0.0)
        self.check.near("no side chain cable: largest envelope CV V", max(map(abs, envelope)), 0.0, 0.0)
        self.check.near("no side chain cable: largest reduction CV V", max(map(abs, reduction)), 0.0, 0.0)
        modui.connect("siggen/out", "jayscomp/key")
        self.set(self.defaults)

    def check_meter(self):
        self.graph.set("siggen", {"waveform": SINE, "frequency": 1000, "level": -6, "on": 1})
        for threshold in (-50, -30, 0):
            self.set(dict(self.defaults, threshold=threshold))
            self.graph.reader.poll(2.0)
            _, _, _, _, reduction = self.capture()
            volts = sum(reduction) / len(reduction)
            self.graph.reader.poll(0.5)
            reported = self.graph.out("jayscomp", "gainReduction")
            self.check.near(f"threshold {threshold}: reported reduction dB (CV {volts:.3f} V)", reported,
                            3.0 * volts, 0.3)
        self.set(self.defaults)

    def check_bypass_cv(self):
        self.graph.set("siggen", {"waveform": SINE, "frequency": 1000, "level": -6, "on": 1})
        self.set(self.defaults)
        for bypassed in (True, False):
            self.graph.bypass(self.plugin, bypassed)
            self.graph.reader.poll(2.0)
            _, _, _, envelope, reduction = self.capture()
            self.check.info(f"bypass {'on' if bypassed else 'off'}: envelope CV {min(envelope):.3f} .. "
                            f"{max(envelope):.3f} V, reduction CV {min(reduction):.3f} .. {max(reduction):.3f} V")

    def check_cv_addressing(self):
        """The envelope drives the level of a second siggen: mapped to -60..0 dB, its level is the detector's."""
        modui.add_plugin(TARGET, URI_BASE + "siggen", x=350, y=600)
        meter = "meterCv"
        modui.add_plugin(meter, URI_BASE + "meter", x=650, y=600)
        try:
            modui.connect(f"{TARGET}/out", f"{meter}/signal")
            modui.connect(f"{TARGET}/out", f"{meter}/reference")
            self.graph.set(TARGET, {"waveform": SINE, "frequency": 440, "level": -60, "on": 1})
            self.graph.set("siggen", {"waveform": SINE, "frequency": 1000, "level": -12, "on": 1})
            self.set(dict(self.defaults, release=1000, attack=1))
            added = modui.http_post("/pedalboard/cv_addressing_plugin_port/add",
                                    {"uri": CV_SOURCE, "name": "Jays Comp Envelope"})
            self.check.info(f"cv source add: {added!r}")
            body = {"uri": CV_SOURCE, "label": "Envelope", "minimum": -60.0, "maximum": 0.0, "value": -60.0,
                    "steps": 33, "tempo": False, "dividers": None, "page": 0, "subpage": 0, "coloured": False,
                    "momentary": 0, "operationalMode": "+"}
            answer = modui.http_post_json(f"/effect/parameter/address/graph/{TARGET}/level", body)
            self.check.info(f"cv addressing: {answer!r}")
            self.graph.reader.poll(2.0)
            _, _, _, envelope, _ = self.capture()
            volts = sum(envelope) / len(envelope)
            self.graph.set(meter, {"window": 1.0})
            self.graph.measure(1.0, meter)
            rms = self.graph.out(meter, "rms")
            expected = -60.0 + 6.0 * volts - 3.01
            self.check.near(f"a siggen level mapped to the envelope CV ({volts:.3f} V): its rms dB", rms, expected, 0.5)
        finally:
            modui.remove_plugin(TARGET)
            modui.remove_plugin(meter)
            modui.http_post("/pedalboard/cv_addressing_plugin_port/remove", {"uri": CV_SOURCE})
            self.set(self.defaults)


def make(audible):
    bench = CompBench(audible)
    jumps = [("threshold", -60, 0), ("ratio", 1, 20), ("knee", 0, 18), ("blend", 0, 100), ("level", -24, 24),
             ("lowCut", 20, 500), ("autoGain", 0, 1), ("source", 0, 1)]
    steps = [
        ("exact", lambda: bench.check_exact([None, {"blend": 0}])),
        ("render", bench.check_render),
        ("sidechain", bench.check_sidechain),
        ("meter", bench.check_meter),
        ("bypass", bench.check_bypass_cv),
        ("cv", bench.check_cv_addressing),
        ("jumps", lambda: bench.check_jumps(jumps)),
        ("extremes", lambda: bench.check_extremes(PEAK_LIMIT_DB, {"threshold": -60, "ratio": 20, "level": 12})),
        ("addressing", lambda: bench.check_addressing([("threshold", 101), ("ratio", 101), ("level", 97)],
                                                      "Jays Comp")),
    ]
    return bench, steps, "test board left loaded (knobs 1 to 3 = threshold, ratio, level, footswitch B = bypass)"


if __name__ == "__main__":
    sys.exit(twinsplit.main(__doc__, make))
