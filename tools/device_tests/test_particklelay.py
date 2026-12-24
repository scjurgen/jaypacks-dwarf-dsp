#!/usr/bin/env python3
"""Device integration test of particklelay on the Dwarf.

Needs siggen, meter and particklelay installed (tools/jp.py test-device particklelay deploys them). Empties the graph
and builds siggen/out -> particklelay/in, particklelay/outL -> meter/signal, outR -> meterR/signal (and the outputs to
the audio outputs unless --mute), then:
  - cpu: mean mod-ui CPU with the plugin at its defaults against the same graph before it was added (reported only),
  - exact: Wet 0 gives the input bit for bit on both outputs, bypass on the left one,
  - scripts: every factory script plays with 16 taps (status ok, sound on the wet, no non-finite or denormal samples),
  - taps: identical particles of a user script add coherently, so the wet level follows 10 log10 of the taps
    (1/sqrt(Taps) scaling against the sum), and a particle panned left leaves the right output silent,
  - arrival: a noise burst comes back after the distance of the particle to the sample (a recording from Out L),
    after five seconds of silent input: the silence gate keeps the plugin running,
  - user: a user script written over ssh plays, a broken file keeps the old one (status 3), a removed one reports
    status 2, the first factory script again is ok,
  - jumps: Dry, Wet, Low pass and High pass between their ends every 50 ms on a 237 Hz sine,
  - extremes: every control at its minimum and at its maximum, and silence after loud settings: no non-finite and
    no denormal samples,
  - load: CPU at 16 and 64 taps and with the chaos script at 64 taps (reported), the script still ok,
  - addressing: knobs 1 to 3 -> Taps, X, Y, confirmed by mod-ui's hw_map messages,
  - no xruns but those allowed for by devicetest.judge_xruns() (recordings, graph changes), no problem lines in the
    jack2 journal,
then leaves the board loaded with the addressing (with --restore: reloads the previous pedalboard).

Usage:
  test_particklelay.py [--restore] [--steps LIST] [--mute]
"""

import subprocess
import sys

import devicetest
import rotor
import twinsplit
from devicetest import SCRATCH, SILENCE, WHITE_NOISE, modui
from twinsplit import Bench

SAMPLE_RATE = 48000
SETTLE = 1.0
RELOAD_WAIT = 1.4  # the plugin looks at the file twice a second
SCRIPT_USER = 8  # the Script port: 0 to 7 the plugin's, 8 = user-1
FACTORY_SCRIPTS = range(8)
TEST_SCRIPT = "/data/jaypacks/scripts/particklelay/user-1.lua"
WINDOW = 2.0
# the factory scripts need up to a few seconds until every tap has had its first particle (Occasional: pauses)
SCRIPT_SETTLE = 5.0
# the level of the sum of identical particles against the input, dB, and its tolerance
LEVEL_TOLERANCE_DB = 0.3
TAPS_LEVELS = [(1, 0.0), (4, 6.0206), (16, 12.0412), (64, 18.0618)]
# peaks of the extremes, dB: dry and wet add, the wet is the sum of particles divided by sqrt(Taps)
PEAK_LIMIT_DB = 12.0
LOUD = {"taps": 64, "dry": 100, "wet": 100, "script": 4, "x": 100, "y": 0}
KNOBS = [("taps", 33), ("x", 33), ("y", 33)]
JUMP_FACTOR = 1.5
JUMPED = ["dry", "wet", "lowpass", "highpass"]
SILENT_DB = -90.0
SENSOR = 1e-3
SEGMENT = 3000
ARRIVAL_SECONDS = 5.0
ARRIVAL_SAMPLES = int(ARRIVAL_SECONDS * SAMPLE_RATE)
REMOTE_WAV = "/root/jp_particklelay_test.wav"
# the particle of the user script: one distance, a life of a minute, all of it on the left
FIXED = ("function assignNextTap(tap)\n"
         "    SetTap(tap, { distance = %s, life = 60, fadeIn = 0.001, fadeOut = 0.001, pan = -1 })\n"
         "end\n")


def lag_of_repeat(samples, low, high):
    """The lag in low..high at which the first burst of the recording best matches itself later on."""
    start = next((i for i, v in enumerate(samples) if abs(v) > SENSOR), None)
    if start is None:
        return None
    start += 100
    segment = samples[start:start + SEGMENT]
    best, best_score = None, None
    for lag in range(low, high + 1):
        later = samples[start + lag:start + lag + SEGMENT]
        if len(later) < SEGMENT:
            break
        score = sum(a * b for a, b in zip(segment, later))
        if best_score is None or score > best_score:
            best, best_score = lag, score
    return best


def write_remote(text):
    subprocess.run(["ssh", *modui.SSH_OPTS, f"root@{modui.HOST}",
                    f"mkdir -p {TEST_SCRIPT.rsplit('/', 1)[0]} && cat > {TEST_SCRIPT}"], input=text, text=True,
                   check=True, timeout=30)


def read_remote():
    try:
        return modui.ssh(f"cat {TEST_SCRIPT} 2>/dev/null; true")
    except modui.DeviceError:
        return ""


class ParticklelayBench(Bench):
    def __init__(self, audible):
        super().__init__("particklelay", ["in"], ["outL", "outR"], audible)
        self.saved = None

    def hold(self, text, wait=RELOAD_WAIT):
        """Writes the user script, selects it and waits until the plugin has loaded it."""
        write_remote(text)
        self.set({"script": SCRIPT_USER})
        self.graph.reader.poll(wait)

    def status(self, what, expected=1.0):
        self.check.near(f"{what}: script status", self.graph.out(self.plugin, "scriptStatus"), expected, 0.0)

    def noise(self):
        self.graph.set("siggen", {"waveform": WHITE_NOISE, "level": -12, "on": 1})
        self.set_window(WINDOW)

    def record_burst(self, symbol, seconds):
        """A short burst of noise into the plugin while the output port symbol is recorded."""
        name = rotor.port_named(rotor.jack_ports(), symbol)
        self.graph.set("siggen", {"waveform": SILENCE, "level": -12, "on": 1})
        self.graph.reader.poll(0.5)
        with modui.disturbing(devicetest.RECORDING):
            modui.ssh(f"rm -f {REMOTE_WAV}; (nohup jack_capture --format wav -b FLOAT -d {seconds} -c 1 -p '{name}' "
                      f"{REMOTE_WAV} >/dev/null 2>&1 &); sleep 0.8")
            self.graph.set("siggen", {"waveform": WHITE_NOISE})
            self.graph.reader.poll(0.1)
            self.graph.set("siggen", {"waveform": SILENCE})
            self.graph.reader.poll(seconds + 0.5)
            SCRATCH.mkdir(parents=True, exist_ok=True)
            local = SCRATCH / "particklelay_capture.wav"
            subprocess.run(["scp", "-O", "-q", *modui.SSH_OPTS, f"root@{modui.HOST}:{REMOTE_WAV}", str(local)],
                           check=True, capture_output=True, timeout=120)
            modui.ssh(f"rm -f {REMOTE_WAV}")
        return rotor.parse_float_wav(local.read_bytes(), 1)[0]

    # --- steps

    def check_exact_steps(self):
        self.check_exact([{"dry": 100, "wet": 0}])
        self.check_exact([None], outputs=["outL"])

    def check_scripts(self):
        self.noise()
        for index in FACTORY_SCRIPTS:
            self.set(dict(self.defaults, dry=0, wet=100, taps=16, script=index))
            self.graph.reader.poll(SCRIPT_SETTLE)
            self.measure(WINDOW)
            what = f"factory script {index}"
            self.status(what)
            self.no_bad_samples(what)
            rms = self.graph.out("meter", "rms")
            peak = self.graph.out("meter", "peak")
            self.check.info(f"{what}: Out L rms {rms} dB, peak {peak} dB")
            self.check.above(f"{what}: Out L rms dB (sound on the wet)", rms, -60.0)
            self.check.below(f"{what}: Out L peak dB", peak, PEAK_LIMIT_DB)
        self.set(self.defaults)

    def check_taps(self):
        self.noise()
        self.hold(FIXED % "0.3")
        for taps, expected in TAPS_LEVELS:
            self.set(dict(self.defaults, dry=0, wet=100, taps=taps, script=SCRIPT_USER))
            self.graph.reader.poll(SETTLE + 1.0)
            self.measure(WINDOW)
            left = self.levels_db()[0]
            self.check.near(f"{taps} identical particles: Out L level against the input, dB (10 log10 of the taps)",
                            left, expected, LEVEL_TOLERANCE_DB)
            self.check.below(f"{taps} identical particles panned left: Out R rms dB", self.graph.out("meterR", "rms"),
                             SILENT_DB)
            self.no_bad_samples(f"{taps} taps")
        self.set(self.defaults)

    def check_arrival(self):
        self.hold(FIXED % f"{ARRIVAL_SECONDS}")
        self.set(dict(self.defaults, dry=100, wet=100, taps=1, script=SCRIPT_USER))
        # the noise of the steps before comes back after the distance: wait until the line has emptied
        self.graph.set("siggen", {"waveform": SILENCE, "level": -12, "on": 1})
        self.graph.reader.poll(ARRIVAL_SECONDS + 1.0)
        samples = self.record_burst("outL", 8)
        lag = lag_of_repeat(samples, ARRIVAL_SAMPLES - 40, ARRIVAL_SAMPLES + 40)
        self.check.near("burst of noise, particle at 5 s, five seconds of silent input between: lag of the echo in "
                        "samples", None if lag is None else float(lag), float(ARRIVAL_SAMPLES), 1.0)
        self.set(self.defaults)

    def check_user(self):
        self.noise()
        self.hold(FIXED % "0.3")
        self.set(dict(self.defaults, dry=0, wet=100, taps=4, script=SCRIPT_USER))
        self.graph.reader.poll(SETTLE + 1.0)
        self.status("user script")
        self.measure(WINDOW)
        played = self.graph.out("meter", "rms")
        self.check.info(f"user script: level against the input {self.levels_db()[0]} dB (4 identical particles: 6.02)")
        self.check.info(f"user script: levels against the input {self.levels_db()}, input rms "
                        f"{self.graph.out('meter', 'refRms')} dB")
        self.check.above("user script: Out L rms dB", played, -60.0)
        write_remote("function assignNextTap(tap  -- oops")
        self.graph.reader.poll(RELOAD_WAIT)
        self.status("a broken file (3: compile error)", 3.0)
        self.measure(WINDOW)
        self.check.near("the old script keeps playing: Out L rms dB", self.graph.out("meter", "rms"), played, 0.6)
        modui.ssh(f"rm -f {TEST_SCRIPT}")
        self.graph.reader.poll(RELOAD_WAIT)
        self.status("the file removed (2: file missing)", 2.0)
        self.set({"script": 0})
        self.graph.reader.poll(SCRIPT_SETTLE)
        self.status("the first factory script again")
        self.set(self.defaults)

    def check_jumps_step(self):
        self.hold(FIXED % "0.3")
        self.set(dict(self.defaults, dry=50, wet=50, taps=4, script=SCRIPT_USER))
        jumps = [(symbol, *self.ranges[symbol]) for symbol in JUMPED]
        saved = self.defaults
        self.defaults = dict(saved, taps=4, script=SCRIPT_USER)  # the bench steps back to these between controls
        try:
            self.check_jumps(jumps, JUMP_FACTOR)
        finally:
            self.defaults = saved
        self.set(self.defaults)

    def check_extremes_steps(self):
        self.set(self.defaults)
        self.check_extremes(PEAK_LIMIT_DB, LOUD)

    def check_load(self):
        self.noise()
        cases = [
            ("16 taps, Dense cloud (the defaults)", dict(self.defaults)),
            ("64 taps, Dense cloud", dict(self.defaults, taps=64)),
            ("64 taps, Chaos, X 100, Y 0 (grains of 5 ms)", dict(self.defaults, taps=64, script=4, x=100, y=0)),
        ]
        for label, settings in cases:
            self.set(settings)
            self.graph.reader.poll(SCRIPT_SETTLE)
            self.cpu_of_graph(label)
            self.status(label)
        self.set(self.defaults)

    def check_addressing_steps(self):
        self.check_addressing(KNOBS, "Bypass")


def make(audible):
    bench = ParticklelayBench(audible)
    steps = [
        ("exact", bench.check_exact_steps),
        ("scripts", bench.check_scripts),
        ("taps", bench.check_taps),
        ("arrival", bench.check_arrival),
        ("user", bench.check_user),
        ("jumps", bench.check_jumps_step),
        ("extremes", bench.check_extremes_steps),
        ("load", bench.check_load),
        ("addressing", bench.check_addressing_steps),
    ]
    return bench, steps, "test board left loaded (knobs 1 to 3 = taps, x, y)"


if __name__ == "__main__":
    saved_script = read_remote() if "--help" not in sys.argv else ""
    try:
        code = twinsplit.main(__doc__, make)
    finally:
        if saved_script:
            write_remote(saved_script)
        elif "--help" not in sys.argv:
            modui.ssh(f"rm -f {TEST_SCRIPT}; true")
    sys.exit(code)
