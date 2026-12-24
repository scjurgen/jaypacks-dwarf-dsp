"""Shared parts of the device tests in this directory (docs/test-plugins.md): pass/fail
bookkeeping, a graph steered and read over one mod-ui websocket with the meter's measure
protocol, CPU and xruns from mod-ui's stats messages, and the jack2 journal.

Standard library only.
"""

import sys
import time
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parent.parent))
import modui  # noqa: E402

URI_BASE = "https://github.com/scjurgen/jaypacks-dwarf-dsp/plugins/"
REPO_DIR = Path(__file__).resolve().parent.parent.parent
SCRATCH = REPO_DIR / "build-dwarf" / "scratch"
FLOOR_DB = -240.0
# siggen menu (siggen.json)
SILENCE, SINE, WHITE_NOISE = 0.0, 1.0, 4.0
# the meter's results of one window arrive within a few mod-ui updates (about 12.5 ms each)
SETTLE = 0.3
# modui.disturbing() kind of a jack_capture recording, with the copying of its file
RECORDING = "recording"
# an xrun reported up to this many seconds after the first stats message read after an action belongs to the action
XRUN_GRACE = 1.5
# journal lines of the jack2 unit (jackd and mod-host) that count as problems
JOURNAL_PROBLEMS = ("xrun", "error", "segfault", "assert", "crash", "killed")


def select_steps(wanted, names):
    """The steps of a device test to run, in the test's order: all of names for None, else those named in the comma
    separated text wanted. ValueError for a name the test does not have, or for no name at all."""
    if wanted is None:
        return list(names)
    chosen = [part.strip() for part in wanted.split(",") if part.strip()]
    unknown = [part for part in chosen if part not in names]
    if unknown or not chosen:
        raise ValueError(f"unknown step '{', '.join(unknown)}'; the steps are {', '.join(names)}")
    return [name for name in names if name in chosen]


class Check:
    """Collects pass/fail lines and informational lines. With a prefix each is printed as soon as it is recorded
    (the status page follows the run) and report() prints only the verdict; without one report() prints them all."""

    def __init__(self, prefix=None):
        self.prefix = prefix
        self.lines = []
        self.failed = 0

    def near(self, name, value, expected, tolerance):
        ok = value is not None and abs(value - expected) <= tolerance
        self.record(ok, f"{name} = {value} (expected {expected} +- {tolerance})")

    def below(self, name, value, limit):
        self.record(value is not None and value < limit, f"{name} = {value} (expected < {limit})")

    def above(self, name, value, limit):
        self.record(value is not None and value > limit, f"{name} = {value} (expected > {limit})")

    def record(self, ok, text):
        self.failed += 0 if ok else 1
        self.add(("ok   " if ok else "FAIL ") + text)

    def info(self, text):
        self.add("info " + text)

    def cpu(self, what, points):
        """The CPU `what` added, in points of mod-ui's DSP load: reported, never judged."""
        self.info(f"cpu added by {what}: {points:.1f} percentage points")

    def add(self, line):
        self.lines.append(line)
        if self.prefix:
            print(f"{self.prefix}: {line}", flush=True)

    def report(self, prefix):
        if not self.prefix:
            print("\n".join(f"{prefix}: {line}" for line in self.lines))
        print(f"{prefix}: {'FAILED, ' + str(self.failed) + ' checks' if self.failed else 'all checks passed'}")
        return 1 if self.failed else 0


class Graph:
    """The current mod-ui graph, steered and read over one websocket."""

    def __init__(self):
        self.ws = modui.WebSocket()
        self.reader = modui.OutputReader(self.ws)
        self.measure_id = 0

    def set(self, instance, values):
        for symbol, value in values.items():
            self.ws.param_set(instance, symbol, value)

    def bypass(self, instance, on):
        self.ws.param_set(instance, ":bypass", 1 if on else 0)

    def start_measure(self, meter="meter"):
        """Send a new measure value; returns it."""
        self.measure_id += 1
        self.ws.param_set(meter, "measure", self.measure_id)
        return self.measure_id

    def wait_result(self, measure_id, window, meter="meter"):
        got = self.reader.wait_for(meter, "resultId", lambda v: v == measure_id, window + 5.0)
        if got is None:
            raise modui.DeviceError(f"no meter result for measure {measure_id}")
        self.reader.poll(SETTLE)

    def measure(self, window, meter="meter"):
        """A new measure value, then wait for its result."""
        self.wait_result(self.start_measure(meter), window, meter)

    def out(self, instance, symbol):
        return self.reader.value(instance, symbol)

    def save_log(self, name, start):
        SCRATCH.mkdir(parents=True, exist_ok=True)
        log = SCRATCH / name
        log.write_text("".join(f"{arrival - start:9.3f} {message}\n" for arrival, message in self.reader.log))
        return log

    def close(self):
        self.ws.close()


def stats_from_log(log, since=None, until=None):
    """CPU percentages and xrun counts of the "stats <cpu> <xruns>" messages, optionally only
    those that arrived between two time.monotonic() values."""
    cpu, xruns = [], []
    for arrival, message in log:
        if (since is not None and arrival < since) or (until is not None and arrival > until):
            continue
        parts = message.split()
        if parts and parts[0] == "stats" and len(parts) >= 3:
            cpu.append(float(parts[1]))
            xruns.append(int(float(parts[2])))
    return cpu, xruns


def last_xruns(reader):
    """The xrun count of the last stats message received, after reading what is waiting."""
    reader.poll(0.1)
    _, counts = stats_from_log(reader.log)
    if not counts:
        return next_xruns(reader)
    return counts[-1]


def next_xruns(reader, timeout=3.0):
    """The xrun count of the next stats message that arrives (mod-ui sends one about once a second). What is waiting
    on the connection is read first, so that an old message is not taken for a new one."""
    reader.poll(0.1)
    since = time.monotonic()
    while time.monotonic() < since + timeout:
        reader.poll(0.05)
        _, counts = stats_from_log(reader.log, since=since)
        if counts:
            return counts[0]
    raise modui.DeviceError("no stats message: xruns unknown")


def judge_xruns(check, log, since=None, disturbances=None, steps=()):
    """The one rule for xruns: none while nothing changes. One per recording, and one per test for the other actions
    of modui.disturbing() together (plugins added and removed, MIDI sent by the test), are reported and pass; the rates
    are in docs/device.md. Increases before `since` are not judged. The messages wait in the socket while an action
    blocks the test, so an action lasts until XRUN_GRACE after the first stats message read after it. steps: [(start,
    name)] of the test's steps, to name the one of an xrun."""
    if disturbances is None:
        disturbances = modui.disturbances
    stats = [(arrival, stats_from_log([(arrival, message)])[1]) for arrival, message in log]
    stats = [(arrival, counts[0]) for arrival, counts in stats if counts]
    judged = [(arrival, count) for arrival, count in stats if since is None or arrival >= since]
    if not judged:
        check.record(False, "no stats messages: xruns unknown")
        return
    check.info(f"xruns over the whole run {stats[0][1]} -> {stats[-1][1]} (graph changes included)")

    actions = []
    for kind, start, end in disturbances:
        if end is None:
            end = stats[-1][0]
        first = next((arrival for arrival, _ in stats if arrival >= end), end)
        actions.append((kind, start, first + XRUN_GRACE))
    used = {}
    unexpected = 0
    for (_, before), (arrival, after) in zip(judged, judged[1:]):
        causes = []
        for _ in range(after - before):
            cause = None
            for number, (kind, start, end) in enumerate(actions):
                budget = number if kind == RECORDING else "others"
                if start <= arrival <= end and not used.get(budget):
                    used[budget] = 1
                    cause = kind
                    break
            unexpected += 0 if cause else 1
            causes.append(cause or "not allowed for")
        step = [name for began, name in steps if began <= arrival]
        for cause in dict.fromkeys(causes):
            check.info(f"{causes.count(cause)} xruns at {arrival - log[0][0]:.1f} s"
                       f"{f', step {step[-1]}' if step else ''}: {cause}")
    check.record(unexpected == 0, f"xruns while processing {judged[0][1]} -> {judged[-1][1]}, {unexpected} of them not "
                                  "allowed for (expected 0)")


def journal_cursor():
    """Cursor of the newest journal entry: the device clock is not reliable, so later entries
    are read after the cursor instead of after a time."""
    for line in modui.ssh("journalctl -u jack2 -n 1 --show-cursor --no-pager").splitlines():
        if line.startswith("-- cursor: "):
            return line[len("-- cursor: "):].strip()
    return ""


def journal_lines(cursor):
    """jack2 journal lines (jackd and mod-host) after the cursor."""
    after = f"--after-cursor='{cursor}'" if cursor else "-n 200"
    return modui.ssh(f"journalctl -u jack2 {after} --no-pager -o cat").splitlines()


def journal_problems(lines):
    """The lines that mention a problem word."""
    return [line for line in lines if any(word in line.lower() for word in JOURNAL_PROBLEMS)]


def missing_plugins(names):
    return [name for name in names if not modui.plugin_installed(URI_BASE + name)]
