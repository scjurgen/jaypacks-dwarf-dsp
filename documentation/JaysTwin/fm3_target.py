#!/usr/bin/env python3
"""Builds JaysTwin's cabinet targets from recordings of FM3 cab IRs (documentation/Recorder,
sweep mode, csv): fm3_jensen.csv (the "2x12 DOUBLE VERB" cabs) and fm3_bludotone.csv (the
"2x12 Bludo ASW 57" cabs).

The recordings stay local (documentation/Recorder/generated/<name>/<name>-sweep.csv, gitignored):
only the smoothed magnitude targets are committed (the author's rule for data derived from
Fractal's IRs: a smoothed magnitude curve and a few biquads, never the IRs or the recordings).

Per recording: the level of both inputs (power mean), normalised to its mean power from 200 Hz
to 2 kHz. Per cabinet: the power average of its recordings (the mic positions), smoothed to
1/N octave (mean power within +-1/(2N) octave; N = 6 by default), sampled at the centres
1000 * 2^(k/N) Hz from 25 Hz to 16 kHz, 0 dB at the mean power from 500 Hz to 2 kHz of the
target points.

Writes the csv files next to this script and the chart data generated/jt_fm3_targets.txt;
--chart also renders jt_fm3_targets.png with documentation/Plot/PyConPlot.py. Not part of
plots.sh: it needs the local recordings.

Usage: fm3_target.py [--recordings DIR] [--fraction N] [--chart]
"""
import argparse
import math
import pathlib
import subprocess
import sys

import numpy as np

HERE = pathlib.Path(__file__).resolve().parent
RECORDINGS = HERE.parent / "Recorder" / "generated"
CABINETS = {
    "jensen": {
        "title": "Jensen: FM3 2x12 DOUBLE VERB",
        "recordings": {"2x12-DOUBLE-VERB-MIX-091": "2x12 DOUBLE VERB MIX (slot 091)",
                       "2x12-DOUBLE-VERB-MIX-123": "2x12 DOUBLE VERB MIX (slot 123)",
                       "2x12-DOUBLE-VERB-R121": "2x12 DOUBLE VERB R121",
                       "2x12-DOUBLE-VERB-M160": "2x12 DOUBLE VERB M160"},
    },
    "bludotone": {
        "title": "Bludotone: FM3 2x12 Bludo ASW 57",
        "recordings": {"2x12-Bludo-ASW-57-A": "2x12 Bludo ASW 57 A",
                       "2x12-Bludo-ASW-57-B": "2x12 Bludo ASW 57 B",
                       "2x12-Bludo-ASW-57-B-Off-axis": "2x12 Bludo ASW 57 B Off-axis",
                       "2x12-Bludo-ASW-57-D": "2x12 Bludo ASW 57 D"},
    },
}
RANGE_HZ = (25.0, 16000.0)
NORMALISE_HZ = (200.0, 2000.0)
LEVEL_HZ = (500.0, 2000.0)


def power_mean_db(db):
    return 10.0 * np.log10(np.mean(10.0 ** (np.asarray(db) / 10.0)))


def centres(fraction):
    """1000 * 2^(k/N) Hz from 25 Hz to 16 kHz (rounded to the nearest centre)."""
    low = round(fraction * math.log2(RANGE_HZ[0] / 1000.0))
    high = round(fraction * math.log2(RANGE_HZ[1] / 1000.0))
    return 1000.0 * 2.0 ** (np.arange(low, high + 1) / fraction)


def load(path):
    """Frequencies and the level of both inputs (power mean) in dB, normalised to the mean power
    from 200 Hz to 2 kHz."""
    data = np.genfromtxt(path, delimiter=",", names=True)
    freqs = data["frequency_hz"]
    columns = [name for name in data.dtype.names if name.startswith("level_db")]
    level = 10.0 * np.log10(np.mean([10.0 ** (data[name] / 10.0) for name in columns], axis=0))
    band = (freqs >= NORMALISE_HZ[0]) & (freqs <= NORMALISE_HZ[1])
    return freqs, level - power_mean_db(level[band])


def smooth(freqs, db, points, fraction):
    """Mean power within +-1/(2N) octave of each point."""
    half = 2.0 ** (1.0 / (2.0 * fraction))
    return np.array([power_mean_db(db[(freqs >= c / half) & (freqs <= c * half)]) for c in points])


def build(recordings, names, fraction):
    """The recordings (normalised), their power average and the smoothed target."""
    curves = {}
    for name in names:
        freqs, db = load(recordings / name / f"{name}-sweep.csv")
        if curves and not np.array_equal(freqs, next(iter(curves.values()))[0]):
            raise SystemExit(f"{name}: other frequency points than the first recording")
        curves[name] = (freqs, db)
    freqs = next(iter(curves.values()))[0]
    average = 10.0 * np.log10(np.mean([10.0 ** (db / 10.0) for _, db in curves.values()], axis=0))
    points = centres(fraction)
    target = smooth(freqs, average, points, fraction)
    target -= power_mean_db(target[(points >= LEVEL_HZ[0]) & (points <= LEVEL_HZ[1])])
    return curves, freqs, average, points, target


def main():
    parser = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    parser.add_argument("--recordings", type=pathlib.Path, default=RECORDINGS)
    parser.add_argument("--fraction", type=int, default=6, help="smoothing and spacing in 1/N octave (default 6)")
    parser.add_argument("--chart", action="store_true", help="render jt_fm3_targets.png")
    args = parser.parse_args()
    plot = []
    for key, cabinet in CABINETS.items():
        names = list(cabinet["recordings"])
        curves, freqs, average, points, target = build(args.recordings, names, args.fraction)
        sources = ", ".join(cabinet["recordings"].values())
        lines = [f"# JaysTwin cabinet target \"{key}\": power average of FM3 cab IRs {sources}.",
                 "# Recorded 2026-12-04 with documentation/Recorder (log sweep 10 Hz to 20 kHz in 10 s, -12 dBFS, "
                 "48 kHz) through the Dwarf,",
                 "# the FM3 (cab block only), a mixer and a UMC202HD (that chain flat within 0.53 dB, "
                 "30 Hz to 12 kHz).",
                 "# Each recording normalised to its mean power from 200 Hz to 2 kHz; the average smoothed to "
                 f"1/{args.fraction} octave",
                 f"# (mean power within +-1/{2 * args.fraction} octave) at the centres "
                 f"1000 * 2^(k/{args.fraction}) Hz; "
                 "0 dB = mean power 500 Hz to 2 kHz.",
                 "# Made by documentation/JaysTwin/fm3_target.py; the recordings are not in the repository.",
                 "# frequency_hz level_db"]
        lines += [f"{f:.1f} {v:.2f}" for f, v in zip(points, target)]
        (HERE / f"fm3_{key}.csv").write_text("\n".join(lines) + "\n", encoding="ascii")

        shift = -power_mean_db(average[(freqs >= LEVEL_HZ[0]) & (freqs <= LEVEL_HZ[1])])
        plot.append(f'@New plot: title="{cabinet["title"]}: mic positions, power average, 1/{args.fraction}-octave '
                    'target" labelx="frequency (Hz)" labely="dB re 500 Hz to 2 kHz" logx=true hzticks=true '
                    'miny=-50 maxy=10')
        keep = (freqs >= 20.0) & (freqs <= 20000.0)
        for name, (_, db) in curves.items():
            plot.append(f"#{cabinet['recordings'][name]}")
            plot += [f"{f:g} {v + shift:.3f}" for f, v in zip(freqs[keep], db[keep])]
        plot.append("#power average")
        plot += [f"{f:g} {v + shift:.3f}" for f, v in zip(freqs[keep], average[keep])]
        plot.append(f"#target (1/{args.fraction} octave)")
        plot += [f"{f:g} {v:.3f}" for f, v in zip(points, target)]

        print(f"{key}: {len(curves)} recordings, target {len(points)} points, {points[0]:.1f} Hz to "
              f"{points[-1]:.0f} Hz")
        fit = (points >= 35.0) & (points <= 8000.0)
        for name, (_, db) in curves.items():
            own = smooth(freqs, db, points, args.fraction)
            own -= power_mean_db(own[(points >= LEVEL_HZ[0]) & (points <= LEVEL_HZ[1])])
            diff = own - target
            print(f"  {name}: re target 35 Hz to 8 kHz rms {np.sqrt(np.mean(diff[fit] ** 2)):.2f} dB, "
                  f"max {np.max(np.abs(diff[fit])):.2f} dB")
    data = HERE / "generated" / "jt_fm3_targets.txt"
    data.parent.mkdir(exist_ok=True)
    data.write_text("\n".join(plot) + "\n", encoding="ascii")
    if args.chart:
        subprocess.run([sys.executable, str(HERE.parent / "Plot" / "PyConPlot.py"), "-f", str(data), "-o",
                        str(HERE / "jt_fm3_targets.png"), "--width", "800", "--height", "330", "--cols", "1",
                        "--palette", "tab10", "--legendpos", "lower center"], check=True, stdout=subprocess.DEVNULL)


if __name__ == "__main__":
    main()
