"""Unit tests for the choice of a device test's steps (devicetest.select_steps; run by ctest as tools.unittest, or
with python3 -m unittest discover -s tools). No device needed."""

import sys
import time
import unittest
from pathlib import Path
from unittest import mock

sys.path.insert(0, str(Path(__file__).resolve().parent))
sys.path.insert(0, str(Path(__file__).resolve().parent / "device_tests"))
import devicetest  # noqa: E402
import rotor  # noqa: E402
import smoke  # noqa: E402
import test_status  # noqa: E402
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


class SmokeTest(unittest.TestCase):
    GOOD = [("outL", 0.0, 0.0, -20.0), ("outR", 0.0, 0.0, -240.0)]

    def failures(self, readings, need_sound=True):
        check = devicetest.Check()
        smoke.judge(check, "defaults", readings, need_sound)
        return check.failed

    def test_one_loud_and_clean_output_passes(self):
        self.assertEqual(self.failures(self.GOOD), 0)

    def test_faults_fail(self):
        for readings in ([("out", 1.0, 0.0, -20.0)], [("out", 0.0, 3.0, -20.0)], [("out", None, None, None)],
                         [("out", 0.0, 0.0, -240.0)]):
            self.assertGreater(self.failures(readings), 0, readings)

    def test_silence_is_accepted_where_no_sound_is_asked_for(self):
        self.assertEqual(self.failures([("out", 0.0, 0.0, -240.0)], need_sound=False), 0)

    def test_the_wiring_comes_from_the_blueprint(self):
        self.assertEqual(smoke.wiring(smoke.blueprint("jayswah")), (["in"], ["out"], False))
        self.assertEqual(smoke.wiring(smoke.blueprint("morphexsynth")), ([], ["outL", "outR"], True))
        self.assertEqual(smoke.wiring(smoke.blueprint("rotormotor")), ([], [], False))

    def test_every_plugin_has_a_meter_per_output(self):
        for path in (smoke.REPO_DIR / "plugins").glob("*/*.json"):
            if path.stem == path.parent.name:
                _, outputs, _ = smoke.wiring(smoke.blueprint(path.stem))
                self.assertLessEqual(len(outputs), len(smoke.METERS), path.stem)

    def test_maxima_leave_out_the_ports_the_host_fills(self):
        values = smoke.maxima(smoke.blueprint("shipahoy"))
        self.assertNotIn("hostTempo", values)
        self.assertNotIn("transport", values)
        self.assertEqual(smoke.maxima(smoke.blueprint("jayswah"))["type"], 4)


class XrunCountTest(unittest.TestCase):
    class Reader:
        """Hands out one prepared batch of messages per poll, stamped with the time of the poll."""

        def __init__(self, batches):
            self.batches = list(batches)
            self.log = []

        def poll(self, seconds):
            for message in (self.batches.pop(0) if self.batches else []):
                self.log.append((time.monotonic(), message))
            time.sleep(seconds)

    def test_the_last_count_includes_what_was_waiting(self):
        reader = self.Reader([["stats 10.0 3"], ["stats 10.0 4"]])
        reader.poll(0.0)
        self.assertEqual(devicetest.last_xruns(reader), 4)

    def test_the_next_count_is_not_one_that_was_waiting(self):
        reader = self.Reader([["stats 10.0 3"], ["output_set x"], ["stats 10.0 5"]])
        self.assertEqual(devicetest.next_xruns(reader), 5)

    def test_no_stats_message_is_an_error(self):
        with self.assertRaises(devicetest.modui.DeviceError):
            devicetest.next_xruns(self.Reader([]), timeout=0.2)


class ReportTest(unittest.TestCase):
    def test_a_check_with_a_prefix_prints_at_once_and_reports_only_the_verdict(self):
        with mock.patch("builtins.print") as shown:
            check = devicetest.Check("test_a")
            check.below("x", 1.0, 2.0)
            self.assertEqual(shown.call_args.args[0], "test_a: ok   x = 1.0 (expected < 2.0)")
            self.assertEqual(check.report("test_a"), 0)
        self.assertEqual(shown.call_count, 2)

    def test_the_status_page_reads_the_lines_of_a_check(self):
        with mock.patch("builtins.print") as shown:
            check = devicetest.Check("test_a")
            check.cpu("the idle synth", 4.14)
            check.near("y", 1.0, 2.0, 0.1)
        cpu, failed = (call.args[0] for call in shown.call_args_list)
        self.assertEqual(test_status.CPU.match(cpu).groups(), ("the idle synth", "4.1"))
        self.assertEqual(test_status.CHECK.match(failed).group(1), "FAIL")
        self.assertIsNone(test_status.CHECK.match(cpu))
        self.assertEqual(check.failed, 1)  # the CPU reading is never a check

    def test_a_port_of_a_system_effect_does_not_count(self):
        ports = {"effect_3:in": [], "effect_9994:in": [], "system:capture_1": []}
        self.assertEqual(rotor.port_named(ports, "in"), "effect_3:in")


class JudgeXrunsTest(unittest.TestCase):
    """The rule of devicetest.judge_xruns() on made-up logs: one stats message per second from 0 s on."""

    def judged(self, counts, disturbances=(), since=None, arrivals=None):
        """(failed checks, printed lines) for the xrun counts of the messages."""
        arrivals = arrivals or range(len(counts))
        log = [(float(at), f"stats 20.0 {count}") for at, count in zip(arrivals, counts)]
        check = devicetest.Check()
        devicetest.judge_xruns(check, log, since, disturbances=disturbances)
        return check.failed, "\n".join(check.lines)

    def test_an_xrun_with_nothing_changing_fails(self):
        self.assertEqual(self.judged([3, 3, 3])[0], 0)
        failed, lines = self.judged([3, 3, 4])
        self.assertEqual(failed, 1)
        self.assertIn("1 xruns at 2.0 s: not allowed for", lines)

    def test_an_xrun_before_the_judged_time_is_only_reported(self):
        failed, lines = self.judged([3, 4, 4, 4], since=1.5)
        self.assertEqual(failed, 0)
        self.assertIn("whole run 3 -> 4", lines)

    def test_one_xrun_at_an_action_passes_and_is_shown(self):
        for kind in ("graph change", "MIDI sender", devicetest.RECORDING):
            failed, lines = self.judged([0, 0, 1, 1, 1], [(kind, 1.2, 1.3)])
            self.assertEqual(failed, 0, kind)
            self.assertIn(f"1 xruns at 2.0 s: {kind}", lines)

    def test_an_xrun_long_after_an_action_fails(self):
        self.assertEqual(self.judged([0, 0, 0, 0, 1], [("graph change", 1.2, 1.3)])[0], 1)

    def test_changes_and_midi_share_one_xrun_per_test(self):
        actions = [("graph change", 1.2, 1.3), ("MIDI sender", 5.2, 5.3)]
        self.assertEqual(self.judged([0, 0, 1, 1, 1, 1, 2, 2], actions)[0], 1)

    def test_every_recording_has_its_own_xrun_but_only_one(self):
        actions = [(devicetest.RECORDING, 1.2, 1.3), (devicetest.RECORDING, 5.2, 5.3)]
        self.assertEqual(self.judged([0, 0, 1, 1, 1, 1, 2, 2], actions)[0], 0)
        self.assertEqual(self.judged([0, 0, 2, 2, 2, 2, 2, 2], actions)[0], 1)

    def test_messages_that_waited_during_a_recording_belong_to_it(self):
        # blocked from 1.2 to 5 s, the Mac computes until 9 s, then the waiting messages are read together
        failed, _ = self.judged([0, 0, 0, 1, 1, 1], [(devicetest.RECORDING, 1.2, 5.0)],
                                arrivals=[0, 1, 9.0, 9.01, 9.02, 10.0])
        self.assertEqual(failed, 0)

    def test_an_action_that_never_ended_lasts_to_the_end(self):
        self.assertEqual(self.judged([0, 0, 0, 1], [("graph change", 1.2, None)])[0], 0)

    def test_without_stats_messages_the_check_fails(self):
        self.assertEqual(self.judged([])[0], 1)


class RecordingTest(unittest.TestCase):
    def test_a_recording_is_noted_as_a_disturbance(self):
        with mock.patch.object(devicetest.modui, "disturbances", []) as noted, \
                mock.patch.object(devicetest.modui, "ssh_bytes", side_effect=devicetest.modui.DeviceError("gone")):
            with self.assertRaises(devicetest.modui.DeviceError):
                rotor.record(["effect_1:out"])
            self.assertEqual([entry[0] for entry in noted], [devicetest.RECORDING])
            self.assertIsNotNone(noted[0][2])  # ended, although the recording failed


if __name__ == "__main__":
    unittest.main()
