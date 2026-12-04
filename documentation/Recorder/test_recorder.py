"""Tests of recorder.py that need no hardware: the command line, the float WAV writer, the level
report. Run by ctest (documentation.recorder) with the repository venv's Python (numpy)."""

import contextlib
import io
import os
import struct
import sys
import tempfile
import unittest
from pathlib import Path

import numpy as np

sys.path.insert(0, str(Path(__file__).resolve().parent))
import recorder  # noqa: E402


def parse_quietly(argv):
    with contextlib.redirect_stderr(io.StringIO()):
        return recorder.parse_args(argv)


def read_wav_float32(path):
    """Minimal reader for the writer's layout: returns format tag, channels, rate, bits, the
    fact frame count and the samples (frames x channels)."""
    data = Path(path).read_bytes()
    assert data[:4] == b"RIFF" and data[8:12] == b"WAVE"
    assert struct.unpack("<I", data[4:8])[0] == len(data) - 8
    pos = 12
    chunks = {}
    while pos < len(data):
        name, size = data[pos:pos + 4], struct.unpack("<I", data[pos + 4:pos + 8])[0]
        chunks[name] = data[pos + 8:pos + 8 + size]
        pos += 8 + size + (size & 1)
    tag, channels, rate, byte_rate, block_align, bits, extra = struct.unpack("<HHIIHHH", chunks[b"fmt "])
    assert byte_rate == rate * block_align and block_align == channels * bits // 8 and extra == 0
    frames = struct.unpack("<I", chunks[b"fact"])[0]
    samples = np.frombuffer(chunks[b"data"], dtype="<f4").reshape(-1, channels)
    return tag, channels, rate, bits, frames, samples


class CommandLine(unittest.TestCase):
    def test_defaults(self):
        args = parse_quietly([])
        self.assertEqual(args.channels, 2)
        self.assertEqual(args.samplerate, 48000)
        self.assertEqual((args.fmin, args.fmax), (10.0, 20000.0))
        self.assertEqual(args.sweeptime, 10.0)
        self.assertIsNone(args.outfile)
        self.assertFalse(args.restore)

    def test_options(self):
        args = parse_quietly(["--mono", "--samplerate", "96000", "--fmin", "30", "--fmax", "12000",
                              "--sweeptime", "5", "--outfile", "x.wav", "--restore"])
        self.assertEqual(args.channels, 1)
        self.assertEqual(args.samplerate, 96000)
        self.assertEqual((args.fmin, args.fmax, args.sweeptime), (30.0, 12000.0, 5.0))
        self.assertEqual(args.outfile, Path("x.wav"))
        self.assertTrue(args.restore)
        self.assertEqual(parse_quietly(["--stereo"]).channels, 2)

    def test_rejected(self):
        for argv in (["--mono", "--stereo"], ["--fmin", "1000", "--fmax", "1000"], ["--fmin", "0.5"],
                     ["--fmax", "21000"], ["--samplerate", "32000"], ["--sweeptime", "0.05"],
                     ["--sweeptime", "61"]):
            with self.subTest(argv=argv), self.assertRaises(SystemExit):
                parse_quietly(argv)


class WavFile(unittest.TestCase):
    def test_round_trip(self):
        rng = np.random.default_rng(1)
        for channels in (1, 2):
            samples = rng.uniform(-1.0, 1.0, (1001, channels)).astype(np.float32)
            with tempfile.TemporaryDirectory(dir=os.environ.get("JP_SCRATCH_DIR")) as folder:
                path = Path(folder) / "x.wav"
                recorder.write_wav_float32(path, samples, 96000)
                tag, read_channels, rate, bits, frames, read = read_wav_float32(path)
            with self.subTest(channels=channels):
                self.assertEqual((tag, read_channels, rate, bits, frames), (3, channels, 96000, 32, 1001))
                np.testing.assert_array_equal(read, samples)

    def test_one_dimensional_is_mono(self):
        with tempfile.TemporaryDirectory(dir=os.environ.get("JP_SCRATCH_DIR")) as folder:
            path = Path(folder) / "x.wav"
            recorder.write_wav_float32(path, np.array([0.0, 0.5, -0.25]), 48000)
            _, channels, _, _, frames, read = read_wav_float32(path)
        self.assertEqual((channels, frames), (1, 3))
        np.testing.assert_array_equal(read[:, 0], [0.0, 0.5, -0.25])


class Levels(unittest.TestCase):
    def test_peak_per_channel(self):
        samples = np.zeros((100, 2), dtype=np.float32)
        samples[10, 0] = -0.5
        samples[20, 1] = 0.1
        peaks = recorder.peak_db(samples)
        self.assertAlmostEqual(peaks[0], 20 * np.log10(0.5), places=5)
        self.assertAlmostEqual(peaks[1], -20.0, places=5)
        self.assertEqual(recorder.peak_db(np.zeros(10)), [-np.inf])

    def test_warnings(self):
        self.assertEqual(recorder.level_warnings([-12.0, -30.0]), [])
        warnings = recorder.level_warnings([-0.5, -70.0])
        self.assertEqual(len(warnings), 2)
        self.assertIn("input 1", warnings[0])
        self.assertIn("clipping", warnings[0])
        self.assertIn("input 2", warnings[1])
        self.assertIn("no signal", warnings[1])
        self.assertIn("no signal", recorder.level_warnings([-np.inf])[0])


if __name__ == "__main__":
    unittest.main()
