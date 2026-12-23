"""Unit tests for the checks of jp.py (run by ctest as tools.unittest, or with
python3 -m unittest discover -s tools)."""

import ast
import os
import sys
import tempfile
import unittest
from pathlib import Path
from unittest import mock

sys.path.insert(0, str(Path(__file__).resolve().parent))
import jp  # noqa: E402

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


if __name__ == "__main__":
    unittest.main()
