#!/usr/bin/env python3
"""Prepare the drum takes of Jays Horsekick from the original recordings.

Reads every <instrument>_<n>.wav of a folder (48 kHz, mono or stereo, PCM 16/24 or 32 bit float) and writes a stereo
16 bit file of the same name, never into the source folder. Per file:

  1. first order highpass at 5 Hz (removes a DC offset without a step at the start)
  2. the tail is cut after the last sample above -50 dB of the file's peak, followed by a 30 ms raised cosine fade
  3. one gain per file so that all files have the same loudness: K weighting and the loudest 400 ms window of
     ITU-R BS.1770 (shorter sounds are padded with silence), as high as it goes with every peak at or below -1 dBFS
  4. 16 bit with TPDF dither, seeded by the file name: the same input gives the same bytes

The start of a file is kept. Standard library only.

Usage: prepare_horsekick_samples.py SOURCE_DIR TARGET_DIR
"""

import math
import random
import struct
import sys
from pathlib import Path

SAMPLE_RATE = 48000
HIGHPASS_HZ = 5.0
CUT_DB = -50.0
FADE_SECONDS = 0.030
CEILING_DBFS = -1.0
WINDOW_SECONDS = 0.400
# K weighting at 48 kHz (ITU-R BS.1770, tables 1 and 2): b0, b1, b2, a1, a2
K_SHELF = (1.53512485958697, -2.69169618940638, 1.19839281085285, -1.69065929318241, 0.73248077421585)
K_HIGHPASS = (1.0, -2.0, 1.0, -1.99004745483398, 0.99007225036621)
FULL_SCALE = 32768.0


class SampleError(Exception):
    """A source file cannot be used."""


def decibel(value):
    return 20.0 * math.log10(value) if value > 0.0 else -math.inf


def read_wav(path):
    """[left, right] as lists of floats; a mono file gives the same list twice."""
    data = Path(path).read_bytes()
    if len(data) < 12 or data[:4] != b"RIFF" or data[8:12] != b"WAVE":
        raise SampleError(f"{path}: not a RIFF WAVE file")
    position = 12
    form = None
    payload = None
    while position + 8 <= len(data):
        chunk = data[position:position + 4]
        size = struct.unpack_from("<I", data, position + 4)[0]
        body = data[position + 8:position + 8 + size]
        if chunk == b"fmt " and len(body) >= 16:
            form = struct.unpack_from("<HHIIHH", body)
        elif chunk == b"data":
            payload = body
        position += 8 + size + (size & 1)
    if form is None or payload is None:
        raise SampleError(f"{path}: no format or no data")
    tag, channels, rate, _, _, bits = form
    if rate != SAMPLE_RATE:
        raise SampleError(f"{path}: {rate} Hz, expected {SAMPLE_RATE}")
    if channels not in (1, 2):
        raise SampleError(f"{path}: {channels} channels")
    width = bits // 8
    count = len(payload) // (width * channels) * channels if width else 0
    if tag == 3 and bits == 32:
        values = list(struct.unpack(f"<{count}f", payload[:count * 4]))
    elif tag == 1 and bits in (16, 24):
        scale = float(1 << (bits - 1))
        values = [int.from_bytes(payload[i * width:(i + 1) * width], "little", signed=True) / scale
                  for i in range(count)]
    else:
        raise SampleError(f"{path}: format {tag} with {bits} bit")
    if not values:
        raise SampleError(f"{path}: empty")
    left = values[0::channels]
    return [left, values[1::channels] if channels == 2 else list(left)]


def highpass(samples, frequency=HIGHPASS_HZ):
    """y[n] = g (x[n] - x[n-1]) + p y[n-1], unity gain at half the sample rate."""
    pole = math.exp(-2.0 * math.pi * frequency / SAMPLE_RATE)
    gain = 0.5 * (1.0 + pole)
    out = []
    last_in = 0.0
    last_out = 0.0
    for value in samples:
        last_out = gain * (value - last_in) + pole * last_out
        last_in = value
        out.append(last_out)
    return out


def biquad(samples, coefficients):
    b0, b1, b2, a1, a2 = coefficients
    z1 = 0.0
    z2 = 0.0
    out = []
    for value in samples:
        y = b0 * value + z1
        z1 = b1 * value - a1 * y + z2
        z2 = b2 * value - a2 * y
        out.append(y)
    return out


def peak_of(channels):
    return max(max(map(abs, channel)) for channel in channels)


def cut_tail(channels, cut_db=CUT_DB, fade_seconds=FADE_SECONDS):
    """Up to the last sample above the threshold, then a raised cosine fade to zero."""
    limit = peak_of(channels) * 10.0 ** (cut_db / 20.0)
    length = len(channels[0])
    last = next((i for i in range(length - 1, -1, -1) if any(abs(c[i]) > limit for c in channels)), -1)
    if last < 0:
        raise SampleError("silent file")
    fade = round(fade_seconds * SAMPLE_RATE)
    end = min(length, last + 1 + fade)
    start = max(0, end - fade)
    out = []
    for channel in channels:
        kept = channel[:end]
        for k in range(start, end):
            kept[k] *= 0.5 + 0.5 * math.cos(math.pi * (k - start + 1) / (end - start))
        out.append(kept)
    return out


def loudness(channels, window_seconds=WINDOW_SECONDS):
    """Loudness of the loudest window in LKFS (BS.1770, channel weights 1)."""
    power = None
    for channel in channels:
        weighted = biquad(biquad(channel, K_SHELF), K_HIGHPASS)
        squares = [value * value for value in weighted]
        power = squares if power is None else [a + b for a, b in zip(power, squares)]
    window = round(window_seconds * SAMPLE_RATE)
    running = 0.0
    largest = 0.0
    for i, value in enumerate(power):
        running += value
        if i >= window:
            running -= power[i - window]
        largest = max(largest, running)
    return -0.691 + 10.0 * math.log10(largest / window) if largest > 0.0 else -math.inf


def common_loudness(measured, ceiling=CEILING_DBFS):
    """The highest loudness every file reaches with its peak at or below the ceiling; measured: (loudness, peak dB)."""
    return min(level + ceiling - peak for level, peak in measured)


def to_int16(channels, seed):
    """Interleaved 16 bit with TPDF dither of one step."""
    dither = random.Random(seed)
    values = []
    for frame in zip(*channels):
        for value in frame:
            noisy = value * FULL_SCALE + dither.random() - dither.random()
            values.append(max(-32768, min(32767, math.floor(noisy + 0.5))))
    return values


def write_wav(path, values, channels=2):
    payload = struct.pack(f"<{len(values)}h", *values)
    form = struct.pack("<HHIIHH", 1, channels, SAMPLE_RATE, SAMPLE_RATE * 2 * channels, 2 * channels, 16)
    body = b"WAVEfmt " + struct.pack("<I", len(form)) + form + b"data" + struct.pack("<I", len(payload)) + payload
    Path(path).write_bytes(b"RIFF" + struct.pack("<I", len(body)) + body)


def prepare(source, target):
    """Process every *.wav of source into target; returns one dict per file."""
    source = Path(source)
    target = Path(target)
    if source.resolve() == target.resolve():
        raise SampleError("source and target are the same folder")
    files = sorted(source.glob("*.wav"))
    if not files:
        raise SampleError(f"{source}: no .wav files")
    shaped = []
    for path in files:
        original = read_wav(path)
        channels = cut_tail([highpass(channel) for channel in original])
        shaped.append((path, original, channels, loudness(channels), decibel(peak_of(channels))))
    level = common_loudness([(measured, peak) for _, _, _, measured, peak in shaped])
    target.mkdir(parents=True, exist_ok=True)
    report = []
    for path, original, channels, measured, peak in shaped:
        gain = 10.0 ** ((level - measured) / 20.0)
        scaled = [[value * gain for value in channel] for channel in channels]
        write_wav(target / path.name, to_int16(scaled, path.name))
        report.append({"name": path.name,
                       "ms_before": 1000.0 * len(original[0]) / SAMPLE_RATE,
                       "ms_after": 1000.0 * len(channels[0]) / SAMPLE_RATE,
                       "bytes_before": path.stat().st_size,
                       "bytes_after": (target / path.name).stat().st_size,
                       "peak_before": decibel(peak_of(original)),
                       "peak_after": decibel(peak_of(scaled)),
                       "loudness_before": loudness(original),
                       "loudness_after": loudness(scaled),
                       "gain_db": decibel(gain)})
    return report


def print_report(report):
    print("file            ms          kB          peak dBFS      loudness LKFS    gain dB")
    for row in report:
        print(f"{row['name']:<14}{row['ms_before']:4.0f} -> {row['ms_after']:3.0f}"
              f"  {row['bytes_before'] / 1000:4.0f} -> {row['bytes_after'] / 1000:3.0f}"
              f"  {row['peak_before']:6.1f} -> {row['peak_after']:5.1f}"
              f"  {row['loudness_before']:6.1f} -> {row['loudness_after']:5.1f}"
              f"  {row['gain_db']:6.1f}")
    before = sum(row["bytes_before"] for row in report)
    after = sum(row["bytes_after"] for row in report)
    print(f"total {before / 1e6:.2f} MB -> {after / 1e6:.2f} MB")


def main(argv):
    if len(argv) != 3:
        print(__doc__.strip().splitlines()[-1], file=sys.stderr)
        return 2
    try:
        print_report(prepare(argv[1], argv[2]))
    except (SampleError, OSError) as error:
        print(error, file=sys.stderr)
        return 1
    return 0


if __name__ == "__main__":
    sys.exit(main(sys.argv))
