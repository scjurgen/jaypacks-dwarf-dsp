#!/usr/bin/env python3
"""Device integration test of jayscopycat on the Dwarf.

Needs siggen, meter and jayscopycat installed (tools/jp.py test-device jayscopycat deploys them). Empties the graph and
builds siggen/out -> jayscopycat/in (the Return stays unpatched), jayscopycat/outL -> meter/signal, outR ->
meterR/signal (and the outputs to the audio outputs unless --mute), then:
  - cpu: mean mod-ui CPU with the plugin at its defaults against the same graph before it was added (reported only),
  - exact: Mix 0 gives the input bit for bit on both outputs, bypass on the left one (the host's bypass copies input
    i to output i, so Out R carries the Return),
  - levels: the level of a sine in each output against the pedal on the Mac (jayscopycat_expected): 1:1 and Analog
    repeats, feedback, Age, diffusion and the stereo wet,
  - hold: noise held with Feed 0 repeats bit for bit for 18 passes at 1:1 (recorded from the left output), and wears
    with Repeats Analog at Age 100,
  - switches: with noise playing, Echo In off keeps the repeats going bit for bit (Feedback 100: nothing new enters),
    Feed In off does the same to a held loop with Feed 100, and Feed In on again layers onto it,
  - bars: Sync Bars follows the board's tempo and beats per bar (mod-ui's transport-bpm and transport-bpb): the
    period of the repeats recorded from Send is the half bar to the sample,
  - loopfx: a cable from Send to Return in Serial makes the loop longer than Time by about one JACK period (reported
    and bounded), Parallel with the Return unpatched keeps the length to the sample,
  - jumps: Feedback, Feed, Diffusion, Age, Mix, Width and Hold between their ends every 50 ms on a 237 Hz sine,
  - extremes: every control at its minimum and at its maximum, and silence after a held loop: no non-finite and no
    denormal samples,
  - addressing: knobs 1 to 3, footswitch B -> Echo In and C -> Feed In, confirmed by mod-ui's hw_map messages,
  - no xruns but those allowed for by devicetest.judge_xruns() (recordings, graph changes), no problem lines in the
    jack2 journal,
then leaves the board loaded with the addressing (with --restore: reloads the previous pedalboard).

Usage:
  test_jayscopycat.py [--restore] [--steps LIST] [--mute]
"""

import math
import subprocess
import sys

import devicetest
import rotor
import twinsplit
from devicetest import SCRATCH, SILENCE, WHITE_NOISE, modui
from twinsplit import Bench

SAMPLE_RATE = 48000
# the level against the Mac, dB: the same code on both, one hardware's rounding apart
LEVEL_TOLERANCE_DB = 0.1
# the level settles after this long (feedback up to 50 %: 0.5 ** 30)
LEVEL_SETTLE = 3.0
# a held 1:1 loop repeats bit for bit; the recording is float
HOLD_TOLERANCE = 1e-6
HOLD_TIME_MS = 100
HOLD_PERIOD = HOLD_TIME_MS * SAMPLE_RATE // 1000
# Analog at Age 100 loses at least this much in 15 passes of noise (the Mac: documentation/JaysCopycat/)
ANALOG_LOSS_DB = -6.0
# peaks of the extremes, dB: the guard bounds the loop, the wet is the loop signal run through allpass chains
PEAK_LIMIT_DB = 12.0
LOUD = {"feedback": 100, "hold": 1, "feed": 100, "loopFx": 2, "mix": 100, "repeats": 1, "age": 100}
# noise level of the switch checks: the loop stays below the level guard's threshold, so it repeats bit for bit
SWITCH_LEVEL = -18
# knobs of the face that the test addresses, and the footswitches take Echo In and Feed In
KNOBS = [("time", 33), ("feedback", 33), ("feed", 33)]
# a loop adds the signal back with a changed gain, so the amplitude itself moves between the steady states at the ends
# (the steps are 20 ms ramps): the sample step may be 1.5 times the largest steady one (the bench's default is 1.3)
JUMP_FACTOR = 1.5
NOT_JUMPED = {"time", "repeats", "loopFx", "sync", "note", "tempo", "beatsPerBar", "bars"}
REMOTE_WAV = "/root/jp_copycat_test.wav"
# (beats per bar, tempo) and the half bar they give in samples
BARS = [(3, 120, 36000), (3, 90, 48000), (7, 120, 84000)]
SENSOR = 1e-3
SEGMENT = 3000

LEVEL_CASES = [
    ({"mix": 100, "width": 0, "time": 100, "feedback": 0, "repeats": 0}, 1000),
    ({"mix": 100, "width": 0, "time": 100, "feedback": 50, "repeats": 0}, 1000),
    ({"mix": 100, "width": 0, "time": 100, "feedback": 0, "repeats": 1, "age": 100}, 8000),
    ({"mix": 100, "width": 0, "time": 100, "feedback": 50, "repeats": 1, "age": 70}, 9000),
    ({"mix": 50, "width": 100, "time": 250, "feedback": 40, "diffusion": 60, "repeats": 1, "age": 50}, 500),
]


def rms(values):
    return (sum(v * v for v in values) / len(values)) ** 0.5


def lag_of_repeat(samples, low, high):
    """The lag in low..high at which the first burst in the recording best matches itself later on (the period of the
    repeats)."""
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


def pass_difference(samples):
    """(passes, largest sample difference of a later pass from the second one) of a loop of HOLD_PERIOD samples."""
    passes = len(samples) // HOLD_PERIOD - 1
    first = samples[HOLD_PERIOD:2 * HOLD_PERIOD]
    worst = max(abs(samples[k * HOLD_PERIOD + i] - first[i]) for k in range(2, passes) for i in range(HOLD_PERIOD))
    return passes, worst


class CopycatBench(Bench):
    def __init__(self, audible):
        super().__init__("jayscopycat", ["in"], ["outL", "outR"], audible)

    def record_port(self, symbol, seconds=rotor.RECORD_SECONDS):
        self.graph.reader.poll(twinsplit.SETTLE)
        name = rotor.port_named(rotor.jack_ports(), symbol)
        return rotor.record([name], seconds)[0]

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
            local = SCRATCH / "copycat_capture.wav"
            subprocess.run(["scp", "-O", "-q", *modui.SSH_OPTS, f"root@{modui.HOST}:{REMOTE_WAV}", str(local)],
                           check=True, capture_output=True, timeout=120)
            modui.ssh(f"rm -f {REMOTE_WAV}")
        return rotor.parse_float_wav(local.read_bytes(), 1)[0]

    # --- steps

    def check_exact_steps(self):
        self.check_exact([{"mix": 0}])
        # the host's bypass copies input i to output i: Out R gets the Return, which is silent unless patched
        self.check_exact([None], outputs=["outL"])

    def check_levels_steps(self):
        self.check_levels(LEVEL_CASES, LEVEL_TOLERANCE_DB, settle=LEVEL_SETTLE)

    def check_hold(self):
        loop = dict(self.defaults, time=HOLD_TIME_MS, feedback=40, feed=100, hold=1, mix=100, width=0, repeats=0,
                    diffusion=0)
        self.set(loop)
        self.graph.set("siggen", {"waveform": WHITE_NOISE, "level": -12, "on": 1})
        self.graph.reader.poll(0.6)
        self.graph.set("siggen", {"waveform": SILENCE})
        self.graph.reader.poll(0.3)
        self.set({"feed": 0})
        frozen = self.record_port("outL")
        passes, worst = pass_difference(frozen)
        self.check.above("held 1:1 loop: peak of the loop", max(abs(v) for v in frozen), 0.05)
        self.check.below(f"held 1:1 loop: largest sample difference between pass 1 and pass {passes - 1}", worst,
                         HOLD_TOLERANCE)
        self.set({"repeats": 1, "age": 100})
        worn = self.record_port("outL")
        loss = 20.0 * math.log10(rms(worn[-HOLD_PERIOD:]) / rms(worn[:HOLD_PERIOD]))
        self.check.below("held Analog loop, Age 100: level of the last pass against the first, dB", loss,
                         ANALOG_LOSS_DB)
        self.set(self.defaults)

    def check_switches(self):
        loop = dict(self.defaults, time=HOLD_TIME_MS, feedback=40, feed=100, hold=0, mix=100, width=0, repeats=0,
                    diffusion=0)
        self.set(loop)
        self.graph.set("siggen", {"waveform": WHITE_NOISE, "level": SWITCH_LEVEL, "on": 1})
        self.graph.reader.poll(0.6)
        for name, values in [("Echo In off, Feedback 100", {"echoIn": 0, "feedback": 100}),
                             ("Feed In off on a held loop", {"feedIn": 0, "hold": 1, "echoIn": 1})]:
            self.set(values)
            tail = self.record_port("outL")
            passes, worst = pass_difference(tail)
            self.check.above(f"{name}, noise playing: peak of the repeats", max(abs(v) for v in tail), 0.02)
            self.check.below(f"{name}: largest sample difference between pass 1 and pass {passes - 1}", worst,
                             HOLD_TOLERANCE)
        self.set({"feedIn": 1})
        passes, worst = pass_difference(self.record_port("outL"))
        self.check.above("Feed In on again: the noise layers onto the loop (difference between passes)", worst, 0.02)
        self.graph.set("siggen", {"waveform": SILENCE, "level": -12})
        self.set(self.defaults)

    def check_bars(self):
        self.set(dict(self.defaults, sync=2, bars=0, feedback=100, mix=100, width=0, repeats=0, diffusion=0))
        for beats, bpm, expected in BARS:
            self.graph.ws.send(f"transport-bpb {beats}")
            self.graph.ws.send(f"transport-bpm {bpm}")
            self.graph.reader.poll(0.5)
            samples = self.record_burst("send", 7)
            lag = lag_of_repeat(samples, expected - 40, expected + 40)
            self.check.near(f"Sync Bars, half a bar of {beats} beats at {bpm} bpm: period of the repeats in samples",
                            None if lag is None else float(lag), float(expected), 1.0)
        self.graph.ws.send("transport-bpb 4")
        self.graph.ws.send("transport-bpm 120")
        self.graph.reader.poll(0.5)
        self.set(self.defaults)

    def check_loopfx(self):
        time_ms = 300
        loop = time_ms * SAMPLE_RATE // 1000
        self.set(dict(self.defaults, time=time_ms, feedback=100, mix=100, width=0, repeats=0, diffusion=0, loopFx=2))
        samples = self.record_burst("send", 6)
        lag = lag_of_repeat(samples, loop - 40, loop + 40)
        self.check.near("Parallel, Return unpatched: period of the repeats in samples", None if lag is None
                        else float(lag), float(loop), 1.0)
        modui.connect("jayscopycat/send", "jayscopycat/returnIn")
        self.set({"loopFx": 1})
        samples = self.record_burst("send", 6)
        lag = lag_of_repeat(samples, loop - 40, loop + 600)
        extra = None if lag is None else lag - loop
        self.check.info(f"Serial, Send patched to its own Return: the loop is {extra} samples longer than Time "
                        "(one JACK period; measured 2026-12-21: 128 at 128 frames)")
        self.check.record(extra is not None and 0 < extra <= 512, f"Serial: extra latency {extra} in 1 to 512 samples")
        modui.disconnect("jayscopycat/send", "jayscopycat/returnIn")
        self.set(self.defaults)

    def check_extremes_steps(self):
        self.check_extremes(PEAK_LIMIT_DB, LOUD)

    def check_addressing_steps(self):
        self.check_addressing(KNOBS, "Echo In", footswitch_port="echoIn", second=("feedIn", "Feed In"))


def make(audible):
    bench = CopycatBench(audible)
    jumps = [(symbol, *bench.ranges[symbol]) for symbol in bench.ranges if symbol not in NOT_JUMPED]
    steps = [
        ("exact", bench.check_exact_steps),
        ("levels", bench.check_levels_steps),
        ("hold", bench.check_hold),
        ("switches", bench.check_switches),
        ("bars", bench.check_bars),
        ("loopfx", bench.check_loopfx),
        ("jumps", lambda: bench.check_jumps(jumps, JUMP_FACTOR)),
        ("extremes", bench.check_extremes_steps),
        ("addressing", bench.check_addressing_steps),
    ]
    return bench, steps, "test board left loaded (knobs 1 to 3 = time, feedback, feed, footswitch B = echoIn, C = feedIn)"


if __name__ == "__main__":
    sys.exit(twinsplit.main(__doc__, make))
