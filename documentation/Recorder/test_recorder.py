"""Tests of recorder.py that need no hardware: the command line, the float WAV writer, the level
report, the output files. Run by ctest (documentation.recorder) with the repository venv's
Python (numpy, matplotlib)."""

import contextlib
import datetime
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
        self.assertEqual(args.format, "csv")
        self.assertEqual(args.mode, "sweep")
        self.assertEqual(parse_quietly(["--mode", "ir"]).mode, "ir")
        self.assertEqual((args.harmonics, args.snr), (0, False))
        self.assertEqual((args.name, args.slug), (None, None))

    def test_name(self):
        args = parse_quietly(["--name", "2x12 '59 Tweed Dbl 57-R A"])
        self.assertEqual(args.name, "2x12 '59 Tweed Dbl 57-R A")
        self.assertEqual(args.slug, "2x12-59-Tweed-Dbl-57-R-A")
        self.assertEqual(recorder.slug("  a.b_c  (d)"), "a.b_c-d")

    def test_distortion_mode(self):
        args = parse_quietly(["--distortionmode", "harmonics-4"])
        self.assertEqual((args.harmonics, args.snr), (4, False))
        args = parse_quietly(["--format", "level", "--distortionmode", "SNR"])
        self.assertEqual((args.format, args.harmonics, args.snr), ("level", 0, True))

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
                     ["--sweeptime", "61"], ["--format", "wav"], ["--distortionmode", "harmonics-10"],
                     ["--distortionmode", "thd"], ["--format", "spectrogram", "--distortionmode", "SNR"],
                     ["--mode", "ir", "--distortionmode", "harmonics-2"], ["--mode", "both"],
                     ["--name", ""], ["--name", "' !"], ["--name", ".."], ["--name", "caf\u00e9"],
                     ["--name", "a\nb"]):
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


class Output(unittest.TestCase):
    """The three formats on a synthetic stereo recording (a sweep with pre-roll and tail)."""

    def setUp(self):
        sys.path.insert(0, str(Path(__file__).resolve().parent))
        import sweep_analysis
        sweep = sweep_analysis.ideal_sweep(20.0, 20000.0, 1.0, 48000, 10 ** (-12 / 20))
        mono = np.concatenate((np.zeros(24000), sweep, np.zeros(72000)))
        self.samples = np.stack((mono, 0.5 * mono), axis=1).astype(np.float32)
        self.started = datetime.datetime(2026, 12, 4, 9, 8, 7)

    def write(self, argv):
        args = parse_quietly(["--fmin", "20", "--sweeptime", "1"] + argv)
        with tempfile.TemporaryDirectory(dir=os.environ.get("JP_SCRATCH_DIR")) as folder:
            path, gains, ir = recorder.write_output(self.samples, self.started, args, Path(folder))
            return path.name, path.read_bytes(), gains, ir

    def test_csv(self):
        name, content, gains, ir = self.write(["--distortionmode", "harmonics-3"])
        self.assertIsNone(ir)
        self.assertEqual(name, "2026-12-04-09-08-07.csv")
        lines = content.decode("ascii").splitlines()
        self.assertEqual(lines[0], "frequency_hz,level_db_l,level_db_r,h2_db_l,h2_db_r,h3_db_l,h3_db_r")
        self.assertEqual(lines[1].split(",")[0], "20.000")
        self.assertAlmostEqual(gains[0], 0.0, delta=0.01)
        self.assertAlmostEqual(gains[1], 20 * np.log10(0.5), delta=0.01)
        self.assertEqual(lines[-1].split(",")[-1], "", "H3 of the last point lies above fmax")

    def test_plots(self):
        for argv in (["--format", "level"], ["--format", "level", "--distortionmode", "harmonics-3"],
                     ["--format", "level", "--distortionmode", "SNR"], ["--format", "spectrogram"]):
            with self.subTest(argv=argv):
                name, content, gains, _ = self.write(argv)
                self.assertEqual(name, "2026-12-04-09-08-07.png")
                self.assertEqual(content[:8], b"\x89PNG\r\n\x1a\n")
                self.assertEqual(gains is None, argv[1] == "spectrogram")


    def test_ir(self):
        name, content, gains, (ir, peak_index) = self.write(["--mode", "ir"])
        self.assertEqual(name, "2026-12-04-09-08-07.csv")
        self.assertIsNone(gains)
        lines = content.decode("ascii").splitlines()
        self.assertEqual(lines[0], "time_s,amplitude_l,amplitude_r")
        self.assertEqual(len(lines), len(ir) + 1)
        self.assertEqual(lines[1 + peak_index].split(",")[0], "0.000000")
        for argv in (["--mode", "ir", "--format", "level"], ["--mode", "ir", "--format", "spectrogram"]):
            with self.subTest(argv=argv):
                name, content, gains, ir = self.write(argv)
                self.assertEqual(content[:8], b"\x89PNG\r\n\x1a\n")
                self.assertIsNotNone(ir, "the IR is also computed for --outfile")

    def test_named_outputs(self):
        slug = "2x12-59-Tweed-Dbl-57-R-A"
        expected = {("sweep", "csv"): "-sweep.csv", ("sweep", "level"): "-sweep-level.png",
                    ("sweep", "spectrogram"): "-sweep-spectrogram.png", ("ir", "csv"): "-ir.csv",
                    ("ir", "level"): "-ir-level.png", ("ir", "spectrogram"): "-ir-spectrogram.png"}
        with tempfile.TemporaryDirectory(dir=os.environ.get("JP_SCRATCH_DIR")) as folder:
            for (mode, fmt), suffix in expected.items():
                with self.subTest(mode=mode, format=fmt):
                    args = parse_quietly(["--name", "2x12 '59 Tweed Dbl 57-R A", "--mode", mode, "--format", fmt])
                    path = recorder.output_path(self.started, args, "x", Path(folder))
                    self.assertEqual(path, Path(folder) / slug / (slug + suffix[:suffix.rindex(".")] + ".x"))
                    self.assertTrue(path.parent.is_dir())
            self.assertEqual(recorder.document_path(args, Path(folder)), Path(folder) / slug / (slug + ".md"))
        args = parse_quietly([])
        self.assertEqual(recorder.output_path(self.started, args, "csv", Path("g")),
                         Path("g/2026-12-04-09-08-07.csv"))

    def test_document(self):
        name = "2x12 '59 Tweed Dbl 57-R A"
        peaks = [-14.25, -14.5]
        with tempfile.TemporaryDirectory(dir=os.environ.get("JP_SCRATCH_DIR")) as folder:
            sweep = parse_quietly(["--name", name, "--format", "level", "--distortionmode", "harmonics-3"])
            ir = parse_quietly(["--name", name, "--mode", "ir"])
            document = recorder.document_path(sweep, Path(folder))
            sweep_path = recorder.output_path(self.started, sweep, "png", Path(folder))
            ir_path = recorder.output_path(self.started, ir, "csv", Path(folder))
            response = np.zeros((10, 2))
            response[4] = [0.5, 0.25]
            recorder.write_document(document, name, recorder.document_section(
                sweep, self.started, sweep_path, peaks, [-0.75, -0.79], None, []))
            recorder.write_document(document, name, recorder.document_section(
                ir, self.started, ir_path, peaks, None, (response, 4),
                [Path("rec.wav"), ir_path.parent / "rec-ir.wav"]))
            first = document.read_text(encoding="ascii")
            later = self.started + datetime.timedelta(minutes=5)
            recorder.write_document(document, name, recorder.document_section(
                sweep, later, sweep_path, [-0.5, -14.5], [-0.70, -0.79], None, []))
            second = document.read_text(encoding="ascii")
        self.assertTrue(first.startswith(f"# {name}\n"))
        headings = [line for line in second.splitlines() if line.startswith("## ")]
        self.assertEqual(headings, ["## 2x12-59-Tweed-Dbl-57-R-A-sweep-level.png",
                                    "## 2x12-59-Tweed-Dbl-57-R-A-ir.csv"], "a rerun replaces its section in place")
        self.assertIn("- Mode: sweep, format: level, distortion mode: harmonics-3", first)
        self.assertIn("- Peak per input: -14.2 dBFS, -14.5 dBFS", first)
        self.assertIn("- Gain at 1000 Hz: -0.75 dB, -0.79 dB", first)
        self.assertIn("![2x12-59-Tweed-Dbl-57-R-A-sweep-level](2x12-59-Tweed-Dbl-57-R-A-sweep-level.png)", first)
        self.assertIn("- Impulse response: 10 samples, peak at sample 4 (0.1 ms), -6.02 dB peak, -12.04 dB peak", first)
        self.assertIn("- WAV: `rec.wav`\n- WAV: [rec-ir.wav](rec-ir.wav)", first, "a link only inside the folder")
        self.assertIn("[2x12-59-Tweed-Dbl-57-R-A-ir.csv](2x12-59-Tweed-Dbl-57-R-A-ir.csv)", first)
        self.assertIn("- Recorded: 2026-12-04 09:13:07", second)
        self.assertNotIn("09:08:07\n- Mode: sweep", second)
        self.assertIn("- Warning: input 1: peak -0.5 dBFS, close to clipping", second)
        self.assertIn("- Gain at 1000 Hz: -0.70 dB", second)
        self.assertEqual(second.count("- Recorded:"), 2)

    def test_ir_wav_path(self):
        self.assertEqual(recorder.ir_wav_path(Path("a/b/rec.wav")), Path("a/b/rec-ir.wav"))
        self.assertEqual(recorder.ir_wav_path(Path("rec")), Path("rec-ir.wav"))


if __name__ == "__main__":
    unittest.main()
