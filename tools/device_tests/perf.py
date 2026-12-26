#!/usr/bin/env python3
"""Performance of jaypacks plugins on the MOD Dwarf: CPU and memory, written to
plugins/<name>/performance.json, and the tables in README.md and docs/plugins/<name>.md
rewritten from them (tools/performance.py). Run by tools/jp.py perf, which deploys first.

The device's hardware and firmware are the same on every Dwarf, so one measurement holds for
all of them until the plugin's DSP changes.

Method, per plugin, repeated for a number of cycles:
  - the graph holds only the source: siggen with white noise at -12 dBFS, connected to every
    audio input of the plugin (siggen itself is measured on an empty graph);
  - CPU without the plugin: mean of mod-ui's "stats" messages (jackd's DSP load in percent,
    about one per second) over one window;
  - the plugin is added and connected (a plugin with a MIDI input also to mod-ui's MIDI input);
  - CPU with the plugin, one window per setting: the defaults, then every preset that differs
    from them, then the plugin's entries in EXTRA_SETTINGS (settings that change the cost but
    no preset uses, such as a quality setting); for a plugin with scenarios in MIDI_SCENARIOS (an instrument or a MIDI processor)
    the defaults without a note, then those scenarios (a number of notes held on the channel 1
    with the settings of a patch, played the way a USB controller does and released after the
    window); an effect with a MIDI input and no scenarios (chronochroma) is measured as any effect;
  - an effect with an audio input also gets one window with the source off and the defaults set, after
    SILENT_SETTLE seconds: the figure of a plugin whose silence gate (dsp/Analysis/SilenceGate.h) has closed (the baseline
    is the one with the source on; a stopped siggen costs about the same);
  - the plugin is removed (except after the last cycle: the graph stays loaded for the web UI,
    --restore reloads the previous pedalboard instead).
The CPU cost of a setting is the mean with the plugin minus the mean without it in the same
cycle, in percentage points; the JSON keeps the median and the range over the cycles. The
figure varies by a few tenths between windows, so a cheap plugin can read slightly below 0.
Xruns are counted only inside the windows (not during graph changes). Memory is what the
plugin allocates, counted on the Mac by its memory probe (tools/performance.py probe_memory):
jackd's growth on the device shows a few kB for every plugin, because its allocator serves
a new plugin from memory freed earlier in the process (docs/device.md).

The run prints where it is ("<plugin> start", "<plugin> cycle n of m", "<plugin> wrap up") for the status page of
tools/jp.py perf, which takes the time plan from planned_steps().

Usage:
  perf.py <plugin>... [--cycles N] [--window SECONDS] [--restore]
"""

import argparse
import datetime
import json
import statistics
import subprocess
import sys
import time

import devicetest
from devicetest import REPO_DIR, URI_BASE, WHITE_NOISE, modui

sys.path.insert(0, str(REPO_DIR / "tools"))
import performance  # noqa: E402

PREFIX = "perf"
SOURCE = "source"
SETTLE = 1.5
# the silent-input window starts this long after the source stops (hold times up to a few seconds, then a tail)
SILENT_SETTLE = 15.0
SILENT_LABEL = "silent input, defaults"
CYCLES = 3
WINDOW = 6.0
# seconds of a run beside its waits, for the plan of the status page: the graph before the first cycle; adding,
# connecting and removing the plugin; the figures read after the last cycle (device and memory probe)
START_SECONDS = 4.0
ADD_SECONDS = 1.0
WRAP_UP_SECONDS = 8.0
NOTE_ON, CONTROL_CHANGE = 0x90, 0xB0
# per plugin with a MIDI input: (label, settings, number of notes held); the notes are 36, 40, 44 ...
# on channel 1. The patches are ones that hold their level (sustain 0.8 or more), so that the load
# stays the same during the window
MIDI_SCENARIOS = {
    "morphexsynth": [
        ("1 note, Retro Poly", {"patch": 7}, 1),
        ("4 notes, Retro Poly", {"patch": 7}, 4),
        ("12 notes, Retro Poly", {"patch": 7}, 12),
        ("12 notes, Cutting Lead", {"patch": 3}, 12),
        ("12 notes, Airy Pad", {"patch": 1}, 12),
        ("12 notes, Section Brass", {"patch": 8}, 12),
        ("12 notes, Warm Bass", {"patch": 9}, 12),
    ],
    # the bank of tonewheels runs for all keys at once, so the drawbars and what moves count more than the notes
    "jaysorgan": [
        ("1 note, Drawbars", {"script": 0}, 1),
        ("10 notes, Jazz", {"script": 1}, 10),
        ("10 notes, Full organ", {"script": 6}, 10),
        ("20 notes, Full organ", {"script": 6}, 20),
        ("10 notes, Slow drift (all drawbars moving)", {"script": 9}, 10),
        ("10 notes, Drawbar steps", {"script": 11}, 10),
    ],
    # the plugin's output goes nowhere here; the notes are held keys: the arpeggiator plays them as 16th notes at the
    # board's tempo, the chord player turns each into a chord, the quantiser and the doubler pass them
    "midiscript": [
        ("Arpeggiator, 3 keys held", {"script": 1}, 3),
        ("Arpeggiator, 8 keys held", {"script": 1}, 8),
        ("Chord Player, 8 keys", {"script": 2}, 8),
        ("Scale Quantiser, 8 keys", {"script": 3}, 8),
        ("Octave Doubler, 8 keys", {"script": 4}, 8),
    ],
}

# per effect: (label, settings over the defaults) measured after the presets, for settings that change the cost but no
# preset uses
EXTRA_SETTINGS = {
    "jayshorsekick": [  # stopped by default; source 1 is its own tempo, rhythm 17 is 12/8
        ("running, 4/4 at 120 bpm", {"run": 1, "source": 1}),
        # the most takes ringing at once: the fastest clicks with the longest takes (instrument 0, BD)
        ("running, BD, 12/8 at 300 bpm", {"run": 1, "source": 1, "rhythm": 17, "tempo": 300, "instrument": 0}),
    ],
    "jaystetrachoir": [
        ("defaults, Economy", {"economy": 1}),
        ("defaults, one voice", {"on2": 0, "on3": 0}),
        ("defaults, four voices", {"on4": 1}),
    ],
    "jaysbasement": [("defaults, Economy", {"economy": 1})],
    "rotorhorn": [
        ("defaults, angle filter 1", {"angleFilter": 1}),
        ("defaults, reflections on", {"reflections": 1}),
        ("defaults, angle filter 1 and reflections on", {"angleFilter": 1, "reflections": 1}),
    ],
    "rotordrum": [("defaults, Doppler 0.75 ms", {"doppler": 0.75})],
    "rotary": [
        ("defaults, Speed Fast", {"speed": 2}),
        ("defaults, reflections on and Doppler 0.75 ms", {"reflections": 1, "doppler": 0.75}),
        ("defaults, everything on, Speed Fast", {"speed": 2, "reflections": 1, "doppler": 0.75, "angleFilter": 1}),
    ],
    "khansvoice": [
        ("defaults, Economy", {"economy": 1}),
        ("defaults, one voice", {"on2": 0, "on3": 0, "on4": 0}),
        ("defaults, two voices", {"on3": 0, "on4": 0}),
    ],
    "jaystwin": [
        ("defaults, reverb quality econ", {"quality": 1}),
        ("defaults, reverb quality off", {"quality": 0}),
        ("defaults, three springs", {"spring": 1}),
        ("defaults, one spring", {"spring": 2}),
    ],
    "jayscopycat": [
        ("defaults, Repeats Analog", {"repeats": 1}),
        ("defaults, Analog, Diffusion 100, Hold on, Feed 50", {"repeats": 1, "diffusion": 100, "hold": 1, "feed": 50}),
        ("defaults, Loop FX Serial, Return unpatched", {"loopFx": 1}),
        ("defaults, Loop FX Parallel, Return unpatched", {"loopFx": 2}),
    ],
    "particklelay": [
        ("defaults, 8 taps", {"taps": 8}),
        ("defaults, 64 taps", {"taps": 64}),
        ("defaults, 64 taps, filters on", {"taps": 64, "lowpass": 8000, "highpass": 100}),
        ("Reverse, 64 taps", {"script": 2, "taps": 64}),
        ("Pitch layers, 64 taps", {"script": 3, "taps": 64}),
        ("Chaos, 64 taps, X 100, Y 0 (grains of 5 ms)", {"script": 4, "taps": 64, "x": 100, "y": 0}),
    ],
    "lab": [
        ("Voltages", {"script": 1}),
        ("Tones", {"script": 2}),
        ("MIDI to CV", {"script": 3}),
        ("CV to MIDI", {"script": 4}),
        ("Envelope", {"script": 5}),
    ],
    "jaysspringtank": [
        ("defaults, reverb quality econ", {"quality": 1}),
        ("defaults, reverb quality off", {"quality": 0}),
        ("defaults, three springs", {"spring": 1}),
        ("defaults, one spring", {"spring": 2}),
    ],
}


def plugin_spec(name):
    return json.loads((REPO_DIR / "plugins" / name / f"{name}.json").read_text())


def settings_list(name, spec):
    """[(label, {symbol: value}, notes)]: the defaults, then each preset that differs from them, then the
    plugin's EXTRA_SETTINGS; for a plugin with MIDI_SCENARIOS the defaults without a note ("idle"), then
    those scenarios."""
    defaults = {port["symbol"]: port["default"] for port in spec.get("ports-control", [])}
    if spec.get("midi-in") and name in MIDI_SCENARIOS:
        result = [("idle (no note)", defaults, 0)]
        for label, values, notes in MIDI_SCENARIOS.get(name, []):
            result.append((label, dict(defaults, **values), notes))
        return result
    result = [("defaults", defaults, 0)]
    for preset in spec.get("presets", []):
        values = dict(defaults, **preset["values"])
        if values != defaults:
            result.append((f"preset {preset['name']}", values, 0))
    for label, values in EXTRA_SETTINGS.get(name, []):
        result.append((label, dict(defaults, **values), 0))
    return result


def planned_steps(name, cycles=CYCLES, window=WINDOW):
    """[(step, seconds)] of one plugin's measurement: the waits of measure(), and the constants above."""
    spec = plugin_spec(name)
    cycle = window + ADD_SECONDS + SETTLE
    for _, _, notes in settings_list(name, spec):
        cycle += SETTLE + window + (2 * SETTLE + 1.5 if notes else 0.0)
    if name != "siggen" and spec.get("audio-ports-in"):
        cycle += SILENT_SETTLE + window + SETTLE
    cycle += SETTLE  # removing the plugin
    return ([("start", START_SECONDS)] + [(f"cycle {n}", round(cycle, 1)) for n in range(1, cycles + 1)]
            + [("wrap up", WRAP_UP_SECONDS)])


def play_notes(count):
    """Strikes count notes on channel 1 the way a USB controller does."""
    modui.midi_send([(20 + 5 * i, [NOTE_ON, 36 + 4 * i, 100]) for i in range(count)])


def release_notes():
    modui.midi_send([(5, [CONTROL_CHANGE, 123, 0])])


def device_info():
    firmware = modui.ssh("head -n 1 /etc/mod-release/release").strip()
    command = modui.ssh("tr '\\0' ' ' < /proc/$(pidof jackd)/cmdline").split()
    rate = command[command.index("-r") + 1] if "-r" in command else "?"
    # not the -p of the command line: the web UI changes the buffer size while jackd runs
    period = modui.ssh("jack_bufsize").strip() or "?"
    return {"firmware": f"MOD OS {firmware}", "jack": f"{rate} Hz, {period} frames"}


def binary_kb(name):
    size = modui.ssh(f"stat -c %s /root/.lv2/jaypacks-{name}.lv2/jaypacks-{name}.so").strip()
    return round(int(size) / 1024)


def repo_commit():
    commit = subprocess.run(["git", "-C", str(REPO_DIR), "rev-parse", "--short", "HEAD"],
                            capture_output=True, text=True).stdout.strip()
    dirty = subprocess.run(["git", "-C", str(REPO_DIR), "status", "--porcelain", "--untracked-files=no"],
                           capture_output=True, text=True).stdout.strip()
    return commit + ("+changes" if dirty else "")


class Window:
    """Mean CPU and xrun change of the stats messages during one window."""

    def __init__(self, graph, seconds):
        start = time.monotonic()
        graph.reader.poll(seconds)
        cpu, xruns = devicetest.stats_from_log(graph.reader.log, since=start)
        if not cpu:
            raise modui.DeviceError("no stats messages from mod-ui")
        self.cpu = sum(cpu) / len(cpu)
        self.xruns = xruns[-1] - xruns[0] if xruns else 0


def add_under_test(name, spec):
    modui.add_plugin(name, URI_BASE + name, x=350, y=200)
    if name != "siggen":
        for port in spec.get("audio-ports-in", []):
            modui.connect(f"{SOURCE}/out", f"{name}/{port['symbol']}")
    if spec.get("midi-in"):
        modui.connect("midi_merger_out", f"{name}/midiIn")


def measure(name, cycles, window, restore):
    spec = plugin_spec(name)
    settings = settings_list(name, spec)
    has_source = name != "siggen" and bool(spec.get("audio-ports-in"))
    cpu = {label: [] for label, _, _ in settings}
    xruns = 0
    print(f"{PREFIX}: {name} start", flush=True)
    with modui.preserved_pedalboard(restore):
        modui.reset()
        if has_source:
            modui.add_plugin(SOURCE, URI_BASE + "siggen", x=50, y=200)
        graph = devicetest.Graph()
        try:
            if has_source:
                graph.set(SOURCE, {"waveform": WHITE_NOISE, "level": -12})
            graph.reader.poll(SETTLE)
            for cycle in range(cycles):
                print(f"{PREFIX}: {name} cycle {cycle + 1} of {cycles}", flush=True)
                base = Window(graph, window)
                xruns += base.xruns
                add_under_test(name, spec)
                graph.reader.poll(SETTLE)
                for label, values, notes in settings:
                    graph.set(name, values)
                    graph.reader.poll(SETTLE)
                    if notes:
                        play_notes(notes)
                        graph.reader.poll(SETTLE)
                    loaded = Window(graph, window)
                    xruns += loaded.xruns
                    cpu[label].append(loaded.cpu - base.cpu)
                    if notes:
                        release_notes()
                        graph.reader.poll(SETTLE + 1.5)
                if has_source:
                    # the silence gate (dsp/Analysis/SilenceGate.h): the source off, the first settings (the
                    # defaults), long enough for a hold time and a tail to pass
                    graph.set(name, settings[0][1])
                    graph.set(SOURCE, {"on": 0})
                    graph.reader.poll(SILENT_SETTLE)
                    silent = Window(graph, window)
                    xruns += silent.xruns
                    cpu.setdefault(SILENT_LABEL, []).append(silent.cpu - base.cpu)
                    graph.set(SOURCE, {"on": 1})
                    graph.reader.poll(SETTLE)
                if cycle + 1 < cycles:
                    modui.remove_plugin(name)
                    graph.reader.poll(SETTLE)
        finally:
            graph.close()
    print(f"{PREFIX}: {name} wrap up", flush=True)
    return {
        "plugin": name,
        "version": f"{spec['major']}.{spec['minor']}.{spec['micro']}",
        "date": datetime.date.today().isoformat(),
        "commit": repo_commit(),
        "device": device_info(),
        "source": "siggen white noise at -12 dBFS" if has_source else
                  "MIDI notes from the ALSA sequencer (see the settings)" if spec.get("midi-in") else
                  "none (no audio input)",
        "cycles": cycles,
        "window_s": window,
        "cpu_points": [
            {"settings": label, "median": round(statistics.median(values), 2), "min": round(min(values), 2),
             "max": round(max(values), 2)}
            for label, values in cpu.items()
        ],
        "memory_kb": dict(performance.probe_memory(name), binary=binary_kb(name)),
        "xruns": xruns,
    }


def main():
    parser = argparse.ArgumentParser(description=__doc__.split("\n\n")[0])
    parser.add_argument("plugins", nargs="+")
    parser.add_argument("--cycles", type=int, default=CYCLES)
    parser.add_argument("--window", type=float, default=WINDOW, help="seconds per CPU window")
    parser.add_argument("--restore", action="store_true", help="reload the previous pedalboard afterwards")
    args = parser.parse_args()
    needed = sorted(set(args.plugins) | {"siggen"})
    missing = devicetest.missing_plugins(needed)
    if missing:
        print(f"{PREFIX}: not installed: {missing} (tools/jp.py perf deploys them)")
        return 1
    for name in args.plugins:
        data = measure(name, args.cycles, args.window, args.restore)
        path = REPO_DIR / "plugins" / name / "performance.json"
        path.write_text(json.dumps(data, indent=2) + "\n")
        print(f"{PREFIX}: wrote {path.relative_to(REPO_DIR)}")
        print(performance.plugin_table(data))
    for path in performance.update_docs():
        print(f"{PREFIX}: updated {path.relative_to(REPO_DIR)}")
    return 0


if __name__ == "__main__":
    sys.exit(main())
