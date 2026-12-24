#!/usr/bin/env python3
"""Generate, build and deploy the jaypacks LV2 plugins.

Commands:
  generate [plugin...]             run the generator (validates the JSON, writes ports.h,
                                   the TTL files and the modgui into build-mac-release/)
  build-mac [plugin...] [--install]
                                   native release build on the Mac into
                                   build-mac-release/lv2/jaypacks-<name>.lv2; --install
                                   copies the bundles to ~/Library/Audio/Plug-Ins/LV2
                                   (e.g. for Reaper), replacing only jaypacks bundles; warns
                                   when a committed snapshot differs from the new screenshot
  snapshot [plugin...]             build on the Mac and copy the modgui screenshot to
                                   docs/plugins/images/<name>.png (committed); without names
                                   the existing snapshots are refreshed
  build-dwarf [plugin...]          cross-build in docker (moddwarf-new, GCC 9.4) into
                                   build-dwarf/, check the binaries (exports, GLIBC) and
                                   assemble the device bundles in build-dwarf/bundles/:
                                   the generated files of the Mac build plus the Dwarf .so
  deploy [plugin...] [--unload]    install the bundles of build-dwarf/bundles/ on the device
                                   through mod-ui and check them with lv2info; mod-ui refuses
                                   to replace a plugin used by the loaded pedalboard, --unload
                                   unloads that board and reloads it afterwards (a saved
                                   pedalboard only: an unsaved graph stays, test-device
                                   empties it)
  test-device <plugin> [--build] [--no-deploy] [--restore] [--steps LIST] [--mute]
                                   device integration test: empties the graph, deploys siggen,
                                   meter and the plugin (--build cross-builds them first) and
                                   runs tools/device_tests/test_<plugin>.py, which leaves its
                                   board loaded (--restore reloads the previous one)
  test-device --quick [plugin...]  smoke test (tools/device_tests/smoke.py), about 8 s per
                                   plugin: loads, is heard, finite samples, clean bypass, no
                                   xruns; without names every plugin
  test-device --all                every device test, one build and install, a table of results
                                   and times; goes on after a failure, logs in
                                   build-dwarf/scratch/all_<name>.log
                                   All three write build-dwarf/scratch/test_status.html: finish
                                   time, steps, checks, CPU against its baseline; --open opens
                                   it in the browser
  soak [--stop | --status | --new] [--open]
                                   the long device run (tools/device_tests/soak.py): CPU of every plugin and
                                   xruns by their cause, about 6 h. Starts it, or resumes the unfinished one, as a
                                   process of its own under caffeinate; --stop interrupts it, --status shows how
                                   far it is, --new drops an unfinished run and starts over. A new run builds and
                                   installs every plugin first
  push-script <plugin> <name> <file>
                                   copy a Lua script to the device, into the scripts folder of the
                                   plugin (/data/jaypacks/scripts/<plugin>/<name>.lua); a plugin
                                   with scripts reloads it within a second; name: letters, digits,
                                   - and _ (for morphexsynth and midiscript user-1 to user-8)
  script-log <plugin> <name>       print <name>.log that the plugin wrote next to the script
                                   (state, error with line, the script's own Log lines)
  perf [plugin...] [--build] [--no-deploy] [--cycles N] [--restore] [--open]
                                   measure CPU and memory on the device (deploys siggen and
                                   the plugins first) and write plugins/<name>/performance.json
                                   and the tables in README.md and docs/plugins/<name>.md;
                                   writes the status page too (finish time, cycles done),
                                   --open opens it

Without plugin names every plugin in plugins/ is used. The Mac build creates or updates the
venv .venv first (dev-scripts/dev-venv.sh), which the modgui images need. Logs go to
build-mac-release/scratch/ and build-dwarf/scratch/.

Environment: JP_DWARF_IMAGE (docker image, default dwarf-new), DWARF_HOST (device, default
192.168.51.1).
"""

import argparse
import contextlib
import filecmp
import os
import re
import shutil
import signal
import subprocess
import sys
import time
import webbrowser
from pathlib import Path

REPO_DIR = Path(__file__).resolve().parent.parent
sys.path.insert(0, str(REPO_DIR / "tools"))
sys.path.insert(0, str(REPO_DIR / "tests" / "host"))
import modgui_check  # noqa: E402
import modui  # noqa: E402
import test_status  # noqa: E402

BUILD_MAC = REPO_DIR / "build-mac-release"
BUILD_DWARF = REPO_DIR / "build-dwarf"
DEVICE_TESTS = REPO_DIR / "tools" / "device_tests"
DWARF_BUNDLES = BUILD_DWARF / "bundles"
SNAPSHOT_DIR = REPO_DIR / "docs" / "plugins" / "images"
MAC_LV2_DIR = Path.home() / "Library" / "Audio" / "Plug-Ins" / "LV2"
URI_BASE = "https://github.com/scjurgen/jaypacks-dwarf-dsp/plugins/"
IMAGE = os.environ.get("JP_DWARF_IMAGE", "dwarf-new")
CONTAINER_REPO = "/home/modbuilder/jaypacks"
TOOLCHAIN_DIR = "/home/modbuilder/mod-plugin-builder"
READELF = "aarch64-modaudio-linux-gnu-readelf"
# newest symbol versions the device provides: glibc 2.27, libstdc++ of GCC 10 (6.0.28)
VERSION_LIMITS = {"GLIBC": (2, 27), "GLIBCXX": (3, 4, 28), "CXXABI": (1, 3, 12)}
EM_AARCH64 = 183


def available_plugins():
    return sorted(p.parent.name for p in REPO_DIR.glob("plugins/*/*.json") if p.stem == p.parent.name)


def select_plugins(requested):
    known = available_plugins()
    unknown = [name for name in requested if name not in known]
    if unknown:
        raise SystemExit(f"unknown plugins {unknown}; available: {known}")
    return requested or known


def run_logged(command, log):
    """Run a command with its output in the file `log`; return True on success."""
    log.parent.mkdir(parents=True, exist_ok=True)
    with open(log, "w") as out:
        result = subprocess.run(command, cwd=REPO_DIR, stdout=out, stderr=subprocess.STDOUT)
    return result.returncode == 0


def own_warnings(log, source_dir=REPO_DIR):
    """Compiler warnings in our own files (not third_party/), with paths under source_dir."""
    pattern = re.compile(r"^" + re.escape(str(source_dir)) + r"/(?!third_party/)[^:]+:\d+:\d+: warning: .*$", re.M)
    return sorted(set(pattern.findall(log.read_text(errors="replace"))))


def build_count(name):
    """Commits that touched the sources of a plugin (its folder without performance.json, dsp/, lv2/, generator/),
    plus 1 while those have uncommitted changes. It is added to micro in the TTL, so that the version mod-ui shows
    follows the source."""
    paths = [f"plugins/{name}", f":(exclude)plugins/{name}/performance.json", "dsp", "lv2", "generator"]
    commits = subprocess.run(["git", "rev-list", "--count", "HEAD", "--", *paths], cwd=REPO_DIR,
                             capture_output=True, text=True)
    changed = subprocess.run(["git", "status", "--porcelain", "--", *paths], cwd=REPO_DIR,
                             capture_output=True, text=True)
    if commits.returncode != 0 or changed.returncode != 0:
        return 0
    return int(commits.stdout.strip()) + (1 if changed.stdout.strip() else 0)


def write_build_counts(build_dir):
    """build_dir/gen/<name>/build-count.txt for every plugin, rewritten only when the number changes (jpgen runs again
    when the file changes)."""
    for name in available_plugins():
        target = build_dir / "gen" / name / "build-count.txt"
        text = f"{build_count(name)}\n"
        if not target.exists() or target.read_text() != text:
            target.parent.mkdir(parents=True, exist_ok=True)
            target.write_text(text)


def configure_mac():
    log = BUILD_MAC / "scratch" / "venv.log"
    if not run_logged(["bash", str(REPO_DIR / "dev-scripts" / "dev-venv.sh")], log):
        print(f"creating the venv failed, see {log}")
        return False
    write_build_counts(BUILD_MAC)
    if (BUILD_MAC / "CMakeCache.txt").exists():
        return True
    log = BUILD_MAC / "scratch" / "configure.log"
    if not run_logged(["cmake", "--preset", "mac-release", "-DJP_BUILD_TESTS=OFF"], log):
        print(f"configure failed, see {log}")
        return False
    return True


def build_mac(targets, log_name):
    log = BUILD_MAC / "scratch" / log_name
    ok = run_logged(["cmake", "--build", str(BUILD_MAC), "--target", *targets], log)
    for warning in own_warnings(log):
        print(warning)
    if not ok:
        print(log.read_text(errors="replace")[-4000:])
        print(f"build failed, see {log}")
    return ok


def cmd_generate(plugins):
    if not configure_mac():
        return 1
    return 0 if build_mac([f"jaypacks-{name}-gen" for name in plugins], "generate.log") else 1


def is_jaypacks_bundle(path):
    manifest = path / "manifest.ttl"
    return manifest.exists() and URI_BASE in manifest.read_text(errors="replace")


def cmd_build_mac(plugins, install):
    if not configure_mac():
        return 1
    if not build_mac([f"jaypacks-{name}" for name in plugins], "build.log"):
        return 1
    status = 0
    for name in plugins:
        bundle = BUILD_MAC / "lv2" / f"jaypacks-{name}.lv2"
        print(f"built {bundle}")
        snapshot = SNAPSHOT_DIR / f"{name}.png"
        if snapshot.exists() and not filecmp.cmp(snapshot, screenshot_of(name), shallow=False):
            print(f"warning: {snapshot.relative_to(REPO_DIR)} is out of date, run tools/jp.py snapshot {name}")
        if not install:
            continue
        target = MAC_LV2_DIR / bundle.name
        if target.exists() and not is_jaypacks_bundle(target):
            print(f"not replacing {target}: it is not a jaypacks bundle")
            status = 1
            continue
        if target.exists():
            shutil.rmtree(target)
        MAC_LV2_DIR.mkdir(parents=True, exist_ok=True)
        shutil.copytree(bundle, target)
        print(f"installed {target}")
    return status


def screenshot_of(name):
    return BUILD_MAC / "lv2" / f"jaypacks-{name}.lv2" / "modgui" / "screenshot.png"


def cmd_snapshot(plugins):
    """Copy the generated modgui screenshots into docs/plugins/images/ (the only generated
    files that are committed: the plugin pages show them)."""
    if cmd_build_mac(plugins, install=False) != 0:
        return 1
    SNAPSHOT_DIR.mkdir(parents=True, exist_ok=True)
    for name in plugins:
        target = SNAPSHOT_DIR / f"{name}.png"
        if target.exists() and filecmp.cmp(target, screenshot_of(name), shallow=False):
            print(f"{target.relative_to(REPO_DIR)} is up to date")
            continue
        shutil.copyfile(screenshot_of(name), target)
        print(f"wrote {target.relative_to(REPO_DIR)}")
    return 0


def docker_build(plugins):
    """Configure and build the plugin targets in the container; write readelf reports."""
    write_build_counts(BUILD_DWARF)
    build = f"{CONTAINER_REPO}/build-dwarf"
    targets = " ".join(f"jaypacks-{name}" for name in plugins)
    reports = "\n".join(
        f"{READELF} --dyn-syms -V -W {build}/lv2/jaypacks-{name}.lv2/jaypacks-{name}.so "
        f"> {build}/scratch/jaypacks-{name}.readelf.txt 2>&1" for name in plugins)
    script = f"""
set -e
source local.env moddwarf-new >/dev/null 2>&1
mkdir -p {build}/scratch
cmake -S {CONTAINER_REPO} -B {build} -G Ninja -DCMAKE_BUILD_TYPE=Release -DJP_BUILD_TESTS=OFF \\
    -DJP_GRAPHICS=OFF > {build}/scratch/configure.log 2>&1 || {{ echo CONFIGURE_FAILED; exit 1; }}
cmake --build {build} --target {targets} > {build}/scratch/build.log 2>&1 || {{ echo BUILD_FAILED; exit 1; }}
{reports}
"""
    result = subprocess.run(["docker", "run", "--rm", "-v", f"{REPO_DIR}:{CONTAINER_REPO}", "-w", TOOLCHAIN_DIR,
                             IMAGE, "bash", "-lc", script], capture_output=True, text=True)
    scratch = BUILD_DWARF / "scratch"
    if (scratch / "build.log").exists():
        for warning in own_warnings(scratch / "build.log", CONTAINER_REPO):
            print(warning)
    if result.returncode != 0:
        print(result.stdout[-2000:], result.stderr[-2000:])
        for log in ("configure.log", "build.log"):
            if (scratch / log).exists():
                print(f"--- {log}\n" + (scratch / log).read_text(errors="replace")[-4000:])
        return False
    return True


def version_tuple(text):
    return tuple(int(part) for part in text.split("."))


def binary_problems(readelf_report):
    """Problems found in `readelf --dyn-syms -V -W` output: exported symbols other than
    lv2_descriptor, symbol versions newer than the device has."""
    problems = []
    exported = set()
    for line in readelf_report.splitlines():
        fields = line.split()
        # Num: Value Size Type Bind Vis Ndx Name
        if len(fields) >= 8 and fields[0].endswith(":") and fields[4] in ("GLOBAL", "WEAK") \
                and fields[6] != "UND" and fields[3] in ("FUNC", "OBJECT"):
            exported.add(fields[7].split("@")[0])
    # _init and _fini are the entry points of the .init and .fini sections in every shared object
    exported -= {"_init", "_fini"}
    if exported != {"lv2_descriptor"}:
        problems.append(f"exports {sorted(exported)}, expected only lv2_descriptor")
    for library, version in set(re.findall(r"Name: (GLIBC|GLIBCXX|CXXABI)_([0-9.]+)", readelf_report)):
        if version_tuple(version) > VERSION_LIMITS[library]:
            limit = ".".join(map(str, VERSION_LIMITS[library]))
            problems.append(f"needs {library}_{version}, the device has {library}_{limit}")
    return problems


def assemble(name):
    """Device bundle: generated files of the Mac build plus the Dwarf binary. Returns problems."""
    problems = []
    mac_bundle = BUILD_MAC / "lv2" / f"jaypacks-{name}.lv2"
    dwarf_bundle = BUILD_DWARF / "lv2" / f"jaypacks-{name}.lv2"
    # the binary was compiled against the container's ports.h; the TTL shipped is the Mac's
    pairs = [(BUILD_MAC / "gen" / name / "ports.h", BUILD_DWARF / "gen" / name / "ports.h")]
    pairs += [(mac_bundle / f.name, f) for f in sorted(dwarf_bundle.glob("*.ttl")) if f.name != "manifest.ttl"]
    for mac_file, dwarf_file in pairs:
        if not mac_file.exists() or not filecmp.cmp(mac_file, dwarf_file, shallow=False):
            problems.append(f"{dwarf_file.name} of the Dwarf build differs from the Mac build")
    target = DWARF_BUNDLES / mac_bundle.name
    if target.exists():
        shutil.rmtree(target)
    shutil.copytree(mac_bundle, target, ignore=shutil.ignore_patterns("*.so", ".DS_Store", "._*"))
    shutil.copy2(dwarf_bundle / f"jaypacks-{name}.so", target / f"jaypacks-{name}.so")
    if (target / "modgui.ttl").exists():
        problems += [f"modgui: {problem}" for problem in modgui_check.check_bundle(target)]
    else:
        problems.append("no modgui (Mac build without JP_GRAPHICS?)")
    return problems


def cmd_build_dwarf(plugins):
    # a plugin with scripts also needs them (and the documents about its script API) in the Mac bundle that the device
    # bundle is assembled from
    targets = [f"jaypacks-{name}-gen" for name in plugins] + [
        f"jaypacks-{name}-scripts" for name in plugins if (REPO_DIR / "plugins" / name / "scripts").is_dir()]
    if not configure_mac() or not build_mac(targets, "generate.log"):
        return 1
    if not docker_build(plugins):
        return 1
    status = 0
    for name in plugins:
        report = BUILD_DWARF / "scratch" / f"jaypacks-{name}.readelf.txt"
        problems = binary_problems(report.read_text(errors="replace")) + assemble(name)
        for problem in problems:
            print(f"jaypacks-{name}: {problem}")
        if problems:
            status = 1
        else:
            print(f"built {DWARF_BUNDLES / f'jaypacks-{name}.lv2'} (exports lv2_descriptor only, "
                  f"symbol versions within the device's, modgui ok)")
    return status


def is_aarch64_elf(path):
    with open(path, "rb") as handle:
        head = handle.read(20)
    return head[:4] == b"\x7fELF" and int.from_bytes(head[18:20], "little") == EM_AARCH64


def deploy(name):
    bundle = DWARF_BUNDLES / f"jaypacks-{name}.lv2"
    binary = bundle / f"jaypacks-{name}.so"
    if not binary.exists() or not is_aarch64_elf(binary):
        print(f"jaypacks-{name}: no aarch64 binary in {bundle}, run: tools/jp.py build-dwarf {name}")
        return False
    uri = URI_BASE + name
    answer = modui.sdk_install(modui.tar_gz(bundle))
    info = modui.lv2info_name(uri)
    ok = bool(answer.get("ok")) and uri in answer.get("installed", []) and info.startswith("Name:")
    favorite = ""
    if ok:
        # the author finds uploaded plugins among the favourites in mod-ui
        favorite = ", favourite: " + ("added" if modui.add_favorite(uri) else "already")
    print(f"jaypacks-{name}: {'ok' if ok else 'FAILED'}, sdk/install {answer}, lv2info: {info or 'not found'}{favorite}")
    return ok


def cmd_deploy(plugins, unload):
    if not unload:
        return 0 if all([deploy(name) for name in plugins]) else 1
    with modui.preserved_pedalboard() as board:
        print(f"unloaded {board or '(no pedalboard)'} for the install")
        results = [deploy(name) for name in plugins]
    return 0 if all(results) else 1


# plugins a device test needs beside siggen, meter and the plugin under test
TEST_HELPERS = {"rotorhorn": ["rotormotor"], "rotordrum": ["rotormotor"], "jaysvca": ["lab"],
                "jayswah": ["lab"], "siggen": ["probe"], "midiscript": ["probe", "morphexsynth"],
                "jaystwincab": ["jaystwinpreamp", "jaysspringtank"]}


def device_test_names():
    """Every device test, the check of the measuring chain first: the <name> of tools/device_tests/test_<name>.py."""
    names = sorted(script.stem[len("test_"):] for script in DEVICE_TESTS.glob("test_*.py"))
    return sorted(names, key=lambda name: name != "plugins_check")


def test_needs(name):
    """The plugins that the device test `name` needs on the device."""
    own = [*TEST_HELPERS.get(name, []), name] if name in available_plugins() else []
    return ["siggen", "meter", *own]


def accepts_mute(script):
    text = script.read_text(encoding="ascii")
    return '"--mute"' in text or "twinsplit.main(" in text


def install(plugins, build, no_deploy):
    """Cross-build (with build) and install (unless no_deploy) the plugins; True on success."""
    if build and cmd_build_dwarf(plugins) != 0:
        return False
    if no_deploy:
        return True
    modui.reset()  # mod-ui refuses to replace plugins that the loaded graph uses
    return all([deploy(name) for name in plugins])


def interrupted(signum, frame):
    raise KeyboardInterrupt


@contextlib.contextmanager
def status_page(level, title, names, show, only=None, planned=None):
    """The status page of a device run (tools/test_status.py); with show it is opened in the browser. A killed run
    writes STOPPED to it like Ctrl-C does."""
    previous = signal.signal(signal.SIGTERM, interrupted)
    try:
        with test_status.Status(BUILD_DWARF / "scratch", level, title, names, only=only, planned=planned) as status:
            print(f"status page: {status.page}", flush=True)
            if show:
                webbrowser.open(status.page.as_uri())
            yield status
    finally:
        signal.signal(signal.SIGTERM, previous)


def install_shown(status, plugins, build, no_deploy):
    status.begin_test("install")
    installed = install(plugins, build, no_deploy)
    status.end_test("install", 0 if installed else 1)
    return installed


def run_test(status, name, command, log):
    """One device test as a process of its own, followed on the status page; returns the exit code."""
    status.begin_test(name)
    code = run_shown(command, log, lambda line: status.line(name, line))
    status.end_test(name, code)
    return code


def cmd_test_device(plugin, build, no_deploy, restore, steps=None, mute=False, show=False):
    script = DEVICE_TESTS / f"test_{plugin}.py"
    if not script.exists():
        print(f"no device test for {plugin}: {script} is missing")
        return 1
    command = [sys.executable, str(script)] + (["--restore"] if restore else [])
    command += ["--steps", steps] if steps is not None else []
    command += ["--mute"] if mute else []
    only = None if steps is None else [step.strip() for step in steps.split(",")]
    with status_page("one plugin", f"One plugin: {plugin}", [plugin], show, only) as status:
        if not install_shown(status, test_needs(plugin), build, no_deploy):
            return 1
        return run_test(status, plugin, command, BUILD_DWARF / "scratch" / f"one_{plugin}.log")


def cmd_test_quick(plugins, build, no_deploy, restore, mute, show=False):
    command = [sys.executable, str(DEVICE_TESTS / "smoke.py"), *plugins]
    command += (["--restore"] if restore else []) + (["--mute"] if mute else [])
    with status_page("smoke test", f"Smoke test: {len(plugins)} plugins", plugins, show) as status:
        if not install_shown(status, sorted({"siggen", "meter", *plugins}), build, no_deploy):
            return 1
        return run_shown(command, BUILD_DWARF / "scratch" / "quick.log", status.smoke_line)


def run_shown(command, log, on_line=None):
    """Run a command, its output on the terminal, in the file `log` and line by line to on_line; returns the exit
    code."""
    log.parent.mkdir(parents=True, exist_ok=True)
    with open(log, "w") as out, subprocess.Popen(command, stdout=subprocess.PIPE, stderr=subprocess.STDOUT, text=True,
                                                 env=dict(os.environ, PYTHONUNBUFFERED="1")) as process:
        for line in process.stdout:
            print(line, end="", flush=True)
            out.write(line)
            if on_line:
                on_line(line)
    return process.returncode


def summary_lines(results):
    """results: (test name, passed, seconds) in the order of the run."""
    lines = [f"{name:18s} {'ok' if passed else 'FAILED':6s} {seconds:6.0f} s" for name, passed, seconds in results]
    failed = [name for name, passed, _ in results if not passed]
    total = sum(seconds for _, _, seconds in results)
    verdict = "FAILED: " + ", ".join(failed) if failed else "all passed"
    lines.append(f"{len(results)} device tests in {total / 60:.0f} min, {verdict}")
    return lines


def cmd_test_all(build, no_deploy, restore, mute, show=False):
    names = device_test_names()
    results = []
    with status_page("full run", "Full run: every device test", names, show) as status:
        if not install_shown(status, sorted({plugin for name in names for plugin in test_needs(name)}), build,
                             no_deploy):
            return 1
        for number, name in enumerate(names, start=1):
            script = DEVICE_TESTS / f"test_{name}.py"
            command = [sys.executable, str(script)] + (["--restore"] if restore else [])
            command += ["--mute"] if mute and accepts_mute(script) else []
            print(f"=== {number} of {len(names)}: {name}", flush=True)
            start = time.monotonic()
            code = run_test(status, name, command, BUILD_DWARF / "scratch" / f"all_{name}.log")
            results.append((name, code == 0, time.monotonic() - start))
    print("\n".join(summary_lines(results)))
    return 0 if all(passed for _, passed, _ in results) else 1


def test_usage_problem(plugins, quick, every, steps):
    """Why these arguments of test-device do not fit together, None if they do."""
    if quick and every:
        return "--quick and --all exclude each other"
    if (quick or every) and steps is not None:
        return "--steps belongs to the test of one plugin"
    if every and plugins:
        return "--all takes no plugin names"
    if not quick and not every and len(plugins) != 1:
        return "name one plugin, or use --quick or --all"
    return None


SCRIPT_ROOT = "/data/jaypacks/scripts"
SCRIPT_NAME_RE = re.compile(r"^[A-Za-z0-9_-]{1,47}$")


def script_remote_path(plugin, name, suffix=".lua"):
    """Where a script (or its log) of a plugin lives on the device; plugin and name are checked, they end up in a
    shell command."""
    if not re.fullmatch(r"[a-z][a-z0-9]*", plugin) or not SCRIPT_NAME_RE.match(name):
        raise ValueError(f"not a plugin or script name: {plugin!r}, {name!r} (letters, digits, - and _)")
    return f"{SCRIPT_ROOT}/{plugin}/{name}{suffix}"


def cmd_push_script(plugin, name, file):
    path = Path(file)
    data = path.read_bytes()
    if any(byte > 126 or (byte < 32 and byte not in (9, 10, 13)) for byte in data):
        print(f"{file}: only plain ASCII text is accepted (no tabs other than 9, no control or non-ASCII characters)")
        return 1
    target = script_remote_path(plugin, name)
    modui.ssh(f"mkdir -p {SCRIPT_ROOT}/{plugin}")
    result = subprocess.run(["scp", "-O", *modui.SSH_OPTS, str(path), f"root@{modui.HOST}:{target}"],
                            capture_output=True, text=True)
    if result.returncode != 0:
        print(result.stderr)
        return 1
    print(f"{file} -> {modui.HOST}:{target} ({len(data)} bytes); the plugin reloads it within about a second, "
          f"read the result with: tools/jp.py script-log {plugin} {name}")
    return 0


def cmd_script_log(plugin, name):
    text = modui.ssh(f"cat {script_remote_path(plugin, name, '.log')} 2>&1; true")
    print(text if text.strip() else "(no log yet: the plugin writes it when it loads the script)")
    return 0


def perf_plan(plugins, cycles):
    """{plugin: [(step, seconds)]} of a performance run, from tools/device_tests/perf.py."""
    sys.path.insert(0, str(DEVICE_TESTS))
    import perf
    return {name: perf.planned_steps(name, cycles) for name in plugins}


def soak_module():
    sys.path.insert(0, str(DEVICE_TESTS))
    import soak
    return soak


def soak_start(run):
    """The runner as a process of its own: it goes on when this one ends, and the Mac does not sleep meanwhile."""
    with open(run.dir / "soak.log", "a") as log:
        subprocess.Popen(["caffeinate", "-i", sys.executable, str(DEVICE_TESTS / "soak.py"), "run"], stdout=log,
                         stderr=subprocess.STDOUT, stdin=subprocess.DEVNULL, start_new_session=True,
                         env=dict(os.environ, PYTHONUNBUFFERED="1"))


def cmd_soak(stop, status, new, show=False):
    soak = soak_module()
    if stop:
        return soak.stop()
    if status:
        return soak.status()
    run = soak.Run.current()
    if run and run.runner():
        print("a long run is in progress (tools/jp.py soak --status, --stop)")
        return 1
    if new or run is None or not run.pending():
        plugins = available_plugins()
        if not install(plugins, True, False):
            return 1
        run = soak.create(plugins)
    soak_start(run)
    deadline = time.monotonic() + 20.0
    while (not run.runner() or not (run.dir / test_status.PAGE).exists()) and time.monotonic() < deadline:
        time.sleep(0.5)
    if not run.runner():
        print(f"the long run did not start, see {run.dir / 'soak.log'}")
        return 1
    print(f"long run of {run.started} started, {len(run.pending())} units left")
    print(f"log: {run.dir / 'soak.log'}")
    print(f"status page: {run.dir / test_status.PAGE}")
    if show:
        webbrowser.open((run.dir / test_status.PAGE).as_uri())
    return 0


def cmd_perf(plugins, build, no_deploy, cycles, restore, show=False):
    needed = sorted(set(plugins) | {"siggen"})
    if build and cmd_build_dwarf(needed) != 0:
        return 1
    command = [sys.executable, str(DEVICE_TESTS / "perf.py"), *plugins,
               "--cycles", str(cycles)] + (["--restore"] if restore else [])
    title = f"Performance: {', '.join(plugins) if len(plugins) <= 4 else f'{len(plugins)} plugins'}"
    with status_page("performance run", title, plugins, show, planned=perf_plan(plugins, cycles)) as status:
        if not install_shown(status, needed, False, no_deploy):
            return 1
        return run_shown(command, BUILD_DWARF / "scratch" / "perf.log", status.perf_line)


def main():
    parser = argparse.ArgumentParser(description=__doc__.split("\n\n")[0], epilog=__doc__,
                                     formatter_class=argparse.RawDescriptionHelpFormatter)
    sub = parser.add_subparsers(dest="command", required=True)
    sub.add_parser("generate", help="run the generator").add_argument("plugins", nargs="*")
    mac = sub.add_parser("build-mac", help="native build on the Mac")
    mac.add_argument("plugins", nargs="*")
    mac.add_argument("--install", action="store_true", help=f"copy the bundles to {MAC_LV2_DIR}")
    sub.add_parser("snapshot", help="copy modgui screenshots to docs/plugins/images/").add_argument("plugins", nargs="*")
    sub.add_parser("build-dwarf", help="cross-build in docker").add_argument("plugins", nargs="*")
    dep = sub.add_parser("deploy", help=f"install on the device ({modui.HOST})")
    dep.add_argument("plugins", nargs="*")
    dep.add_argument("--unload", action="store_true", help="unload the loaded pedalboard during the install")
    test = sub.add_parser("test-device", help="device tests: one plugin, --quick smoke test, or --all")
    test.add_argument("plugin", nargs="*")
    test.add_argument("--quick", action="store_true", help="smoke test; without names every plugin")
    test.add_argument("--all", action="store_true", help="every device test")
    test.add_argument("--build", action="store_true", help="cross-build the plugins of the test first")
    test.add_argument("--no-deploy", action="store_true", help="use what is installed on the device")
    test.add_argument("--restore", action="store_true", help="reload the previous pedalboard afterwards")
    test.add_argument("--steps", help="run only these steps of the test, comma separated (where the test has steps)")
    test.add_argument("--mute", action="store_true", help="keep the plugin under test off the outputs")
    test.add_argument("--open", action="store_true", help="open the status page of the run in the browser")
    perf = sub.add_parser("perf", help="measure CPU and memory on the device")
    perf.add_argument("plugins", nargs="*")
    perf.add_argument("--build", action="store_true", help="cross-build siggen and the plugins first")
    perf.add_argument("--no-deploy", action="store_true", help="use what is installed on the device")
    perf.add_argument("--cycles", type=int, default=3, help="cycles with and without the plugin")
    perf.add_argument("--restore", action="store_true", help="reload the previous pedalboard afterwards")
    perf.add_argument("--open", action="store_true", help="open the status page of the run in the browser")
    long_run = sub.add_parser("soak", help="the long device run: CPU and xruns, stoppable and resumable")
    what = long_run.add_mutually_exclusive_group()
    what.add_argument("--stop", action="store_true", help="interrupt the run")
    what.add_argument("--status", action="store_true", help="units done and left, xruns, finish time")
    what.add_argument("--new", action="store_true", help="drop an unfinished run and start over")
    long_run.add_argument("--open", action="store_true", help="open the status page of the run in the browser")
    push = sub.add_parser("push-script", help="copy a Lua script to the plugin's scripts folder on the device")
    push.add_argument("plugin")
    push.add_argument("name")
    push.add_argument("file")
    slog = sub.add_parser("script-log", help="print the log the plugin wrote next to a script")
    slog.add_argument("plugin")
    slog.add_argument("name")
    args = parser.parse_args()
    if args.command == "push-script":
        return cmd_push_script(args.plugin, args.name, args.file)
    if args.command == "script-log":
        return cmd_script_log(args.plugin, args.name)
    if args.command == "soak":
        return cmd_soak(args.stop, args.status, args.new, args.open)
    if args.command == "perf":
        return cmd_perf(select_plugins(args.plugins), args.build, args.no_deploy, args.cycles, args.restore,
                        args.open)
    if args.command == "test-device":
        problem = test_usage_problem(args.plugin, args.quick, args.all, args.steps)
        if problem:
            parser.error(problem)
        if args.all:
            return cmd_test_all(args.build, args.no_deploy, args.restore, args.mute, args.open)
        if args.quick:
            return cmd_test_quick(select_plugins(args.plugin), args.build, args.no_deploy, args.restore, args.mute,
                                  args.open)
        return cmd_test_device(select_plugins(args.plugin)[0], args.build, args.no_deploy, args.restore, args.steps,
                               args.mute, args.open)
    if args.command == "snapshot":
        existing = sorted(p.stem for p in SNAPSHOT_DIR.glob("*.png"))
        if not args.plugins and not existing:
            raise SystemExit("no snapshots yet: name the plugins")
        return cmd_snapshot(select_plugins(args.plugins or existing))
    plugins = select_plugins(args.plugins)
    if args.command == "generate":
        return cmd_generate(plugins)
    if args.command == "build-mac":
        return cmd_build_mac(plugins, args.install)
    if args.command == "build-dwarf":
        return cmd_build_dwarf(plugins)
    return cmd_deploy(plugins, args.unload)


if __name__ == "__main__":
    sys.exit(main())
