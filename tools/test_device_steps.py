"""Unit tests for the choice of a device test's steps (devicetest.select_steps; run by ctest as tools.unittest, or
with python3 -m unittest discover -s tools). No device needed."""

import sys
import unittest
from pathlib import Path
from unittest import mock

sys.path.insert(0, str(Path(__file__).resolve().parent))
sys.path.insert(0, str(Path(__file__).resolve().parent / "device_tests"))
import devicetest  # noqa: E402
import test_morphexsynth  # noqa: E402

NAMES = ("cpu", "tones", "zone")


class SelectStepsTest(unittest.TestCase):
    def test_nothing_wanted_means_all(self):
        self.assertEqual(devicetest.select_steps(None, NAMES), ["cpu", "tones", "zone"])

    def test_the_chosen_steps_run_in_the_order_of_the_test(self):
        self.assertEqual(devicetest.select_steps("zone, cpu", NAMES), ["cpu", "zone"])

    def test_an_unknown_or_an_empty_choice_is_refused(self):
        for wanted in ("tone", "zone,all", "", ","):
            with self.assertRaises(ValueError, msg=wanted):
                devicetest.select_steps(wanted, NAMES)

    def test_the_steps_of_morphexsynth_have_distinct_names(self):
        self.assertEqual(len(set(test_morphexsynth.STEPS)), len(test_morphexsynth.STEPS))


class OutputsTest(unittest.TestCase):
    def test_the_synth_under_test_is_audible_by_default(self):
        self.assertTrue(test_morphexsynth.audible)

    def test_the_audio_outputs_are_connected_when_audible_only(self):
        for audible in (False, True):
            with mock.patch.object(test_morphexsynth, "audible", audible), \
                    mock.patch.object(test_morphexsynth.modui, "add_plugin"), \
                    mock.patch.object(test_morphexsynth.modui, "connect") as connect:
                test_morphexsynth.wire_synth()
            targets = [call.args[1] for call in connect.call_args_list]
            self.assertEqual("playback_1" in targets and "playback_2" in targets, audible)
            self.assertIn("meter/signal", targets)


if __name__ == "__main__":
    unittest.main()
