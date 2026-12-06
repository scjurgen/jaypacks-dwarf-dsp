#!/usr/bin/env python3
"""Measure how system exclusive (SysEx) messages travel through the Dwarf's MIDI paths, with the probe plugin.

Needs the probe plugin 0.2.0 or later installed (tools/jp.py deploy probe) and, for paths B and C, the MIDI
interface on the Mac (ESI MIDIMATE eX, USB to DIN) cabled to the Dwarf's DIN input and output, and python-rtmidi
(requirements.txt, .venv). Saves the loaded pedalboard, empties the graph and runs the test messages of
plugins/probe/ProbePedal.h (tools/sysex_test_message.py: sequence number, position-dependent payload, checksum) over
three paths, each time into a freshly loaded probe:
  A  inside the device: ALSA sequencer, jackd's bridge, mod-midi-merger, probe (alsa_midi_send.py runs on the device),
  B  Mac, interface, DIN input of the Dwarf (ttymidi), merger, probe,
  C  probe, mod-midi-broadcaster, ttymidi, DIN output, interface, Mac (the probe's sysexBurst writes the messages).
Sizes 10 to 4096 bytes, at three spacings each: on A 100, 10 and 1 ms, on B and C 2, 1 and 0.5 times the time that
the message needs on a DIN cable (10 bits per byte at 31250 baud; on C at most 1000 ms, the largest burstInterval of
the probe). The probe's counters (A, B) or the Mac's own count of what arrived (C) tell, per run, whether every
message arrived whole and once ("clean"), was cut in pieces ("split"), was lost ("lost") or damaged. Which Mac port
of the interface is cabled is found by trying. The measurement is reported, not judged: only that the shortest
messages of path A arrive is a check. The table is also written to build-dwarf/scratch/sysex_check.txt.
Then leaves the probe loaded (with --restore: reloads the previous pedalboard).

Usage:
  sysex_check.py [--restore]
"""

import argparse
import sys
import time
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parent))
import devicetest  # noqa: E402
import modui  # noqa: E402

sys.path.insert(0, str(Path(__file__).resolve().parent.parent))
import sysex_test_message as sx  # noqa: E402

try:
    import rtmidi
except ImportError:
    rtmidi = None

URI = devicetest.URI_BASE + "probe"
INSTANCE = "probe"
INTERFACE = "ESI MIDIMATE eX"
SETTLE = 0.6
A_INTERVALS_MS = (100.0, 10.0, 1.0)
DIN_FACTORS = (2.0, 1.0, 0.5)
COUNTERS = ("sysexEvents", "sysexBytes", "sysexLength", "sysexGood", "sysexBad", "sysexGaps", "sysexSeq", "sysexSent",
            "midiDropped")


def fresh_probe(graph, to_din_output=False):
    """Loads a new probe (its counters start at 0) with the board's MIDI input wired to it, and with to_din_output its
    MIDI output wired to the Dwarf's MIDI output. The values the reader still holds are forgotten: mod-ui does not
    report an output that stays at its initial 0."""
    modui.reset()
    graph.reader.values.clear()
    modui.add_plugin(INSTANCE, URI)
    modui.connect("midi_merger_out", f"{INSTANCE}/midiIn")
    if to_din_output:
        modui.connect(f"{INSTANCE}/midiOut", "midi_broadcaster_in")
    graph.reader.poll(1.0)


def counters(graph):
    """The probe's SysEx counters; an output mod-ui never reported is 0."""
    return {name: graph.out(INSTANCE, name) or 0.0 for name in COUNTERS}


def wait_for_events(graph, count, limit):
    """Waits until the probe has counted count events (at most limit seconds), then a little longer for events that
    should not come (pieces)."""
    graph.reader.wait_for(INSTANCE, "sysexEvents", lambda value: value >= count, limit)
    graph.reader.poll(SETTLE)


class MacReceiver:
    """A Mac MIDI input port that keeps every message, SysEx included, with its arrival time."""

    def __init__(self, index):
        self.midi = rtmidi.MidiIn()
        self.midi.ignore_types(sysex=False, timing=True, active_sense=True)
        self.midi.set_callback(self.arrived)
        self.midi.open_port(index)
        self.messages = []

    def arrived(self, event, _data=None):
        self.messages.append((time.monotonic(), list(event[0])))

    def clear(self):
        self.messages.clear()

    def close(self):
        self.midi.cancel_callback()
        self.midi.close_port()
        self.midi.delete()


def interface_ports(midi):
    """Indexes of the interface's ports of an rtmidi input or output object."""
    return [index for index, name in enumerate(midi.get_ports()) if INTERFACE in name]


class Table:
    """The rows of the report: one line per run."""

    HEADER = (f"{'path':4} {'size':>5} {'spacing ms':>10} {'sent':>4} {'events':>6} {'good':>4} {'bad':>4} "
              f"{'gaps':>4} {'dropped':>7} {'bytes/s':>8} {'jitter ms':>9}  verdict")

    def __init__(self):
        self.rows = []
        self.lines = [self.HEADER]

    def add(self, path, size, interval, sent, events, good, bad, gaps, dropped, rate, jitter):
        word = sx.verdict(sent, events, good, bad, gaps)
        self.rows.append((path, size, word))
        rate_text = "-" if rate is None else f"{rate:.0f}"
        jitter_text = "-" if jitter is None else f"{jitter * 1000:.1f}"
        self.lines.append(f"{path:4} {size:5d} {interval:10.1f} {sent:4d} {events:6.0f} {good:4.0f} {bad:4.0f} "
                          f"{gaps:4.0f} {dropped:7.0f} {rate_text:>8} {jitter_text:>9}  {word}")
        print(self.lines[-1], flush=True)
        return word

    def sizes(self, path):
        return [(size, word) for row_path, size, word in self.rows if row_path == path]


def run_a(graph, table, size, interval):
    """Path A: the messages come from the ALSA sequencer on the device."""
    interval, count = sx.plan(interval, None)
    fresh_probe(graph)
    messages = [(round(k * interval), sx.make(k, size)) for k in range(count)]
    report = modui.midi_send(messages)
    wait_for_events(graph, count, count * interval / 1000.0 + 3.0)
    now = counters(graph)
    sent = int(report.split()[1])  # "sent N failed M"
    table.add("A", size, interval, sent, now["sysexEvents"], now["sysexGood"], now["sysexBad"], now["sysexGaps"],
              now["midiDropped"], None, None)


def run_b(graph, table, out, size, interval):
    """Path B: the messages come from the Mac, through the interface."""
    interval, count = sx.plan(interval, None)
    fresh_probe(graph)
    start = time.monotonic()
    for k in range(count):
        wait = start + k * interval / 1000.0 - time.monotonic()
        if wait > 0:
            time.sleep(wait)
        out.send_message(sx.make(k, size))
    duration = count * interval / 1000.0 + sx.wire_ms(size) / 1000.0
    wait_for_events(graph, count, duration + 3.0)
    now = counters(graph)
    last = graph.reader.values.get((INSTANCE, "sysexBytes"))
    rate = None
    if last is not None and last[1] > start and now["sysexBytes"] > 0:
        rate = now["sysexBytes"] / (last[1] - start)
    table.add("B", size, interval, count, now["sysexEvents"], now["sysexGood"], now["sysexBad"], now["sysexGaps"],
              now["midiDropped"], rate, None)


def run_c(graph, table, receiver, size, interval):
    """Path C: the probe writes a burst, the Mac listens."""
    interval, count = sx.plan(interval)
    fresh_probe(graph, to_din_output=True)
    receiver.clear()
    for symbol, value in (("burstCount", count), ("burstLength", size), ("burstInterval", interval)):
        graph.ws.param_set(INSTANCE, symbol, value)
    graph.reader.poll(0.3)
    graph.ws.param_set(INSTANCE, "sysexBurst", 1)
    end = time.monotonic() + count * interval / 1000.0 + sx.wire_ms(size) / 1000.0 + 3.0
    while time.monotonic() < end and len(receiver.messages) < count:
        graph.reader.poll(0.05)
    graph.reader.poll(SETTLE + 2 * sx.wire_ms(size) / 1000.0)
    tally = sx.Tally()
    for _, message in receiver.messages:
        tally.feed(message)
    now = counters(graph)
    arrivals = [arrival for arrival, _ in receiver.messages]
    statistics = sx.gap_statistics(arrivals)
    rate = sx.throughput(arrivals, [len(message) for _, message in receiver.messages])
    table.add("C", size, interval, int(now["sysexSent"]), tally.events, tally.good, tally.bad, tally.gaps,
              now["midiDropped"], rate, None if statistics is None else statistics[1])


def find_mac_output(graph, check):
    """The Mac output port of the interface whose notes reach the Dwarf, or None."""
    midi = rtmidi.MidiOut()
    found = None
    for index in interface_ports(midi):
        name = midi.get_ports()[index]
        fresh_probe(graph)
        port = rtmidi.MidiOut()
        port.open_port(index)
        for _ in range(3):
            port.send_message([0x90, 60, 100])
            time.sleep(0.05)
        graph.reader.poll(SETTLE)
        reached = graph.out(INSTANCE, "midiEvents") or 0.0
        port.close_port()
        port.delete()
        check.info(f"Mac output '{name}': {reached:.0f} of 3 notes reached the probe")
        if reached > 0 and found is None:
            found = index
    midi.delete()
    return found


def find_mac_input(graph, check, out_index):
    """A receiver on the Mac input port of the interface that hears the Dwarf's MIDI output, or None. A note is sent
    from the Mac through the probe to the DIN output (a SysEx burst could not tell a missing cable from the SysEx
    that ttymidi drops)."""
    probe = rtmidi.MidiIn()
    names = probe.get_ports()
    indexes = interface_ports(probe)
    probe.delete()
    receivers = [(index, MacReceiver(index)) for index in indexes]
    fresh_probe(graph, to_din_output=True)
    out = rtmidi.MidiOut()
    out.open_port(out_index)
    for _ in range(3):
        out.send_message([0x90, 60, 100])
        time.sleep(0.05)
    graph.reader.poll(SETTLE)
    out.close_port()
    out.delete()
    found = None
    for index, receiver in receivers:
        check.info(f"Mac input '{names[index]}': {len(receiver.messages)} of 3 notes from the probe")
        if receiver.messages and found is None:
            found = receiver
        else:
            receiver.close()
    return found


def summary(table, path, check):
    rows = table.sizes(path)
    if not rows:
        return
    largest = sx.largest_clean(rows)
    words = sorted({word for _, word in rows if word != "clean"})
    check.info(f"path {path}: every run clean up to {largest if largest else 'no size'} bytes"
               + (f"; seen: {', '.join(words)}" if words else "; all runs clean"))


def run(restore):
    if not modui.plugin_installed(URI):
        print(f"sysex_check: {URI} is not installed (tools/jp.py deploy probe)")
        return 1
    check = devicetest.Check()
    table = Table()
    receiver = None
    with modui.preserved_pedalboard(restore) as board:
        print(f"sysex_check: saved pedalboard {board or '(none)'}")
        graph = devicetest.Graph()
        try:
            print(Table.HEADER)
            for interval in A_INTERVALS_MS:
                for size in sx.SIZES:
                    run_a(graph, table, size, interval)
            shortest = [word for size, word in table.sizes("A") if size in (10, 64)]
            check.record(all(word == "clean" for word in shortest),
                         f"path A: messages of 10 and 64 bytes arrive whole at every spacing ({shortest})")

            if rtmidi is None:
                check.info("python-rtmidi is not installed (dev-scripts/dev-venv.sh): paths B and C skipped")
            elif not interface_ports(rtmidi.MidiOut()):
                check.info(f"no MIDI interface '{INTERFACE}' on the Mac: paths B and C skipped")
            else:
                out_index = find_mac_output(graph, check)
                if out_index is None:
                    check.info("no output port of the interface reaches the Dwarf: path B skipped "
                               "(DIN cable, mod-ui MIDI settings)")
                else:
                    out = rtmidi.MidiOut()
                    out.open_port(out_index)
                    for factor in DIN_FACTORS:
                        for size in sx.SIZES:
                            run_b(graph, table, out, size, factor * sx.wire_ms(size))
                    out.close_port()
                    out.delete()
                    receiver = find_mac_input(graph, check, out_index)
                    if receiver is None:
                        check.info("no input port of the interface hears the Dwarf: path C skipped (DIN cable)")
                    else:
                        for factor in DIN_FACTORS:
                            for size in sx.SIZES:
                                run_c(graph, table, receiver, size, factor * sx.wire_ms(size))
            for path in "ABC":
                summary(table, path, check)
        finally:
            if receiver is not None:
                receiver.close()
            graph.close()
    devicetest.SCRATCH.mkdir(parents=True, exist_ok=True)
    (devicetest.SCRATCH / "sysex_check.txt").write_text("\n".join(table.lines) + "\n")
    return check.report("sysex_check")


def main(argv=None):
    parser = argparse.ArgumentParser(description=__doc__.split("\n")[0])
    parser.add_argument("--restore", action="store_true", help="reload the previous pedalboard afterwards")
    arguments = parser.parse_args(argv)
    return run(arguments.restore)


if __name__ == "__main__":
    sys.exit(main())
