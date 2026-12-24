"""Unit tests for the checks of jp.py (run by ctest as tools.unittest, or with
python3 -m unittest discover -s tools)."""

import ast
import json
import os
import sys
import tempfile
import unittest
from pathlib import Path
from unittest import mock

sys.path.insert(0, str(Path(__file__).resolve().parent))
import jp  # noqa: E402
import test_status  # noqa: E402

# ctest points this at <build>/scratch; otherwise the system temp directory is used
SCRATCH = os.environ.get("JP_SCRATCH_DIR")

DYNSYM = """
Symbol table '.dynsym' contains 5 entries:
   Num:    Value          Size Type    Bind   Vis      Ndx Name
     0: 0000000000000000     0 NOTYPE  LOCAL  DEFAULT  UND
     4: 0000000000000000     0 FUNC    GLOBAL DEFAULT  UND _ZdlPvm@CXXABI_1.3.9 (2)
    20: 0000000000000db8     0 FUNC    GLOBAL DEFAULT    8 _init
    21: 00000000000025d4     0 FUNC    GLOBAL DEFAULT   11 _fini
    22: 0000000000000fb0    20 FUNC    GLOBAL DEFAULT   10 lv2_descriptor
"""
VERSIONS = """
Version needs section '.gnu.version_r' contains 2 entries:
  000000: Version: 1  File: libm.so.6  Cnt: 2
  0x0010:   Name: GLIBC_2.27  Flags: none  Version: 5
  0x0020:   Name: GLIBC_2.17  Flags: none  Version: 4
  0x0030: Version: 1  File: libstdc++.so.6  Cnt: 2
  0x0040:   Name: CXXABI_1.3.9  Flags: none  Version: 2
  0x0050:   Name: GLIBCXX_3.4  Flags: none  Version: 3
"""


class BinaryCheckTest(unittest.TestCase):
    def test_good_binary(self):
        self.assertEqual(jp.binary_problems(DYNSYM + VERSIONS), [])

    def test_extra_export(self):
        extra = DYNSYM + "    23: 0000000000001000    40 FUNC    GLOBAL DEFAULT   10 _ZN2jp4Testv\n"
        self.assertEqual(jp.binary_problems(extra + VERSIONS),
                         ["exports ['_ZN2jp4Testv', 'lv2_descriptor'], expected only lv2_descriptor"])

    def test_missing_entry_point(self):
        without = "\n".join(line for line in DYNSYM.splitlines() if "lv2_descriptor" not in line)
        self.assertEqual(len(jp.binary_problems(without + VERSIONS)), 1)

    def test_too_new_versions(self):
        newer = VERSIONS.replace("GLIBC_2.27", "GLIBC_2.28").replace("GLIBCXX_3.4 ", "GLIBCXX_3.4.29 ")
        self.assertEqual(sorted(jp.binary_problems(DYNSYM + newer)),
                         ["needs GLIBCXX_3.4.29, the device has GLIBCXX_3.4.28",
                          "needs GLIBC_2.28, the device has GLIBC_2.27"])

    def test_aarch64_detection(self):
        if SCRATCH:
            Path(SCRATCH).mkdir(parents=True, exist_ok=True)
        with tempfile.TemporaryDirectory(dir=SCRATCH) as tmp:
            arm = Path(tmp) / "arm.so"
            arm.write_bytes(b"\x7fELF" + bytes(14) + (183).to_bytes(2, "little"))
            x86 = Path(tmp) / "x86.so"
            x86.write_bytes(b"\x7fELF" + bytes(14) + (62).to_bytes(2, "little"))
            macho = Path(tmp) / "mac.so"
            macho.write_bytes(b"\xcf\xfa\xed\xfe" + bytes(16))
            self.assertTrue(jp.is_aarch64_elf(arm))
            self.assertFalse(jp.is_aarch64_elf(x86))
            self.assertFalse(jp.is_aarch64_elf(macho))


class ScriptPathTest(unittest.TestCase):
    def test_a_script_and_its_log_live_in_the_folder_of_the_plugin(self):
        self.assertEqual(jp.script_remote_path("morphexsynth", "user-1"), "/data/jaypacks/scripts/morphexsynth/user-1.lua")
        self.assertEqual(jp.script_remote_path("morphexsynth", "user-1", ".log"),
                         "/data/jaypacks/scripts/morphexsynth/user-1.log")

    def test_names_that_could_leave_the_folder_or_reach_the_shell_are_refused(self):
        for plugin, name in (("morphexsynth", "../x"), ("morphexsynth", "a b"), ("morphexsynth", "a;rm"),
                             ("morphexsynth", ""), ("morphexsynth", "x" * 48), ("../etc", "user-1"),
                             ("Morph", "user-1"), ("a/b", "c"), ("", "c")):
            with self.assertRaises(ValueError, msg=f"{plugin!r} {name!r}"):
                jp.script_remote_path(plugin, name)

    def test_push_script_accepts_only_plain_text(self):
        Path(SCRATCH or tempfile.gettempdir()).mkdir(parents=True, exist_ok=True)
        with tempfile.TemporaryDirectory(dir=SCRATCH) as tmp:
            bad = Path(tmp) / "bad.lua"
            bad.write_bytes("x = 1 -- caf\u00e9\n".encode("utf-8"))
            self.assertEqual(jp.cmd_push_script("morphexsynth", "user-1", str(bad)), 1)


class DeviceTestHelpersTest(unittest.TestCase):
    """test-device deploys siggen, meter, TEST_HELPERS and the plugin: a test loading another one fails on a Dwarf
    that does not have it yet."""

    def test_every_plugin_a_device_test_names_is_deployed_for_it(self):
        plugins = {path.name for path in (jp.REPO_DIR / "plugins").iterdir() if path.is_dir()}
        folder = jp.REPO_DIR / "tools" / "device_tests"
        checked = 0
        for script in sorted(folder.glob("test_*.py")):
            name = script.stem[len("test_"):]
            if name not in plugins:
                continue
            deployed = {"siggen", "meter", name, *jp.TEST_HELPERS.get(name, [])}
            with self.subTest(script=script.name):
                self.assertEqual(sorted(named_plugins(script, plugins) - deployed), [])
            checked += 1
        self.assertGreater(checked, 20)


class DeviceTestLevelsTest(unittest.TestCase):
    def test_all_runs_every_device_test_and_the_check_of_the_chain_first(self):
        names = jp.device_test_names()
        self.assertEqual(names[0], "plugins_check")
        self.assertEqual(sorted(names), sorted(p.stem[5:] for p in jp.DEVICE_TESTS.glob("test_*.py")))

    def test_what_a_device_test_needs(self):
        self.assertEqual(jp.test_needs("jayswah"), ["siggen", "meter", "lab", "jayswah"])
        self.assertEqual(jp.test_needs("plugins_check"), ["siggen", "meter"])

    def test_mute_goes_only_to_tests_that_know_it(self):
        self.assertTrue(jp.accepts_mute(jp.DEVICE_TESTS / "test_jayswah.py"))
        self.assertTrue(jp.accepts_mute(jp.DEVICE_TESTS / "test_morphexsynth.py"))
        self.assertFalse(jp.accepts_mute(jp.DEVICE_TESTS / "test_plugins_check.py"))
        self.assertFalse(jp.accepts_mute(jp.DEVICE_TESTS / "test_shipahoy.py"))

    def test_arguments_that_fit_together(self):
        for arguments in ((["a"], False, False, None), (["a"], False, False, "x"), ([], True, False, None),
                          (["a", "b"], True, False, None), ([], False, True, None)):
            self.assertIsNone(jp.test_usage_problem(*arguments), arguments)

    def test_arguments_that_do_not(self):
        for arguments in (([], False, False, None), (["a", "b"], False, False, None), ([], True, True, None),
                          (["a"], False, True, None), (["a"], True, False, "x"), ([], False, True, "x")):
            self.assertIsNotNone(jp.test_usage_problem(*arguments), arguments)

    def test_the_summary_names_what_failed(self):
        lines = jp.summary_lines([("a", True, 60.0), ("b", False, 120.0)])
        self.assertIn("FAILED", lines[1])
        self.assertEqual(lines[-1], "2 device tests in 3 min, FAILED: b")
        self.assertTrue(jp.summary_lines([("a", True, 60.0)])[-1].endswith("all passed"))

    def test_the_output_of_a_test_is_logged_and_its_exit_code_returned(self):
        if SCRATCH:
            Path(SCRATCH).mkdir(parents=True, exist_ok=True)
        with tempfile.TemporaryDirectory(dir=SCRATCH) as tmp, mock.patch("builtins.print"):
            log = Path(tmp) / "a.log"
            self.assertEqual(jp.run_shown([sys.executable, "-c", "print('hello'); raise SystemExit(3)"], log), 3)
            self.assertEqual(log.read_text(), "hello\n")


class TestStatusTest(unittest.TestCase):
    """tools/test_status.py with a clock of its own and nothing written unless a folder is given."""

    def setUp(self):
        self.now = 1000.0

    def status(self, names, level="full run", directory=None, only=None):
        return test_status.Status(directory, level, "t", names, only=only, clock=lambda: self.now, baselines=None)

    def run_test(self, status, name, lines, code=0):
        """lines: (seconds that pass first, output line)."""
        status.begin_test(name)
        for seconds, line in lines:
            self.now += seconds
            status.line(name, line)
        status.end_test(name, code)

    RUN = [(2.0, "test_a: cpu ..."), (10.0, "test_a: info cpu added by a: 4.0 percentage points"),
           (0.0, "test_a: exact ..."), (5.0, "test_a: ok   one"), (15.0, "test_a: FAIL two")]

    def test_steps_checks_and_times_come_from_the_output(self):
        status = self.status(["a"])
        self.run_test(status, "a", self.RUN, code=1)
        test = status.data()["tests"][1]
        self.assertEqual(test["state"], "failed")
        self.assertEqual([(s["name"], s["state"], s["took"]) for s in test["steps"]],
                         [("start", "passed", 2.0), ("cpu", "passed", 10.0), ("exact", "failed", 20.0)])
        self.assertEqual((test["steps"][2]["ok"], test["steps"][2]["fail"], test["steps"][2]["errors"]),
                         (1, 1, ["two"]))
        self.assertEqual(test["took"], 32.0)

    def test_the_finish_time_is_estimated_again_after_every_step(self):
        status = self.status(["a", "b"])
        status.begin_test("install")
        status.end_test("install", 0)
        for name in ("a", "b"):
            status.history.add_test(name, 32.0)
        for step, seconds in (("start", 2.0), ("cpu", 10.0), ("exact", 20.0)):
            status.history.add_step("a", step, seconds)
        status.tests[1].steps = [test_status.Step(step) for step in ("start", "cpu", "exact")]
        status.begin_test("a")

        def left():
            return status.data()["finish"] / 1000.0 - self.now

        self.assertEqual(left(), 64.0)
        self.now += 5.0
        status.line("a", "test_a: cpu ...")  # the first step took 3 s longer
        self.assertEqual(left(), 62.0)
        self.now += 4.0
        status.line("a", "test_a: exact ...")  # cpu was done 6 s early
        self.assertEqual(left(), 52.0)
        self.now += 30.0  # over its estimate: nothing left of it, b still to come
        self.assertEqual(left(), 32.0)

    def test_the_estimate_shown_is_the_one_from_before_the_run(self):
        status = self.status(["a"])
        status.history.add_test("a", 50.0)
        status.history.add_step("a", "exact", 9.0)
        self.run_test(status, "a", self.RUN)
        test = status.data()["tests"][1]
        self.assertEqual((test["estimate"], test["took"]), (50.0, 32.0))
        self.assertEqual((test["steps"][-1]["estimate"], test["steps"][-1]["took"]), (9.0, 20.0))

    def test_a_crash_keeps_the_traceback_and_records_no_duration(self):
        status = self.status(["a"])
        home = str(Path.home())
        self.run_test(status, "a", [(1.0, "test_a: cpu ..."), (1.0, "test_a: ok   one"),
                                    (1.0, "Traceback (most recent call last):"),
                                    (0.0, f'  File "{test_status.REPO_DIR}/tools/x.py", line 1'),
                                    (0.0, f'  File "{home}/lib/y.py", line 2')], code=1)
        test = status.data()["tests"][1]
        self.assertEqual(test["state"], "crashed")
        self.assertIn('  File "tools/x.py", line 1', test["traceback"])
        self.assertIn('  File "~/lib/y.py", line 2', test["traceback"])
        self.assertIsNone(status.history.test_seconds("a"))

    def test_a_cpu_baseline_is_kept_and_a_missing_one_added(self):
        if SCRATCH:
            Path(SCRATCH).mkdir(parents=True, exist_ok=True)
        with tempfile.TemporaryDirectory(dir=SCRATCH) as tmp:
            baselines = Path(tmp) / "baselines.json"
            baselines.write_text('{"a/a": 3.0}')
            history = test_status.History(None, baselines)
            self.assertEqual(history.add_cpu("a/a", 9.0), (3.0, 9.0))
            self.assertEqual(history.add_cpu("a/a", 2.0), (3.0, 9.0))
            history.save()
            self.assertEqual(baselines.read_text(), '{"a/a": 3.0}')  # nothing added: not rewritten
            self.assertEqual(history.add_cpu("b/b", 4.26), (None, 4.26))
            self.assertEqual(history.add_cpu("b/b", 5.0), (4.3, 5.0))
            history.save()
            self.assertEqual(json.loads(baselines.read_text()), {"a/a": 3.0, "b/b": 4.3})

    def test_a_reading_well_above_its_baseline_is_marked(self):
        self.assertTrue(test_status.above_baseline(9.0, 3.0))
        self.assertFalse(test_status.above_baseline(3.8, 3.0))  # less than 30 %
        self.assertFalse(test_status.above_baseline(1.0, 0.5))  # less than a point
        self.assertFalse(test_status.above_baseline(9.0, None))

    def test_the_smoke_test_is_one_process_with_a_test_per_plugin(self):
        status = self.status(["x", "y"], level="smoke test")
        for line in ("smoke: pedalboard before the test: (none)", "smoke: x ...",
                     "smoke: x                  ok    5.0 s  7 ok, 0 failed", "smoke: y ...",
                     "smoke: y                  FAILED    6.1 s  2 ok, 1 failed",
                     "smoke:   FAIL bypass on: diff peak dB", "smoke: FAILED: y"):
            self.now += 3.0
            status.smoke_line(line)
        x, y = status.data()["tests"][1:]
        self.assertEqual((x["state"], x["steps"][0]["ok"]), ("passed", 7))
        self.assertEqual((y["state"], y["steps"][0]["fail"], y["steps"][0]["errors"]),
                         ("failed", 1, ["bypass on: diff peak dB"]))
        self.assertIsNotNone(status.history.test_seconds("smoke:x"))

    def test_a_partial_run_estimates_its_steps_and_keeps_no_test_duration(self):
        status = self.status(["a"], level="one plugin", only=["exact"])
        self.run_test(status, "a", self.RUN)
        self.assertIsNone(status.history.test_seconds("a"))
        self.assertEqual(status.history.step_seconds("a", "exact"), 20.0)

    def test_the_page_and_its_data_are_written_and_a_broken_run_says_stopped(self):
        if SCRATCH:
            Path(SCRATCH).mkdir(parents=True, exist_ok=True)
        with tempfile.TemporaryDirectory(dir=SCRATCH) as tmp:
            with self.assertRaises(KeyboardInterrupt):
                with self.status(["a"], directory=tmp) as status:
                    status.begin_test("a")
                    raise KeyboardInterrupt
            self.assertTrue(status.page.exists())
            text = (Path(tmp) / test_status.DATA).read_text()
            data = json.loads(text[text.index("(") + 1:text.rindex(")")])
            self.assertEqual((data["state"], data["tests"][1]["state"]), ("stopped", "crashed"))


class PerfStatusTest(unittest.TestCase):
    """The status page of a performance run: perf.py plans the steps and prints where it is."""

    PLAN = {"a": [("start", 4.0), ("cycle 1", 60.0), ("cycle 2", 60.0), ("wrap up", 8.0)],
            "b": [("start", 4.0), ("cycle 1", 30.0), ("cycle 2", 30.0), ("wrap up", 8.0)]}

    def setUp(self):
        self.now = 1000.0

    def status(self):
        return test_status.Status(None, "performance run", "t", ["a", "b"], clock=lambda: self.now, baselines=None,
                                  planned=self.PLAN)

    def lines(self, status, lines):
        """lines: (seconds that pass first, output line)."""
        for seconds, line in lines:
            self.now += seconds
            status.perf_line(line + "\n")

    def left(self, status):
        return status.data()["finish"] / 1000.0 - self.now

    def test_there_is_a_finish_time_before_anything_was_measured(self):
        status = self.status()
        status.begin_test("install")
        status.end_test("install", 0)
        self.assertEqual(self.left(status), 132.0 + 72.0)
        test = status.data()["tests"][1]
        self.assertEqual((test["estimate"], test["guess"], test["planned"]), (132.0, True, True))
        self.assertEqual([s["name"] for s in test["steps"]], ["start", "cycle 1", "cycle 2", "wrap up"])

    def test_the_steps_follow_the_output_and_are_measured(self):
        status = self.status()
        status.begin_test("install")
        status.end_test("install", 0)
        self.lines(status, [(0.0, "perf: a start"), (5.0, "perf: a cycle 1 of 2"), (70.0, "perf: a cycle 2 of 2")])
        self.assertEqual(self.left(status), 68.0 + 72.0)
        self.lines(status, [(70.0, "perf: a wrap up"), (9.0, "perf: wrote plugins/a/performance.json"),
                            (0.0, "| Settings | CPU |")])
        test = status.data()["tests"][1]
        self.assertEqual(test["state"], "passed")
        self.assertEqual([(s["name"], s["state"], s["took"]) for s in test["steps"]],
                         [("start", "passed", 5.0), ("cycle 1", "passed", 70.0), ("cycle 2", "passed", 70.0),
                          ("wrap up", "passed", 9.0)])
        # a run without checks keeps its durations, under its own key
        self.assertEqual(status.history.test_seconds("perf:a"), 154.0)
        self.assertEqual(status.history.step_seconds("perf:a", "cycle 1"), 70.0)
        self.assertIsNone(status.history.typical(False))

    def test_a_plugin_without_a_start_line_is_begun_by_its_first_line(self):
        status = self.status()
        self.lines(status, [(0.0, "perf: a cycle 1 of 2"), (60.0, "perf: wrote plugins/a/performance.json"),
                            (0.0, "perf: wrote plugins/b/performance.json")])
        self.assertEqual([t["state"] for t in status.data()["tests"][1:]], ["passed", "passed"])

    def test_measured_steps_replace_the_plan(self):
        status = self.status()
        status.history.add_step("perf:b", "cycle 1", 40.0)
        self.assertEqual(status.data()["tests"][2]["estimate"], 4.0 + 40.0 + 30.0 + 8.0)

    def test_a_crash_keeps_the_traceback(self):
        status = self.status()
        self.lines(status, [(0.0, "perf: a start"), (1.0, "Traceback (most recent call last):"),
                            (0.0, "modui.DeviceError: gone")])
        status.close("done")
        test = status.data()["tests"][1]
        self.assertEqual(test["state"], "crashed")
        self.assertIn("modui.DeviceError: gone", test["traceback"])

    def test_the_plan_comes_from_the_measurement_method(self):
        plan = jp.perf_plan(["jaystwin", "siggen"], 2)
        self.assertEqual([name for name, _ in plan["jaystwin"]], ["start", "cycle 1", "cycle 2", "wrap up"])
        # jaystwin has presets and extra settings and a silent window: far longer per cycle than the source alone
        self.assertGreater(dict(plan["jaystwin"])["cycle 1"], 3 * dict(plan["siggen"])["cycle 1"])


def named_plugins(script, plugins):
    """The plugin names in string literals of a device test and of the definitions it uses from the modules beside
    it (module.name or "from module import name"), followed through those modules."""

    def tree(source):
        return ast.parse(source.read_text(encoding="utf-8"))

    def siblings(module_tree):
        imported = [alias.name for node in module_tree.body if isinstance(node, ast.Import) for alias in node.names]
        return {name for name in imported if (script.parent / f"{name}.py").exists()}

    def definitions(module_tree):
        found = {}
        for node in module_tree.body:
            if isinstance(node, (ast.FunctionDef, ast.ClassDef)):
                found[node.name] = node
            elif isinstance(node, ast.Assign):
                found.update({t.id: node for t in node.targets if isinstance(t, ast.Name)})
        return found

    names, seen = set(), set()
    waiting = [(script, tree(script))]
    while waiting:
        source, node = waiting.pop()
        module_tree = tree(source)
        modules, local = siblings(module_tree), definitions(module_tree)
        borrowed = {alias.asname or alias.name: (script.parent / f"{n.module}.py", alias.name)
                    for n in module_tree.body if isinstance(n, ast.ImportFrom) and n.module
                    and (script.parent / f"{n.module}.py").exists() for alias in n.names}
        for child in ast.walk(node):
            wanted = None
            if isinstance(child, ast.Constant) and child.value in plugins:
                names.add(child.value)
            elif isinstance(child, ast.Attribute) and isinstance(child.value, ast.Name) and child.value.id in modules:
                wanted = (script.parent / f"{child.value.id}.py", child.attr)
            elif isinstance(child, ast.Name) and child.id in local:
                wanted = (source, child.id)
            elif isinstance(child, ast.Name) and child.id in borrowed:
                wanted = borrowed[child.id]
            if wanted and wanted not in seen:
                seen.add(wanted)
                found = definitions(tree(wanted[0])).get(wanted[1])
                if found is not None:
                    waiting.append((wanted[0], found))
    return names


class LongRunCommandTest(unittest.TestCase):
    def call(self, run, installed=True, **options):
        """cmd_soak with a stand-in for tools/device_tests/soak.py: (exit code, the module, install, start)."""
        soak = mock.MagicMock()
        soak.Run.current.return_value = run
        soak.create.return_value = self.run_of(running=[None, 7], pending=[1, 2])
        with mock.patch.object(jp, "soak_module", return_value=soak), \
                mock.patch.object(jp, "install", return_value=installed) as install, \
                mock.patch.object(jp, "soak_start") as start, mock.patch("builtins.print"), \
                mock.patch.object(jp.time, "sleep"), mock.patch.object(jp.time, "monotonic", side_effect=range(100)):
            code = jp.cmd_soak(options.get("stop", False), options.get("status", False), options.get("new", False))
        return code, soak, install, start

    def run_of(self, running, pending):
        """A run as cmd_soak sees it; `running` are the process ids seen by one look after the other."""
        run = mock.MagicMock()
        run.runner.side_effect = [*running, *running[-1:] * 100]
        run.pending.return_value = pending
        folder = tempfile.TemporaryDirectory(dir=SCRATCH)
        self.addCleanup(folder.cleanup)
        run.dir = Path(folder.name)
        (run.dir / test_status.PAGE).write_text("")
        return run

    def test_an_unfinished_run_is_resumed_without_building(self):
        unfinished = self.run_of(running=[None, 7], pending=[1])
        code, soak, install, start = self.call(unfinished)
        self.assertEqual(code, 0)
        install.assert_not_called()
        soak.create.assert_not_called()
        start.assert_called_once_with(unfinished)

    def test_a_new_run_installs_every_plugin_first(self):
        for current, options in ((None, {}), (self.run_of(running=[None], pending=[]), {}),
                                 (self.run_of(running=[None], pending=[1]), {"new": True})):
            code, soak, install, start = self.call(current, **options)
            self.assertEqual(code, 0)
            install.assert_called_once_with(jp.available_plugins(), True, False)
            soak.create.assert_called_once_with(jp.available_plugins())
            start.assert_called_once()

    def test_nothing_is_started_while_a_run_is_in_progress_or_after_a_failed_install(self):
        code, _, install, start = self.call(self.run_of(running=[7], pending=[1]), new=True)
        self.assertEqual(code, 1)
        install.assert_not_called()
        start.assert_not_called()
        code, soak, _, start = self.call(None, installed=False)
        self.assertEqual(code, 1)
        soak.create.assert_not_called()
        start.assert_not_called()

    def test_a_runner_that_does_not_come_up_is_reported(self):
        code, _, _, start = self.call(self.run_of(running=[None], pending=[1]))
        self.assertEqual(code, 1)
        start.assert_called_once()

    def test_stop_and_status_go_to_the_runner_module(self):
        for option, function in (("stop", "stop"), ("status", "status")):
            _, soak, install, start = self.call(None, **{option: True})
            getattr(soak, function).assert_called_once_with()
            install.assert_not_called()
            start.assert_not_called()


if __name__ == "__main__":
    unittest.main()
