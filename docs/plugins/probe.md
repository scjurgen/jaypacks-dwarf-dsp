# probe: control output readback and MIDI check

`plugins/probe/` (`jp::ProbePedal`), bundle `jaypacks-probe.lv2`, URI
`https://github.com/scjurgen/jaypacks-dwarf-dsp/plugins/probe`. Mono in, mono out, the audio
passed through unchanged, a MIDI input and a MIDI output. The smallest plugin with control outputs: it checks
that a host, mod-ui in particular, reports control output values to a client, that MIDI
messages (all 16 channels) reach a plugin and leave it again, that the host's worker thread runs a job and
answers, and since 0.2.0 how system exclusive (SysEx) data travels in both directions. Part of the test plugins
(`docs/test-plugins.md`).

## Ports

| Port | Direction | Range | Meaning |
|---|---|---|---|
| `echoIn` | input | -1000 to 1000 | Any value |
| `burstCount` | input | 1 to 1000 (10) | Test messages per burst |
| `burstLength` | input | 10 to 4096 bytes (64) | Length of each test message, F0 and F7 included |
| `burstInterval` | input | 1 to 1000 ms (10) | Time from one test message to the next |
| `sysexBurst` | input (trigger) | | A press sends a burst: the first message at the start of the block that sees the press, numbered on from the last burst (a burst still running is replaced) |
| `echoOut` | output | -1000 to 1000 | Repeats `echoIn` after the next audio block |
| `seconds` | output | 0 to 16777216 s | Audio time since the plugin was activated |
| `midiEvents` | output | 0 to 16777216 | MIDI messages received since activation |
| `midiChannels` | output | 0 to 65535 | Bit n set when a message arrived on channel n + 1 (system messages belong to no channel) |
| `midiStatus`, `midiData1`, `midiData2` | output | 0 to 255 | The last message |
| `midiSent` | output | 0 to 16777216 | MIDI messages passed on to the MIDI output (every one, at the frame it came in) |
| `midiDropped` | output | 0 to 16777216 | Messages the host's output buffer could not take |
| `workerJobs` | output | 0 to 16777216 | Jobs worked on the host's worker thread (one per note on with a velocity above 0) |
| `workerAnswers` | output | 0 to 16777216 | Answers received on the audio thread, at the start of a later block |
| `workerNote` | output | 0 to 127 | The note of the last answer |
| `sysexEvents` | output | 0 to 16777216 | SysEx events received (every event that starts with F0 or is longer than 3 bytes) |
| `sysexBytes` | output | 0 to 16777216 | Bytes in them |
| `sysexLength` | output | 0 to 16777216 | Length of the last one |
| `sysexGood` | output | 0 to 16777216 | Valid test messages (format below) |
| `sysexBad` | output | 0 to 16777216 | SysEx events that are not valid test messages: fragments, changed bytes, other formats |
| `sysexGaps` | output | 0 to 16777216 | Test messages missing between the sequence numbers received (counted across the wrap at 2^21) |
| `sysexSeq` | output | 0 to 2097151 | Sequence number of the last valid test message |
| `sysexSent` | output | 0 to 16777216 | SysEx messages the MIDI output took (passed on and sent by bursts; what it refused counts in `midiDropped`) |
| `midiIn` | input (atom) | | MIDI input |
| `midiOut` | output (atom) | | MIDI output |

With these a script measures the readback path on the device: which message carries an
output value, how often values arrive, and how long a value set on an input takes to come
back (`tools/device_tests/probe_readback.py`; results in `docs/test-plugins.md`). The MIDI
counters do the same for MIDI: `tools/device_tests/midi_check.py` plays messages into the
device and reads what arrived.

## SysEx test message

Every SysEx event is passed on to the MIDI output unchanged, at the frame it came in, and checked against this
format (`ProbePedal::SysexTest`; the bursts write it):

```
F0 7C 4A 50 7F s2 s1 s0 p0 ... pn-1 c F7
```

- `7C`: the MIDI 1.0 manufacturer ID for public products without financial gain; `4A 50`: "JP"; `7F`: the test message.
- `s2 s1 s0`: the sequence number in 7-bit groups, most significant first (modulo 2^21).
- `pi = (sequence + i) mod 128`: a byte lost, doubled or changed anywhere breaks the pattern.
- `c`: the sum of the bytes from `7C` to the last payload byte, modulo 128.
- Length 10 (no payload) to 4096 bytes. Example: sequence 0x12345, length 12:
  `F0 7C 4A 50 7F 04 46 45 45 46 2F F7`.

A message that arrives whole adds to `sysexGood`; one split on the way shows as two or more `sysexBad` events
whose bytes still add up (`sysexBytes`), one lost as a gap in the sequence numbers (`sysexGaps`).

## Techniques

| Technique | Where |
|---|---|
| Audio time as an integer sample count divided by the sample rate, so it does not drift (as a float it resolves about 60 us after 1000 s) | `plugins/probe/ProbePedal.h` |
| SysEx test message with sequence number, position-dependent payload and checksum, so loss, splitting and corruption show apart | `plugins/probe/ProbePedal.h` (`SysexTest`) |
| Burst messages at sample-exact intervals across blocks (the remaining wait carried to the next block), so the output does not depend on the block size | `plugins/probe/ProbePedal.h` |
| Control outputs listed in `modgui:monitoredOutputs`, so mod-ui asks mod-host for them | generated `modgui.ttl` (`generator/jpgen.py`) |

Common to every plugin (the LV2 adapter, `lv2/Lv2Adapter.h`): any host block size,
flush-to-zero for denormal floats while `run()` executes (`lv2/FlushDenormals.h`), NaN
control values ignored (bit-pattern test, safe under `-ffast-math`), no allocation, locks or
I/O in `run()`.

## Performance on the Dwarf

<!-- perf:begin -->
| Settings | CPU (points of mod-ui's DSP load) | Range over the cycles |
|---|---|---|
| defaults | 9.0 | 8.9 to 9.1 |
| silent input, defaults | 9.0 | 8.8 to 9.1 |

Memory: the plugin allocates 4.6 kB when it is created (at 48 kHz, peak 4.6 kB, nothing while it runs; counted by its memory probe on 2026-12-24); the binary is 22 kB. Xruns while processing: 0.

Measured 2026-12-24 with tools/jp.py perf: plugin 0.2.0, commit f7c248c+changes, MOD OS v1.13.5.3315, jackd 48000 Hz, 128 frames; input siggen white noise at -12 dBFS; median of 3 cycles of 6 s with and without the plugin.
<!-- perf:end -->

## Tests

`tests/unit/Plugins/ProbePedal_test.cpp` (the SysEx test message against bytes worked out by hand, every length
accepted, any changed byte and any fragment refused), `tests/host/Probe_test.cpp` (audio unchanged, echo, audio
time, MIDI counts, channels and the last message, the MIDI output at every sample for blocks of 1 to 2000, the
worker round trip inline and on a thread, a refused job, SysEx counted and checked, fragments and damaged
messages, gaps across the wrap, SysEx passed on at its sample for blocks of 1 to 2000, bursts at their interval for
any block size, across blocks and numbered on, a burst checked by a second probe), the generic host tests (the
burst settings are exempt from "every control reaches the plugin": they act only on a press), and on the device
`tools/device_tests/probe_readback.py` and `tools/device_tests/midi_check.py`.
