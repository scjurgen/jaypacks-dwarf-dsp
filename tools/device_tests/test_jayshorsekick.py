#!/usr/bin/env python3
"""Device integration test of jayshorsekick on the Dwarf.

Needs siggen, meter and jayshorsekick installed (tools/jp.py test-device jayshorsekick deploys them). Empties the graph
and builds
  jayshorsekick/outL -> meter/signal, jayshorsekick/outR -> meterR/signal
(and both to the audio outputs unless --mute), then drives the board's transport and records the plugin's outputs on
the device. Every recording is explained sample by sample with the takes of plugins/jayshorsekick/samples/: each click
is one take at the level of an accent, and nothing else sounds. It checks:
  - cpu: mean mod-ui CPU with the plugin idle against the same graph before it was added (reported only),
  - ports: mod-ui shows no jack for the transport input,
  - silence: stopped transport with Start on, Source Own with Start off,
  - own: Source Own at 137 bpm in 3+2/4: Start clicks on 1, click spacing, accents, takes in turn, Stop,
  - instruments: the four takes of each instrument, sample exact; levels: a level at -60 dB is off,
  - mix: BD+HH in 3+2/4: bass drum on the first click of every group, hi-hat on the others,
  - transport: a transport that starts is found on 1, stops silently and starts on 1 again,
  - join: a second instance started while the transport rolls clicks with the first one, at the same place in the bar,
  - tempo: the board's tempo changes while rolling and the bar goes on,
  - eighths: 4+4+3/8 against the board's beat (dotted quarter),
  - beats per bar: the board's beats per bar change while rolling and the metronome's bar stays,
  - bypass: silent while bypassed, then on the board's beats and in the same bar again,
  - extremes: every control at its minimum and at its maximum: no non-finite and no denormal samples,
  - addressing: knobs 1 to 3 -> instrument, rhythm, tempo, footswitch B -> Start/Stop, C -> bypass,
  - xruns unchanged while the graph processes, apart from those while the device records and copies the recordings
    off (both counted and shown per step), no problem lines in the jack2 journal,
then puts the board's transport back and leaves the board loaded with the addressing (with --restore: reloads the
previous pedalboard). Raw messages go to build-dwarf/scratch/test_jayshorsekick.log, the last recording to
build-dwarf/scratch/jayshorsekick_capture.wav.

Usage:
  test_jayshorsekick.py [--restore] [--steps LIST] [--mute]
"""

import json
import subprocess
import sys
import time
import urllib.parse
import wave
import array

import devicetest
import rotor
import twinsplit
from devicetest import REPO_DIR, SCRATCH, URI_BASE, modui

PLUGIN = "jayshorsekick"
SECOND = "horsekick2"
REMOTE_WAV = "/tmp/jayshorsekick_capture.wav"
SAMPLE_RATE = 48000
CODES = ("bd", "sd", "hhsoft", "wood")
NAMES = ("BD", "SD", "HH", "Wood")
MIX = 4  # the Instrument choice BD+HH
WOOD, HIHAT = 3, 2
TRANSPORT, OWN = 0, 1
# indices of the Rhythm control
FOUR_FOUR, FIVE_FOUR, THREE_TWO, ELEVEN_EIGHT = 2, 3, 4, 16
DEFAULT_LEVELS = {"S": 0.0, "M": -6.0, "w": -12.0}
# above the dithered end of a take, below the start of its attack
FLOOR = 2e-4
# a recorded sample against the take times the gain: float rounding only
TOLERANCE = 2e-6


def load_takes():
    """{code: [(left, right), ...]} of the takes as the plugin reads them."""
    takes = {}
    for code in CODES:
        takes[code] = []
        for number in range(1, 5):
            with wave.open(str(REPO_DIR / "plugins" / PLUGIN / "samples" / f"{code}_{number}.wav")) as file:
                data = array.array("h", file.readframes(file.getnframes()))
                channels = file.getnchannels()
            takes[code].append(([x / 32768.0 for x in data[0::channels]],
                                [x / 32768.0 for x in data[channels - 1::channels]]))
    return takes


class Click:
    def __init__(self, frame, take, accent):
        self.frame, self.take, self.accent = frame, take, accent


def explain(left, right, takes, levels):
    """The clicks that make up a recording of one instrument with these accent levels in dB, and what is left over
    (the largest sample that no click explains). A take cut off by the end of the recording counts as far as it got."""
    rest_left, rest_right = list(left), list(right)
    gains = {accent: 10.0 ** (db / 20.0) for accent, db in levels.items()}
    candidates = []
    for number, (take_left, take_right) in enumerate(takes, start=1):
        for accent, gain in gains.items():
            head = next(i for i, x in enumerate(take_left) if abs(x * gain) > FLOOR)
            candidates.append((number, accent, gain, head, take_left, take_right))
    clicks = []
    at = 0
    while at < len(rest_left):
        if abs(rest_left[at]) <= FLOOR:
            at += 1
            continue
        best = None
        for number, accent, gain, head, take_left, take_right in candidates:
            for start in (at - head, at - head - 1, at - head + 1):
                if start < 0:
                    continue
                length = min(2000, len(take_left), len(rest_left) - start)
                error = max((abs(rest_left[start + i] - gain * take_left[i]) for i in range(length)), default=1.0)
                if best is None or error < best[0]:
                    best = (error, start, number, accent, gain, take_left, take_right)
        if best is None or best[0] > TOLERANCE:
            return clicks, max(abs(x) for x in rest_left[at:]), at
        _, start, number, accent, gain, take_left, take_right = best
        for i in range(min(len(take_left), len(rest_left) - start)):
            rest_left[start + i] -= gain * take_left[i]
            rest_right[start + i] -= gain * take_right[i]
        clicks.append(Click(start, number, accent))
    residue = max((abs(x) for x in rest_left + rest_right), default=0.0)
    return clicks, residue, None


def spacings(clicks):
    return [b.frame - a.frame for a, b in zip(clicks, clicks[1:])]


def pattern(clicks):
    return "".join(click.accent for click in clicks)


def repeated(bar, count):
    return (bar * (count // len(bar) + 1))[:count]


class TwoBench(twinsplit.Bench):
    """The bench with the second instance of the join step, added with the rest of the graph: the step is about Start
    while the transport rolls, not about adding a plugin."""

    def check_cpu(self, measured=True):
        super().check_cpu(measured)
        before = rotor.jack_ports()
        self.first_out = rotor.port_named(before, "outL")
        modui.add_plugin(SECOND, URI_BASE + PLUGIN, x=350, y=500)
        self.wire_outputs(SECOND)
        self.graph.reader.poll(2.0)
        self.second_out = next(name for name in rotor.jack_ports() if name not in before and name.endswith(":outL"))
        return time.monotonic()


class Test:
    def __init__(self, audible):
        self.bench = TwoBench(PLUGIN, [], ["outL", "outR"], audible)
        self.check = self.bench.check
        self.takes = load_takes()
        self.transport_before = None
        # xruns seen while the device recorded and while the recording was copied off it
        self.xruns = {"recording": 0, "copying": 0}

    # --- the board

    def send(self, message):
        self.bench.graph.ws.send(message)

    def poll(self, seconds):
        self.bench.graph.reader.poll(seconds)

    def set(self, values, instance=PLUGIN):
        self.bench.graph.set(instance, values)

    def read_transport(self):
        """(rolling, beats per bar, bpm) of the board before the first change, from mod-ui's transport message."""
        if self.transport_before is not None:
            return
        seen = [message.split() for _, message in self.bench.graph.reader.log if message.startswith("transport ")]
        self.transport_before = (int(seen[-1][1]), float(seen[-1][2]), float(seen[-1][3])) if seen else (0, 4.0, 120.0)

    def board(self, rolling=0, bpm=120, bpb=4):
        """One message at a time: a tempo sent along with a stop of a rolling transport gets lost (docs/device.md)."""
        for message in (f"transport-rolling {rolling}", f"transport-bpm {bpm}", f"transport-bpb {bpb}"):
            self.send(message)
            self.poll(0.5)

    def restore_transport(self):
        rolling, bpb, bpm = self.transport_before
        self.board(rolling, bpm, bpb)

    def arm(self, instance=PLUGIN, run=1, **settings):
        """Defaults with these settings, Start pressed afresh (so the takes begin with the first)."""
        values = dict(self.bench.defaults, **settings)
        values["run"] = 0
        self.set(values, instance)
        self.poll(0.3)
        if run:
            self.set({"run": 1}, instance)

    # --- recording

    def capture(self, ports, seconds, actions=()):
        """One channel per JACK port, recorded on the device; actions are (seconds after the start, function)."""
        before = devicetest.last_xruns(self.bench.graph.reader)
        names = " ".join(f"-p '{port}'" for port in ports)
        modui.ssh(f"rm -f {REMOTE_WAV}; (nohup jack_capture --format wav -b FLOAT -d {seconds} -c {len(ports)} "
                  f"{names} {REMOTE_WAV} >/dev/null 2>&1 &); sleep 0.8")
        start = time.monotonic()
        for at, action in actions:
            self.poll(max(0.0, start + at - time.monotonic()))
            action()
        self.poll(max(0.0, start + seconds - time.monotonic()) + 0.8)
        recorded = devicetest.next_xruns(self.bench.graph.reader)
        SCRATCH.mkdir(parents=True, exist_ok=True)
        local = SCRATCH / "jayshorsekick_capture.wav"
        subprocess.run(["scp", "-O", "-q", *modui.SSH_OPTS, f"root@{modui.HOST}:{REMOTE_WAV}", str(local)],
                       check=True, capture_output=True, timeout=120)
        modui.ssh(f"rm -f {REMOTE_WAV}")
        # the copy loads the device too (sshd): part of the recording, not of the plugin
        copied = devicetest.next_xruns(self.bench.graph.reader)
        self.xruns["recording"] += recorded - before
        self.xruns["copying"] += copied - recorded
        self.bench.recording_xruns += copied - before
        return rotor.parse_float_wav(local.read_bytes(), len(ports))

    def stereo(self):
        """The JACK ports of the first instance (the second one has the same port names)."""
        left = self.bench.first_out
        return [left, left[:-1] + "R"]

    def clicks(self, what, recording, instrument, levels=None):
        """The clicks of a stereo recording; fails if anything else sounds."""
        clicks, residue, at = explain(recording[0], recording[1], self.takes[CODES[instrument]],
                                      levels or DEFAULT_LEVELS)
        where = "" if at is None else f" (first at frame {at})"
        self.check.record(residue <= TOLERANCE and at is None,
                          f"{what}: nothing but takes of {NAMES[instrument]} sounds, {len(clicks)} clicks, largest "
                          f"sample left over {residue:.2g}{where}")
        return clicks

    def silent(self, what, seconds=2):
        recording = self.capture(self.stereo(), seconds)
        peak = max(max(abs(x) for x in channel) for channel in recording)
        self.check.near(f"{what}: largest output sample", peak, 0.0, 0.0)

    def in_turn(self, what, clicks):
        takes = [click.take for click in clicks]
        self.check.record(takes == [(takes[0] - 1 + i) % 4 + 1 for i in range(len(takes))] and takes[:1] == [1],
                          f"{what}: takes 1 to 4 in turn from 1: {''.join(str(take) for take in takes)}")

    def bar(self, what, clicks, bar, at_least):
        got = pattern(clicks)
        self.check.record(len(clicks) >= at_least and got == repeated(bar, len(clicks)),
                          f"{what}: accents {got}, expected {bar} from 1")

    def even(self, what, clicks, frames):
        """A click sits on the first sample at or after its time, so a spacing may be one sample off."""
        got = spacings(clicks)
        worst = max((abs(d - frames) for d in got), default=None)
        self.check.below(f"{what}: spacings {sorted(set(got))}, worst distance from {frames:.2f} samples", worst, 1.01)

    # --- steps

    def check_ports(self):
        info = json.loads(modui.http_get("/effect/get?" + urllib.parse.urlencode({"uri": URI_BASE + PLUGIN})))
        midi = [port["symbol"] for port in info["ports"]["midi"]["input"]]
        self.check.record(not midi, f"mod-ui shows no jack for the transport input (MIDI inputs: {midi})")

    def check_silence(self):
        self.board()
        self.arm(source=TRANSPORT, instrument=WOOD)
        self.poll(0.5)
        self.silent("Source Transport, transport stopped, Start on")
        self.arm(run=0, source=OWN, instrument=WOOD)
        self.poll(0.5)
        self.silent("Source Own, Start off")

    def check_own(self):
        self.board()
        self.arm(run=0, source=OWN, instrument=WOOD, rhythm=THREE_TWO, tempo=137)
        self.poll(0.5)
        recording = self.capture(self.stereo(), 7, [(0.5, lambda: self.set({"run": 1})),
                                                    (4.0, lambda: self.set({"run": 0}))])
        clicks = self.clicks("Own 137 bpm, 3+2/4", recording, WOOD)
        self.bar("Own", clicks, "SwwMw", 8)
        self.in_turn("Own", clicks)
        self.even("Own", clicks, 60.0 * SAMPLE_RATE / 137.0)
        # the recorder's start is not known to the second, so Stop is judged from the first click, which is Start
        ran = (clicks[-1].frame - clicks[0].frame) / SAMPLE_RATE if clicks else 0.0
        self.check.near("Own: first to last click, s (3.5 s from Start to Stop, a click every 0.44 s)", ran, 3.28, 0.35)

    def check_instruments(self):
        self.board()
        for instrument, name in enumerate(NAMES):
            self.arm(run=0, source=OWN, instrument=instrument)
            self.poll(0.5)
            recording = self.capture(self.stereo(), 3, [(0.3, lambda: self.set({"run": 1}))])
            clicks = self.clicks(f"{name} at 120 bpm", recording, instrument)
            self.in_turn(name, clicks)
            self.check.above(f"{name}: clicks", len(clicks), 3.5)

    def check_mix(self):
        self.board()
        self.arm(run=0, source=OWN, instrument=MIX, rhythm=THREE_TWO, weak=-3)
        self.poll(0.5)
        recording = self.capture(self.stereo(), 6, [(0.3, lambda: self.set({"run": 1}))])
        # takes 1 to 4 of the bass drum, 5 to 8 those of the hi-hat
        clicks, residue, at = explain(recording[0], recording[1], self.takes["bd"] + self.takes["hhsoft"],
                                      {"S": 0.0, "M": -6.0, "w": -3.0})
        self.check.record(residue <= TOLERANCE and at is None,
                          f"BD+HH: nothing but takes of the bass drum and the hi-hat sounds, {len(clicks)} clicks, "
                          f"largest sample left over {residue:.2g}")
        self.bar("BD+HH", clicks, "SwwMw", 8)
        drums = "".join("B" if click.take <= 4 else "H" for click in clicks)
        self.check.record(drums == repeated("BHHBH", len(clicks)), f"BD+HH: drums {drums}, expected BHHBH from 1")
        for name, low in (("bass drum", 1), ("hi-hat", 5)):
            takes = [click.take - low + 1 for click in clicks if low <= click.take < low + 4]
            self.check.record(takes == [i % 4 + 1 for i in range(len(takes))],
                              f"BD+HH: the {name} takes in turn: {''.join(str(take) for take in takes)}")

    def check_beats_per_bar(self):
        self.board()
        self.arm(source=TRANSPORT, instrument=WOOD, rhythm=FIVE_FOUR)
        self.poll(0.5)
        send = lambda message: lambda: self.send(message)
        recording = self.capture(self.stereo(), 9, [(0.5, send("transport-rolling 1")),
                                                    (3.25, send("transport-bpb 3")),
                                                    (5.75, send("transport-bpb 7")),
                                                    (8.2, send("transport-rolling 0"))])
        clicks = self.clicks("5/4 while the board goes from 4 to 3 to 7 beats per bar", recording, WOOD)
        self.bar("beats per bar", clicks, "Swwww", 12)
        self.even("beats per bar", clicks, 24000)

    def check_level_off(self):
        self.board()
        levels = {"strong": -6, "medium": -60, "weak": 0}
        self.arm(run=0, source=OWN, instrument=WOOD, **levels)
        self.poll(0.5)
        recording = self.capture(self.stereo(), 5, [(0.3, lambda: self.set({"run": 1}))])
        clicks = self.clicks("Strong -6, Medium off, Weak 0", recording, WOOD, {"S": -6.0, "w": 0.0})
        self.bar("levels", clicks, "Sww", 6)
        got = spacings(clicks)[:6]
        expected = [24000, 48000, 24000, 24000, 48000, 24000][:len(got)]
        self.check.record(len(got) >= 5 and all(abs(a - b) <= 1 for a, b in zip(got, expected)),
                          f"levels: the medium click is left out: spacings {got}")

    def check_transport(self):
        self.board()
        self.arm(source=TRANSPORT, instrument=WOOD)
        self.poll(0.5)
        rolling = lambda on: lambda: self.send(f"transport-rolling {on}")
        recording = self.capture(self.stereo(), 8, [(0.5, rolling(1)), (3.7, rolling(0)), (5.0, rolling(1)),
                                                    (7.2, rolling(0))])
        clicks = self.clicks("transport at 120 bpm, started twice", recording, WOOD)
        cut = next((i + 1 for i, d in enumerate(spacings(clicks)) if d > 36000), len(clicks))
        first, second = clicks[:cut], clicks[cut:]
        self.bar("first start", first, "SwMw", 5)
        self.even("first start", first, 24000)
        self.bar("second start", second, "SwMw", 3)
        self.even("second start", second, 24000)
        self.in_turn("transport", clicks)
        self.check.record(bool(first and second) and second[0].frame - first[-1].frame > 48000,
                          "transport: silent while it is stopped")

    def check_join(self):
        self.board()
        try:
            self.arm(source=TRANSPORT, instrument=WOOD, rhythm=FIVE_FOUR)
            self.arm(SECOND, run=0, source=TRANSPORT, instrument=HIHAT, rhythm=FIVE_FOUR)
            self.poll(0.5)
            recording = self.capture([self.bench.first_out, self.bench.second_out], 7, [
                (0.5, lambda: self.send("transport-rolling 1")),
                (3.25, lambda: self.set({"run": 1}, SECOND)),
                (6.2, lambda: self.send("transport-rolling 0"))])
        finally:
            modui.remove_plugin(SECOND)
        wood = self.clicks_one_channel("join, first instance", recording[0], WOOD)
        hats = self.clicks_one_channel("join, second instance", recording[1], HIHAT)
        self.bar("join, first instance", wood, "Swwww", 10)
        place = {click.frame: click.accent for click in wood}
        self.check.record(len(hats) >= 4 and all(click.frame in place for click in hats),
                          f"join: every click of the second instance on a click of the first ({len(hats)} clicks)")
        self.check.record(all(place.get(click.frame) == click.accent for click in hats),
                          f"join: the same place in the bar: {pattern(hats)}, first instance "
                          f"{''.join(place.get(click.frame, '-') for click in hats)}")
        self.check.record(bool(hats) and hats[0].accent == "w",
                          "join: Start while rolling does not begin the bar anew (first click is weak)")
        self.in_turn("join, second instance", hats)

    def clicks_one_channel(self, what, channel, instrument):
        """As clicks() for the left channel alone."""
        takes = [(left, left) for left, _ in self.takes[CODES[instrument]]]
        clicks, residue, at = explain(channel, channel, takes, DEFAULT_LEVELS)
        where = "" if at is None else f" (first at frame {at})"
        self.check.record(residue <= TOLERANCE and at is None,
                          f"{what}: nothing but takes of {NAMES[instrument]} sounds, {len(clicks)} clicks, largest "
                          f"sample left over {residue:.2g}{where}")
        return clicks

    def check_tempo(self):
        self.board()
        self.arm(source=TRANSPORT, instrument=WOOD)
        self.poll(0.5)
        send = lambda message: lambda: self.send(message)
        recording = self.capture(self.stereo(), 10, [(0.5, send("transport-rolling 1")),
                                                     (3.25, send("transport-bpm 90")),
                                                     (6.0, send("transport-bpm 150")),
                                                     (9.2, send("transport-rolling 0"))])
        clicks = self.clicks("tempo 120, 90, 150 while rolling", recording, WOOD)
        self.bar("tempo changes", clicks, "SwMw", 16)
        tempos = (24000, 32000, 19200)
        kinds = []
        for d in spacings(clicks):
            exact = [t for t in tempos if abs(d - t) <= 1]
            kinds.append(exact[0] if exact else 0)
        runs = [kind for i, kind in enumerate(kinds) if kind and (i == 0 or kind != next(
            (k for k in reversed(kinds[:i]) if k), None))]
        self.check.record(runs == list(tempos), f"tempo changes: spacings settle on {runs}, expected {list(tempos)}")
        between = [d for d, kind in zip(spacings(clicks), kinds) if not kind]
        self.check.record(len(between) <= 2 and all(19200 < d < 32000 for d in between),
                          f"tempo changes: no click missing or doubled (spacings across the changes: {between})")

    def check_eighths(self):
        self.board()
        self.arm(source=TRANSPORT, instrument=WOOD, rhythm=ELEVEN_EIGHT)
        self.poll(0.5)
        recording = self.capture(self.stereo(), 5, [(0.5, lambda: self.send("transport-rolling 1")),
                                                    (4.2, lambda: self.send("transport-rolling 0"))])
        clicks = self.clicks("4+4+3/8 on the board at 120 bpm", recording, WOOD)
        self.bar("4+4+3/8", clicks, "SwwwMwwwMww", 18)
        self.even("4+4+3/8", clicks, 8000)

    def check_bypass(self):
        self.board()
        self.arm(source=TRANSPORT, instrument=WOOD)
        self.poll(0.5)
        recording = self.capture(self.stereo(), 7, [
            (0.5, lambda: self.send("transport-rolling 1")),
            (2.25, lambda: self.bench.graph.bypass(PLUGIN, True)),
            (4.25, lambda: self.bench.graph.bypass(PLUGIN, False)),
            (6.2, lambda: self.send("transport-rolling 0"))])
        clicks = self.clicks("bypassed for 2 s while rolling", recording, WOOD)
        if not clicks:
            return
        gaps = [d for d in spacings(clicks) if d > 36000]
        self.check.record(len(gaps) == 1, f"bypass: one silence while bypassed (long spacings {gaps})")
        beats = [(click.frame - clicks[0].frame) / 24000.0 for click in clicks]
        self.check.below("bypass: worst distance of a click from the board's beat grid, samples",
                         max(abs(b - round(b)) * 24000.0 for b in beats), 1.0)
        self.check.record(all(click.accent == "SwMw"[round(b) % 4] for click, b in zip(clicks, beats)),
                          f"bypass: the bar goes on: {pattern(clicks)} at beats {[round(b) for b in beats]}")

    def check_cpu_clicking(self):
        self.board()
        self.arm(source=OWN, tempo=300, rhythm=ELEVEN_EIGHT, instrument=0)
        self.poll(1.0)
        self.bench.cpu_of_graph("clicking at 900 per minute")
        self.set({"run": 0})

    def steps(self):
        def on_the_board(name, step):
            def run():
                self.read_transport()
                before = devicetest.next_xruns(self.bench.graph.reader)
                counted = dict(self.xruns)
                try:
                    step()
                finally:
                    self.set({"run": 0})
                    self.restore_transport()
                    seen = devicetest.next_xruns(self.bench.graph.reader) - before
                    if seen:
                        self.check.info(f"xruns in {name}: {seen}, of them while recording "
                                        f"{self.xruns['recording'] - counted['recording']}, while copying "
                                        f"{self.xruns['copying'] - counted['copying']}")
            return run

        steps = [("ports", self.check_ports), ("silence", self.check_silence), ("own", self.check_own),
                 ("instruments", self.check_instruments), ("levels", self.check_level_off), ("mix", self.check_mix),
                 ("transport", self.check_transport), ("join", self.check_join), ("tempo", self.check_tempo),
                 ("eighths", self.check_eighths), ("beats_per_bar", self.check_beats_per_bar),
                 ("bypass", self.check_bypass), ("load", self.check_cpu_clicking),
                 ("extremes", lambda: self.bench.check_extremes(6.0, {"instrument": WOOD, "source": OWN, "run": 1})),
                 ("addressing", lambda: self.bench.check_addressing(
                     [("instrument", 5), ("rhythm", 19), ("tempo", 261)], "Start/Stop", footswitch_port="run",
                     second=(":bypass", "Horsekick")))]
        return [(name, on_the_board(name, step)) for name, step in steps]


def make(audible):
    test = Test(audible)
    left_loaded = "test board left loaded (knob 1 = instrument, 2 = rhythm, 3 = tempo, footswitch B = Start/Stop, "
    return test.bench, test.steps(), left_loaded + "C = bypass)"


if __name__ == "__main__":
    sys.exit(twinsplit.main(__doc__, make))
