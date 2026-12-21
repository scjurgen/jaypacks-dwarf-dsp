# Phase vocoder pitch shift

Checks `dsp/Spectral/PhaseVocoderPitchShifter.h`: `PhaseVocoderPitchShifter<Voices>`, one input and `Voices` outputs on a shared
analysis, each shifting by -12 to +12 semitones. A caller can read the peaks of a frame between `analyseHop()` and
`synthesiseHop()` and choose the shifts for that same frame (`documentation/PeakPitch/`).
Frames of 128 x `frames` samples every 128 samples; Jays Basement, Khans Voice and Jays Tetrachoir use 10 frames, or 8 with Economy on. All numbers
are at 48 kHz and come from `generated/summary.txt` of `PhaseVocoderExplore`.

| frames | FFT | bin width | latency |
|---|---|---|---|
| 8 | 1024 | 46.9 Hz | 1024 samples, 21.3 ms |
| 10 | 1280 | 37.5 Hz | 1280 samples, 26.7 ms |

The latency is the FFT size: the window and one hop of buffering.

## Pitch

![pitch error](pv_pitch.png)

A frame starts on a whole sample. Rounding the frame distance once per setting would give errors of up to half a step
of the distance (13.5 cent steps around unison, 27 cent at -12). The voice reads its stretched signal at the exact ratio
instead: the measured error is 0.0 cent over -12 to +12 semitones in 0.05 steps (fit step 0.1 cent).

## Signal to residual

![signal to residual over the shift](pv_shift.png)

One sine, everything that is not the shifted sine counted as residual:

| sine | 8 frames | 10 frames |
|---|---|---|
| 110 Hz, lowest over the shifts | 43 dB | 43 dB |
| 440 Hz | 55 dB | 61 dB |
| 3000 Hz | 40 dB | 40 dB |

At 3 kHz the limit is the linear interpolation of the read-back, the same for every length.

## Level over the input frequency

![level and residual over frequency](pv_frequency.png)

Shown for -5 and +7 semitones. Shifting down, a low E (82 Hz) comes out within 0.1 dB.

## Shifting up

A bin that would land above Nyquist is left out, so it cannot fold back. Sines of 13 to 22 kHz an octave up come out
below -100 dB. The price: an octave up, nothing of the input above 12 kHz is heard.

## Sweeping the pitch

A frame advances its phase by the distance from the frame before, not by the one chosen now. The unit test
`PhaseVocoder.SweepingThePitchKeepsTheLevel` sweeps a 2 kHz sine by +-12 semitones twice a second: the level stays
within -0.2 and +0.1 dB for 6, 8 and 10 frames. With the wrong distance it drops by 2.2 to 5.8 dB.

## Low notes with harmonics

![saw an octave down](pv_spectrum.png)

A single sine says little about a guitar note: partials closer together than about 3 bins are not resolved, fall into
one peak's region and can cancel. Saws an octave down, largest deviation of the first eight harmonics from their level
in the input:

| saw | 8 frames | 10 frames |
|---|---|---|
| 82 Hz (low E) | -58 dB | -51 dB |
| 110 Hz (A) | -22 dB | -0.4 dB |
| 165 Hz | -0.1 dB | 0.0 dB |
| 220 Hz | 0.0 dB | 0.0 dB |
| 330 Hz | -0.1 dB | -0.1 dB |

So a clean octave down of every harmonic needs a fundamental of about 165 Hz with 8 frames and 110 Hz with 10; below
that single harmonics are missing from the shifted tone. This is the window length, not the implementation: the
AbacDsp classes it is ported from lose the same harmonics.

## Cost

Every bin of a peak's region is the analysis bin turned by one angle, so the peaks are found once for all voices and
a voice needs one cosine and sine per peak instead of per bin (header brief). The unit test
`PhaseVocoder.SameOutputAsTheMethodWrittenOutBinByBin` compares the output with the method written out bin by bin,
on a sine, a saw chord and noise while the pitch changes: the difference is below -70 dB. Times on the device are in
`docs/plans/pitch-shifters.md` (Jays Basement).
