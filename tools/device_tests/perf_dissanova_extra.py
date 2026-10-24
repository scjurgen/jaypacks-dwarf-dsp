#!/usr/bin/env python3
"""CPU of dissanova on the MOD Dwarf beyond tools/jp.py perf: two instances in parallel, and the four carrier families.

Statistics only (the author's rule: no ceilings, no optimising unless asked): the figures are printed, nothing is judged.
Method as in perf.py: the graph holds siggen with white noise at -12 dBFS connected to every instance of dissanova; the
CPU is the mean of mod-ui's "stats" messages over a window with the instances minus the mean over a window without them,
in percentage points, median over the cycles. The families are held by a user script (user-1) that sets the family, the
shape at 100 % and a carrier of 220 Hz, so that every instance runs the same carrier; the instances are removed after
each scenario. The user script that was there is restored.

Needs siggen and dissanova installed (tools/jp.py perf dissanova deploys them).

Usage:
  perf_dissanova_extra.py [--cycles N] [--window SECONDS] [--restore]
"""

import argparse
import statistics
import subprocess
import sys
import time

import devicetest
from devicetest import URI_BASE, WHITE_NOISE, modui

PREFIX = "perf_dissanova_extra"
SETTLE = 1.5
TEST_SCRIPT = "/data/jaypacks/scripts/dissanova/user-1.lua"
SCRIPT_USER = 9
FAMILIES = [(0, "Odd"), (1, "Full"), (2, "Pulse"), (3, "Noise")]
FOLLOW = 3  # the factory script Pentatonic Follow: it runs the YIN pitch detector


def write_remote(path, text):
    folder = path.rsplit("/", 1)[0]
    subprocess.run(["ssh", *modui.SSH_OPTS, f"root@{modui.HOST}", f"mkdir -p {folder} && cat > {path}"], input=text,
                   text=True, check=True, timeout=30)


def family_script(family):
    return (f"function OnStart()\n    SetFamily({family})\n    SetShape(100, {{ glide = 0 }})\n"
            f"    SetFrequency(220, {{ glide = 0 }})\nend\n")


def mean_cpu(graph, window):
    graph.reader.poll(SETTLE)
    start = time.monotonic()
    graph.reader.poll(window)
    cpu, xruns = devicetest.stats_from_log(graph.reader.log, since=start)
    return sum(cpu) / len(cpu), (xruns[-1] - xruns[0] if xruns else 0)


def scenario(graph, instances, script_port, cycles, window):
    """Median and range of the CPU added by `instances` instances (percentage points); script_port is the value of the
    Script port of every instance (None: the default)."""
    points = []
    xruns = 0
    for _ in range(cycles):
        without, _ = mean_cpu(graph, window)
        names = []
        for k in range(instances):
            name = "dissanova" if k == 0 else f"dissanova{k + 1}"
            modui.add_plugin(name, URI_BASE + "dissanova", x=350, y=100 + 120 * k)
            modui.connect("source/out", f"{name}/in")
            if script_port is not None:
                graph.set(name, {"script": script_port})
            names.append(name)
        with_instances, window_xruns = mean_cpu(graph, window)
        xruns += window_xruns
        points.append(with_instances - without)
        for name in names:
            modui.remove_plugin(name)
    return statistics.median(points), min(points), max(points), xruns


def main(argv=None):
    parser = argparse.ArgumentParser(description=__doc__.split("\n\n")[0])
    parser.add_argument("--cycles", type=int, default=3)
    parser.add_argument("--window", type=float, default=6.0)
    parser.add_argument("--restore", action="store_true")
    args = parser.parse_args(argv)
    if devicetest.missing_plugins(["siggen", "dissanova"]):
        print(f"{PREFIX}: siggen and dissanova must be installed (tools/jp.py perf dissanova)")
        return 1
    saved = modui.ssh(f"cat {TEST_SCRIPT} 2>/dev/null; true")
    rows = []
    with modui.preserved_pedalboard(args.restore):
        modui.reset()
        modui.add_plugin("source", URI_BASE + "siggen", x=50, y=200)
        graph = devicetest.Graph()
        try:
            graph.set("source", {"waveform": WHITE_NOISE, "level": -12, "on": 1})
            rows.append(("1 instance, defaults (Classic)",) + scenario(graph, 1, None, args.cycles, args.window))
            rows.append(("2 instances, defaults (Classic)",) + scenario(graph, 2, None, args.cycles, args.window))
            # the pitch detector runs only while the script listens: two instances run two detectors; the source is noise
            rows.append(("1 instance, Pentatonic Follow (pitch detector)",) + scenario(graph, 1, FOLLOW, args.cycles, args.window))
            rows.append(("2 instances, Pentatonic Follow (two pitch detectors)",) + scenario(graph, 2, FOLLOW, args.cycles, args.window))
            for family, label in FAMILIES:
                write_remote(TEST_SCRIPT, family_script(family))
                graph.reader.poll(1.5)
                rows.append((f"1 instance, {label} family, shape 100 %, 220 Hz",) +
                            scenario(graph, 1, SCRIPT_USER, args.cycles, args.window))
        finally:
            if saved:
                write_remote(TEST_SCRIPT, saved)
            else:
                modui.ssh(f"rm -f {TEST_SCRIPT}; true")
            graph.close()
    print(f"| Settings | CPU (points of mod-ui's DSP load) | Range over the cycles | Xruns in the windows |")
    print("|---|---|---|---|")
    for label, median, low, high, xruns in rows:
        print(f"| {label} | {median:.1f} | {low:.1f} to {high:.1f} | {xruns} |")
    return 0


if __name__ == "__main__":
    sys.exit(main())
