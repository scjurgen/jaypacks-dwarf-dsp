"""Unit tests for sysex_test_message.py: the bytes against the golden messages of the probe's C++ test (run by ctest as
tools.unittest, or with python3 -m unittest discover -s tools). No device needed."""

import sys
import unittest
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parent))
import sysex_test_message as sx  # noqa: E402


class MakeTest(unittest.TestCase):
    def test_golden_message(self):
        # tests/unit/Plugins/ProbePedal_test.cpp, TheBytesAreTheDocumentedOnes
        expected = [0xF0, 0x7C, 0x4A, 0x50, 0x7F, 0x04, 0x46, 0x45, 0x45, 0x46, 0x2F, 0xF7]
        self.assertEqual(sx.make(0x12345, 12), expected)
        self.assertEqual(sx.check(expected), 0x12345)

    def test_shortest_message_has_no_payload(self):
        # tests/unit/Plugins/ProbePedal_test.cpp, TheShortestMessageHasNoPayload
        self.assertEqual(sx.make(1, sx.MIN_LENGTH), [0xF0, 0x7C, 0x4A, 0x50, 0x7F, 0, 0, 1, 0x16, 0xF7])

    def test_lengths_outside_the_range_are_refused(self):
        for length in (sx.MIN_LENGTH - 1, sx.MAX_LENGTH + 1):
            with self.assertRaises(ValueError):
                sx.make(0, length)

    def test_sequence_wraps(self):
        self.assertEqual(sx.make(sx.SEQUENCE_MODULO + 5, 20), sx.make(5, 20))


class CheckTest(unittest.TestCase):
    def test_accepts_what_make_writes(self):
        for sequence in (0, 1, 127, 128, 16383, 16384, sx.SEQUENCE_MODULO - 1):
            for length in list(range(sx.MIN_LENGTH, sx.MAX_LENGTH, 311)) + [sx.MAX_LENGTH]:
                self.assertEqual(sx.check(sx.make(sequence, length)), sequence, (sequence, length))

    def test_refuses_any_changed_byte(self):
        message = sx.make(300, 40)
        for i in range(len(message)):
            changed = list(message)
            changed[i] = 0xF8 if i in (0, len(message) - 1) else (changed[i] + 1) & 0x7F
            self.assertEqual(sx.check(changed), -1, i)

    def test_refuses_fragments_and_wrong_lengths(self):
        message = sx.make(7, 64)
        self.assertEqual(sx.check(message[:-1]), -1)
        self.assertEqual(sx.check(message[32:]), -1)
        self.assertEqual(sx.check([0xF0, 0x7C, 0x4A, 0x50, 0x7F, 0, 0, 0xF7]), -1)
        self.assertEqual(sx.check(sx.make(7, sx.MAX_LENGTH) + [0]), -1)


class TallyTest(unittest.TestCase):
    def test_counts_good_bad_and_gaps(self):
        tally = sx.Tally()
        for message in (sx.make(5, 20), sx.make(6, 20), sx.make(9, 20), [0xF0, 1, 2, 0xF7]):
            tally.feed(message)
        self.assertEqual((tally.events, tally.good, tally.bad, tally.gaps), (4, 3, 1, 2))
        self.assertEqual(tally.bytes, 3 * 20 + 4)
        self.assertEqual(tally.last_sequence, 9)

    def test_gaps_count_across_the_wrap(self):
        tally = sx.Tally()
        tally.feed(sx.make(sx.SEQUENCE_MODULO - 2, 20))
        tally.feed(sx.make(1, 20))
        self.assertEqual(tally.gaps, 2)

    def test_the_first_message_has_no_gap(self):
        tally = sx.Tally()
        tally.feed(sx.make(1000, 20))
        self.assertEqual(tally.gaps, 0)


class TimingTest(unittest.TestCase):
    def test_even_gaps_have_no_jitter(self):
        mean, deviation, worst = sx.gap_statistics([0.0, 0.1, 0.2, 0.3])
        self.assertAlmostEqual(mean, 0.1)
        self.assertAlmostEqual(deviation, 0.0)
        self.assertAlmostEqual(worst, 0.0)

    def test_one_late_message(self):
        mean, deviation, worst = sx.gap_statistics([0.0, 0.1, 0.2, 0.35, 0.45])
        self.assertAlmostEqual(mean, 0.1125)
        self.assertGreater(deviation, 0.0)
        self.assertAlmostEqual(worst, 0.05)

    def test_too_few_arrivals(self):
        self.assertIsNone(sx.gap_statistics([0.0, 0.1]))
        self.assertIsNone(sx.throughput([0.0], [10]))

    def test_throughput_starts_the_clock_with_the_first_message(self):
        self.assertAlmostEqual(sx.throughput([1.0, 2.0, 3.0], [100, 50, 50]), 50.0)


class MatrixTest(unittest.TestCase):
    def test_wire_time_of_a_din_cable(self):
        self.assertAlmostEqual(sx.wire_ms(1000), 320.0)

    def test_plan_keeps_the_interval_within_the_limits_and_fills_the_run(self):
        self.assertEqual(sx.plan(0.1), (1.0, 40))
        self.assertEqual(sx.plan(5000.0), (1000.0, 10))
        self.assertEqual(sx.plan(500.0), (500.0, 20))

    def test_plan_without_a_maximum_sends_at_least_three_messages(self):
        self.assertEqual(sx.plan(2621.0, None), (2621.0, 3))
        self.assertEqual(sx.plan(60000.0, None), (60000.0, 3))

    def test_verdicts(self):
        self.assertEqual(sx.verdict(10, 10, 10, 0, 0), "clean")
        self.assertEqual(sx.verdict(10, 12, 8, 4, 0), "split")
        self.assertEqual(sx.verdict(10, 8, 8, 0, 2), "lost")
        self.assertEqual(sx.verdict(0, 0, 0, 0, 0), "unsent")
        self.assertEqual(sx.verdict(10, 10, 9, 1, 0), "damaged")
        self.assertEqual(sx.verdict(10, 9, 8, 1, 1), "damaged")

    def test_largest_clean_size_stops_at_the_first_failing_size(self):
        rows = [(10, "clean"), (10, "clean"), (64, "clean"), (64, "lost"), (256, "clean")]
        self.assertEqual(sx.largest_clean(rows), 10)
        self.assertEqual(sx.largest_clean([(10, "clean"), (64, "clean")]), 64)
        self.assertIsNone(sx.largest_clean([(10, "lost")]))
        self.assertIsNone(sx.largest_clean([]))


if __name__ == "__main__":
    unittest.main()
