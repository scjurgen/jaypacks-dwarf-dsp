#!/usr/bin/env python3
"""Play a Standard MIDI File from the Mac to a MIDI output port, for instance the interface that is cabled to the
Dwarf's DIN input (MIDI Association, "Standard MIDI Files", RP-001).

The file is sent as it is: every channel message on its channel, at its time (the tempo map of the file). System
exclusive and meta events are not sent. With --loop the file starts again after its end of track, so a rest at the
end of the file is kept. However the run ends (end of file, Ctrl-C, kill), every sounding note gets a note off and
every used channel sustain off, all notes off (CC 123), pressure 0 and pitch bend centre.

Usage:
  midi_play.py --list
  midi_play.py --port NAME FILE [--loop]

NAME is a part of the port name that matches exactly one output. Needs python-rtmidi (requirements.txt, .venv);
reading a file (read_smf) needs only the standard library.
"""

import argparse
import signal
import struct
import sys
import time

DEFAULT_TEMPO_US = 500000  # microseconds per quarter note when the file sets none (RP-001)


def read_quantity(data, position):
    """A variable length quantity: (value, position behind it)."""
    value = 0
    while True:
        byte = data[position]
        position += 1
        value = (value << 7) | (byte & 0x7F)
        if byte < 0x80:
            return value, position


def read_track(data):
    """One MTrk body: ([(tick, message)], [(tick, tempo_us)], end tick). message is a list of 2 or 3 bytes."""
    messages, tempos = [], []
    tick, position, status = 0, 0, 0
    while position < len(data):
        delta, position = read_quantity(data, position)
        tick += delta
        if data[position] >= 0x80:
            status = data[position]
            position += 1
        if status == 0xFF:
            kind = data[position]
            length, position = read_quantity(data, position + 1)
            if kind == 0x51 and length == 3:
                tempos.append((tick, int.from_bytes(data[position:position + 3], "big")))
            position += length
            if kind == 0x2F:
                break
        elif status in (0xF0, 0xF7):
            length, position = read_quantity(data, position)
            position += length
        elif 0x80 <= status < 0xF0:
            size = 1 if status & 0xF0 in (0xC0, 0xD0) else 2
            if position + size > len(data):
                raise ValueError("the file ends inside an event")
            messages.append((tick, [status] + list(data[position:position + size])))
            position += size
        else:
            raise ValueError(f"unexpected status byte 0x{status:02X}")
    return messages, tempos, tick


def read_smf(data):
    """The bytes of a file of format 0 or 1: ([(seconds, message)] in playing order, length in seconds)."""
    if data[:4] != b"MThd" or len(data) < 14:
        raise ValueError("not a Standard MIDI File")
    size, file_format, _, division = struct.unpack(">IHHH", data[4:14])
    if file_format > 1:
        raise ValueError("format 2 files are not supported")
    if division & 0x8000 or division == 0:
        raise ValueError("only files with ticks per quarter note are supported")
    messages, tempos, end = [], [], 0
    position = 8 + size
    try:
        while position + 8 <= len(data):
            kind = data[position:position + 4]
            length = struct.unpack(">I", data[position + 4:position + 8])[0]
            body = data[position + 8:position + 8 + length]
            position += 8 + length
            if kind != b"MTrk":
                continue
            track_messages, track_tempos, track_end = read_track(body)
            messages += track_messages
            tempos += track_tempos
            end = max(end, track_end)
    except IndexError:
        raise ValueError("the file ends inside an event") from None
    messages.sort(key=lambda entry: entry[0])  # stable: events of one tick keep their track and file order
    tempos.sort(key=lambda entry: entry[0])

    def seconds(tick):
        total, last, tempo = 0.0, 0, DEFAULT_TEMPO_US
        for change, value in tempos:
            if change >= tick:
                break
            total += (change - last) * tempo / (division * 1e6)
            last, tempo = change, value
        return total + (tick - last) * tempo / (division * 1e6)

    return [(seconds(tick), message) for tick, message in messages], seconds(end)


def release_messages(sounding, channels):
    """What silences a receiver after the player stopped: sounding is {(channel, note)}, channels the used ones."""
    messages = [[0x80 | channel, note, 0] for channel, note in sorted(sounding)]
    for channel in sorted(channels):
        messages += [[0xB0 | channel, 64, 0], [0xB0 | channel, 123, 0], [0xD0 | channel, 0], [0xE0 | channel, 0, 64]]
    return messages


def play(events, length, send, loop=False, clock=time.monotonic, sleep=time.sleep):
    """Sends the events at their times with send(message), again and again with loop. Releases on every way out."""
    if loop and length <= 0.0:
        raise ValueError("a file without a length cannot be looped")
    sounding, channels = set(), set()
    start = clock()

    def wait_until(offset):
        remaining = start + offset - clock()
        if remaining > 0:
            sleep(remaining)

    try:
        while True:
            for offset, message in events:
                wait_until(offset)
                channel = message[0] & 0x0F
                kind = message[0] & 0xF0
                channels.add(channel)
                if kind == 0x90 and message[2] > 0:
                    sounding.add((channel, message[1]))
                elif kind in (0x80, 0x90):
                    sounding.discard((channel, message[1]))
                send(message)
            wait_until(length)
            if not loop:
                return
            start += length
    finally:
        for message in release_messages(sounding, channels):
            send(message)


def find_port(names, wanted):
    """Index of the one port whose name contains wanted."""
    found = [index for index, name in enumerate(names) if wanted in name]
    if len(found) != 1:
        listing = ", ".join(f"'{name}'" for name in names) or "none"
        raise ValueError(f"'{wanted}' matches {len(found)} of the outputs: {listing}")
    return found[0]


def interrupt(*_):
    raise KeyboardInterrupt


def main(argv=None):
    parser = argparse.ArgumentParser(description="Play a MIDI file to a MIDI output port.")
    parser.add_argument("file", nargs="?", help="Standard MIDI File, format 0 or 1")
    parser.add_argument("--port", help="part of the output port's name")
    parser.add_argument("--loop", action="store_true", help="start again after the end of the file")
    parser.add_argument("--list", action="store_true", help="list the output ports")
    args = parser.parse_args(argv)

    try:
        import rtmidi
    except ImportError:
        sys.exit("python-rtmidi is not installed: run dev-scripts/dev-venv.sh and use .venv/bin/python")
    output = rtmidi.MidiOut()
    names = output.get_ports()
    if args.list:
        print("\n".join(names))
        return 0
    if not args.file or not args.port:
        parser.error("FILE and --port are needed")
    try:
        with open(args.file, "rb") as handle:
            events, length = read_smf(handle.read())
        output.open_port(find_port(names, args.port))
        print(f"{args.file}: {len(events)} messages, {length:.1f} s{', looping (Ctrl-C stops)' if args.loop else ''}",
              flush=True)
        signal.signal(signal.SIGTERM, interrupt)
        play(events, length, output.send_message, args.loop)
    except (OSError, ValueError) as error:
        sys.exit(str(error))
    except KeyboardInterrupt:
        print("stopped")
    finally:
        time.sleep(0.2)  # the release messages leave before the port closes
        output.close_port()
    return 0


if __name__ == "__main__":
    sys.exit(main())
