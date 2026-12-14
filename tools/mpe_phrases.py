#!/usr/bin/env python3
"""Write MPE test phrases as Standard MIDI Files, to listen to a Morphexsynth sound without an MPE controller
(play them with tools/midi_play.py).

MPE lower zone: every note has a member channel of its own (MIDI channels 2 to 16, taken in turn), and before its
note on the channel gets pitch bend, CC 74 and channel pressure (MPE specification, RP-053). Pitch bend (X) is
written for a bend range of 12 semitones, the default of the plugin's Bend range setting; CC 74 (Y) starts at 0,
where the patches sound as they are. A moving value is updated every 20 ms and only when it changed, which keeps a
chord of four moving notes inside what a DIN MIDI cable carries (31250 baud, 3125 bytes/s).

  velocity.mid  single notes over five octaves, soft, medium and hard, then short notes
  pressure.mid  held notes with a slow swell and pulses of pressure (Z)
  slide.mid     held notes with CC 74 (Y) up and down
  bend.mid      vibrato that gets wider, a slide of two semitones, glides of an octave (X)
  chord.mid     chords in which every finger moves on its own

Usage:
  mpe_phrases.py [--out DIR]     DIR defaults to scratch/mpe (gitignored)
"""

import argparse
import math
import struct
import sys
from pathlib import Path

DIVISION = 480  # ticks per quarter note
TEMPO_US = 500000  # 120 quarter notes per minute: 960 ticks per second
TICKS_PER_SECOND = DIVISION * 1000000 // TEMPO_US
BEND_RANGE = 12.0  # semitones at full pitch bend
STEP = 0.02  # seconds between two values of a moving controller
MEMBERS = range(1, 16)  # channels 2 to 16, counted from 0
TAIL = 1.5  # seconds of rest at the end, so that a loop lets the releases ring


def still(value):
    return lambda x: value


def ramp(*points):
    """Linear interpolation through (position 0 ... 1, value) points."""
    def curve(x):
        for (x0, v0), (x1, v1) in zip(points, points[1:]):
            if x <= x1:
                return v0 + (v1 - v0) * (x - x0) / (x1 - x0)
        return points[-1][1]
    return curve


def pitch_bend(channel, semitones):
    value = min(16383, max(0, 8192 + round(semitones / BEND_RANGE * 8192)))
    return [0xE0 | channel, value & 0x7F, value >> 7]


def timbre(channel, amount):
    return [0xB0 | channel, 74, round(127 * min(1.0, max(0.0, amount)))]


def pressure(channel, amount):
    return [0xD0 | channel, round(127 * min(1.0, max(0.0, amount)))]


class Phrase:
    """Collects notes with their gestures and writes them as one track."""

    def __init__(self):
        self.events = []  # (tick, order, message)
        self.end = 0.0
        self.notes = 0

    def add(self, seconds, message):
        self.events.append((round(seconds * TICKS_PER_SECOND), len(self.events), message))

    def note(self, start, duration, pitch, velocity=80, bend=still(0.0), slide=still(0.0), press=still(0.0)):
        """bend (semitones), slide (CC 74, 0 ... 1) and press (0 ... 1) are functions of the position 0 ... 1."""
        channel = MEMBERS[self.notes % len(MEMBERS)]
        self.notes += 1
        moving = ((pitch_bend, bend), (timbre, slide), (pressure, press))
        sent = [build(channel, curve(0.0)) for build, curve in moving]
        for message in sent:
            self.add(start, message)
        self.add(start, [0x90 | channel, pitch, velocity])
        steps = int(duration / STEP)
        for step in range(1, steps):
            position = step * STEP / duration
            for index, (build, curve) in enumerate(moving):
                message = build(channel, curve(position))
                if message != sent[index]:
                    sent[index] = message
                    self.add(start + step * STEP, message)
        self.add(start + duration, [0x80 | channel, pitch, 0])
        self.end = max(self.end, start + duration)

    def to_bytes(self):
        def quantity(value):
            parts = [value & 0x7F]
            while value > 0x7F:
                value >>= 7
                parts.append(0x80 | (value & 0x7F))
            return bytes(reversed(parts))

        track = bytearray(quantity(0) + bytes([0xFF, 0x51, 3]) + TEMPO_US.to_bytes(3, "big"))
        last = 0
        for tick, _, message in sorted(self.events):
            track += quantity(tick - last) + bytes(message)
            last = tick
        track += quantity(round((self.end + TAIL) * TICKS_PER_SECOND) - last) + bytes([0xFF, 0x2F, 0])
        return b"MThd" + struct.pack(">IHHH", 6, 0, 1, DIVISION) + b"MTrk" + struct.pack(">I", len(track)) + track


def velocity_phrase():
    phrase = Phrase()
    time = 0.0
    for pitch in (36, 48, 60, 72, 84):
        for velocity in (40, 80, 120):
            phrase.note(time, 0.5, pitch, velocity)
            time += 0.7
    for index, pitch in enumerate((48, 55, 60, 63, 67, 72, 67, 63, 60, 55, 48, 48)):
        phrase.note(time, 0.1, pitch, 110 if index % 3 == 0 else 70)
        time += 0.2
    return phrase


def pressure_phrase():
    phrase = Phrase()
    swell = ramp((0.0, 0.0), (0.2, 0.0), (0.6, 1.0), (0.8, 1.0), (1.0, 0.0))

    def pulses(x):
        return 0.5 - 0.5 * math.cos(2.0 * math.pi * 6.0 * x)

    time = 0.0
    for pitch in (43, 60, 72):
        phrase.note(time, 4.0, pitch, press=swell)
        phrase.note(time + 4.5, 3.0, pitch, press=pulses)
        time += 8.0
    return phrase


def slide_phrase():
    phrase = Phrase()
    up_and_down = ramp((0.0, 0.0), (0.15, 0.0), (0.5, 1.0), (0.65, 1.0), (1.0, 0.0))
    time = 0.0
    for pitch in (43, 55, 67, 79):
        phrase.note(time, 4.0, pitch, slide=up_and_down)
        time += 4.5
    return phrase


def bend_phrase():
    phrase = Phrase()

    def vibrato(x):
        seconds = 4.0 * x
        return 0.6 * x * math.sin(2.0 * math.pi * 5.5 * seconds)

    time = 0.0
    for pitch in (55, 67):
        phrase.note(time, 4.0, pitch, 90, bend=vibrato)
        phrase.note(time + 4.5, 2.5, pitch, 90, bend=ramp((0.0, 0.0), (0.3, 0.0), (0.45, 2.0), (0.75, 2.0), (0.9, 0.0)))
        phrase.note(time + 7.5, 4.0, pitch, 90, bend=ramp((0.0, 0.0), (0.2, 0.0), (0.45, 12.0), (0.6, 12.0),
                                                          (0.85, -5.0), (1.0, -5.0)))
        time += 12.0
    return phrase


def chord_phrase():
    phrase = Phrase()
    swell = ramp((0.0, 0.0), (0.3, 0.0), (0.7, 1.0), (1.0, 0.2))
    open_up = ramp((0.0, 0.0), (0.4, 0.0), (0.9, 1.0), (1.0, 1.0))
    lean = ramp((0.0, 0.0), (0.5, 0.0), (0.65, 2.0), (1.0, 2.0))
    chords = ((48, 55, 63, 70), (44, 56, 60, 67), (41, 53, 60, 69), (43, 55, 62, 71))
    time = 0.0
    for low, second, third, high in chords:
        phrase.note(time, 3.5, low, 90)
        phrase.note(time + 0.08, 3.42, second, 75, press=swell)
        phrase.note(time + 0.16, 3.34, third, 75, slide=open_up)
        phrase.note(time + 0.24, 3.26, high, 85, bend=lean, press=swell)
        time += 4.0
    return phrase


PHRASES = {
    "velocity": velocity_phrase,
    "pressure": pressure_phrase,
    "slide": slide_phrase,
    "bend": bend_phrase,
    "chord": chord_phrase,
}


def main(argv=None):
    parser = argparse.ArgumentParser(description="Write MPE test phrases as MIDI files.")
    default = Path(__file__).resolve().parent.parent / "scratch" / "mpe"
    parser.add_argument("--out", type=Path, default=default, help="folder for the files (default: scratch/mpe)")
    args = parser.parse_args(argv)
    args.out.mkdir(parents=True, exist_ok=True)
    for name, build in PHRASES.items():
        phrase = build()
        path = args.out / f"{name}.mid"
        path.write_bytes(phrase.to_bytes())
        print(f"{path}: {phrase.notes} notes, {phrase.end + TAIL:.1f} s")
    return 0


if __name__ == "__main__":
    sys.exit(main())
