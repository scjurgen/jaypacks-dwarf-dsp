# Note name from the spectral peaks

Checks `dsp/Analysis/PeakNoteReader.h`: the note a monophonic signal plays, read once per hop from the peaks that
`PhaseVocoderPitchShifter` finds anyway (`analyseHop()`, `peakCount()`, `peak()`), so that the interval of a scale
harmony can be chosen for the very frame that is shifted. Jays Tetrachoir uses it
(`docs/plugins/jaystetrachoir.md`). All numbers are at 48 kHz and come from `generated/summary.txt` of `PeakPitchExplore`
(`dev-scripts/dev-docs-plots.sh PeakPitch`). The first charts are synthetic, the last two sections are guitar recordings.

## The rule

1. Peaks from 70 Hz up. The strongest one up to 5 kHz must reach -50 dBFS, else the note is held.
2. The lowest peak within 10 dB of the strongest. The window has to stay clear of the first side lobe of the Hann
   window (-31 dB; F. J. Harris 1978) and of strings that sound along (see Bends).
3. A stronger peak an octave above it (within 2 semitones) is read instead: the same note name.
4. The held note changes after 5 hops (13 ms) that name the same new note, each more than 65 cent from the held one.

The note name is what counts for a scale interval, so reading the 2nd harmonic instead of the fundamental is no
error.

## Peaks

![peaks of three notes](peak_spectrum.png)

At 220 Hz the harmonics stand apart. At 82 Hz they are 2.2 bins apart and merge: each peak is pulled by its
neighbours.

## Pitch error

![error over the range](peak_error.png)

Harmonics falling with 1/h, D2 (MIDI note 38) to E6 (88):

| frames | every frame names the right note | largest error from D3 (note 50) up |
|---|---|---|
| 8 (Economy) | from 89.9 Hz (about F#2) | 6.7 cent |
| 10 | from D2, 73.4 Hz | 2.8 cent |

## Weak fundamental, strong 3rd harmonic

![weak fundamental](peak_weak_fundamental.png)

- From A2 (110 Hz) up the fundamental may be missing altogether.
- E2 with 10 frames and a fundamental weaker than harmonics 2 and 3: 75 to 90 % of the frames are right.
- E2 with 8 frames is unreliable (under 50 % once the fundamental is not the strongest).
- A 3rd harmonic more than 10 dB above harmonics 1 and 2 reads a fifth high (at +12 dB wrong at every note here).

## Noise

![noise](peak_noise.png)

White noise, 10 frames: every frame right at 10 dB signal to noise for E2 and A3; at 0 dB 94 % (E2) and 100 % (A3).

## Note changes

![note change](peak_note_change.png)

The reading wanders while the window holds two notes; the held note waits for 5 equal hops.

300 random changes from E2 to E5, each with a pick attack (a 4 ms noise burst), time from the onset to the right
name:

| frames | confirm hops | median | 95 % | never right | third note taken in between |
|---|---|---|---|---|---|
| 10 | 1 | 18.8 ms | 26.7 ms | 0 | 499 |
| 10 | 3 | 24.2 ms | 31.9 ms | 0 | 77 |
| 10 | 5 | 29.5 ms | 36.8 ms | 0 | 4 |
| 8 | 5 | 27.2 ms | 32.9 ms | 7 | 0 |

The notes last 150 ms. The frame that sets the shift for a given input sample is centred on it 13.3 ms later with 10
frames (half the window). A note read 30 ms after its onset therefore leaves about the first 16 ms of the new note
with the previous interval.

## Guitar recordings

![scale, palm muted and 7 string chromatic](peak_guitar.png)

Reference: the note of every onset (`samples/*.notes.txt`; onsets and notes from a separate analysis of the
recordings). The scale and the palm muted pentatonic are those of `documentation/Chronochroma/samples/`, the 7 string
chromatic run (B1 to E6) is in `samples/`. 10 frames, 5 hops:

| recording | onset to right name, median / 95 % | right held name (from 50 ms after the onset) |
|---|---|---|
| C major scale, C3 to C5 | 43 / 106 ms | 98.9 % |
| A minor pentatonic, palm muted | 40 / 70 ms | 96.1 % |
| 7 string chromatic | 38 / 66 ms | 89.3 %, B1 and C2 never (below 70 Hz) |

A real note takes longer to read than the synthetic one (30 ms).

## Bends

![bends](peak_guitar_bends.png)

Reference: a continuous pitch track of the same recording (`samples/guitar-bends.f0.txt`, values under 55, its floor
between notes, removed). The reading follows the bends (median 6 cent, 95 % within 53 cent with 10 frames), and the
held note is within a semitone of the track 96.1 % of the time (8 frames: 97.8 %).

The bending finger touches the next string (the author), which then sounds at about 2/3 of the played note, 11 to 15 dB
under its strongest harmonic (measured at 2.9, 4.9 and 6.7 s). The window decides whether it is taken for the note:

| window | scale | palm muted | 7 string | bends, held note within a semitone |
|---|---|---|---|---|
| 6 dB | 98.9 % | 95.9 % | 89.4 % | 98.5 % |
| 10 dB (in use) | 98.9 % | 96.1 % | 89.3 % | 96.1 % |
| 15 dB | 98.9 % | 96.0 % | 88.8 % | 89.9 % |
| 20 dB | 98.7 % | 96.4 % | 88.8 % | 85.2 % |
| 30 dB | 98.1 % | 95.1 % | 85.0 % | 76.1 % |

(10 frames, 5 hops.) The price of a narrower window is the strong 3rd harmonic above.

## MIDI notes (measurements for a MIDI output)

Research, closed: no plugin has a MIDI output for the read note. The delay needed to keep wrong notes off a synth, about
70 ms from the attack, is too much (the author, 2026-12-18). Kept for reference.

The trial note tracker is in `PeakPitchExplore`: NoteOn after a number of readings in a
row name one note, a new one when the held note changes, NoteOff after 24 ms without a reading.

![MIDI notes](peak_midi.png)

### Octave

The reader prefers the harmonic an octave up, which keeps the name but not the octave. For MIDI the octave is taken from
the lowest peak of the same name within 10 dB of the strongest. First NoteOn of each note in the right octave, 10
frames, 5 hops, notes from 70 Hz up:

| recording | reader's note | lowest within 10 dB |
|---|---|---|
| C major scale | 13/16 | 16/16 |
| A minor pentatonic, palm muted | 20/48 | 41/43 |
| 7 string chromatic | 12/44 | 39/42 (misses D2 to E2) |

A wider window is no better on the guitar and worse on the 7 string (30 dB: 34/42). It only helps with a fundamental
far under harmonics 2 and 3 (synthetic, -10 dB: 32 % right with 10 dB, 88 % with 20 dB).

### Wrong names and delay

The harmonizer's 5 hops take many short wrong notes, which a synth plays. 10 frames, octave within 10 dB; wrong names /
all NoteOns, then ms from onset to NoteOn (median / 95 %):

| confirm hops | scale | palm muted | 7 string |
|---|---|---|---|
| 5 | 5/22, 43 / 106 | 32/83, 39 / 59 | 38/82, 43 / 69 |
| 8 | 3/19, 51 / 114 | 6/45, 47 / 67 | 22/66, 54 / 97 |
| 11 | 2/18, 59 / 122 | 3/39, 55 / 86 | 11/59, 60 / 105 |
| 15 | 2/18, 70 / 133 | 2/35, 66 / 96 | 4/56, 69 / 137 |
| 19 | 2/18, 80 / 144 | 0/31, 75 / 96 | 4/54, 77 / 109 |

With 15 hops the first NoteOns are in the right octave 16/16, 29/30 and 45/52 times.

### Note end and repeated notes

With 11 to 200 ms without a reading as the note end, no steady note was sent twice (one case at 11 ms). A note picked
again is only sent again when the signal had a gap: of the 48 repeated palm muted notes, 41 were with 11 ms, 37 with
24 ms, 27 with 200 ms (5 hops). A longer confirm time sends fewer still. On the bends recording every step of a
semitone is a new NoteOn (83 in all; no pitch bend).

### Level

The largest input sample of the 43 ms before the NoteOn is, in the median, the peak of the note's first 100 ms (95 %:
within 1.3 dB on the scale, 10 to 16 dB under it on the other two). Levels at the NoteOn: scale -22 to -13 dBFS, palm
muted -31 to 0, 7 string -32 to -1 (medians -18, -5, -5).

### The design that was considered

For a later attempt, for example with a faster note detection:

- Channel 1 the played note, channels 2 to 5 the four voices (played note plus interval), each delayed like its audio;
  no just intonation, no pitch bend.
- Velocity from the input peak, linear in dB from about -36 to 0 dBFS (not tried on a synth).
- The adapter and generator already support a MIDI output (`midi-out`, as MIDI Script uses it). The reader keeps its
  note through silence, so the NoteOff needs its own state, as in the trial tracker.
- Not checked: whether mod-host still runs a bypassed plugin. If it does not, a sounding note would hang.
- Missing for repeated notes without a gap: onset detection.
