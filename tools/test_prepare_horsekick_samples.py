"""Unit tests for tools/prepare_horsekick_samples.py on synthetic sounds (run by ctest as tools.unittest)."""

import math
import os
import struct
import sys
import tempfile
import unittest
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parent))
import prepare_horsekick_samples as tool  # noqa: E402

RATE = tool.SAMPLE_RATE


def sine(frequency, amplitude, seconds):
    return [amplitude * math.sin(2.0 * math.pi * frequency * n / RATE) for n in range(round(seconds * RATE))]


def decaying(frequency, amplitude, tau, seconds):
    return [value * math.exp(-n / (tau * RATE)) for n, value in enumerate(sine(frequency, amplitude, seconds))]


def write_float(path, left, right):
    payload = b"".join(struct.pack("<ff", a, b) for a, b in zip(left, right))
    form = struct.pack("<HHIIHH", 3, 2, RATE, RATE * 8, 8, 32)
    body = b"WAVEfmt " + struct.pack("<I", len(form)) + form + b"data" + struct.pack("<I", len(payload)) + payload
    Path(path).write_bytes(b"RIFF" + struct.pack("<I", len(body)) + body)


class LoudnessTest(unittest.TestCase):
    def test_full_scale_sine_in_one_channel_reads_minus_three(self):
        # the reference of ITU-R BS.1770: 997 Hz at 0 dBFS in one front channel reads -3.01 LKFS
        level = tool.loudness([sine(997.0, 1.0, 1.0), [0.0] * RATE])
        self.assertAlmostEqual(level, -3.01, delta=0.02)

    def test_short_sound_counts_over_the_whole_window(self):
        level = tool.loudness([sine(997.0, 1.0, 0.1), [0.0] * round(0.1 * RATE)])
        self.assertAlmostEqual(level, -3.01 - 6.02, delta=0.1)

    def test_common_loudness_is_limited_by_the_peakiest_file(self):
        self.assertAlmostEqual(tool.common_loudness([(-10.0, -3.0), (-20.0, -2.0)]), -19.0)


class ShapeTest(unittest.TestCase):
    def test_highpass_removes_an_offset_and_starts_without_a_step(self):
        out = tool.highpass([0.0] + [0.25] * RATE)
        self.assertEqual(out[0], 0.0)
        self.assertLess(abs(out[-1]), 1e-3)

    def test_tail_is_cut_and_faded(self):
        tau = 0.02
        channels = [decaying(1000.0, 0.8, tau, 0.5), decaying(1000.0, 0.4, tau, 0.5)]
        cut = tool.cut_tail([list(c) for c in channels])
        # an exponential falls 50 dB in tau ln(10^2.5), then the fade follows
        expected = tau * math.log(10.0 ** 2.5) + tool.FADE_SECONDS
        self.assertAlmostEqual(len(cut[0]) / RATE, expected, delta=0.002)
        self.assertEqual(len(cut[0]), len(cut[1]))
        self.assertEqual(cut[0][-1], 0.0)
        untouched = len(cut[0]) - round(tool.FADE_SECONDS * RATE)
        self.assertEqual(cut[0][:untouched], channels[0][:untouched])

    def test_silent_file_is_refused(self):
        with self.assertRaises(tool.SampleError):
            tool.cut_tail([[0.0] * 100, [0.0] * 100])


class PrepareTest(unittest.TestCase):
    def setUp(self):
        self.folder = tempfile.TemporaryDirectory(dir=os.environ.get("JP_SCRATCH_DIR"))
        self.addCleanup(self.folder.cleanup)
        self.source = Path(self.folder.name) / "source"
        self.source.mkdir()
        write_float(self.source / "bd_1.wav", decaying(60.0, 0.7, 0.05, 0.5), decaying(60.0, 0.5, 0.05, 0.5))
        write_float(self.source / "hh_1.wav", decaying(8000.0, 0.1, 0.02, 0.4), decaying(7000.0, 0.1, 0.02, 0.4))

    def test_loudness_peak_and_size(self):
        report = tool.prepare(self.source, Path(self.folder.name) / "out")
        self.assertEqual([row["name"] for row in report], ["bd_1.wav", "hh_1.wav"])
        self.assertAlmostEqual(report[0]["loudness_after"], report[1]["loudness_after"], delta=0.05)
        self.assertAlmostEqual(max(row["peak_after"] for row in report), tool.CEILING_DBFS, delta=0.01)
        for row in report:
            self.assertLess(row["ms_after"], row["ms_before"])
            self.assertLess(row["bytes_after"], row["bytes_before"] / 2)
        written = tool.read_wav(Path(self.folder.name) / "out" / "bd_1.wav")
        self.assertAlmostEqual(tool.loudness(written), report[0]["loudness_after"], delta=0.05)

    def test_same_input_gives_the_same_bytes(self):
        first = Path(self.folder.name) / "first"
        second = Path(self.folder.name) / "second"
        tool.prepare(self.source, first)
        tool.prepare(self.source, second)
        for name in ("bd_1.wav", "hh_1.wav"):
            self.assertEqual((first / name).read_bytes(), (second / name).read_bytes())

    def test_the_originals_are_never_overwritten(self):
        with self.assertRaises(tool.SampleError):
            tool.prepare(self.source, self.source)

    def test_other_sample_rate_is_refused(self):
        data = bytearray((self.source / "bd_1.wav").read_bytes())
        data[24:28] = struct.pack("<I", 44100)
        (self.source / "bd_1.wav").write_bytes(bytes(data))
        with self.assertRaises(tool.SampleError):
            tool.read_wav(self.source / "bd_1.wav")


if __name__ == "__main__":
    unittest.main()
