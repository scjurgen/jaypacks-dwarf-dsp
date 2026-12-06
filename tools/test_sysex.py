"""Unit tests for sysex.py: the packing, the framing and the messages, against golden bytes that tests/unit/Lv2/
JpSysex_test.cpp checks as well (run by ctest as tools.unittest, or with python3 -m unittest discover -s tools). No
device needed."""

import sys
import unittest
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parent))
import sysex  # noqa: E402

# Golden messages (the same bytes in tests/unit/Lv2/JpSysex_test.cpp). The checksum of the restart message, by hand:
# (7C + 4A + 50 + 01 + 10 + 2A) mod 128 = 337 mod 128 = 0x51.
GOLDEN_RESTART = [0xF0, 0x7C, 0x4A, 0x50, 0x01, 0x10, 0x00, 0x00, 0x00, 0x00, 0x2A, 0x51, 0xF7]
GOLDEN_SWEEP_END = [0xF0, 0x7C, 0x4A, 0x50, 0x01, 0x03, 0x00, 0x00, 0x00, 0x00, 0x07, 0x00, 0x00, 0x00, 0x00, 0x01,
                    0x60, 0x00, 0x0A, 0x00, 0x0C, 0xF7]
# Progress(0x01020304, 0x1122334455667788, 440.0): the data 01 02 03 04 11 22 33 | 44 55 66 77 88 43 DC | 00 00; the
# second group has the top bits of 88 (byte 4) and DC (byte 6): 0x10 + 0x40 = 0x50.
GOLDEN_PROGRESS = [0xF0, 0x7C, 0x4A, 0x50, 0x01, 0x02, 0x00, 0x01, 0x02, 0x03, 0x04, 0x11, 0x22, 0x33, 0x50, 0x44, 0x55,
                   0x66, 0x77, 0x08, 0x43, 0x5C, 0x00, 0x00, 0x00, 0x76, 0xF7]


class PackTest(unittest.TestCase):
    def test_seven_bytes_become_eight(self):
        self.assertEqual(sysex.pack(bytes([0xFF] * 7)), [0x7F] + [0x7F] * 7)
        self.assertEqual(sysex.pack(bytes([0x80, 0x00, 0x81, 0x01, 0x00, 0x00, 0xFF])),
                         [0b1000101, 0, 0, 1, 1, 0, 0, 0x7F])

    def test_a_partial_group_has_its_own_top_bits_byte(self):
        self.assertEqual(sysex.pack(bytes([0x80, 0x01])), [0b01, 0, 1])
        self.assertEqual(sysex.pack(b""), [])
        self.assertEqual(len(sysex.pack(bytes(8))), 8 + 2)

    def test_unpack_reverses_pack_for_every_length(self):
        for length in range(0, 60):
            data = bytes((i * 37 + 0x80 * (i % 3 == 0)) & 0xFF for i in range(length))
            self.assertEqual(sysex.unpack(sysex.pack(data)), data, length)

    def test_unpack_refuses_malformed_input(self):
        self.assertIsNone(sysex.unpack([0x01]), "a top bits byte and no data")
        self.assertIsNone(sysex.unpack([0] * 8 + [0]), "a second group without data")
        self.assertIsNone(sysex.unpack([0, 0x80]), "a byte with its top bit set")


class FrameTest(unittest.TestCase):
    def test_golden_restart(self):
        self.assertEqual(sysex.to_bytes(sysex.Restart(42)), GOLDEN_RESTART)
        self.assertEqual(sysex.parse(GOLDEN_RESTART), sysex.Restart(42))

    def test_golden_sweep_end(self):
        message = sysex.SweepEnd(7, 0x0001_6000_0A00)
        self.assertEqual(sysex.to_bytes(message), GOLDEN_SWEEP_END)
        self.assertEqual(sysex.parse(GOLDEN_SWEEP_END), message)

    def test_golden_progress(self):
        message = sysex.Progress(0x01020304, 0x1122334455667788, 440.0)
        self.assertEqual(sysex.to_bytes(message), GOLDEN_PROGRESS)
        self.assertEqual(sysex.parse(GOLDEN_PROGRESS), message)

    def test_every_message_fits_and_survives_the_round_trip(self):
        messages = [sysex.Start(16777215, 6, 1, -20.0, 20.0, 20000.0, 5.0), sysex.Progress(3, 2 ** 40 + 5, 1234.5),
                    sysex.SweepEnd(0, 2 ** 64 - 1), sysex.Off(9, 0), sysex.Restart(0)]
        for message in messages:
            encoded = sysex.to_bytes(message)
            self.assertLessEqual(len(encoded), sysex.MAX_LENGTH)
            self.assertEqual(sysex.parse(encoded), message)

    def test_the_documented_lengths(self):
        self.assertEqual(len(sysex.to_bytes(sysex.Start(0, 0, 0, 0.0, 0.0, 0.0, 0.0))), 34)
        self.assertEqual(len(sysex.to_bytes(sysex.Progress(0, 0, 0.0))), 27)
        self.assertEqual(len(sysex.to_bytes(sysex.SweepEnd(0, 0))), 22)
        self.assertEqual(len(sysex.to_bytes(sysex.Off(0, 0))), 22)
        self.assertEqual(len(sysex.to_bytes(sysex.Restart(0))), 13)

    def test_a_message_longer_than_127_bytes_is_not_written(self):
        sysex.encode(sysex.TYPE_START, bytes(104))
        with self.assertRaises(ValueError):
            sysex.encode(sysex.TYPE_START, bytes(105))
        self.assertEqual(len(sysex.encode(sysex.TYPE_START, bytes(104))), sysex.MAX_LENGTH)

    def test_any_changed_byte_is_refused(self):
        message = sysex.to_bytes(sysex.Progress(3, 1000, 440.0))
        for i in range(len(message)):
            changed = list(message)
            changed[i] = 0xF8 if i in (0, len(message) - 1) else (changed[i] + 1) & 0x7F
            self.assertIsNone(sysex.parse(changed), i)

    def test_fragments_and_other_messages_are_refused(self):
        message = sysex.to_bytes(sysex.Progress(3, 1000, 440.0))
        self.assertIsNone(sysex.parse(message[:-1]))
        self.assertIsNone(sysex.parse(message[10:]))
        self.assertIsNone(sysex.parse([]))
        self.assertIsNone(sysex.parse([0x90, 60, 100]))

    def test_another_version_unknown_type_and_wrong_size_are_refused(self):
        body = [0x7C, 0x4A, 0x50, 0x02, sysex.TYPE_RESTART] + sysex.pack(bytes(4))
        self.assertIsNone(sysex.parse([0xF0] + body + [sysex.checksum(body), 0xF7]), "version 2")
        self.assertEqual(sysex.decode([0xF0] + body + [sysex.checksum(body), 0xF7])[0], 2)
        body = [0x7C, 0x4A, 0x50, sysex.VERSION, 0x55] + sysex.pack(bytes(4))
        self.assertIsNone(sysex.parse([0xF0] + body + [sysex.checksum(body), 0xF7]), "unknown type")
        self.assertIsNone(sysex.parse(sysex.encode(sysex.TYPE_RESTART, bytes(5))), "five bytes for a restart")

    def test_the_probe_test_message_is_not_one_of_these(self):
        import sysex_test_message
        self.assertIsNone(sysex.parse(sysex_test_message.make(1, 20)))


if __name__ == "__main__":
    unittest.main()
