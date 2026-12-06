"""The SysEx test message of plugins/probe/ProbePedal.h (ProbePedal::SysexTest), for the Mac side of the device
check tools/device_tests/sysex_check.py: the same bytes, the same rules for a valid message and for gaps.

  F0 7C 4A 50 7F s2 s1 s0 p0 ... pn-1 c F7

7C is the MIDI 1.0 ID for public products without financial gain, 4A 50 is "JP", 7F marks the test message. s2 s1 s0
is the sequence number in 7-bit groups, most significant first (modulo 2^21). Payload byte i is (sequence + i) mod
128, so a byte lost, doubled or changed anywhere shows. c is the sum of the bytes from 7C to the last payload byte,
modulo 128. Length 10 (no payload) to 4096 bytes. The golden message in test_sysex_test_message.py is the one of
tests/unit/Plugins/ProbePedal_test.cpp.

Standard library only.
"""

HEADER = (0xF0, 0x7C, 0x4A, 0x50, 0x7F)
MIN_LENGTH = 10
MAX_LENGTH = 4096
SEQUENCE_MODULO = 1 << 21
END = 0xF7


def checksum(message):
    """Sum of the bytes from the ID to the last payload byte, modulo 128 (message without its checksum and F7)."""
    return sum(message[1:-2]) & 0x7F


def make(sequence, length):
    """The test message with this sequence number (modulo 2^21) and length (MIN_LENGTH to MAX_LENGTH), as a list."""
    if not MIN_LENGTH <= length <= MAX_LENGTH:
        raise ValueError(f"length {length} is not {MIN_LENGTH} to {MAX_LENGTH}")
    sequence %= SEQUENCE_MODULO
    message = list(HEADER)
    message += [(sequence >> 14) & 0x7F, (sequence >> 7) & 0x7F, sequence & 0x7F]
    message += [(sequence + i) & 0x7F for i in range(length - MIN_LENGTH)]
    message += [0, END]
    message[-2] = checksum(message)
    return message


def check(message):
    """The sequence number of a valid test message, -1 for anything else (a fragment, a changed byte)."""
    size = len(message)
    if size < MIN_LENGTH or size > MAX_LENGTH or tuple(message[:5]) != HEADER or message[-1] != END:
        return -1
    if any(byte >= 0x80 for byte in message[1:-1]):
        return -1
    sequence = (message[5] << 14) | (message[6] << 7) | message[7]
    if any(message[8 + i] != (sequence + i) & 0x7F for i in range(size - MIN_LENGTH)):
        return -1
    return sequence if message[-2] == checksum(message) else -1


class Tally:
    """What ProbePedal counts, for the messages the Mac received: events, bytes, good, bad and gaps."""

    def __init__(self):
        self.events = 0
        self.bytes = 0
        self.good = 0
        self.bad = 0
        self.gaps = 0
        self.last_sequence = None

    def feed(self, message):
        self.events += 1
        self.bytes += len(message)
        sequence = check(message)
        if sequence < 0:
            self.bad += 1
            return
        if self.last_sequence is not None:
            self.gaps += (sequence - self.last_sequence - 1) % SEQUENCE_MODULO
        self.last_sequence = sequence
        self.good += 1


def gap_statistics(arrivals):
    """(mean, standard deviation, largest deviation from the median) of the gaps in seconds between consecutive
    arrival times, or None for fewer than three arrivals."""
    gaps = [later - earlier for earlier, later in zip(arrivals, arrivals[1:])]
    if len(gaps) < 2:
        return None
    mean = sum(gaps) / len(gaps)
    deviation = (sum((gap - mean) ** 2 for gap in gaps) / len(gaps)) ** 0.5
    ordered = sorted(gaps)
    middle = len(ordered) // 2
    median = ordered[middle] if len(ordered) % 2 else (ordered[middle - 1] + ordered[middle]) / 2
    return mean, deviation, max(abs(gap - median) for gap in gaps)


def throughput(arrivals, sizes):
    """Bytes per second between the first and the last arrival (the first message only starts the clock), or None
    for fewer than two arrivals."""
    if len(arrivals) < 2 or arrivals[-1] <= arrivals[0]:
        return None
    return sum(sizes[1:]) / (arrivals[-1] - arrivals[0])


# The test matrix of tools/device_tests/sysex_check.py: sizes, how many messages at which spacing, and how a run is
# judged.

SIZES = (10, 64, 256, 512, 1000, 1024, 2048, 4096)
DIN_MS_PER_BYTE = 10 / 31.25  # 31250 baud, 10 bits per byte
INTERVAL_MIN_MS = 1.0
INTERVAL_MAX_MS = 1000.0  # the largest burstInterval of the probe
MESSAGES = 40
RUN_MS = 10000.0


def wire_ms(size):
    """Milliseconds that a message of this size takes on a DIN cable."""
    return size * DIN_MS_PER_BYTE


def plan(interval_ms, maximum=INTERVAL_MAX_MS):
    """(interval, count) of a run: the spacing, at least INTERVAL_MIN_MS and at most maximum (the burstInterval of
    the probe for a burst of the probe, None for no limit), and as many messages as fit into RUN_MS (3 to
    MESSAGES)."""
    interval = max(interval_ms, INTERVAL_MIN_MS)
    if maximum is not None:
        interval = min(interval, maximum)
    return interval, max(3, min(MESSAGES, int(RUN_MS / interval)))


def verdict(sent, events, good, bad, gaps):
    """One word for a run: clean (every message arrived whole, once), split (more events than messages), lost
    (fewer events than messages, none damaged), damaged (anything else), unsent (nothing was sent, so nothing was
    measured)."""
    if sent == 0:
        return "unsent"
    if good == sent and bad == 0 and gaps == 0 and events == sent:
        return "clean"
    if events > sent:
        return "split"
    if bad == 0:
        return "lost"
    return "damaged"


def largest_clean(rows):
    """The largest size up to which every run was clean: rows are (size, verdict) pairs; None if the smallest size
    already failed."""
    largest = None
    for size in sorted({size for size, _ in rows}):
        if any(word != "clean" for row_size, word in rows if row_size == size):
            break
        largest = size
    return largest
