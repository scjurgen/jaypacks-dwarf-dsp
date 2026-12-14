"""Unit tests for midi_play.py: reading files, playing them on a fake clock, releasing, choosing the port (run by
ctest as tools.unittest, or with python3 -m unittest discover -s tools). No device and no python-rtmidi needed."""

import struct
import sys
import unittest
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parent))
import midi_play  # noqa: E402

END = bytes([0x00, 0xFF, 0x2F, 0x00])


def smf(*tracks, file_format=1, division=100):
    header = b"MThd" + struct.pack(">IHHH", 6, file_format, len(tracks), division)
    return header + b"".join(b"MTrk" + struct.pack(">I", len(track)) + track for track in tracks)


class ReadTest(unittest.TestCase):
    def test_running_status_and_a_track_without_tempo_play_at_120(self):
        track = bytes([0x00, 0x91, 60, 100, 100, 62, 100, 100, 0xD1, 50, 100, 51]) + END
        events, length = midi_play.read_smf(smf(track))
        self.assertEqual([message for _, message in events],
                         [[0x91, 60, 100], [0x91, 62, 100], [0xD1, 50], [0xD1, 51]])
        self.assertEqual([at for at, _ in events], [0.0, 0.5, 1.0, 1.5])
        self.assertEqual(length, 1.5)

    def test_the_tempo_of_one_track_applies_to_all_and_tracks_merge_by_time(self):
        # 100 ticks per quarter: 0.5 s each until tick 100, then 1 s each.
        tempo = bytes([0x64, 0xFF, 0x51, 0x03, 0x0F, 0x42, 0x40]) + END
        notes = bytes([0x00, 0x90, 60, 90, 0x81, 0x48, 0x80, 60, 0]) + bytes([0x64, 0xFF, 0x2F, 0x00])
        events, length = midi_play.read_smf(smf(tempo, notes))
        self.assertEqual(events, [(0.0, [0x90, 60, 90]), (1.5, [0x80, 60, 0])])
        self.assertEqual(length, 2.5, "the rest before the end of track counts")

    def test_meta_and_system_exclusive_events_are_not_played(self):
        track = bytes([0x00, 0xFF, 0x03, 0x02, 0x41, 0x42, 0x00, 0xF0, 0x02, 0x7C, 0xF7, 0x00, 0xC0, 5]) + END
        events, _ = midi_play.read_smf(smf(track, file_format=0))
        self.assertEqual(events, [(0.0, [0xC0, 5])])

    def test_bad_files_are_refused(self):
        for data in (b"RIFF", smf(END, file_format=2), smf(END, division=0xE728), smf(bytes([0x00, 0x90, 60]))[:-1],
                     smf(bytes([0x00]))):
            with self.assertRaises(ValueError):
                midi_play.read_smf(data)


class FakeTime:
    def __init__(self):
        self.now = 10.0
        self.sent = []

    def clock(self):
        return self.now

    def sleep(self, seconds):
        self.now += seconds

    def send(self, message):
        self.sent.append((round(self.now - 10.0, 6), message))


class PlayTest(unittest.TestCase):
    EVENTS = [(0.0, [0x91, 60, 100]), (0.5, [0x81, 60, 0])]

    def test_events_at_their_times_then_the_release(self):
        time = FakeTime()
        midi_play.play(self.EVENTS, 2.0, time.send, clock=time.clock, sleep=time.sleep)
        self.assertEqual(time.sent[:2], [(0.0, [0x91, 60, 100]), (0.5, [0x81, 60, 0])])
        self.assertEqual(time.sent[2:], [(2.0, message) for message in midi_play.release_messages(set(), {1})])

    def test_loop_starts_again_after_the_length_and_an_interrupt_releases_the_sounding_note(self):
        time = FakeTime()

        def send(message):
            time.send(message)
            if len(time.sent) == 3:
                raise KeyboardInterrupt

        with self.assertRaises(KeyboardInterrupt):
            midi_play.play(self.EVENTS, 2.0, send, loop=True, clock=time.clock, sleep=time.sleep)
        self.assertEqual(time.sent[2], (2.0, [0x91, 60, 100]))
        self.assertEqual(time.sent[3], (2.0, [0x81, 60, 0]), "the note that sounded gets its note off")
        self.assertIn((2.0, [0xB1, 123, 0]), time.sent)
        self.assertIn((2.0, [0xE1, 0, 64]), time.sent)

    def test_a_file_without_length_cannot_loop(self):
        with self.assertRaises(ValueError):
            midi_play.play([], 0.0, lambda message: None, loop=True)


class PortTest(unittest.TestCase):
    NAMES = ["Bus 1", "Interface Port 1", "Interface Port 2"]

    def test_the_one_match(self):
        self.assertEqual(midi_play.find_port(self.NAMES, "Port 2"), 2)

    def test_none_or_several_are_refused(self):
        for wanted in ("Interface", "Other"):
            with self.assertRaises(ValueError):
                midi_play.find_port(self.NAMES, wanted)


if __name__ == "__main__":
    unittest.main()
