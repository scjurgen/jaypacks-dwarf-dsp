# Chronochroma

Charts of the blocks of Chronochroma (plan in `docs/roadmap.md`, section "Chronochroma"),
built as the plugin will use them: one line (`dsp/Delays/MultiTapDelay.h`) with four taps
and a feedback head at note values of the tempo (`dsp/Numbers/NoteValue.h`), the write
clamped to [-1, 1]; the comb (`dsp/Filters/TunedComb.h`), the LP24 of the pole-mixing
filter (`dsp/Filters/PoleMixingFilter.h`) and the ring carrier (`dsp/Wavetables/BankCarrierSource.h`
on a sine and a square). The pedal itself comes in step 3; the chart of the stereo spread
of its defaults comes with it.

`ChronochromaExplore.cpp` writes the data and `summary.txt`; all numbers here are from that
summary (48 kHz). Regenerate with `dev-scripts/dev-docs-plots.sh Chronochroma`.

## Tap arrivals

![Default taps at three tempos](cc_taps.png)

The default taps (1/8, 1/4, 1/4 D, levels 1 here) and the feedback head (1/4 at 35 %) for an
impulse at 60, 120 and 180 bpm. The taps read the line, which holds the input and its
feedback repeats, so every tap repeats at the feedback time too: the 1/4 D tap and the 1/8
tap reading the first feedback repeat land on the same sample (1 + 0.35). Every one of the
23 note values at 40, 120 and 300 bpm arrives on its exact sample (69 of 69). The line for
4/1 at 40 bpm is 1152000 samples, 4.6 MB of floats.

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
passband by about 6 to 7 dB.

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
