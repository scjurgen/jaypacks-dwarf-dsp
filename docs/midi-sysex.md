# SysEx messages between the test plugins and the Mac

The format of the status and command messages that siggen (and later other test plugins) exchange with the Mac over
MIDI SysEx. C++: `lv2/JpSysex.h`, Python: `tools/sysex.py`; both are tested against the same golden messages
(`tests/unit/Lv2/JpSysex_test.cpp`, `tools/test_sysex.py`). The probe's own test message
(`plugins/probe/ProbePedal.h`, `docs/plugins/probe.md`) is a separate format with the version byte 7F.

## Decisions

- **Short messages.** At most 127 bytes (fewer than 128), the author's decision of 2026-12-06: long SysEx are not
  needed, and short ones are the safest choice, also for older devices. Bigger data is split into several messages.
- **ID 7C**, the MIDI 1.0 ID for public products without financial gain (MIDI Association, "New MIDI Association SysEx
  Id Policies as of Oct 15, 2025", `docs/references.md`), then `4A 50` ("JP").
- **Transport: USB MIDI.** Measured on the Dwarf (`docs/device.md`, MIDI, SysEx): inside the device (ALSA sequencer,
  jackd's bridge, merger) messages up to 1024 bytes pass, at 1 ms spacing without loss; the DIN jack passes no SysEx at
  all (mod-ttymidi skips events longer than 3 bytes). A USB MIDI interface on the Dwarf's USB host port takes the first
  path; it was not tried on real hardware.
- **Rate.** siggen reports its progress every 100 ms: 27 bytes, 270 bytes/s. Even a DIN cable behind a USB interface
  (31250 baud, about 3100 bytes/s) carries that.

## Frame

```
F0 7C 4A 50 vv tt p0 ... pn-1 cc F7
```

| Part | Meaning |
|---|---|
| `F0 7C 4A 50` | SysEx start, the ID, "JP" |
| `vv` | Format version, 01. 7F is the probe's test message; other values are refused |
| `tt` | Message type (below) |
| `p0 ... pn-1` | The data of the message, packed 7 bytes into 8 |
| `cc` | The sum of the bytes from `7C` to the last packed byte, modulo 128 |
| `F7` | End |

A message that is not whole (cut, damaged, another version, an unknown type, data of the wrong size) is not a message:
the decoder returns nothing for it and the receiver ignores it, so a controller or another device on the same MIDI
connection cannot disturb a plugin.

### Packing

A MIDI data byte has its top bit clear, so data bytes are sent 7 at a time with their top bits collected in a byte of
their own: per group of up to 7 data bytes one byte with the top bits (bit i for byte i), then the 7 low parts. n data
bytes take n + ceil(n / 7) bytes. Example: the data `88 43 DC` is sent as `05 08 43 5C` (top bits of `88` and
`DC`: bit 0 and bit 2). The longest message, 127 bytes, has 119 packed bytes and carries 104 data bytes.

Numbers in the data are big-endian; a float is the IEEE 754 single precision bits as a 32-bit number.

## Messages

| Type | Name | Direction | Data | Bytes |
|---|---|---|---|---|
| `01` | Start | siggen to Mac | restart id u32, waveform u8, sweep mode u8, level (dBFS), frequency (Hz), sweep end (Hz), sweep time (s) as floats | 34 |
| `02` | Progress | siggen to Mac | restart id u32, samples since the restart u64, current frequency (Hz) float; every 100 ms while running | 27 |
| `03` | Sweep end | siggen to Mac | restart id u32, samples u64: a one shot sweep has ended | 22 |
| `04` | Off | siggen to Mac | restart id u32, samples u64: switched off | 22 |
| `10` | Restart | Mac to siggen | restart id u32: what the `restart` port takes; the generator restarts like a new value on that port | 13 |

The waveform and sweep mode are the menu indexes of `docs/plugins/siggen.md`, which also says when each message is
sent. siggen 0.2.0 is the first user; the version byte makes a later change possible: a receiver that sees another
version ignores the message.

## Golden messages

| Message | Bytes |
|---|---|
| Restart, id 42 | `F0 7C 4A 50 01 10 00 00 00 00 2A 51 F7` |
| Sweep end, id 7, samples 0x000160000A00 | `F0 7C 4A 50 01 03 00 00 00 00 07 00 00 00 00 01 60 00 0A 00 0C F7` |
| Progress, id 0x01020304, samples 0x1122334455667788, 440 Hz | `F0 7C 4A 50 01 02 00 01 02 03 04 11 22 33 50 44 55 66 77 08 43 5C 00 00 00 76 F7` |

The checksum of the restart message: 7C + 4A + 50 + 01 + 10 + 2A = 337, modulo 128 = 51.

## Using the codec

C++ (real-time safe, no allocation; the adapter's `MidiOutput::send()` takes the bytes):

```cpp
std::array<uint8_t, jp::sysex::c_maxLength> out;
const uint32_t length = jp::sysex::encodeMessage(jp::sysex::Progress{id, samples, hz}, out.data(), out.size());
output.send(frame, out.data(), length);

// in sysex(const uint8_t* msg, uint32_t size)
jp::sysex::Frame frame;
jp::sysex::Restart restart;
if (jp::sysex::decode(msg, size, frame) && jp::sysex::decodeMessage(frame, restart)) { ... }
```

Mac side of a measurement: `documentation/Recorder/recorder.py --midi PORT` records siggen's messages with the audio
and compares them (`documentation/Recorder/README.md`, "MIDI status").

Python:

```python
import sysex
message = sysex.parse(received_bytes)   # a Start, Progress, SweepEnd, Off or Restart, or None
data = sysex.to_bytes(sysex.Restart(42))
```
