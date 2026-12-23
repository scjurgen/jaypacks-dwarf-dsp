# Plan: Jays Basement, Khans Voice and Jays Tetrachoir

A finished plan moved out of `docs/roadmap.md`. Its sections keep their names; the state of every plan is in the index of `docs/roadmap.md`.

## Jays Basement

A pitch shifter (-12 to +12 semitones, fractional), mainly an octaver, on a phase vocoder ported from
AbacDsp (plan of 2026-12-18, `.claude/done/done-twovoices-pitch-shifter.md`). Khans Voice
(4 voices, MIDI intervals) follows; Twin Voice (2 voices) is deferred (`.claude/voice-pitch-plugins.md`).

| Step | Content | Status |
|---|---|---|
| 1 | `dsp/Spectral/PhaseVocoderPitchShifter.h` and PFFFT: the AbacDsp shifter in C++17 without allocation in the processing, read-back at the exact ratio (pitch error 0.0 cent instead of 13.5 cent steps), 8 and 10 frames in use (3 and 6 were dropped as unusable, the author, 2026-12-18), latency 1024 and 1280 samples; unit tests; `documentation/PhaseVocoder/` | done |
| 2 | Optimise the shifter: peaks found once, one cosine and sine per peak (times below) | done |
| 3 | The plugin `jaysbasement` 0.1.0 (`docs/plugins/jaysbasement.md`), built before step 2 so that it can be heard (the author, 2026-12-18) | done |
| 4 | Dwarf: build, deploy, snapshot, performance, listening and device test (`test_jaysbasement.py`) | done |
| 5 | 0.2.0: range -12 to +12, Economy switch (default off: 10 frames), pitch follows the knob in 5 ms, Delay is the total delay (latency taken out) | done |
| 6 | Khans Voice 0.1.0: 4 voices with switches, delay in ms or note values; added load on the Dwarf 25 % with 4 voices, 21 % with Economy (`tools/jp.py perf`, after polynomial trigonometry, one arctangent per peak and a cached pan) (`docs/plugins/khansvoice.md`) | done, performance, listening and device test (`test_khansvoice.py`) done |
| 6b | Twin Voice (2 voices), on the same code | deferred (the author, 2026-12-18): Khans Voice with two voices on covers it, its presets are there |
| 7 | Khans Voice: intervals from MIDI notes around middle C | open |

Listening (the author, 2026-12-18): very good with Economy off; good with Economy on, when playing above about the low A.

Knob lag (the author, 2026-12-18): turning a knob in the web UI, the sound trails it, with every knob, so probably the
web UI and not the shifter (LV2 and websocket `param_set` followed within about 30 ms). Open: check with a MIDI CC on
Pitch.

Findings of step 1:

- Low notes lose harmonics when shifted: partials closer than about 3 bins are not resolved. A clean octave needs a
  fundamental from about 165 Hz with 8 frames and 110 Hz with 10; at 82 Hz (low E) single harmonics are missing at every
  frame count. The AbacDsp classes do the same (`documentation/PhaseVocoder/`).
- On the Dwarf, before step 2, one voice took 21, 40, 54 and 70 % of a 128 sample block for 3, 6, 8 and 10 frames
  (throwaway benchmark, mean, one core).

Time of the shifter alone on the Dwarf, mean % of a 128 sample period, `-O3`, 2026-12-18 (before -> after step 2;
about the same for noise and a saw chord):

| Voices | 6 frames | 8 frames (Economy) | 10 frames |
|---|---|---|---|
| 1 | 8 -> 5 | 11 -> 7 | 14 -> 8 |
| 2 | 12 -> 7 | 16 -> 9 | 21 -> 13 |
| 3 | 16 -> 9 | 22 -> 13 | 29 -> 17 |

Times of 40 to 149 % measured earlier were from a build without optimisation and are wrong: 2 and 3 voices fit.

## Scale harmonizer

A four voice harmonizer for single notes: each voice is a scale interval in a chosen key, the played note read from the
spectral peaks of the phase vocoder; optional just intonation. A new plugin on `VoiceShifterPedal`, beside Khans
Voice (plan of 2026-12-18, `.claude/done/done-scale-harmonizer.md`): Jays Tetrachoir (`jaystetrachoir`). Chord mode comes later.

| Step | Content | Status |
|---|---|---|
| 1 | Note reading: `dsp/Analysis/PeakNoteReader.h`, peak access and `analyseHop()`/`synthesiseHop()` in the shifter, unit tests, `documentation/PeakPitch/` | done |
| 2 | `dsp/Numbers/ScaleInterval.h`: nine scales, intervals in scale steps, 5-limit just shifts, unit tests | done |
| 3 | The plugin `jaystetrachoir` 0.1.0 (`docs/plugins/jaystetrachoir.md`), shift policy in `VoiceShifterPedal`, `FourVoicePorts.h`, host tests, snapshot | done |
| 4 | Dwarf: `jaystetrachoir_expected`, `test_jaystetrachoir.py`, performance (also Khans Voice and Jays Basement, shared code changed), listening | done: device tests, performance; the author's listening: works fine (2026-12-18) |

Findings of step 1 (10 frames): the right note name from D2 up for tones with a full fundamental; a new note is read
30 ms after its onset on synthetic tones (95 %: 37 ms) and 38 to 43 ms on guitar recordings (median), so its start
keeps the previous interval. The window under the strongest peak is 10 dB: with 20 dB the string that the bending
finger touches was read instead of the note (bends held right 85 %, now 96 %); the price is that a 3rd harmonic 10 dB
above the first two reads a fifth high. With 8 frames (Economy) notes below about F#2 are unreliable; the plugin keeps
the switch (the author, 2026-12-18) and its page states the limit.

## Jays Tetrachoir MIDI out

Closed after the measurements (the author, 2026-12-18): sending the read note and the harmony as MIDI needs about 70 ms
from the attack to avoid wrong notes, which is too much. Results and the design that was considered:
`documentation/PeakPitch/README.md`, MIDI notes.
