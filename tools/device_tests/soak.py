#!/usr/bin/env python3
"""The long device run (docs/testing.md "Long run"): CPU of every plugin and xruns counted by their cause, stoppable
and resumable. Started by tools/jp.py soak, which builds and installs first.

A run is a list of units in build-dwarf/scratch/soak/<date-time>/. A unit writes units/<name>.json when it is finished
and is never run again; a stopped unit writes nothing. In this order:
  - background-start-n: siggen and meter only, nothing touched;
  - cause-<action>-n: one action repeated with nothing else changing: a plugin added and removed, a cable plugged and
    unplugged, a jack_capture recording, a control change. The xrun counter is read before and after every one;
  - perf-<plugin>: tools/device_tests/perf.py, which writes performance.json and the tables;
  - still-<plugin>: the plugin alone at its most expensive setting of perf-<plugin>, its outputs connected, no change
    and no recording;
  - background-end-n: as background-start, to show a drift over the run.
report.md is written after every unit.

A stop is SIGTERM (tools/jp.py soak --stop): the unit is dropped, the graph emptied, the process ends. A device that
stops answering is rebooted once and the unit repeated; a device that does not come back ends the run, resumable.

Usage:
  soak.py new [--plugins NAME...] [--seconds N] [--units N] [--repeats N] [--cycles N]   (a trial if any is given)
  soak.py run | stop | status
"""

import argparse
import datetime
import fcntl
import json
import os
import signal
import subprocess
import sys
import time
import traceback
from pathlib import Path

import devicetest
import perf
from devicetest import REPO_DIR, SCRATCH, URI_BASE, WHITE_NOISE, modui

sys.path.insert(0, str(REPO_DIR / "tools"))
import performance  # noqa: E402
import test_status  # noqa: E402

SOAK_DIR = SCRATCH / "soak"
LEVEL = "soak run"
SECONDS = 300
UNITS = 6
CAUSES = ("add", "cable", "record", "control")
CAUSE_UNITS = 5
REPEATS = 20
# seconds one action of a cause takes with its wait, for the finish time
ACTION_SECONDS = {"add": 3.0, "cable": 2.5, "record": 5.5, "control": 2.0}
ACTION_SETTLE = 1.5
RECORD_SECONDS = 3
REMOTE_WAV = "/root/jp_soak.wav"
RECORD_PORT = "mod-monitor:out_1"
# the plugin that the cause "add" adds and removes: a small one
ADDED = "jaysgate"
# seconds of a unit beside its measuring: the graph built, the settling, the journal read
UNIT_SECONDS = 8.0
REBOOT_SECONDS = 240.0
# mod-ui sends its stats about once a second; a window with fewer than this share of them was not watched
STATS_SHARE = 0.5


class Stopped(BaseException):
    """A stop was asked for. Not an Exception: no unit's error handling may take it."""


class DeviceGone(Exception):
    """The device did not come back from a reboot."""


# what a device that is gone raises
DEVICE_ERRORS = (modui.DeviceError, OSError, subprocess.TimeoutExpired)


# --- the plan and the run on disk


def plan(plugins, seconds=SECONDS, units=UNITS, repeats=REPEATS, cycles=perf.CYCLES):
    """The units of a run, in order: dicts with name, kind, the planned seconds and what the unit needs."""
    def background(part):
        return [{"name": f"background-{part}-{n}", "kind": "background", "part": part, "length": seconds,
                 "seconds": seconds + UNIT_SECONDS} for n in range(1, units + 1)]

    causes = [{"name": f"cause-{action}-{n}", "kind": "cause", "action": action, "repeats": repeats,
               "seconds": repeats * ACTION_SECONDS[action] + UNIT_SECONDS}
              for action in CAUSES for n in range(1, min(units, CAUSE_UNITS) + 1)]
    measured = [{"name": f"perf-{name}", "kind": "perf", "plugin": name, "cycles": cycles,
                 "seconds": sum(s for _, s in perf.planned_steps(name, cycles)) + UNIT_SECONDS} for name in plugins]
    still = [{"name": f"still-{name}", "kind": "still", "plugin": name, "length": seconds,
              "seconds": seconds + UNIT_SECONDS} for name in plugins]
    return background("start") + causes + measured + still + background("end")


def write_atomically(path, text):
    path.parent.mkdir(parents=True, exist_ok=True)
    temporary = path.with_name(path.name + ".tmp")
    temporary.write_text(text)
    os.replace(temporary, path)


class Run:
    def __init__(self, directory):
        self.dir = Path(directory)
        data = json.loads((self.dir / "run.json").read_text())
        self.units = data["units"]
        self.write_performance = data["write_performance"]
        self.started = data["started"]

    @classmethod
    def create(cls, soak_dir, units, write_performance, now=None):
        stamp = (now or datetime.datetime.now()).strftime("%Y-%m-%d-%H%M%S")
        directory = Path(soak_dir) / stamp
        (directory / "units").mkdir(parents=True)
        data = {"started": stamp, "units": units, "write_performance": write_performance}
        write_atomically(directory / "run.json", json.dumps(data, indent=1) + "\n")
        write_atomically(Path(soak_dir) / "current", stamp + "\n")
        return cls(directory)

    @classmethod
    def current(cls, soak_dir=SOAK_DIR):
        """The run that was started last, None without one."""
        pointer = Path(soak_dir) / "current"
        return cls(Path(soak_dir) / pointer.read_text().strip()) if pointer.exists() else None

    def result_path(self, name):
        return self.dir / "units" / f"{name}.json"

    def result(self, name):
        path = self.result_path(name)
        return json.loads(path.read_text()) if path.exists() else None

    def results(self):
        """[(unit, result)] of the finished units, in the order of the run."""
        found = ((unit, self.result(unit["name"])) for unit in self.units)
        return [(unit, result) for unit, result in found if result is not None]

    def pending(self):
        return [unit for unit in self.units if not self.result_path(unit["name"]).exists()]

    def save(self, unit, data):
        write_atomically(self.result_path(unit["name"]), json.dumps(data, indent=1) + "\n")
        write_atomically(self.dir / "report.md", report(self.units, self.results()))

    def lock(self):
        """Holds the run for this process as long as the returned file is open; None if another process has it."""
        handle = open(self.dir / "lock", "a+")
        try:
            fcntl.flock(handle, fcntl.LOCK_EX | fcntl.LOCK_NB)
        except OSError:
            handle.close()
            return None
        handle.seek(0)
        handle.truncate()
        handle.write(f"{os.getpid()}\n")
        handle.flush()
        return handle

    def runner(self):
        """The process id of the running runner, None if the run is not running."""
        path = self.dir / "lock"
        if not path.exists():
            return None
        with open(path) as handle:
            try:
                fcntl.flock(handle, fcntl.LOCK_SH | fcntl.LOCK_NB)
            except OSError:
                return int(handle.read().strip() or 0) or None
        return None


# --- the report


def count(result):
    """The xruns of a finished unit while nothing but its own subject went on."""
    return sum(event["xruns"] for event in result.get("events", []))


def report(units, results):
    """report.md of a run: units is the whole plan, results [(unit, result)] of the finished units."""
    done = [(unit, result) for unit, result in results if "failed" not in result]
    lines = [f"# Long run: {len(results)} of {len(units)} units finished", ""]

    lines += ["## Background (nothing touched)", "", "| Part | Minutes | Xruns | Per hour |", "|---|---|---|---|"]
    for part in ("start", "end"):
        chosen = [(u, r) for u, r in done if u["kind"] == "background" and u["part"] == part]
        if chosen:
            seconds = sum(u["length"] for u, _ in chosen)
            total = sum(count(r) for _, r in chosen)
            lines.append(f"| {part} | {seconds / 60:.0f} | {total} | {total * 3600 / seconds:.1f} |")

    lines += ["", "## Causes", "", "| Action | Times | Xruns | Per 100 |", "|---|---|---|---|"]
    for action in CAUSES:
        chosen = [(u, r) for u, r in done if u["kind"] == "cause" and u["action"] == action]
        if chosen:
            times = sum(u["repeats"] for u, _ in chosen)
            total = sum(count(r) for _, r in chosen)
            lines.append(f"| {action} | {times} | {total} | {total * 100 / times:.1f} |")

    lines += ["", "## Plugins", "",
              "| Plugin | Xruns in the performance windows | Xruns over the measurement, graph changes included | "
              "Xruns standing still | Still at | CPU standing still, mean and highest |",
              "|---|---|---|---|---|---|"]
    by_name = {}
    for unit, result in done:
        if unit["kind"] in ("perf", "still"):
            by_name.setdefault(unit["plugin"], {})[unit["kind"]] = (unit, result)
    for name, kinds in by_name.items():
        measured = kinds.get("perf", (None, None))[1]
        unit, still = kinds.get("still", (None, None))
        cells = [name,
                 str(measured["window_xruns"]) if measured else "",
                 str(measured["total_xruns"]) if measured else "",
                 f"{count(still)} in {unit['length'] / 60:.0f} min" if still else "",
                 still["setting"] if still else "",
                 f"{still['cpu_mean']:.1f}, {still['cpu_max']:.1f} %" if still else ""]
        lines.append("| " + " | ".join(cells) + " |")

    failed = [(u, r) for u, r in results if "failed" in r]
    if failed:
        lines += ["", "## Failed units", ""] + [f"- {u['name']}: {r['failed']}" for u, r in failed]

    binaries = {}
    for unit, result in results:
        if result.get("binary"):
            binaries.setdefault(unit["plugin"], set()).add(result["binary"])
    changed = sorted(name for name, sums in binaries.items() if len(sums) > 1)
    if changed:
        lines += ["", "## Binaries that changed during the run", ""] + [f"- {name}" for name in changed]

    events = [(u, r["began"], e) for u, r in results for e in r.get("events", [])]
    if events:
        lines += ["", "## Every xrun", ""]
        for unit, began, event in events:
            at = f"action {event['action']}" if "action" in event else f"{event['after']:.0f} s after its start"
            lines.append(f"- {unit['name']}, begun {began}, {at}: {event['xruns']}")
    return "\n".join(lines) + "\n"


# --- the loop


def drive(run, execute, answers, reboot, progress):
    """Runs what is pending. execute(unit, run) gives a result; answers() says whether the device responds, reboot()
    brings it back (False: it did not); progress has begin(unit) and end(unit, failed)."""
    for unit in run.pending():
        progress.begin(unit)
        rebooted = False
        while True:
            try:
                data = execute(unit, run)
                break
            except Exception as error:  # a unit's fault does not end the run
                traceback.print_exc()
                if not rebooted and not answers():
                    if not reboot():
                        raise DeviceGone(f"no answer after a reboot, at {unit['name']}") from error
                    rebooted = True
                    continue
                data = {"failed": f"{type(error).__name__}: {error}", "began": clock_text()}
                break
        run.save(unit, data)
        progress.end(unit, "failed" in data)


def clock_text():
    return datetime.datetime.now().strftime("%d %H:%M:%S")


# --- the units on the device


def watch(graph, seconds):
    """(CPU readings, xrun events) of the stats messages over `seconds` in which nothing is done."""
    last = devicetest.next_xruns(graph.reader)
    start = time.monotonic()
    graph.reader.poll(seconds)
    cpu, events = [], []
    for arrival, message in graph.reader.log:
        values, counts = devicetest.stats_from_log([(arrival, message)], since=start)
        if not counts:
            continue
        cpu += values
        if counts[0] > last:
            events.append({"after": round(arrival - start, 1), "xruns": counts[0] - last})
        last = counts[0]
    if len(cpu) < max(1.0, seconds * STATS_SHARE):
        raise modui.DeviceError(f"{len(cpu)} stats messages from mod-ui in {seconds} s: the window was not watched")
    return cpu, events


def idle_graph():
    """siggen with white noise into the meter, and nothing else."""
    modui.reset()
    modui.add_plugin(perf.SOURCE, URI_BASE + "siggen", x=50, y=200)
    modui.add_plugin("meter", URI_BASE + "meter", x=650, y=200)
    modui.connect(f"{perf.SOURCE}/out", "meter/signal")
    graph = devicetest.Graph()
    graph.set(perf.SOURCE, {"waveform": WHITE_NOISE, "level": -12})
    graph.reader.poll(2.0)
    return graph


def run_background(unit, run):
    graph = idle_graph()
    try:
        cpu, events = watch(graph, unit["length"])
    finally:
        graph.close()
    return {"cpu_mean": sum(cpu) / len(cpu), "cpu_max": max(cpu), "events": events}


def act(graph, action, number):
    if action == "add":
        modui.add_plugin("added", URI_BASE + ADDED, x=350, y=400)
        graph.reader.poll(1.0)
        modui.remove_plugin("added")
    elif action == "cable":
        modui.connect(f"{perf.SOURCE}/out", "meter/reference")
        graph.reader.poll(0.5)
        modui.disconnect(f"{perf.SOURCE}/out", "meter/reference")
    elif action == "record":
        record = f"jack_capture --format wav -b FLOAT -d {RECORD_SECONDS} -c 1 -p '{RECORD_PORT}' {REMOTE_WAV}"
        modui.ssh(f"rm -f {REMOTE_WAV}; {record} >/dev/null 2>&1 && rm -f {REMOTE_WAV}")
    elif action == "control":
        graph.set(perf.SOURCE, {"level": -18 if number % 2 == 0 else -12})
    else:
        raise ValueError(action)


def run_cause(unit, run):
    graph = idle_graph()
    events = []
    try:
        for number in range(1, unit["repeats"] + 1):
            before = devicetest.next_xruns(graph.reader)
            act(graph, unit["action"], number)
            graph.reader.poll(ACTION_SETTLE)
            xruns = devicetest.next_xruns(graph.reader) - before
            if xruns > 0:
                events.append({"action": number, "xruns": xruns})
    finally:
        graph.close()
    return {"events": events}


def counter():
    graph = devicetest.Graph()
    try:
        return devicetest.next_xruns(graph.reader)
    finally:
        graph.close()


def run_perf(unit, run):
    name = unit["plugin"]
    before = counter()
    data = perf.measure(name, unit["cycles"], perf.WINDOW, restore=False)
    if run.write_performance:
        (REPO_DIR / "plugins" / name / "performance.json").write_text(json.dumps(data, indent=2) + "\n")
        performance.update_docs()
    return {"cpu_points": data["cpu_points"], "window_xruns": data["xruns"], "total_xruns": counter() - before}


def heaviest(run, name):
    """(label, settings, notes) of the most expensive setting that perf-<name> measured, else the defaults."""
    settings = perf.settings_list(name, perf.plugin_spec(name))
    measured = run.result(f"perf-{name}") or {}
    rows = [row for row in measured.get("cpu_points", []) if row["settings"] != perf.SILENT_LABEL]
    if not rows:
        return settings[0]
    label = max(rows, key=lambda row: row["median"])["settings"]
    return next((entry for entry in settings if entry[0] == label), settings[0])


def run_still(unit, run):
    name = unit["plugin"]
    spec = perf.plugin_spec(name)
    label, values, notes = heaviest(run, name)
    modui.reset()
    has_source = name != "siggen" and bool(spec.get("audio-ports-in"))
    if has_source:
        modui.add_plugin(perf.SOURCE, URI_BASE + "siggen", x=50, y=200)
    graph = devicetest.Graph()
    try:
        if has_source:
            graph.set(perf.SOURCE, {"waveform": WHITE_NOISE, "level": -12})
        perf.add_under_test(name, spec)
        for number, port in enumerate(spec.get("audio-ports-out", [])[:2], start=1):
            modui.connect(f"{name}/{port['symbol']}", f"playback_{number}")
        graph.set(name, values)
        graph.reader.poll(perf.SETTLE)
        if notes:
            perf.play_notes(notes)
            graph.reader.poll(perf.SETTLE)
        try:
            cpu, events = watch(graph, unit["length"])
        finally:
            if notes:
                perf.release_notes()
    finally:
        graph.close()
    return {"setting": label, "cpu_mean": sum(cpu) / len(cpu), "cpu_max": max(cpu), "events": events}


UNIT_KINDS = {"background": run_background, "cause": run_cause, "perf": run_perf, "still": run_still}


def binary_sum(name):
    return modui.ssh(f"md5sum /root/.lv2/jaypacks-{name}.lv2/jaypacks-{name}.so").split()[0]


def on_device(unit, run):
    began = clock_text()
    cursor = devicetest.journal_cursor()
    data = UNIT_KINDS[unit["kind"]](unit, run)
    if "plugin" in unit:
        data["binary"] = binary_sum(unit["plugin"])
    data["began"] = began
    data["journal"] = devicetest.journal_problems(devicetest.journal_lines(cursor))
    return data


def device_answers():
    try:
        counter()
        return True
    except DEVICE_ERRORS:
        return False


def reboot_device():
    print("soak: the device does not answer, rebooting it", flush=True)
    try:
        modui.ssh("reboot")
    except DEVICE_ERRORS as error:
        print(f"soak: reboot: {error}", flush=True)  # the connection may drop before ssh returns
    deadline = time.monotonic() + REBOOT_SECONDS
    time.sleep(30.0)
    while time.monotonic() < deadline:
        if device_answers():
            return True
        time.sleep(5.0)
    return False


class Page:
    """The status page of the run (tools/test_status.py), with the units finished before a resume."""

    def __init__(self, run):
        planned = {unit["name"]: [("run", unit["seconds"])] for unit in run.units}
        self.status = test_status.Status(run.dir, LEVEL, f"Long run of {run.started}",
                                         [unit["name"] for unit in run.units], planned=planned)
        self.status.restore("install", 0.0)
        for unit, result in run.results():
            self.status.restore(unit["name"], unit["seconds"], failed="failed" in result)

    def begin(self, unit):
        print(f"soak: {clock_text()} {unit['name']} ...", flush=True)
        self.status.begin_test(unit["name"])
        self.status.line(unit["name"], "test_soak: run ...")

    def end(self, unit, failed):
        print(f"soak: {clock_text()} {unit['name']} {'FAILED' if failed else 'done'}", flush=True)
        self.status.end_test(unit["name"], 1 if failed else 0)


def stop_signal(signum, frame):
    for name in (signal.SIGTERM, signal.SIGINT):
        signal.signal(name, signal.SIG_IGN)  # a second one must not cut the cleaning up short
    raise Stopped()


def run_current():
    run = Run.current()
    if run is None:
        print("soak: there is no run; start one with tools/jp.py soak")
        return 1
    lock = run.lock()
    if lock is None:
        print(f"soak: already running, process {run.runner()}")
        return 1
    for name in (signal.SIGTERM, signal.SIGINT):
        signal.signal(name, stop_signal)
    with lock:
        try:
            page = Page(run)
            with page.status:
                drive(run, on_device, device_answers, reboot_device, page)
            print(f"soak: finished, report in {run.dir / 'report.md'}")
            return 0
        except Stopped:
            print(f"soak: stopped, {len(run.pending())} units left")
            return 0
        except DeviceGone as error:
            print(f"soak: {error}; resume with tools/jp.py soak")
            return 1
        finally:
            try:
                modui.reset()  # no plugin and no held note stays behind
            except DEVICE_ERRORS as error:
                print(f"soak: the graph could not be emptied: {error}")


def stop(soak_dir=SOAK_DIR, wait=60.0):
    run = Run.current(soak_dir)
    pid = run.runner() if run else None
    if pid is None:
        print("soak: no run is in progress")
        return 0
    os.kill(pid, signal.SIGTERM)
    deadline = time.monotonic() + wait
    while run.runner() is not None:
        if time.monotonic() > deadline:
            print(f"soak: process {pid} has not ended after {wait:.0f} s")
            return 1
        time.sleep(0.5)
    print(f"soak: stopped, {len(run.units) - len(run.pending())} of {len(run.units)} units finished")
    return 0


def status(soak_dir=SOAK_DIR, now=None):
    run = Run.current(soak_dir)
    if run is None:
        print("soak: there is no run")
        return 0
    pending = run.pending()
    results = run.results()
    left = sum(unit["seconds"] for unit in pending)
    finish = (now or datetime.datetime.now()) + datetime.timedelta(seconds=left)
    state = "running" if run.runner() else "finished" if not pending else "stopped"
    print(f"soak: run of {run.started}: {state}, {len(results)} of {len(run.units)} units finished, "
          f"{sum('failed' in r for _, r in results)} failed, {sum(count(r) for _, r in results)} xruns counted")
    if pending:
        when = f"finish about {finish:%H:%M}" if run.runner() else "once resumed"
        print(f"soak: {left / 3600:.1f} h left, {when}; next: {pending[0]['name']}")
    print(f"soak: report: {run.dir / 'report.md'}")
    print(f"soak: status page: {run.dir / test_status.PAGE}")
    return 0


def create(plugins, seconds=SECONDS, units=UNITS, repeats=REPEATS, cycles=perf.CYCLES, soak_dir=SOAK_DIR):
    """A new current run. Only a run with the full lengths writes performance.json."""
    full = (seconds, units, repeats, cycles) == (SECONDS, UNITS, REPEATS, perf.CYCLES)
    return Run.create(soak_dir, plan(plugins, seconds, units, repeats, cycles), full)


def main(argv=None):
    parser = argparse.ArgumentParser(description=__doc__.split("\n\n")[0])
    sub = parser.add_subparsers(dest="command", required=True)
    new = sub.add_parser("new")
    new.add_argument("--plugins", nargs="+", required=True)
    new.add_argument("--seconds", type=int, default=SECONDS)
    new.add_argument("--units", type=int, default=UNITS)
    new.add_argument("--repeats", type=int, default=REPEATS)
    new.add_argument("--cycles", type=int, default=perf.CYCLES)
    for name in ("run", "stop", "status"):
        sub.add_parser(name)
    args = parser.parse_args(argv)
    if args.command == "new":
        current = Run.current()
        if current and current.runner():
            print("soak: a run is in progress, stop it first")
            return 1
        print(create(args.plugins, args.seconds, args.units, args.repeats, args.cycles).dir)
        return 0
    return {"run": run_current, "stop": stop, "status": status}[args.command]()


if __name__ == "__main__":
    sys.exit(main())
