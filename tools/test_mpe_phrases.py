"""Unit tests for mpe_phrases.py: every phrase reads back with midi_play.read_smf, follows the MPE zone and fits a
DIN MIDI cable (run by ctest as tools.unittest, or with python3 -m unittest discover -s tools). No device needed."""

import sys
import unittest
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parent))
import midi_play  # noqa: E402
import mpe_phrases  # noqa: E402

DIN_BYTES_PER_SECOND = 3125  # 31250 baud, 10 bits per byte


def read(name):
    return midi_play.read_smf(mpe_phrases.PHRASES[name]().to_bytes())


class PhraseTest(unittest.TestCase):
    def test_every_note_has_a_member_channel_of_its_own_and_its_values_first(self):
        for name in mpe_phrases.PHRASES:
            events, _ = read(name)
            sounding, seen = {}, {}
            for _, message in events:
                kind, channel = message[0] & 0xF0, message[0] & 0x0F
                self.assertIn(channel, mpe_phrases.MEMBERS, name)
                if kind == 0x90:
                    self.assertNotIn(channel, sounding, f"{name}: two notes on channel {channel + 1}")
                    self.assertEqual(seen.get(channel), {0xE0, 0xB0, 0xD0}, f"{name}: values before the note on")
                    sounding[channel] = message[1]
                elif kind == 0x80:
                    self.assertEqual(sounding.pop(channel), message[1], name)
                    seen[channel] = set()
                else:
                    seen.setdefault(channel, set()).add(kind)
            self.assertEqual(sounding, {}, f"{name}: a note is left on")

    def test_every_window_of_100_ms_fits_the_cable(self):
        for name in mpe_phrases.PHRASES:
            events, _ = read(name)
            first, used = 0, 0
            for at, message in events:
                used += len(message)
                while events[first][0] <= at - 0.1:
                    used -= len(events[first][1])
                    first += 1
                self.assertLessEqual(used, DIN_BYTES_PER_SECOND // 10, f"{name} at {at:.2f} s")

    def test_each_phrase_moves_its_controller_and_ends_with_a_rest(self):
        moved = {"pressure": 0xD0, "slide": 0xB0, "bend": 0xE0}
        for name, kind in moved.items():
            events, _ = read(name)
            values = {tuple(message[1:]) for _, message in events if message[0] & 0xF0 == kind}
            self.assertGreater(len(values), 20, name)
        for name in mpe_phrases.PHRASES:
            events, length = read(name)
            self.assertAlmostEqual(length - events[-1][0], mpe_phrases.TAIL, places=2, msg=name)

    def test_the_bend_is_written_for_twelve_semitones_and_limited(self):
        self.assertEqual(mpe_phrases.pitch_bend(1, 0.0), [0xE1, 0, 64])
        self.assertEqual(mpe_phrases.pitch_bend(1, 6.0), [0xE1, 0, 96])
        self.assertEqual(mpe_phrases.pitch_bend(1, 12.0), [0xE1, 127, 127])
        self.assertEqual(mpe_phrases.pitch_bend(1, -40.0), [0xE1, 0, 0])


if __name__ == "__main__":
    unittest.main()
