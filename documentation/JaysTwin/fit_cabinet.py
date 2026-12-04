#!/usr/bin/env python3
"""Fits JaysTwin's two cabinets (fm3_jensen.csv, fm3_bludotone.csv, made by fm3_target.py) with
one chain of eight biquads: HighPass, HighPass, four Peak, LowPass, LowPass. Both cabinets use
the same chain; only the parameters differ, so dsp/Filters/TwinCabinet.h switches between two
tables.

The bounds (BOUNDS) give each kind of section its role, wide enough for both cabinets and tight
enough that no two sections work against each other: the highpasses shape the low end (the
Jensen target is down 10 dB near 34 Hz, the Bludotone near 60 Hz), the peaks are free within
+-15 dB (the Bludotone's notch near 115 Hz and hump near 160 Hz, its peak near 800 Hz and dip
near 6.9 kHz; the Jensen's bass hump near 80 Hz, plateau near 350 Hz, dip near 1.6 kHz and
presence near 4 kHz), the lowpasses (3 kHz and up, Q at most 2) make the fall above 4 to 5 kHz;
plus a level offset within 4 dB of the 500 Hz to 2 kHz mean. Wider bounds (peaks +-20 dB,
lowpasses from 1.5 kHz with Q up to 3, offset 8 dB) fitted the Jensen 0.35 dB rms better above
12 kHz only, with a +17.6 dB peak against a 2.1 kHz lowpass and a Q 3 resonance near 18 kHz.
The designs are those of dsp/Filters/Biquad.h (BiquadCoefficients), computed here in double.

The targets have 1/6-octave points; the fit runs on them interpolated linearly in log frequency
to a 1/24-octave grid from 35 Hz to 16 kHz (a chain cannot swing between the points), the
points above 8 kHz weighted 0.3, least squares in dB, Nelder-Mead on log frequency, log Q and
gain, restarted from its own result until it stops improving, from several start sets per
cabinet (STARTS, clamped into the bounds; the first set is the result in TwinCabinet.h, the best
fit is kept), and at most -10 dB re the passband at 20 Hz and below (no subsonic boost). Fitting
only up to 8 kHz instead lost the Bludotone's shelf at 8 to 10 kHz (-30 instead of -17 dB at
10 kHz) for 0.05 to 0.25 dB rms below 8 kHz. The errors are reported on the target's own points.

Usage: fit_cabinet.py [--rate 48000] [--chart]
Prints per cabinet the fit error (rms and worst over 35 Hz to 8 kHz and to 16 kHz, mean error per
band), the level offset (the table's trim to 0 dB at the target's 500 Hz to 2 kHz level) and the
section table for TwinCabinet.h; writes generated/jt_cabinets_fit.txt, and with --chart renders
generated/jt_cabinets_fit.png (documentation/Plot/PyConPlot.py; the README shows the C++ chain
against the targets, jt_cabinet.png from JaysTwinExplore). numpy only; the fits run in parallel (a
few minutes).
"""
import argparse
import math
import pathlib
import subprocess
import sys
from multiprocessing import Pool

import numpy as np

HERE = pathlib.Path(__file__).resolve().parent
CABINETS = {"jensen": HERE / "fm3_jensen.csv", "bludotone": HERE / "fm3_bludotone.csv"}
KINDS = ["HighPass", "HighPass", "Peak", "Peak", "Peak", "Peak", "LowPass", "LowPass"]
PEAK = ((35, 16000), (0.4, 10.0), (-15, 15))
LOWPASS = ((3000, 20000), (0.5, 2.0), (0, 0))
# per section: frequency, Q, gain (min, max)
BOUNDS = [((20, 250), (0.5, 3.0), (0, 0)), ((15, 250), (0.5, 1.5), (0, 0)), PEAK, PEAK, PEAK, PEAK, LOWPASS, LOWPASS]
# start sets per cabinet: frequency, Q, gain for the sections in KINDS order
STARTS = {
    "jensen": [
        [(47.6, 1.107, 0), (22.3, 1.406, 0), (82.6, 1.456, 6.46), (347.4, 0.933, 7.22), (1607.4, 5.528, -5.96),
         (3860.0, 0.814, 8.64), (3000.0, 0.795, 0), (16064.6, 0.5, 0)],
        [(46.6, 1.07, 0), (23.7, 1.2, 0), (82.4, 1.41, 6.7), (343.7, 1.0, 7.2), (1640.8, 4.1, -8.9),
         (4684.1, 1.47, 14.7), (2008.2, 1.39, 0), (16000, 1.3, 0)],
        [(75, 1.27, 0), (21, 1.0, 0), (345, 1.08, 5.6), (1611, 3.3, -7.7), (1856, 1.03, 5.5), (36, 1.17, 10),
         (3536, 0.99, 0), (7435, 1.02, 0)],
        [(58, 1.2, 0), (25, 1.0, 0), (80, 1.5, 4), (340, 1.5, 3), (1600, 3, -6), (2500, 2, 3), (3500, 0.9, 0),
         (8000, 1.0, 0)],
        [(46, 1.1, 0), (27, 1.2, 0), (82, 1.4, 5), (340, 1.0, 4), (1630, 4, -7), (2500, 3, 3), (4500, 0.8, 0),
         (9000, 0.8, 0)],
    ],
    "bludotone": [
        [(85.6, 0.978, 0), (44.0, 0.606, 0), (115.0, 4.627, -15.0), (155.4, 1.83, 14.26), (786.9, 6.841, 5.30),
         (6834.0, 5.123, -14.91), (5251.5, 1.641, 0), (10898.3, 0.899, 0)],
        [(150, 1.2, 0), (60, 0.8, 0), (118, 4, -8), (180, 1.5, 5), (800, 2, 3), (6300, 3, -8), (5500, 0.9, 0),
         (12000, 1.0, 0)],
        [(160, 1.0, 0), (40, 1.0, 0), (115, 5, -9), (190, 1.2, 4), (5000, 2, 3), (9500, 2, 6), (4500, 0.8, 0),
         (14000, 0.7, 0)],
    ],
}
FIT_HZ = (35.0, 16000.0)
HIGH_FROM_HZ = 8000.0
HIGH_WEIGHT = 0.3
SUBSONIC_HZ = np.array([10.0, 15.0, 20.0])
SUBSONIC_DB = -10.0
OFFSET_RANGE_DB = 4.0
BANDS = ((35, 80), (80, 200), (200, 500), (500, 1000), (1000, 2000), (2000, 4000), (4000, 8000), (8000, 16001))


def design(kind, fs, f, q, gain):
    """b0, b1, b2, a1, a2 as BiquadCoefficients::coefficients() computes them."""
    f = min(max(f, 1.0), 0.49 * fs)
    k = math.tan(math.pi * f / fs)
    kk = k * k
    if kind == "LowPass":
        norm = 1 / (1 + k / q + kk)
        b0 = kk * norm
        return b0, 2 * b0, b0, 2 * (kk - 1) * norm, (1 - k / q + kk) * norm
    if kind == "HighPass":
        norm = 1 / (1 + k / q + kk)
        return norm, -2 * norm, norm, 2 * (kk - 1) * norm, (1 - k / q + kk) * norm
    if kind == "Peak":
        v, v1 = 10 ** (abs(gain) / 20), 1.0
        if gain < 0:
            v, v1 = v1, v
        norm = 1 / (1 + v1 / q * k + kk)
        b1 = 2 * (kk - 1) * norm
        return (1 + v / q * k + kk) * norm, b1, (1 - v / q * k + kk) * norm, b1, (1 - v1 / q * k + kk) * norm
    raise ValueError(kind)


def response_db(params, freqs, fs):
    z = np.exp(-2j * np.pi * np.asarray(freqs, dtype=float) / fs)
    h = np.ones_like(z)
    for kind, (f, q, g) in zip(KINDS, params):
        b0, b1, b2, a1, a2 = design(kind, fs, f, q, g)
        h *= (b0 + b1 * z + b2 * z * z) / (1 + a1 * z + a2 * z * z)
    return 20 * np.log10(np.abs(h))


def pack(params, offset):
    x = []
    for f, q, g in params:
        x += [math.log(f), math.log(q), g]
    return np.array(x + [offset])


def unpack(x):
    params = []
    for i, kind in enumerate(KINDS):
        g = float(x[3 * i + 2]) if kind == "Peak" else 0.0
        params.append((math.exp(x[3 * i]), math.exp(x[3 * i + 1]), g))
    return params, float(x[-1])


def nelder_mead(cost, x0, step, iterations):
    n = len(x0)
    simplex = [x0] + [x0 + step * np.eye(n)[i] for i in range(n)]
    values = [cost(x) for x in simplex]
    for _ in range(iterations):
        order = np.argsort(values)
        simplex = [simplex[i] for i in order]
        values = [values[i] for i in order]
        centroid = np.mean(simplex[:-1], axis=0)
        reflected = centroid + (centroid - simplex[-1])
        fr = cost(reflected)
        if fr < values[0]:
            expanded = centroid + 2 * (centroid - simplex[-1])
            fe = cost(expanded)
            simplex[-1], values[-1] = (expanded, fe) if fe < fr else (reflected, fr)
        elif fr < values[-2]:
            simplex[-1], values[-1] = reflected, fr
        else:
            contracted = centroid + 0.5 * (simplex[-1] - centroid)
            fc = cost(contracted)
            if fc < values[-1]:
                simplex[-1], values[-1] = contracted, fc
            else:
                simplex = [simplex[0] + 0.5 * (s - simplex[0]) for s in simplex]
                values = [cost(s) for s in simplex]
    best = int(np.argmin(values))
    return simplex[best], values[best]


def load(path):
    data = np.loadtxt(path)
    points, values = data[:, 0], data[:, 1]
    passband = float(np.mean(values[(points >= 500) & (points <= 2000)]))
    return points, values, passband


def clamp(start):
    """A start set moved just inside the bounds."""
    out = []
    for (f, q, g), (fb, qb, gb) in zip(start, BOUNDS):
        f = min(max(f, fb[0] * 1.0001), fb[1] * 0.9999)
        q = min(max(q, qb[0] * 1.0001), qb[1] * 0.9999)
        g = min(max(g, gb[0] * 0.9999), gb[1] * 0.9999) if gb[1] > gb[0] else 0.0
        out.append((float(f), float(q), float(g)))
    return out


def fit(job):
    """One cabinet, one start set: params, offset, cost."""
    cabinet, start = job
    points, values, passband = load(CABINETS[cabinet])
    fs = job_rate
    grid = FIT_HZ[0] * 2.0 ** (np.arange(0, int(24 * math.log2(FIT_HZ[1] / FIT_HZ[0])) + 1) / 24.0)
    target = np.interp(np.log(grid), np.log(points), values)
    weights = np.where(grid > HIGH_FROM_HZ, HIGH_WEIGHT, 1.0)

    def cost(x):
        p, o = unpack(x)
        if abs(o - passband) > OFFSET_RANGE_DB:
            return 1e9
        for (f, q, g), (fb, qb, gb) in zip(p, BOUNDS):
            if not (fb[0] <= f <= fb[1] and qb[0] <= q <= qb[1] and gb[0] <= g <= gb[1]):
                return 1e9
        err = response_db(p, grid, fs) + o - target
        value = float(np.sum(weights * err * err) / np.sum(weights))
        low = np.maximum(response_db(p, SUBSONIC_HZ, fs) + o - passband - SUBSONIC_DB, 0.0)
        return value + float(np.sum(low * low))

    x = pack(clamp(start), passband)
    best = cost(x)
    for _ in range(60):
        x, value = nelder_mead(cost, x, 0.1, 4000)
        if best - value < 1e-7:
            break
        best = value
    params, offset = unpack(x)
    return cabinet, params, offset, best


job_rate = 48000.0


def init(rate):
    global job_rate
    job_rate = rate


def main():
    parser = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    parser.add_argument("--rate", type=float, default=48000.0)
    parser.add_argument("--chart", action="store_true", help="render generated/jt_cabinets_fit.png")
    args = parser.parse_args()
    jobs = [(c, s) for c in CABINETS for s in STARTS[c]]
    with Pool(initializer=init, initargs=(args.rate,)) as pool:
        results = pool.map(fit, jobs)
    best = {}
    for cabinet, params, offset, value in results:
        if cabinet not in best or value < best[cabinet][2]:
            best[cabinet] = (params, offset, value)

    fs = args.rate
    fine = 10.0 * 2.0 ** (np.arange(0, int(48 * math.log2(20000 / 10.0)) + 1) / 48.0)
    plot = []
    for cabinet, path in CABINETS.items():
        points, values, passband = load(path)
        params, offset, _ = best[cabinet]
        err = response_db(params, points, fs) + offset - values
        to8 = (points >= FIT_HZ[0] / 1.01) & (points <= 8000 * 1.01)
        to16 = (points >= FIT_HZ[0] / 1.01) & (points <= 16000 * 1.01)
        print(f"// {cabinet} at {fs:.0f} Hz: 35 Hz to 8 kHz rms {np.sqrt(np.mean(err[to8] ** 2)):.2f} dB, "
              f"worst {np.max(np.abs(err[to8])):.2f} dB at {points[to8][np.argmax(np.abs(err[to8]))]:.0f} Hz; "
              f"to 16 kHz rms {np.sqrt(np.mean(err[to16] ** 2)):.2f} dB, worst {np.max(np.abs(err[to16])):.2f} dB "
              f"at {points[to16][np.argmax(np.abs(err[to16]))]:.0f} Hz; level offset {offset - passband:+.2f} dB")
        bands = []
        for lo, hi in BANDS:
            m = (points >= lo) & (points < hi)
            bands.append(f"{lo}-{min(hi, 16000)}: {np.mean(err[m]):+.2f}")
        print("//   mean error per band: " + ", ".join(bands))
        edge = response_db(params, [20.0, 10000.0, 16000.0], fs) + offset - passband
        print(f"//   re passband: 20 Hz {edge[0]:+.1f}, 10 kHz {edge[1]:+.1f}, 16 kHz {edge[2]:+.1f} dB")
        for kind, (f, q, g), (fb, qb, gb) in zip(KINDS, params, BOUNDS):
            at = [name for name, value, (lo, hi) in (("f", f, fb), ("Q", q, qb), ("gain", g, gb))
                  if hi > lo and min(abs(value - lo), abs(value - hi)) < 1e-3 * max(1.0, abs(value))]
            note = f"  // at bound: {', '.join(at)}" if at else ""
            print(f"    {{BiquadFilterType::{kind}, {f:.1f}f, {q:.3f}f, {g:.2f}f}},{note}")
        plot.append(f'@New plot: title="{cabinet}: 1/6-octave target and the 8-biquad chain" labelx="frequency (Hz)" '
                    'labely="dB" logx=true hzticks=true miny=-50 maxy=10')
        plot.append("#target")
        plot += [f"{f:g} {v:.3f}" for f, v in zip(points, values)]
        plot.append("#8 biquads")
        plot += [f"{f:g} {v:.3f}" for f, v in zip(fine, response_db(params, fine, fs) + offset)]
    data = HERE / "generated" / "jt_cabinets_fit.txt"
    data.parent.mkdir(exist_ok=True)
    data.write_text("\n".join(plot) + "\n", encoding="ascii")
    if args.chart:
        subprocess.run([sys.executable, str(HERE.parent / "Plot" / "PyConPlot.py"), "-f", str(data), "-o",
                        str(data.with_suffix(".png")), "--width", "800", "--height", "330", "--cols", "1",
                        "--palette", "tab10", "--legendpos", "lower center"], check=True, stdout=subprocess.DEVNULL)


if __name__ == "__main__":
    main()
