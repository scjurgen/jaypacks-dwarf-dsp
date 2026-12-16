#!/usr/bin/env python3
"""Spectra and coherence of Jays SpringTank's wet (TwinSplitExplore.cpp writes the raw signals).

Usage: split_tanks.py <generated directory>
Reads split_tone_wet.txt (the burst, then the wet at Tone 0, 5 and 10) and split_tails.txt (one tank twice, then the
pair at Length -3 and +3 %). Writes jt_split_wet.txt (the wet's energy spectrum against the burst's per Tone, sixth
octave smoothed) and jt_split_tanks.txt (coherence of the two tails by Welch's method, the level of each tail), and
appends the numbers to split_tanks_summary.txt. Ported from AbacDsp documentation/JaysTwin/stereo_tanks.py
(be7c353). numpy only.
"""
import pathlib
import sys

import numpy as np

RATE = 48000.0
WINDOW = 4096
TAIL_FROM = 3 * 2400


def coherence(left, right):
    """Magnitude-squared coherence by Welch's method (Hann, 50 % overlap)."""
    window = np.hanning(WINDOW)
    hop = WINDOW // 2
    sll = srr = slr = 0
    for start in range(0, len(left) - WINDOW + 1, hop):
        a = np.fft.rfft(window * left[start:start + WINDOW])
        b = np.fft.rfft(window * right[start:start + WINDOW])
        sll = sll + np.abs(a) ** 2
        srr = srr + np.abs(b) ** 2
        slr = slr + a * np.conj(b)
    return np.abs(slr) ** 2 / (sll * srr + 1e-30)


def rms_db(x, rate, window_seconds=0.05):
    size = int(window_seconds * rate)
    blocks = x[: len(x) // size * size].reshape(-1, size)
    return 10 * np.log10(np.mean(blocks ** 2, axis=1) + 1e-20)


def smoothed_db(energy, freqs, centres, fraction=6):
    """Energy averaged over a 1/fraction octave around each centre, in dB."""
    half = 2.0 ** (0.5 / fraction)
    return np.array([10 * np.log10(np.mean(energy[(freqs >= c / half) & (freqs < c * half)]) + 1e-30)
                     for c in centres])


def main():
    directory = pathlib.Path(sys.argv[1])
    lines = []
    summary = []
    # the wet per Tone: energy spectrum of the wet over that of the burst (the tank is linear at this level)
    data = np.loadtxt(directory / "split_tone_wet.txt")
    burst = np.abs(np.fft.rfft(data[:, 0])) ** 2
    freqs = np.fft.rfftfreq(len(data[:, 0]), 1 / RATE)
    centres = 40.0 * 2.0 ** (np.arange(0, 9 * 12 + 1) / 12.0)
    centres = centres[centres <= 16000]
    lines.append('@New plot: title="Wet of a noise burst against the burst, Reverb 10 (energy, 1/6 octave)" '
                 'labelx="frequency (Hz)" labely="dB" logx=true hzticks=true miny=-40 maxy=20')
    curves = {}
    for column, tone in ((1, 0), (2, 5), (3, 10)):
        wet = np.abs(np.fft.rfft(data[:, column])) ** 2
        curves[tone] = smoothed_db(wet, freqs, centres) - smoothed_db(burst, freqs, centres)
        lines.append(f"#tone {tone}")
        lines += [f"{f:g} {v:.3f}" for f, v in zip(centres, curves[tone])]
    band = (centres >= 400) & (centres <= 4300)
    peak = centres[np.argmax(curves[5])]
    summary.append(f"wet at tone 5: largest at {peak:.0f} Hz, "
                   f"-10 dB from {centres[np.argmax(curves[5] > curves[5].max() - 10)]:.0f} Hz to "
                   f"{centres[len(centres) - 1 - np.argmax(curves[5][::-1] > curves[5].max() - 10)]:.0f} Hz")
    def at(curve, f):
        return curve[np.argmin(np.abs(centres - f))]

    def band_energy(curve):
        return np.mean(10 ** (curve[band] / 10))

    for tone in (0, 10):
        diff = curves[tone] - curves[5]
        summary.append(f"tone {tone} against tone 5: {at(diff, 100):.2f} dB at 100 Hz, "
                       f"{at(diff, 1000):.2f} dB at 1 kHz, {at(diff, 8000):.2f} dB at 8 kHz, energy in 400 Hz to 4.3 kHz "
                       f"{10 * np.log10(band_energy(curves[tone]) / band_energy(curves[5])):.2f} dB")
    (directory / "jt_split_wet.txt").write_text("\n".join(lines) + "\n", encoding="ascii")
    # the tails of one tank twice and of the pair
    lines = []
    tails = np.loadtxt(directory / "split_tails.txt")[TAIL_FROM:]
    pairs = {"one tank twice": (tails[:, 0], tails[:, 1]), "Length -3 and +3 %": (tails[:, 2], tails[:, 3])}
    freqs = np.fft.rfftfreq(WINDOW, 1 / RATE)
    keep = (freqs >= 40) & (freqs <= 16000)
    lines.append('@New plot: title="Coherence of the two tails" labelx="frequency (Hz)" labely="coherence" '
                 'logx=true hzticks=true miny=0 maxy=1.3')
    for name, (left, right) in pairs.items():
        coh = coherence(left, right)
        lines.append(f"#{name}")
        lines += [f"{f:g} {c:.4f}" for f, c in zip(freqs[keep], coh[keep])]
        corr = np.corrcoef(left, right)[0, 1]
        bands = ", ".join(f"{lo} to {hi} Hz {np.mean(coh[(freqs >= lo) & (freqs < hi)]):.2f}"
                          for lo, hi in ((40, 500), (500, 2000), (2000, 8000)))
        summary.append(f"{name}: correlation {corr:+.3f}, mean coherence {bands}")
    lines.append('@New plot: title="Level of each tail" labelx="time after the burst (s)" labely="dB (50 ms rms)" '
                 'miny=-110 maxy=-30')
    for label, signal in (("Length 0", tails[:, 0]), ("Length -3 %", tails[:, 2]), ("Length +3 %", tails[:, 3])):
        level = rms_db(signal, RATE)
        lines.append(f"#{label}")
        lines += [f"{0.05 * (i + 0.5) + TAIL_FROM / RATE:.3f} {v:.2f}" for i, v in enumerate(level)]
    (directory / "jt_split_tanks.txt").write_text("\n".join(lines) + "\n", encoding="ascii")
    (directory / "split_tanks_summary.txt").write_text("\n".join(summary) + "\n", encoding="ascii")


if __name__ == "__main__":
    main()
