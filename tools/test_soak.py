#!/usr/bin/env python3
"""Unit tests of the long device run (tools/device_tests/soak.py) without hardware: the plan, what a stop and a resume
keep, the reboot, the report and the status page after a resume."""

import json
import os
import signal
import subprocess
import sys
import tempfile
import time
import unittest
import unittest.mock
from pathlib import Path

TOOLS = Path(__file__).resolve().parent
sys.path[:0] = [str(TOOLS), str(TOOLS / "device_tests")]

import soak  # noqa: E402

PLUGINS = ["jayscopycat", "eigenghost"]


class Progress:
    def __init__(self):
        self.ended = []

    def begin(self, unit):
        pass

    def end(self, unit, failed):
        self.ended.append((unit["name"], failed))


def finished(unit, run):
    """A result with the fields of every kind of unit."""
    return {"events": [], "began": "01 00:00:00", "window_xruns": 0, "total_xruns": 0, "setting": "defaults",
            "cpu_mean": 1.0, "cpu_max": 2.0}


class SoakTest(unittest.TestCase):
    def setUp(self):
        self.folder = tempfile.TemporaryDirectory()
        self.addCleanup(self.folder.cleanup)
        self.soak_dir = Path(self.folder.name)

    def run_of(self, **lengths):
        return soak.create(PLUGINS, soak_dir=self.soak_dir, **lengths)

    def drive(self, run, execute, answers=lambda: True, reboot=lambda: True):
        progress = Progress()
        soak.drive(run, execute, answers, reboot, progress)
        return progress


class PlanTest(SoakTest):
    def test_the_order_and_the_length_of_the_full_run(self):
        units = soak.plan(PLUGINS)
        names = [unit["name"] for unit in units]
        self.assertEqual(len(names), len(set(names)))
        self.assertEqual(names[:6], [f"background-start-{n}" for n in range(1, 7)])
        self.assertEqual(names[-6:], [f"background-end-{n}" for n in range(1, 7)])
        kinds = [unit["kind"] for unit in units]
        order = ["background", "cause", "perf", "still", "background"]
        self.assertEqual([k for i, k in enumerate(kinds) if i == 0 or kinds[i - 1] != k], order)
        for action in soak.CAUSES:
            self.assertEqual(sum(u["repeats"] for u in units if u.get("action") == action), 100)
        self.assertEqual([u["name"] for u in units if u["kind"] == "still"],
                         ["still-jayscopycat", "still-eigenghost"])
        self.assertLessEqual(max(u["seconds"] for u in units if u["kind"] != "perf"), 320.0)

    def test_only_a_run_with_the_full_lengths_writes_performance_files(self):
        self.assertTrue(self.run_of().write_performance)
        time.sleep(1.1)  # a run is named by its second
        self.assertFalse(self.run_of(seconds=10, units=1, repeats=2, cycles=1).write_performance)


class ResumeTest(SoakTest):
    def test_a_stopped_unit_leaves_no_result_and_is_run_again(self):
        run = self.run_of()
        seen = []

        def stopped_at_the_third(unit, run):
            if len(seen) == 2:
                raise soak.Stopped()
            seen.append(unit["name"])
            return finished(unit, run)

        with self.assertRaises(soak.Stopped):
            self.drive(run, stopped_at_the_third)
        self.assertEqual([u["name"] for u, _ in run.results()], seen)

        again = soak.Run.current(self.soak_dir)
        resumed = []
        self.drive(again, lambda unit, run: resumed.append(unit["name"]) or finished(unit, run))
        self.assertEqual(resumed[0], "background-start-3")
        self.assertFalse(set(seen) & set(resumed), "a finished unit is never run again")
        self.assertEqual(again.pending(), [])

    def test_a_device_that_stops_answering_is_rebooted_once_and_the_unit_repeated(self):
        run = self.run_of()
        calls, reboots = [], []

        def fails_once(unit, run):
            calls.append(unit["name"])
            if len(calls) == 1:
                raise soak.modui.DeviceError("no stats messages from mod-ui")
            return finished(unit, run)

        self.drive(run, fails_once, answers=lambda: False, reboot=lambda: reboots.append(1) or True)
        self.assertEqual((len(reboots), calls[:2]), (1, ["background-start-1"] * 2))
        self.assertNotIn("failed", run.result("background-start-1"))

    def test_a_unit_that_fails_twice_or_on_an_answering_device_is_marked_and_the_run_goes_on(self):
        def fails_first_unit(unit, run):
            if unit["name"] == "background-start-1":
                raise ValueError("broken")
            return finished(unit, run)

        for answers in (lambda: True, lambda: False):
            run = self.run_of()
            reboots = []
            progress = self.drive(run, fails_first_unit, answers=answers,
                                  reboot=lambda: reboots.append(1) or True)
            self.assertEqual(run.result("background-start-1")["failed"], "ValueError: broken")
            self.assertEqual(progress.ended[0], ("background-start-1", True))
            self.assertEqual(run.pending(), [])
            self.assertEqual(len(reboots), 0 if answers() else 1)
            time.sleep(1.1)

    def test_a_device_that_does_not_come_back_ends_the_run_resumable(self):
        run = self.run_of()

        def fails(unit, run):
            raise soak.modui.DeviceError("gone")

        with self.assertRaises(soak.DeviceGone):
            self.drive(run, fails, answers=lambda: False, reboot=lambda: False)
        self.assertEqual(len(run.pending()), len(run.units))


class Reader:
    """A devicetest reader that gets the given "stats" messages (seconds after the poll began, cpu, xruns)."""

    def __init__(self, first, stats):
        self.first, self.stats, self.log = first, stats, []

    def poll(self, seconds):
        if seconds > 1.0:
            now = time.monotonic()
            self.log += [(now + after, f"stats {cpu} {xruns}") for after, cpu, xruns in self.stats]


class WatchTest(unittest.TestCase):
    def watch(self, stats, seconds=10):
        graph = type("Graph", (), {"reader": Reader(5, stats)})()
        with unittest.mock.patch.object(soak.devicetest, "next_xruns", return_value=5):
            return soak.watch(graph, seconds)

    def test_a_rise_of_the_counter_is_an_event_with_its_time(self):
        stats = [(n, 20.0, 5 if n < 4 else 7 if n < 8 else 8) for n in range(1, 11)]
        cpu, events = self.watch(stats)
        self.assertEqual(len(cpu), 10)
        self.assertEqual([(round(e["after"]), e["xruns"]) for e in events], [(4, 2), (8, 1)])

    def test_a_window_whose_stats_stop_is_not_taken_as_free_of_xruns(self):
        with self.assertRaises(soak.modui.DeviceError):
            self.watch([(1, 20.0, 5), (2, 20.0, 5)])


class ProcessTest(SoakTest):
    def test_stop_ends_the_runner_and_the_lock_is_free_again(self):
        run = self.run_of()
        self.assertIsNone(run.runner())
        code = ("import signal, sys, time\n"
                f"sys.path[:0] = {[str(TOOLS), str(TOOLS / 'device_tests')]!r}\n"
                "import soak\n"
                f"run = soak.Run({str(run.dir)!r})\n"
                "for name in (signal.SIGTERM, signal.SIGINT):\n"
                "    signal.signal(name, soak.stop_signal)\n"
                "with run.lock():\n"
                "    try:\n"
                "        print('ready', flush=True)\n"
                "        time.sleep(60)\n"
                "    except soak.Stopped:\n"
                "        print('cleaned up', flush=True)\n")
        with subprocess.Popen([sys.executable, "-c", code], stdout=subprocess.PIPE, text=True) as process:
            self.assertEqual(process.stdout.readline(), "ready\n")
            self.assertEqual(run.runner(), process.pid)
            self.assertIsNone(run.lock(), "a second runner does not get the run")
            self.assertEqual(soak.stop(self.soak_dir, wait=20.0), 0)
            self.assertEqual(process.stdout.read(), "cleaned up\n")
        self.assertIsNone(run.runner())


class ReportTest(SoakTest):
    def test_xruns_are_counted_by_their_cause(self):
        units = soak.plan(PLUGINS)
        by_name = {unit["name"]: unit for unit in units}
        began = {"began": "01 02:00:00"}
        results = [
            (by_name["background-start-1"], {**began, "events": [{"after": 12.0, "xruns": 1}]}),
            (by_name["background-start-2"], {**began, "events": []}),
            (by_name["cause-record-1"], {**began, "events": [{"action": 4, "xruns": 2}]}),
            (by_name["perf-jayscopycat"], {**began, "window_xruns": 0, "total_xruns": 3, "binary": "a"}),
            (by_name["still-jayscopycat"], {**began, "events": [], "setting": "defaults", "cpu_mean": 21.04,
                                            "cpu_max": 23.0, "binary": "b"}),
            (by_name["still-eigenghost"], {**began, "failed": "DeviceError: no"}),
        ]
        text = soak.report(units, results)
        self.assertIn(f"# Long run: 6 of {len(units)} units finished", text)
        self.assertIn("| start | 10 | 1 | 6.0 |", text)
        self.assertIn("| record | 20 | 2 | 10.0 |", text)
        self.assertIn("| jayscopycat | 0 | 3 | 0 in 5 min | defaults | 21.0, 23.0 % |", text)
        self.assertIn("- still-eigenghost: DeviceError: no", text)
        self.assertIn("## Binaries that changed during the run\n\n- jayscopycat", text)
        self.assertIn("- cause-record-1, begun 01 02:00:00, action 4: 2", text)

    def test_the_report_is_written_with_every_result(self):
        run = self.run_of()
        run.save(run.units[0], {"events": [], "began": "01 00:00:00"})
        self.assertIn("1 of", (run.dir / "report.md").read_text())

    def test_still_uses_the_most_expensive_setting_measured(self):
        run = self.run_of()
        self.assertEqual(soak.heaviest(run, "jayscopycat")[0], "defaults")
        labels = [entry[0] for entry in soak.perf.settings_list("jayscopycat", soak.perf.plugin_spec("jayscopycat"))]
        rows = [{"settings": label, "median": 1.0} for label in labels]
        rows[-1]["median"] = 9.0
        rows.append({"settings": soak.perf.SILENT_LABEL, "median": 50.0})
        run.save(next(u for u in run.units if u["name"] == "perf-jayscopycat"),
                 {"cpu_points": rows, "window_xruns": 0, "total_xruns": 0, "began": "01 00:00:00"})
        self.assertEqual(soak.heaviest(run, "jayscopycat")[0], labels[-1])


class PageTest(SoakTest):
    def test_a_resumed_run_shows_the_finished_units_as_done(self):
        run = self.run_of()
        first, second = run.units[0], run.units[1]
        run.save(first, {"events": []})
        run.save(second, {"failed": "DeviceError: no"})
        page = soak.Page(run)
        data = page.status.data()
        states = {test["name"]: test["state"] for test in data["tests"]}
        self.assertEqual([states["install"], states[first["name"]], states[second["name"]]],
                         ["passed", "passed", "failed"])
        self.assertEqual(states[run.units[2]["name"]], "waiting")

    def test_a_unit_runs_through_the_page_and_keeps_its_duration(self):
        run = self.run_of()
        page = soak.Page(run)
        with page.status:
            page.begin(run.units[0])
            page.end(run.units[0], False)
        history = json.loads((run.dir / soak.test_status.HISTORY).read_text())
        self.assertIn(f"soak:{run.units[0]['name']}", history["tests"])
        self.assertEqual(history["cpu"], {}, "the run adds no CPU baseline")


if __name__ == "__main__":
    unittest.main()
