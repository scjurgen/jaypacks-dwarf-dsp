"""Shared parts of the device tests of the rotary speaker (test_rotormotor.py, test_rotorhorn.py, test_rotordrum.py):
recording of JACK ports on the Dwarf (audio and CV alike, float samples), and the test of a rotor plugin (horn or drum),
whose outputs are rebuilt from the recorded input and phase CV by the pedal itself on the Mac
(tests/host/RotorExpected.cpp).

Standard library only.
"""

import array
import math
import subprocess
import sys

import devicetest
import twinsplit
from devicetest import REPO_DIR, SCRATCH, SINE, URI_BASE, WHITE_NOISE, modui

SAMPLE_RATE = 48000.0
VOLTS_PER_TURN = 10.0
MOTOR = "motor"
REMOTE_WAV = "/root/jp_rotor_test.wav"
SYSTEM_EFFECTS = 9000
# samples at the start of a recording that are not compared: the Mac pedal starts with an empty delay
SKIP = 4800
RECORD_SECONDS = 2
# device against Mac, the difference relative to the Mac's output; one sample of CV delay reads about -50 dB
RESIDUAL_DB = -80.0
# white noise at -12 dBFS, level at +12 dB, crosstalk adds the other mic
PEAK_LIMIT_DB = 6.0
SILENT_DB = -200.0


def jack_ports():
    """{full port name: [connected port names]} of the device's JACK graph."""
    ports, current = {}, None
    for line in modui.ssh("jack_lsp -c").splitlines():
        if line.startswith((" ", "\t")):
            if current is not None:
                ports[current].append(line.strip())
        elif ":" in line:
            current = line.strip()
            ports[current] = []
    return ports


def port_named(ports, symbol):
    """The only port with this symbol among the plugins of the graph; the system's own effects have numbers from
    SYSTEM_EFFECTS on (effect_9994 listens to Input 2 and has a port "in" too)."""
    found = [name for name in ports if name.startswith("effect_") and name.split(":", 1)[1] == symbol
             and int(name[len("effect_"):].split(":", 1)[0]) < SYSTEM_EFFECTS]
    if len(found) != 1:
        raise modui.DeviceError(f"{len(found)} JACK ports named {symbol}")
    return found[0]


def parse_float_wav(data, channels):
    """The channels of a float32 WAV file as arrays of floats."""
    at = 12
    while at + 8 <= len(data):
        chunk, size = data[at:at + 4], int.from_bytes(data[at + 4:at + 8], "little")
        if chunk == b"data":
            samples = array.array("f")
            body = data[at + 8:at + 8 + size]
            samples.frombytes(body[:len(body) - len(body) % (4 * channels)])
            return [samples[k::channels] for k in range(channels)]
        at += 8 + size + size % 2
    raise modui.DeviceError("no data chunk in the recording")


def record(names, seconds=RECORD_SECONDS):
    """Record the JACK ports on the device, one channel each, in the same cycles; recorded and fetched in one ssh call."""
    ports = " ".join(f"-p '{name}'" for name in names)
    data = modui.ssh_bytes(
        f"jack_capture --format wav -b FLOAT -d {seconds} -c {len(names)} {ports} {REMOTE_WAV} >/dev/null 2>&1 "
        f"&& cat {REMOTE_WAV}; status=$?; rm -f {REMOTE_WAV}; exit $status", timeout=seconds + 120)
    SCRATCH.mkdir(parents=True, exist_ok=True)
    (SCRATCH / "rotor_capture.wav").write_bytes(data)
    return parse_float_wav(data, len(names))


def rotor_hz(cv):
    """(mean, lowest, highest) rotation in Hz from a phase CV."""
    steps = []
    for before, after in zip(cv, cv[1:]):
        step = (after - before) / VOLTS_PER_TURN
        steps.append(step - round(step))
    return (sum(steps) / len(steps) * SAMPLE_RATE, min(steps) * SAMPLE_RATE, max(steps) * SAMPLE_RATE)


def interleave(first, second):
    both = array.array("f", bytes(8 * len(first)))
    both[0::2], both[1::2] = first, second
    return both


class RotorBench(twinsplit.Bench):
    """The bench of a rotor plugin: the twin split bench with the motor as a CV source."""

    def __init__(self, plugin, kind, audible):
        super().__init__(plugin, ["in"], ["outL", "outR"], audible)
        self.kind = kind
        self.expected_tool = REPO_DIR / "build-tests" / "tests" / "host" / "rotor_expected"

    def mac_render(self, source, cv, settings):
        """(left, right) of the pedal on the Mac."""
        if not self.expected_tool.exists():
            subprocess.run(["cmake", "--build", str(REPO_DIR / "build-tests"), "--target", "rotor_expected"],
                           check=True, capture_output=True)
        SCRATCH.mkdir(parents=True, exist_ok=True)
        given, made = SCRATCH / "rotor_in.f32", SCRATCH / "rotor_out.f32"
        given.write_bytes(interleave(source, cv).tobytes())
        subprocess.run([str(self.expected_tool), self.kind, str(given), str(made),
                        *[f"{k}={v}" for k, v in settings.items()]], check=True, capture_output=True)
        samples = array.array("f")
        samples.frombytes(made.read_bytes())
        return samples[0::2], samples[1::2]

    def compare(self, what, settings, turning):
        self.graph.reader.poll(twinsplit.SETTLE)
        ports = jack_ports()
        source = ports[port_named(ports, "in")]
        names = [source[0], port_named(ports, "outL"), port_named(ports, "outR")]
        if turning:
            names.append(port_named(ports, "hornPhase" if self.kind == "horn" else "drumPhase"))
        # a recording can cost an xrun (jack_capture joining the graph), which the run's xrun check allows for
        before = devicetest.last_xruns(self.graph.reader)
        channels = record(names)
        self.recording_xruns += devicetest.next_xruns(self.graph.reader) - before
        cv = channels[3] if turning else array.array("f", bytes(4 * len(channels[0])))
        if turning:
            self.check.info(f"{what}: rotor {rotor_hz(cv)[0]:.3f} Hz")
        for side, device, mac in zip(("left", "right"), channels[1:3],
                                     self.mac_render(channels[0], cv, dict(self.defaults, **settings))):
            error = math.fsum((d - m) ** 2 for d, m in zip(device[SKIP:], mac[SKIP:]))
            power = math.fsum(m * m for m in mac[SKIP:])
            residual = None if power == 0.0 else 10.0 * math.log10(error / power + 1e-30)
            self.check.below(f"{what}, {side}: device - Mac dB", residual, RESIDUAL_DB)

    def check_render(self, cases):
        """The motor at fast turns the rotor; white noise in."""
        modui.add_plugin(MOTOR, URI_BASE + "rotormotor", x=350, y=600)
        symbol = "hornPhase" if self.kind == "horn" else "drumPhase"
        try:
            modui.connect(f"{MOTOR}/{symbol}", f"{self.plugin}/phase")
            self.graph.set(MOTOR, {"speed": 2})
            self.graph.set("siggen", {"waveform": WHITE_NOISE, "level": -12, "on": 1})
            self.graph.reader.poll(8.0)
            for settings in cases:
                self.set(dict(self.defaults, **settings))
                self.compare(twinsplit.describe(settings), settings, True)
        finally:
            modui.remove_plugin(MOTOR)
            self.set(self.defaults)

    def check_unplugged(self):
        """Without a cable at Phase the rotor stands at the front."""
        self.graph.set("siggen", {"waveform": SINE, "frequency": 1000, "level": -12, "on": 1})
        self.set(self.defaults)
        self.compare("no cable at Phase", {}, False)

    def check_off(self):
        self.set_window(twinsplit.LEVEL_WINDOW)
        self.graph.set("siggen", {"waveform": SINE, "frequency": 500, "level": -12, "on": 1})
        self.set(dict(self.defaults, level=-60))
        self.graph.reader.poll(twinsplit.SETTLE)
        self.measure(twinsplit.LEVEL_WINDOW)
        for meter in self.meters:
            self.check.below(f"level -60: {self.side(meter)}peak dB", self.graph.out(meter, "peak"), SILENT_DB)
        self.set(self.defaults)


def make(plugin, kind, label, cases, knobs, loud, audible):
    bench = RotorBench(plugin, kind, audible)
    jumps = [(symbol, *bench.ranges[symbol]) for symbol in bench.ranges]
    steps = [
        ("render", lambda: bench.check_render(cases)),
        ("unplugged", bench.check_unplugged),
        ("off", bench.check_off),
        ("jumps", lambda: bench.check_jumps(jumps)),
        ("extremes", lambda: bench.check_extremes(PEAK_LIMIT_DB, loud)),
        ("addressing", lambda: bench.check_addressing(knobs, label)),
    ]
    missing = devicetest.missing_plugins(["rotormotor"])
    if missing:
        sys.exit(f"test_{plugin}: not installed: {missing} (tools/jp.py test-device {plugin} deploys it)")
    return bench, steps, "test board left loaded"

