"""The status page of a long run on the device (tools/jp.py test-device and perf): it reads the run's output, keeps
measured durations, compares CPU readings with their baselines, estimates the finish time again at every step and writes
the data that tools/test_status.html shows (docs/testing.md, "Three levels").

The output it reads, `<prefix>` being test_<name>:
  <prefix>: <step> ...                         a step starts
  <prefix>: ok   <text> / <prefix>: FAIL <text>    one check
  <prefix>: info cpu added by <what>: <points> percentage points
of smoke.py `smoke: <plugin> ...`, `smoke:   FAIL <text>` and `smoke: <plugin> ok|FAILED ... <n> ok, <m> failed`,
and of perf.py `perf: <plugin> start`, `perf: <plugin> cycle <n> of <m>`, `perf: <plugin> wrap up` and
`perf: wrote plugins/<plugin>/performance.json`. A performance run has no checks; its steps and their durations are
planned by perf.py, so it has a finish time before it was ever measured.

Standard library only.
"""

import json
import os
import re
import shutil
import statistics
import threading
import time
from pathlib import Path

PAGE_SOURCE = Path(__file__).resolve().parent / "test_status.html"
REPO_DIR = Path(__file__).resolve().parent.parent
PAGE = "test_status.html"
DATA = "test_status_data.js"
HISTORY = "test_history.json"
# committed: the Dwarf's hardware does not change, so the CPU baselines belong to the project
BASELINES = Path(__file__).resolve().parent / "device_tests" / "cpu_baselines.json"
# estimates use the last measured durations; the readings kept show the highest seen
DURATIONS_KEPT = 3
CPU_KEPT = 20
# a reading is marked when it is above the baseline by both
CPU_ABOVE_FACTOR = 1.3
CPU_ABOVE_POINTS = 1.0
# seconds, for a test that never ran and no other to compare with
DEFAULT_SECONDS = {"one plugin": 180.0, "full run": 180.0, "smoke test": 8.0}
HEARTBEAT_SECONDS = 5.0
ERROR_LINES = 40
# the step of everything before a script's first step line
START = "start"

STEP = re.compile(r"^test_\w+: (?!ok |FAIL |info )(.+?) \.\.\.$")
CHECK = re.compile(r"^test_\w+: (ok|FAIL) +(.*)$")
CPU = re.compile(r"^test_\w+: info cpu added by (.+): (-?\d+(?:\.\d+)?) percentage points$")
SMOKE_START = re.compile(r"^smoke: (\w+) \.\.\.$")
SMOKE_END = re.compile(r"^smoke: (\w+) +(ok|FAILED) +[\d.]+ s +(\d+) ok, (\d+) failed$")
SMOKE_FAIL = re.compile(r"^smoke:   (?:FAIL )?(.*)$")
PERF_STEP = re.compile(r"^perf: (\w+) (start|cycle \d+|wrap up)(?: of \d+)?$")
PERF_END = re.compile(r"^perf: wrote plugins/(\w+)/performance\.json$")
PERF = "performance run"
SOAK = "soak run"
# history keys of the kinds of run that do not measure whole device tests
PREFIXES = {"smoke test": "smoke:", PERF: "perf:", SOAK: "soak:"}


def without_home(text):
    """A traceback line without the paths of this machine."""
    return text.replace(f"{REPO_DIR}{os.sep}", "").replace(str(Path.home()), "~")


def read_json(path, empty):
    """The object in the file `path`; `empty` without a path or a file, or (with a message) if it is not readable."""
    if path and path.exists():
        try:
            return json.loads(path.read_text())
        except (OSError, ValueError):
            print(f"{path}: not readable")
    return empty


def write_json(path, data):
    path.parent.mkdir(parents=True, exist_ok=True)
    temporary = path.with_suffix(".tmp")
    temporary.write_text(json.dumps(data, indent=1, sort_keys=True) + "\n")
    os.replace(temporary, path)


class History:
    """Measured durations (tests and their steps) and CPU readings, in a JSON file of this machine; the CPU
    baselines in a second one, which belongs to the project. A baseline is never changed here, only added where a
    reading has none."""

    def __init__(self, path=None, baselines=None):
        self.path = Path(path) if path else None
        self.data = {"tests": {}, "steps": {}, "order": {}, "cpu": {}}
        self.data.update(read_json(self.path, {}))
        self.baselines_path = Path(baselines) if baselines else None
        self.baselines = read_json(self.baselines_path, {})
        self.added = {}

    def save(self):
        if self.path:
            write_json(self.path, self.data)
        if self.baselines_path and self.added:
            # read again: a figure edited while the test ran stays
            write_json(self.baselines_path, {**self.added, **read_json(self.baselines_path, {})})
            self.added = {}

    def add_test(self, key, seconds):
        kept = self.data["tests"].setdefault(key, [])
        kept[:] = [*kept, round(seconds, 1)][-DURATIONS_KEPT:]

    def add_step(self, key, step, seconds):
        kept = self.data["steps"].setdefault(key, {}).setdefault(step, [])
        kept[:] = [*kept, round(seconds, 1)][-DURATIONS_KEPT:]

    def set_order(self, key, steps):
        self.data["order"][key] = steps

    def test_seconds(self, key):
        """The median of the last durations, None without one."""
        kept = self.data["tests"].get(key)
        return statistics.median(kept) if kept else None

    def step_seconds(self, key, step):
        kept = self.data["steps"].get(key, {}).get(step)
        return statistics.median(kept) if kept else None

    def order(self, key):
        return self.data["order"].get(key, [])

    def typical(self, smoke):
        """The median over all tests of one kind (smoke tests are far shorter), None without one."""
        medians = [statistics.median(kept) for key, kept in self.data["tests"].items()
                   if kept and key.startswith("smoke:") == smoke and not key.startswith(("install", "perf:"))]
        return statistics.median(medians) if medians else None

    def add_cpu(self, key, reading):
        """Records a reading and returns (baseline, highest of this machine's readings). Without a baseline the
        reading becomes it and None is returned: there was nothing to compare with."""
        kept = self.data["cpu"].setdefault(key, [])
        kept[:] = [*kept, round(reading, 2)][-CPU_KEPT:]
        baseline = self.baselines.get(key)
        if baseline is None:
            self.baselines[key] = self.added[key] = round(reading, 1)
        return baseline, max(kept)


def above_baseline(reading, baseline):
    return baseline is not None and reading > baseline * CPU_ABOVE_FACTOR and reading > baseline + CPU_ABOVE_POINTS


class Step:
    def __init__(self, name, state="waiting"):
        self.name = name
        self.state = state
        self.began = None
        self.took = None
        self.expected = None  # what the history said when it began, without this run's own time
        self.ok = 0
        self.fail = 0
        self.errors = []


class Test:
    def __init__(self, name, key, setup=False):
        self.name = name
        self.key = key
        self.setup = setup
        self.state = "waiting"
        self.began = None
        self.took = None
        self.expected = None  # (seconds, guessed) as estimated when it began
        self.steps = []
        self.traceback = []

    def step(self, name):
        found = next((s for s in self.steps if s.name == name), None)
        if found is None:
            found = Step(name)
            self.steps.append(found)
        return found

    def current(self):
        return next((s for s in self.steps if s.state == "running"), None)


class Status:
    """One run. level: "one plugin", "full run", "smoke test", "performance run" or "soak run"; names: its tests in
    order. With directory None nothing is written (tests). only: the steps asked for of a partial run, which keeps no
    durations of whole tests. planned: {test name: [(step, seconds)]}, the steps a run knows of in advance, with what
    each should take until it has been measured."""

    def __init__(self, directory, level, title, names, only=None, clock=time.time, baselines=BASELINES,
                 planned=None):
        self.directory = Path(directory) if directory else None
        self.level = level
        self.title = title
        self.partial = only is not None
        self.clock = clock
        self.history = (History(self.directory / HISTORY, baselines) if self.directory else History())
        prefix = PREFIXES.get(level, "")
        self.tests = [Test("install", f"install:{level}", setup=True)]
        self.tests += [Test(name, prefix + name) for name in names]
        self.planned = {prefix + name: dict(steps) for name, steps in (planned or {}).items()}
        for test in self.tests:
            always = (START, "cpu", "setup", "wrap up")
            order = list(self.planned[test.key]) if test.key in self.planned else self.history.order(test.key)
            test.steps = [Step(name) for name in order if only is None or name in only or name in always]
        self.cpu = []
        self.state = "running"
        self.started = clock()
        self.finished = None
        self.lock = threading.RLock()
        self.stop_beating = threading.Event()
        self.thread = None
        self.smoke_last = None

    # --- the run

    def __enter__(self):
        if self.directory:
            self.directory.mkdir(parents=True, exist_ok=True)
            shutil.copyfile(PAGE_SOURCE, self.directory / PAGE)
            self.write()
            self.thread = threading.Thread(target=self.beat, daemon=True)
            self.thread.start()
        return self

    def __exit__(self, kind, error, trace):
        self.close("done" if kind is None else "stopped")
        return False

    def beat(self):
        while not self.stop_beating.wait(HEARTBEAT_SECONDS):
            self.write()

    def close(self, state):
        self.stop_beating.set()
        if self.thread:
            self.thread.join(timeout=10)
        with self.lock:
            self.state = state
            self.finished = self.clock()
            for test in self.tests:
                if test.state == "running":
                    test.state = "crashed"
                    test.took = self.finished - test.began
                    step = test.current()
                    if step:
                        step.state, step.took = "crashed", self.finished - step.began
        self.write()

    @property
    def page(self):
        return self.directory / PAGE if self.directory else None

    def find(self, name):
        return next(t for t in self.tests if t.name == name)

    def begin_test(self, name):
        with self.lock:
            test = self.find(name)
            test.expected = self.estimate(test)
            test.state, test.began = "running", self.clock()
            if not test.setup:
                self.begin_step(test, START)
        self.write()

    def restore(self, name, seconds, failed=False):
        """A test that an earlier process of the same run has finished, after `seconds`: shown as done."""
        with self.lock:
            test = self.find(name)
            test.state = "failed" if failed else "passed"
            test.took = seconds
            for step in test.steps:
                step.state = test.state

    def begin_step(self, test, name):
        now = self.clock()
        previous = test.current()
        if previous:
            self.end_step(test, previous, now)
        step = test.step(name)
        step.expected = self.step_seconds(test, name)
        step.state, step.began = "running", now

    def end_step(self, test, step, now):
        step.took = now - step.began
        step.state = "failed" if step.fail else "passed"
        if not test.setup:
            self.history.add_step(test.key, step.name, step.took)

    def line(self, name, text):
        """One line of the output of the running test `name`."""
        text = text.rstrip("\n")
        with self.lock:
            test = self.find(name)
            if test.traceback or text.startswith("Traceback "):
                test.traceback = [*test.traceback, without_home(text)][-ERROR_LINES:]
                return
            step_line, check, cpu = STEP.match(text), CHECK.match(text), CPU.match(text)
            if step_line:
                self.begin_step(test, step_line.group(1))
            elif check:
                step = test.current() or test.step(START)
                if check.group(1) == "ok":
                    step.ok += 1
                else:
                    step.fail += 1
                    step.errors = [*step.errors, without_home(check.group(2))][-ERROR_LINES:]
            elif cpu:
                self.add_cpu(test, cpu.group(1), float(cpu.group(2)))
            else:
                return
        self.write()

    def add_cpu(self, test, what, reading):
        baseline, highest = self.history.add_cpu(f"{test.name}/{what}", reading)
        self.cpu.append({"test": test.name, "what": what, "reading": reading, "baseline": baseline,
                         "highest": highest, "above": above_baseline(reading, baseline)})

    def end_test(self, name, code):
        """The process of the test ended with the exit code `code`."""
        with self.lock:
            test = self.find(name)
            now = self.clock()
            test.took = now - test.began
            verdict = code in (0, 1) and not test.traceback
            step = test.current()
            if step and verdict:
                self.end_step(test, step, now)
            elif step:
                step.state, step.took = "crashed", now - step.began
            test.state = "crashed" if not verdict else "passed" if code == 0 else "failed"
            for left in test.steps:
                if left.state == "waiting":
                    left.state = "skipped"
            unchecked = self.level in (PERF, SOAK)  # these kinds of run measure, they have no checks
            complete = verdict and (test.setup or unchecked or any(s.ok + s.fail for s in test.steps))
            if complete and not self.partial and (code == 0 or not test.setup):
                self.history.add_test(test.key, test.took)
                if not test.setup:
                    self.history.set_order(test.key, [s.name for s in test.steps if s.state != "skipped"])
            self.history.save()
        self.write()

    def smoke_line(self, text):
        """One line of smoke.py, which runs every plugin in one process."""
        text = text.rstrip("\n")
        start, end, fail = SMOKE_START.match(text), SMOKE_END.match(text), SMOKE_FAIL.match(text)
        running = next((t for t in self.tests if t.state == "running"), None)
        if running and (running.traceback or text.startswith("Traceback ")):
            with self.lock:
                running.traceback = [*running.traceback, without_home(text)][-ERROR_LINES:]
            return
        if start:
            self.begin_test(start.group(1))
            return
        with self.lock:
            if end:
                test = self.find(end.group(1))
                step = test.current() or test.step(START)
                step.ok, step.fail = int(end.group(3)), int(end.group(4))
            elif fail and running is None and self.smoke_last:
                step = self.smoke_last.steps[0]
                step.errors = [*step.errors, without_home(fail.group(1))][-ERROR_LINES:]
            else:
                return
        if end:
            self.end_test(end.group(1), 0 if end.group(2) == "ok" else 1)
            self.smoke_last = self.find(end.group(1))
        else:
            self.write()

    def perf_line(self, text):
        """One line of perf.py, which measures every plugin in one process."""
        text = text.rstrip("\n")
        step, end = PERF_STEP.match(text), PERF_END.match(text)
        running = next((t for t in self.tests if t.state == "running"), None)
        if running and (running.traceback or text.startswith("Traceback ")):
            with self.lock:
                running.traceback = [*running.traceback, without_home(text)][-ERROR_LINES:]
            return
        found = step or end
        if not found:
            return
        test = self.find(found.group(1))
        if test.state == "waiting":
            self.begin_test(test.name)
        if end:
            self.end_test(test.name, 0)
        elif step.group(2) != START:
            with self.lock:
                self.begin_step(test, step.group(2))
            self.write()

    # --- estimates and data

    def step_seconds(self, test, name):
        """The measured duration of a step, else the planned one, None without either."""
        measured = self.history.step_seconds(test.key, name)
        return measured if measured is not None else self.planned.get(test.key, {}).get(name)

    def estimate(self, test):
        """(seconds, guessed) of a test, as estimated when it began."""
        if test.expected:
            return test.expected
        if test.key in self.planned:
            guessed = any(self.history.step_seconds(test.key, s.name) is None for s in test.steps)
            return sum(self.step_seconds(test, s.name) or 0.0 for s in test.steps), guessed
        steps = [self.history.step_seconds(test.key, s.name) for s in test.steps]
        if self.partial and steps and all(s is not None for s in steps):
            return sum(steps), False
        seconds = self.history.test_seconds(test.key)
        if seconds is not None:
            return seconds, False
        if test.setup:
            return 30.0, True
        return self.history.typical(test.key.startswith("smoke:")) or DEFAULT_SECONDS.get(self.level, 180.0), True

    def remaining(self, test, now):
        """Seconds the test still takes."""
        if test.state not in ("waiting", "running"):
            return 0.0
        estimate, _ = self.estimate(test)
        if test.state == "waiting":
            return estimate
        known = {s.name: self.step_seconds(test, s.name) for s in test.steps}
        step = test.current()
        if step and test.steps and all(v is not None for v in known.values()):
            later = sum(known[s.name] for s in test.steps if s.state == "waiting")
            return max(0.0, known[step.name] - (now - step.began)) + later
        return max(0.0, estimate - (now - test.began))

    def data(self):
        with self.lock:
            now = self.finished or self.clock()
            tests = []
            for test in self.tests:
                estimate, guessed = self.estimate(test)
                took = test.took if test.took is not None else (now - test.began if test.began else None)
                steps = []
                for step in test.steps:
                    step_took = step.took if step.took is not None else (now - step.began if step.began else None)
                    known = step.expected if step.began else self.step_seconds(test, step.name)
                    steps.append({"name": step.name, "state": step.state, "estimate": known, "took": step_took,
                                  "ok": step.ok, "fail": step.fail, "errors": step.errors})
                tests.append({"name": test.name, "setup": test.setup, "state": test.state, "estimate": estimate,
                              "guess": guessed, "took": took, "over": took is not None and took > estimate,
                              "planned": bool(test.key in self.planned or self.history.order(test.key)),
                              "steps": steps, "traceback": test.traceback})
            left = 0.0 if self.state != "running" else sum(self.remaining(t, now) for t in self.tests)
            return {"level": self.level, "title": self.title, "state": self.state, "partial": self.partial,
                    "started": self.started * 1000.0, "updated": self.clock() * 1000.0,
                    "finish": (now + left) * 1000.0, "tests": tests, "cpu": self.cpu}

    def write(self):
        if not self.directory:
            return
        with self.lock:
            target = self.directory / DATA
            temporary = target.with_suffix(".tmp")
            temporary.write_text(f"window.testStatus({json.dumps(self.data())});\n")
            os.replace(temporary, target)
