"""The SysEx messages between the jaypacks test plugins and the Mac (docs/midi-sysex.md), Python side. The C++ side is
lv2/JpSysex.h; both are tested against the same golden messages.

  F0 7C 4A 50 vv tt p0 ... pn-1 cc F7

7C is the MIDI 1.0 ID for public products without financial gain, 4A 50 is "JP", vv the format version (VERSION), tt
the message type, p0 ... the data of the message packed 7 bytes into 8 (pack()), cc the sum of the bytes from 7C to
the last packed byte, modulo 128. A message is at most MAX_LENGTH (127) bytes. Numbers are big-endian, floats are IEEE
754 single precision.

Standard library only.
"""

import struct
from dataclasses import dataclass

HEADER = (0xF0, 0x7C, 0x4A, 0x50)
END = 0xF7
VERSION = 1
MAX_LENGTH = 127
OVERHEAD = len(HEADER) + 2 + 2  # header, version and type, checksum and F7

TYPE_START = 0x01
TYPE_PROGRESS = 0x02
TYPE_SWEEP_END = 0x03
TYPE_OFF = 0x04
TYPE_RESTART = 0x10


def pack(data):
    """Bytes of any value as 7-bit bytes: per group of up to 7 data bytes one byte with their top bits (bit i for
    byte i), then the data bytes without their top bit. n data bytes give n + ceil(n / 7) bytes."""
    packed = []
    for start in range(0, len(data), 7):
        group = data[start:start + 7]
        packed.append(sum((byte >> 7) << i for i, byte in enumerate(group)))
        packed.extend(byte & 0x7F for byte in group)
    return packed


def unpack(packed):
    """The data bytes of pack(), or None if a byte has its top bit set or a group has a top-bits byte and no data."""
    data = []
    for start in range(0, len(packed), 8):
        group = packed[start:start + 8]
        if len(group) < 2 or any(byte >= 0x80 for byte in group):
            return None
        data.extend((byte & 0x7F) | (((group[0] >> i) & 1) << 7) for i, byte in enumerate(group[1:]))
    return bytes(data)


def checksum(body):
    """Sum of the bytes from the ID to the last packed byte, modulo 128."""
    return sum(body) & 0x7F


def encode(message_type, data):
    """The SysEx message of a type with this data, as a list of bytes."""
    packed = pack(data)
    if OVERHEAD + len(packed) > MAX_LENGTH:
        raise ValueError(f"{len(data)} data bytes do not fit into {MAX_LENGTH} bytes")
    body = [HEADER[1], HEADER[2], HEADER[3], VERSION, message_type] + packed
    return [HEADER[0]] + body + [checksum(body), END]


def decode(message):
    """(version, type, data) of a well-formed message, or None: wrong header, length, end, a byte with its top bit
    set, a wrong checksum or a malformed packing. The version is not judged here."""
    size = len(message)
    if size < OVERHEAD or size > MAX_LENGTH or tuple(message[:4]) != HEADER or message[-1] != END:
        return None
    if any(byte >= 0x80 for byte in message[1:-1]) or message[-2] != checksum(message[1:-2]):
        return None
    data = unpack(list(message[6:-2]))
    return None if data is None else (message[4], message[5], data)


@dataclass(frozen=True)
class Start:
    """A sweep or tone starts: what the generator is set to."""
    restart_id: int
    waveform: int
    sweep_mode: int
    level: float
    frequency: float
    sweep_end: float
    sweep_time: float

    TYPE = TYPE_START
    FORMAT = ">IBBffff"

    def data(self):
        return struct.pack(self.FORMAT, self.restart_id, self.waveform, self.sweep_mode, self.level, self.frequency,
                           self.sweep_end, self.sweep_time)


@dataclass(frozen=True)
class Progress:
    """Sent every 100 ms: samples since the restart and the current frequency (the set one but for a sweep)."""
    restart_id: int
    samples: int
    frequency: float

    TYPE = TYPE_PROGRESS
    FORMAT = ">IQf"

    def data(self):
        return struct.pack(self.FORMAT, self.restart_id, self.samples, self.frequency)


@dataclass(frozen=True)
class SweepEnd:
    """A one shot sweep has ended, after this many samples."""
    restart_id: int
    samples: int

    TYPE = TYPE_SWEEP_END
    FORMAT = ">IQ"

    def data(self):
        return struct.pack(self.FORMAT, self.restart_id, self.samples)


@dataclass(frozen=True)
class Off:
    """The generator was switched off, after this many samples."""
    restart_id: int
    samples: int

    TYPE = TYPE_OFF
    FORMAT = ">IQ"

    def data(self):
        return struct.pack(self.FORMAT, self.restart_id, self.samples)


@dataclass(frozen=True)
class Restart:
    """To the generator: restart with this restart id (the value that the restart port takes)."""
    restart_id: int

    TYPE = TYPE_RESTART
    FORMAT = ">I"

    def data(self):
        return struct.pack(self.FORMAT, self.restart_id)


MESSAGES = {cls.TYPE: cls for cls in (Start, Progress, SweepEnd, Off, Restart)}


def to_bytes(message):
    """The SysEx message (a list of bytes) of Start, Progress, SweepEnd, Off or Restart."""
    return encode(message.TYPE, message.data())


def parse(message):
    """The Start, Progress, SweepEnd, Off or Restart in a SysEx message, or None for anything else: not a message of
    this format, another version, an unknown type or data of the wrong size."""
    decoded = decode(message)
    if decoded is None or decoded[0] != VERSION:
        return None
    _, message_type, data = decoded
    cls = MESSAGES.get(message_type)
    if cls is None or len(data) != struct.calcsize(cls.FORMAT):
        return None
    return cls(*struct.unpack(cls.FORMAT, data))
