"""Tests of sweep_analysis.py on synthetic recordings: siggen's sweep (its own phase accumulator,
plugins/siggen/SigGenPedal.h) through known chains, with pre-roll and tail as recorder.py
records them. Run by ctest (documentation.recorder) with the repository venv's Python."""

import math
import os
import sys
import tempfile
import unittest
from pathlib import Path

import numpy as np

sys.path.insert(0, str(Path(__file__).resolve().parent))
import sweep_analysis as sa  # noqa: E402

FS = 48000
F0, F1, T = 20.0, 20000.0, 2.0
AMPLITUDE = 10 ** (-12 / 20)


def siggen_sweep(f0=F0, f1=F1, sweep_time=T, fs=FS, amplitude=AMPLITUDE):
    """siggen's log sweep: frequency f0 (f1 / f0)^(k / N), phase accumulated per sample."""
    n = int(round(sweep_time * fs))
    increment = f0 * (f1 / f0) ** (np.arange(n) / n) / fs
    phase = np.concatenate(([0.0], np.cumsum(increment)[:-1]))
    return amplitude * np.sin(2.0 * np.pi * (phase - np.floor(phase)))


def recording(signal, delay=0, fs=FS):
    """0.5 s pre-roll plus delay, the signal, 1.5 s tail."""
    pre = int(0.5 * fs) + delay
    return np.concatenate((np.zeros(pre), signal, np.zeros(int(1.5 * fs))))


def one_pole_highpass(x, fc, fs=FS):
    """y[n] = c (y[n-1] + x[n] - x[n-1]), c = 1 / (1 + 2 pi fc / fs)."""
    c = 1.0 / (1.0 + 2.0 * math.pi * fc / fs)
    y = np.empty_like(x)
    prev_x = prev_y = 0.0
    for i, value in enumerate(x):
        prev_y = c * (prev_y + value - prev_x)
        prev_x = value
        y[i] = prev_y
    return y


def one_pole_highpass_db(f, fc, fs=FS):
    c = 1.0 / (1.0 + 2.0 * math.pi * fc / fs)
    z = np.exp(-2j * np.pi * f / fs)
    return 20 * np.log10(np.abs(c * (1 - z) / (1 - c * z)))


def middle(points, low=1.5 * F0, high=0.9 * F1):
    return (points >= low) & (points <= high)


class DistortionMode(unittest.TestCase):
    def test_accepted(self):
        self.assertEqual(sa.parse_distortion_mode("SNR"), ("snr", None))
        self.assertEqual(sa.parse_distortion_mode("harmonics-2"), ("harmonics", 2))
        self.assertEqual(sa.parse_distortion_mode("harmonics-9"), ("harmonics", 9))

    def test_rejected(self):
        for text in ("snr", "harmonics", "harmonics-1", "harmonics-10", "harmonics-3x", "THD", ""):
            with self.subTest(text=text), self.assertRaises(ValueError):
                sa.parse_distortion_mode(text)


class Sweep(unittest.TestCase):
    def test_ideal_sweep_matches_siggen(self):
        # siggen's per-sample sum lags the integral by (f(t) - f0) / (2 fs) cycles (half a
        # sample at every frequency); with that lag the two agree, without it they differ
        ideal = sa.ideal_sweep(F0, F1, T, FS, AMPLITUDE)
        log_ratio = math.log(F1 / F0)
        t = np.arange(len(ideal)) / FS
        cycles = F0 * T / log_ratio * np.expm1(t * log_ratio / T)
        frequency = F0 * np.exp(t * log_ratio / T)
        lagged = AMPLITUDE * np.sin(2 * math.pi * (cycles - (frequency - F0) / (2 * FS)))
        self.assertLess(np.max(np.abs(siggen_sweep() - lagged)), 1e-3 * AMPLITUDE)
        self.assertGreater(np.max(np.abs(siggen_sweep() - ideal)), 0.1 * AMPLITUDE)

    def test_points(self):
        points = sa.log_points(10.0, 20000.0)
        self.assertEqual(points[0], 10.0)
        self.assertLessEqual(points[-1], 20000.0)
        self.assertAlmostEqual(points[24], 20.0)
        self.assertEqual(len(points), int(24 * math.log2(2000)) + 1)

    def test_harmonic_offsets(self):
        offsets = sa.harmonic_offsets(F0, F1, T, 3)
        self.assertEqual(offsets[0], 0.0)
        self.assertAlmostEqual(offsets[1], T * math.log(2) / math.log(1000))
        self.assertAlmostEqual(offsets[2], T * math.log(3) / math.log(1000))


class Response(unittest.TestCase):
    def test_flat_chain_with_gain_and_delay(self):
        x = recording(0.5 * siggen_sweep(), delay=123)
        points, columns, gains = sa.analyse(x, F0, F1, T, FS, AMPLITUDE)
        self.assertAlmostEqual(gains[0], 20 * math.log10(0.5), delta=0.01)
        level = columns["level_db"][middle(points)]
        self.assertLess(np.max(np.abs(level)), 0.01)
        peak = sa.analyse_channel(x, F0, F1, T, FS, AMPLITUDE, points)["peak"]
        self.assertEqual(peak, int(0.5 * FS) + 123)

    def test_known_filters(self):
        # FIR [0.25, 0.5, 0.25]: cos^2(pi f / fs); a one-pole highpass at 30 Hz
        fir = np.convolve(siggen_sweep(), [0.25, 0.5, 0.25])
        points, columns, gains = sa.analyse(recording(fir), F0, F1, T, FS, AMPLITUDE)
        expected = 20 * np.log10(np.cos(np.pi * points / FS) ** 2)
        expected -= np.interp(math.log(1000.0), np.log(points), expected)
        error = (columns["level_db"] - expected)[middle(points)]
        self.assertLess(np.max(np.abs(error)), 0.02)
        hp = one_pole_highpass(recording(siggen_sweep()), 30.0)
        points, columns, gains = sa.analyse(hp, F0, F1, T, FS, AMPLITUDE)
        expected = one_pole_highpass_db(points, 30.0)
        expected -= np.interp(math.log(1000.0), np.log(points), expected)
        error = (columns["level_db"] - expected)[middle(points)]
        self.assertLess(np.max(np.abs(error)), 0.02)

    def test_harmonics_of_a_polynomial(self):
        # y = x + a x^2 + b x^3, x = A sin: fundamental A + 3 b A^3 / 4, H2 a A^2 / 2, H3 b A^3 / 4
        a, b = 0.3, 0.8
        x = siggen_sweep()
        y = x + a * x ** 2 + b * x ** 3
        points, columns, _ = sa.analyse(recording(y), F0, F1, T, FS, AMPLITUDE, harmonics=5)
        fundamental = AMPLITUDE + 0.75 * b * AMPLITUDE ** 3
        expected_h2 = 20 * math.log10(a * AMPLITUDE ** 2 / 2 / fundamental)
        expected_h3 = 20 * math.log10(b * AMPLITUDE ** 3 / 4 / fundamental)
        for name, expected, n in (("h2_db", expected_h2, 2), ("h3_db", expected_h3, 3)):
            # fundamentals below fs / 6 only: above it the cubic term's third harmonic aliases (the
            # test chain is not band limited) and its alias, a sweep downwards, smears over the IR
            values = columns[name][middle(points, 4 * F0, min(0.9 * F1 / n, 0.95 * FS / 6))]
            with self.subTest(name=name):
                self.assertLess(np.max(np.abs(values - expected)), 0.05, f"{name}: expected {expected:.2f} dB")
        for name in ("h4_db", "h5_db"):
            values = columns[name][middle(points, 4 * F0, 0.9 * F1 / 5)]
            self.assertLess(np.max(values), expected_h3 - 40, name)
        self.assertTrue(np.all(np.isnan(columns["h3_db"][points * 3 > F1])))
        self.assertFalse(np.any(np.isnan(columns["h3_db"][points * 3 <= F1])))

    def test_second_harmonic_up_to_the_end_of_the_sweep(self):
        a = 0.3
        x = siggen_sweep()
        points, columns, _ = sa.analyse(recording(x + a * x ** 2), F0, F1, T, FS, AMPLITUDE, harmonics=2)
        values = columns["h2_db"][middle(points, 4 * F0, 0.95 * F1 / 2)]
        self.assertLess(np.max(np.abs(values - 20 * math.log10(a * AMPLITUDE / 2))), 0.02)

    def test_snr_follows_the_noise(self):
        # white noise against a sweep whose power density falls with 1 / f: SNR -3 dB per octave
        rng = np.random.default_rng(7)
        clean = recording(siggen_sweep())
        snrs = []
        for sigma in (1e-3, 2e-3):
            noisy = clean + rng.normal(0.0, sigma, len(clean))
            points, columns, _ = sa.analyse(noisy, F0, F1, T, FS, AMPLITUDE, snr=True)
            snrs.append(columns["snr_db"])
        band = middle(points, 100.0, 10000.0)
        self.assertAlmostEqual(np.mean((snrs[0] - snrs[1])[band]), 20 * math.log10(2), delta=0.5)
        slope = np.polyfit(np.log2(points[band]), snrs[0][band], 1)[0]
        self.assertAlmostEqual(slope, -10 * math.log10(2), delta=0.5)

    def test_stereo_columns(self):
        sweep = siggen_sweep()
        x = np.stack((recording(sweep), recording(0.25 * sweep)), axis=1)
        points, columns, gains = sa.analyse(x, F0, F1, T, FS, AMPLITUDE, harmonics=2)
        self.assertEqual(list(columns), ["level_db_l", "level_db_r", "h2_db_l", "h2_db_r"])
        self.assertAlmostEqual(gains[0], 0.0, delta=0.01)
        self.assertAlmostEqual(gains[1], 20 * math.log10(0.25), delta=0.01)

    def test_recording_rate_above_the_generator(self):
        # at 96 kHz the reference is the same continuous sweep
        x = recording(siggen_sweep(fs=96000), fs=96000)
        points, columns, gains = sa.analyse(x, F0, F1, T, 96000, AMPLITUDE)
        self.assertLess(np.max(np.abs(columns["level_db"][middle(points)])), 0.01)
        self.assertAlmostEqual(gains[0], 0.0, delta=0.01)


class ImpulseResponse(unittest.TestCase):
    def test_fir_chain(self):
        # the IR's spectrum is the chain's; the peak sits at the returned index
        taps = [0.6, 0.3, -0.15, 0.05]
        x = recording(np.convolve(siggen_sweep(), taps), delay=77)
        ir, peak_index = sa.impulse_response(x, F0, F1, T, FS, AMPLITUDE)
        self.assertEqual(ir.shape[1], 1)
        self.assertEqual(int(np.argmax(np.abs(ir[:, 0]))), peak_index)
        offsets = sa.harmonic_offsets(F0, F1, T, 2)
        self.assertEqual(peak_index, min(int(round(sa.c_preMaxS * FS)), int(round(offsets[1] * FS)) // 2))
        # the IR runs to the last lag at which the whole sweep overlaps the recording; siggen's half-sample
        # phase lag puts the peak between the first two taps, so it may land on either sample
        after = len(x) - int(round(T * FS)) - (int(0.5 * FS) + 77)
        self.assertIn(len(ir) - peak_index, (after, after - 1))
        points = sa.log_points(F0, F1)
        measured = sa.to_db(sa.band_power(ir[:, 0], FS, points))
        z = np.exp(-2j * np.pi * points / FS)
        expected = 20 * np.log10(np.abs(sum(tap * z ** k for k, tap in enumerate(taps))))
        error = (measured - expected)[middle(points)]
        self.assertLess(np.max(np.abs(error)), 0.02)

    def test_stereo_keeps_the_relative_delay(self):
        sweep = siggen_sweep()
        left = recording(sweep)
        right = recording(0.5 * sweep, delay=10)[: len(left)]
        ir, peak_index = sa.impulse_response(np.stack((left, right), axis=1), F0, F1, T, FS, AMPLITUDE)
        self.assertEqual(int(np.argmax(np.abs(ir[:, 0]))), peak_index)
        self.assertEqual(int(np.argmax(np.abs(ir[:, 1]))), peak_index + 10)
        self.assertAlmostEqual(np.max(np.abs(ir[:, 1])) / np.max(np.abs(ir[:, 0])), 0.5, delta=1e-3)

    def test_too_short(self):
        x = siggen_sweep()
        with self.assertRaises(ValueError):
            sa.impulse_response(x, F0, F1, T, FS, AMPLITUDE)

    def test_csv(self):
        ir = np.array([[0.0, 0.1], [1.0, 0.5], [-0.25, 0.0]])
        with tempfile.TemporaryDirectory(dir=os.environ.get("JP_SCRATCH_DIR")) as folder:
            path = Path(folder) / "x.csv"
            sa.write_ir_csv(path, ir, 48000, 1)
            lines = path.read_text().splitlines()
        self.assertEqual(lines, ["time_s,amplitude_l,amplitude_r", "-0.000021,0,0.1", "0.000000,1,0.5",
                                 "0.000021,-0.25,0"])


class Csv(unittest.TestCase):
    def test_header_values_and_empty_cells(self):
        points = np.array([100.0, 200.0])
        columns = {"level_db": np.array([0.0, -1.23456]), "h2_db": np.array([-60.0, np.nan])}
        with tempfile.TemporaryDirectory(dir=os.environ.get("JP_SCRATCH_DIR")) as folder:
            path = Path(folder) / "x.csv"
            sa.write_csv(path, points, columns)
            lines = path.read_text().splitlines()
        self.assertEqual(lines, ["frequency_hz,level_db,h2_db", "100.000,0.000,-60.000", "200.000,-1.235,"])


if __name__ == "__main__":
    unittest.main()
