# Chronochroma

Charts of Chronochroma (plans in `docs/plans/chronochroma.md`, sections "Chronochroma" and "Chronochroma
MIDI"). The tap charts run the pedal itself (`plugins/chronochroma/ChronochromaPedal.h`): its
tap times are consecutive, each counted from the tap before it. The blocks are shown as the
pedal uses them: one line (`dsp/Delays/MultiTapDelay.h`) with a feedback head at note values of
the tempo (`dsp/Numbers/NoteValue.h`), the write clamped to [-1, 1]; the comb
(`dsp/Filters/TunedComb.h`), the LP24 of the pole-mixing filter (`dsp/Filters/PoleMixingFilter.h`)
and the ring carrier (`dsp/Wavetables/BankCarrierSource.h` on a sine and a square). The pedal
again: the stereo spread of its defaults, its Filter with its gain, the loudness of a tap per
module on two guitar recordings, which the pedal's level curves are fitted to, and All Sound
Off (MIDI CC 120).

`ChronochromaExplore.cpp` writes the data and `summary.txt`; all numbers here are from that
summary (48 kHz). Regenerate with `dev-scripts/dev-docs-plots.sh Chronochroma`.

## Tap arrivals

![Default taps at three tempos](cc_taps.png)

The default taps through the pedal (1/8 each, after the one before: at 1/8, 1/4 and 1/4 D;
levels 1 and hard left here, tap 4 at its default Level 0) and the feedback head (1/4 at 35 %)
for an impulse at 60, 120 and 180 bpm. The taps read the line, which holds the input and its
feedback repeats, so every tap repeats at the feedback time too: tap 3 at 1/4 D and tap 1
reading the first feedback repeat land on the same sample (1 + 0.35).

![A chain with a silent tap, and with a shorter first tap](cc_chain.png)

Times 1/4, 1/8 T, 1/16, 1/8 D at 120 bpm with tap 2 at Level 0 (up): the taps sound at 0.5,
0.7917 and 1.1667 s; the silent tap 2 is not heard but its 1/8 T (0.1667 s) still counts, so
tap 3 comes 1/8 T + 1/16 after tap 1. With T1 1/8 (down) every tap after it moves 0.25 s
earlier with it, at 0.25, 0.5417 and 0.9167 s; the spacing of the others stays.

The pedal sums a tap's times in beats and rounds to the sample once. Through the pedal, four
equal values of each of the 17 tap times and 20 random chains, at 40, 120 and 300 bpm, put 444
impulses on their exact sample (0 off). Four times 1/1 at 40 bpm end at 1152000 samples,
exactly the line, which is built for the longest feedback time (4/1 at 40 bpm, 4.6 MB of
floats); the feedback head's 23 note values at the three tempos arrive on their exact sample
on the line itself (69 of 69).

## Tempo change

![A tempo change: crossfade against a jump](cc_tempo.png)

The 1/4 tap over a 220 Hz sine when the tempo moves from 120 to 126 bpm. The jump steps by
0.513; the crossfade (1440 samples, 30 ms) steps by 0.0147 at most, against 0.0144 when
steady. The read positions never move continuously, so nothing bends in pitch: the fade
mixes the old and the new position. That mix has a cost in level:

- On a sine the two reads differ in phase by 2 pi f (d1 - d2) / fs, and their linear mix
  dips to |cos(phase / 2)| at the middle: -2.68 dB here (theory -2.71 dB). At a phase of pi
  it would cancel for a moment.
- On material that is uncorrelated between the two positions (noise, most music a tempo
  change apart) the power of a linear fade is (1 - k)² + k²: -2.98 dB at the middle,
  averaged over 64 noise signals (theory -3.01 dB).

An equal-power fade would hold the level of uncorrelated material and lift correlated
material by 3 dB instead; the linear one is right for short, similar positions and costs
3 dB for 15 ms on a tempo change.

## Comb and Comb Odd

![Comb and Comb Odd at A2](cc_comb.png)

The comb at A2 (110 Hz) with a T60 of 0.5 s, positive (Comb) and negative (Comb Odd), the
closed form of `TunedComb::response()` against the gain measured with a sine every 1.1 Hz
from 20 to 900 Hz: within 0.0023 dB. Comb Odd has its peaks on the odd harmonics and dips
on the even ones and at DC. The comb itself (tuning from C1 to C8, decay, limits) is
analysed in AbacDsp `documentation/Filters/TunedComb/`.

## Filter (LP24)

![LP24 at four Amounts](cc_lp24.png)

The 4 pole lowpass of the pole-mixing filter with its resonance peak tuned to A4
(`poleMixingTuningForPeak()`), Amount as a percentage of the self-oscillation threshold,
as in Ship Ahoy; the closed form `poleMixingResponse()`.

| Amount | 20 Hz | 440 Hz | Largest |
|---|---|---|---|
| 0 % | -0.04 dB | -12.5 dB | -0.04 dB at 20 Hz |
| 50 % | -5.65 dB | -2.31 dB | +2.26 dB at 358 Hz |
| 85 % | -6.96 dB | +10.2 dB | +13.7 dB at 420 Hz |
| 95 % | -7.22 dB | +20.3 dB | +23.4 dB at 433 Hz |

The note is where the resonance peaks, not the cutoff: without resonance the filter is
12.5 dB down at the note (darker than the note suggests), and the resonance lowers the
passband by about 6 to 7 dB. The pedal makes that up (last chart).

## Ring

![Ring carrier and product across the morph](cc_ring.png)

The carrier morphs from the sine to the square of the wavetable bank (Amount 0 to 100 % is
the shape 0 to 0.5 of a sine-square-square row), scaled to the RMS of a sine of peak 1
(0.7071 / 0.57). Its RMS stays between 0.70706 and 0.70711 across the morph; the
fundamental falls from 0 to -0.90 dB and the third harmonic rises to -10.44 dB at 100 %
(a square: 4 / pi and 4 / (3 pi) of its plateau). The product of a sine of peak 1
(300.3 Hz) with the carrier (439.5 Hz, both on FFT bins) has its difference and sum lines
at -6.02 dB at 0 % and -6.87 dB at 100 %; the line at three times the carrier minus the
input rises from nothing to -22.3 dB at 50 % and -16.4 dB at 100 %.

## Feedback

![Feedback decay and the clamp](cc_feedback.png)

Top: an impulse through the feedback head (1/4 at 120 bpm). Every pass loses
20 log10(feedback): -12.04, -6.02, -2.50 and -0.92 dB per pass at 25, 50, 75 and 90 %, as
measured; at 100 % pass 200 equals pass 1 exactly. Bottom: at 100 % with a sine of 0.3
coming in (a whole number of periods per beat, so the passes add up), the line grows by 0.3
per beat and reaches the clamp at 1 in beat 4; from there it is clipped hard.

## Stereo spread of the defaults

![The defaults on the left and right outputs](cc_stereo.png)

The pedal at its defaults (120 bpm, taps 1/8, 1/4, 1/4 D at levels 80, 65, 50 % and pans
-50, +50, -25 %, feedback 1/4 at 35 %), Mix 100 %, for an impulse of 1. Each tap lands on
both sides by the constant-power pan law: tap 2 alone at 0.5 s is 0.249 left and 0.601 right
(0.65 times cos and sin of 3 pi / 8). From 0.75 s on the taps also read the feedback repeats,
so tap 3 at 0.75 s adds tap 1's first repeat: 0.674 left, 0.385 right. The repeats wander
between the sides because every tap re-reads each repeat at its own pan.

## Filter with its gain

![The Filter tap with its gain](cc_makeup.png)

The pedal multiplies the Filter by a make-up (1 + r a) / (1 + r g), a and g the resonance
feedback (1.7) and input gain (0.5) of the 4 pole lowpass: the closed form at DC is
(1 + r g) / (1 + r a), so the make-up alone returns the passband to 0 dB (+5.67, +6.98, +7.24 dB
at Amount 50, 85, 95 %). On top of it the level curve of the next section lowers the Filter
above 30 %, so the gain is +4.61, -1.04 and -3.97 dB at 50, 85 and 95 %; the passband at 20 Hz
then lies at the curve (-1.04, -8.01, -11.19 dB, also measured through the pedal,
`tests/unit/Plugins/ChronochromaPedal_test.cpp`) and the resonance peak at +6.9, +12.7 and
+19.4 dB.

## Module levels

![Loudness of a tap per module against Amount](cc_levels.png)

A comb is a selective resonator: a played note on its harmonics rings, anything else is
attenuated, and a long ring time passes less of a short note (the comb needs about its ring
time to build up). Pink noise averages that away, so the levels are measured on music: two
guitar recordings in `samples/` (a C major scale C3 to C5 and a palm-muted A minor pentatonic,
the author's own, MIT like the code; 16-bit mono 48 kHz). Tap 1 alone (1/8, level 100 %,
centre, wet only) with the module note on each of the 12 pitch classes in octaves 3 and 4;
integrated loudness after ITU-R BS.1770-4 (K-weighting, 400 ms blocks at 75 % overlap, gates
at -70 LUFS and -10 LU; a full-scale 1 kHz sine in one channel reads -3.004 LUFS, the
standard's -3.01), against the plain tap; the median over the notes of the scale ("in key").

Without a level curve the in-key Comb fell from -2.9 LU (Amount 0 %) to -14.2 LU (100 %),
averaged over the two recordings, and the in-key Filter climbed from -1.8 (30 %) to +14.0 LU
(100 %). The pedal's curves (bottom chart; a = Amount 0 .. 1):

- Comb: `3 + 11 max(0, (a - 0.3) / 0.7)^1.5` dB, Comb Odd 2 dB more (the author's choice;
  pink noise had it 1.5 to 2 dB below the Comb), both followed by a soft limiter that leaves
  the signal unchanged up to 0.5 and bends it towards 1 above (0.5 + 0.5 tanh((|x| - 0.5) / 0.5)).
- Filter: `-13 max(0, (a - 0.3) / 0.7)^2` dB on top of the make-up.

With them, the average of the two recordings in key lies at -0.2 to +0.5 LU for the Comb at
every Amount, at +0.1 to +2.9 LU for Comb Odd (in key the two combs measured alike, so the
extra 2 dB shows), and at -1.1 to +0.9 LU for the Filter from 40 % up (below, the Filter is
darker rather than quieter: -10.6 LU at 0 %, a peak on the note with the passband below it).
Out of key the Comb lies at -3.4 to -15.8 LU: the selectivity of the comb, which the curve
leaves in place. The two recordings differ: the sustained scale passes the comb better than
the short palm-muted notes (about 8 LU at 50 % without the curve), so the curves sit between
them.

## All Sound Off

![A ringing comb without and with All Sound Off](cc_soundoff.png)

MIDI CC 120 fades the taps out in 5 ms, then empties the line (`MultiTapDelay::clear()`, in
constant time: reads further back than the samples written since return 0, so the 4.6 MB
buffer is not touched inside `run()`), which ends the feedback, and resets the modules. Here
tap 1 runs a Comb on A3 at Amount 100 % (ring time 10 s) with feedback 80 % on a 220 Hz sine
of 0.05 for 0.5 s; the CC comes at 1.5 s, in the middle of a block. Without it the tap would
ring on at -9.3 dB RMS; with it the last non-zero sample is 4.96 ms after the CC, and the
output is exactly 0 from there on. The linear fade adds no step: the largest step in it is
0.0095, against 0.0127 in the 0.1 s before (the ring's own slope).
