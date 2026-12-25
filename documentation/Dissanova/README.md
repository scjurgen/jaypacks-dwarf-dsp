# Dissanova carrier

Charts and measurements of the carrier of Dissanova: the sources in `dsp/Generators/PulseCarrierSource.h`,
`NoiseCarrierSource.h` and `dsp/Wavetables/BankCarrierSource.h` and the frequency path and phase in
`dsp/Generators/CarrierPhase.h`. The design is in `openspec/changes/add-dissanova-pedal/design.md`; this folder checks it
against theory. Every source ends zero-mean with the same RMS (0.5) at every shape and pitch, so the blocks after it never know
the family. Regenerate with `dev-scripts/dev-docs-plots.sh Dissanova` (program `DissanovaExplore.cpp`, data in `generated/`,
rendering in `plots.sh`). All charts at fs = 48 kHz.

## The Pulse source against the exact pulse width

![Harmonics of the Pulse source and of the exact pulse width, 100 Hz](dz_pulse_spectrum.png)

The Pulse source is a sigmoid comparator on a sine, `tanh(k' (sin(2 pi phase) - t))`, with t = cos(pi D) for the duty D; the
reference is the wavetable oscillator's `setPwm` with a saw and the strong mode (a saw minus its copy shifted by the duty: an
exact band-limited pulse of 135 harmonics). Harmonics in dB re the fundamental at 100 Hz (edges 2 samples or 0.0044 cycles wide,
whichever is longer). Where the exact pulse has content (above -40 dB re the fundamental, harmonics 1 to 20) the soft pulse lies
within 0.72 dB (duty 20 %) and 0.34 dB (duty 5 %) of it; both follow the same sinc envelope with its zeros at k D = 1, 2, 3 ... The
soft edges take the upper harmonics down: the highest of harmonics 60 to 135 is -38.9 dB against -31.7 dB (20 %) and -29.1 dB
against -20.8 dB (5 %), and above the bank's 135 harmonics the soft pulse has content (at most -64.4 dB and -54.9 dB) where the
band-limited pulse has none. The ideal rectangle's harmonics fall as 1 / k, the soft edge adds a roll-off.

Not an exact pulse width but a measured contract: the mean of a pulse with tanh edges is not -2 asin(t) / pi (the ideal
rectangle) and the RMS of a pulse that cannot reach its plateau is smaller, so the source tabulates both by quadrature
(unit tests: `tests/unit/Generators/PulseCarrierSource_test.cpp`): duty 50, 20 and 5 % within 0.1 % at the anchors, the
duty sweeps without a staircase (the duty is monotonic over 100 shape steps and the largest step is below 1 %), edges of equal
speed at every duty (2 pi k per cycle, 252 to 259 against 251.3), 2.9 to 3.1 % of the cycle between the two levels at 100 Hz,
RMS within 0.0008 dB and mean below 1.3e-5 over shape 0 to 100 % at 0.5 Hz to 11 kHz.

## Level and mean across the families

![Carrier RMS across the shape](dz_level.png)

RMS of the equal-RMS carrier in dB re c_carrierRms (0.57), at 100 Hz and 2 kHz, over whole periods, shape 0 to 100 % in steps of
5 %. Odd, Full and Pulse lie within 0.019 dB of each other (RMS 0.5696 to 0.5709); the Noise family is a statistical level over
10^6 samples and lies 0.05 dB above in the middle (the pink mix). The mean of the tone families is below 1e-5 of the peak, except
for the narrowest pulse at 2 kHz (2.2e-4): see Aliasing.

## The family crossfade

![Odd to Full at 440 Hz, shape 60 %, the change at 5 ms](dz_crossfade.png)

The weights of the old and the new family move linearly in 15 ms on one shared phase: the carrier changes from the triangle-to-square
mix of the Odd row to the rounded-saw-to-saw mix of the Full row without a jump. The largest step during and after the change is
0.2393, exactly the largest step of the steady carriers (1.0 x; the spec allows 1.5 x).

## Sum and difference lines

![Spectrum of a 1 kHz sine times a 300 Hz sine](dz_lines.png)

Through `RingModulator` with both lowpasses open: lines at 700 and 1300 Hz, every other bin 99 dB below them with a Hann window (an exact
projection over whole periods in the unit test gives 96 dB; the spec asks for 80 dB). The lines are 0.5 c sqrt(2) / 2 = 0.2015 each for an
input of amplitude 0.5.

## The offset gate

![Square carrier at 4 Hz, offset 0, 0.5 and 1](dz_gate.png)

Offset 0 is the ring carrier (a square of RMS 0.57, plateaus at +-0.57), offset 1 a gate that takes only 0 and 1: over one second
23980 samples are above 0.99, 23980 below 0.01 and 40 lie on the eight edges of the band-limited square. Offset 0.5 is the exact mean of the two.

## Aliasing

![Aliased components against the strongest sideband](dz_aliasing.png)

A sine at 0.2 of the sample rate (9.6 kHz) times a carrier of the family at 100 Hz to 7 kHz; the largest component more than 40 bins
(29 Hz of a 65536-point Hann FFT) away from every line f_in +- h f_c, h up to the carrier's harmonics (0.3 fs / f_c at most), in dB re the strongest line. The bank
limits the carrier to 0.3 of the sample rate, so 0.2 + 0.3 = 0.5: nothing folds. What is left are the images of the interpolation
between table samples: Odd (triangle, square) and Full (saw) -76.7 dB or lower at every carrier frequency (spec: -60 dB); the floor of the
measurement is about -106 dB. Not covered by the claim, and measured:
a 5 % pulse (the edge is two samples wide, its harmonics reach past Nyquist): -95 dB at 100 Hz, -45 dB at 250 Hz, -34 dB at 500 Hz,
-29 dB at 1 kHz, -19 dB at 1.7 kHz, -11 to -5 dB above 2.5 kHz; a bright input at 0.4 fs against a square: -94 dB at 100 Hz, -27 dB at 250 Hz,
-14 dB at 1 kHz, 0 dB above 5 kHz. A narrow pulse or a bright input that aliases is a sound the script author may choose.
With a whole number of samples per period a folded harmonic of a narrow pulse can land on DC: the mean of the 5 % pulse is 2.2e-4 of the
peak at 2 kHz and about 1e-2 at 8 kHz (the carrier test measures the pulse up to 1 kHz).

## Gate against ring modulator

![RMS of the gate re the ring carrier](dz_gate_level.png)

With the carrier RMS at 0.5 the gate of Odd and Full (offset 1: (c_p + 1) / 2) was 0.23 to 2.98 dB louder than the ring carrier, 1.14 dB on
average, because the gate is a unipolar signal of a peak of 1 and a mean of 0.5. The common carrier RMS `c_carrierRms` is therefore 0.57:
the gate of Odd and Full is now -0.90 to +1.84 dB around the ring carrier, mean 0.004 dB. The Pulse family follows the square root of its
duty (+1.8 dB at 50 % to -8.6 dB at 5 %); a narrow gate is quiet and it is not equalised.

## The ratios of the Interval script

![Where the partials of a harmonic tone lie after ring modulation by r times its pitch](dz_interval.png)

A harmonic tone at f0 = 220 Hz (twelve partials of amplitude 1 / n) times a sine carrier at r f0: the product has its lines at
|n +- r| f0. The chart gives, for every quarter ratio from 1/2 to 5, the share of the power (a Hann FFT of 65536 samples, the
power of the bins around each line) that lies on integer multiples of f0 (the harmonic series of the note), on odd multiples
of f0 / 2, and elsewhere; the eight ratios of `plugins/dissanova/scripts/interval.lua` (1/2, 1, 3/2, 2, 5/2, 3, 4, 5) are the peaks.

- **Whole ratios** (1, 2, 3, 4, 5): 100 % of the power on the harmonic series of the note. The line at f0 stays, 2.5 dB (ratio 1),
  0 dB (2), 4.1 dB (3), 6.6 dB (4) and 8.5 dB (5) below the strongest line; ratio 1 turns the first partial into DC (the
  difference of a partial and a carrier of the same frequency).
- **Half ratios** (1/2, 3/2, 5/2, and 7/2, 9/2): 100 % on odd multiples of f0 / 2, no line at f0 at all, the lowest strong line at
  f0 / 2: the spectrum of a note an octave lower with its odd harmonics only.
- **Everything between** (quarters: 3/4, 5/4, 7/4 ...): 100 % on neither series, the lowest strong line at f0 / 4: inharmonic.

The header of the script says the same. That the half ratios sound hollow and the whole ones keep the note is what the spectrum predicts;
the author's listening test on the Dwarf decides how they sound.

## The factory scripts

Nine scripts, each with its X and Y in its header (`-- X:` and `-- Y:`); the knob moves of the scripts take a fixed 20 ms (`ms = 20,
glide = 1`), so that the smoothing does not follow the Tempo knob. Tested in `tests/unit/Plugins/DissanovaPedal_test.cpp` against the
carrier (the frequencies of the notes, the families, the shape, the glides) and in `tests/host/Dissanova_test.cpp` through the binary:

- Interval follows a played 220 Hz note at every one of its eight ratios within 0.107 cent (the error of the YIN detector on a sine);
- Pentatonic Follow visits exactly the degrees 0, 3, 5, 7, 10 and 12 above the played A3, all of them in 36 steps, each within 1 cent;
  Pentatonic Hop lands only on the fifteen notes of the scale over three octaves (A2 to G5);
- Dive starts the carrier at 622.23 Hz for a played 220 Hz and Y 50 (an octave and a half above, -0.065 cent off), is three quarters of an octave above the pitch at the
  halfway point (linear in semitones) and on the pitch after the 219 ms of X 40;
- Noise Breath starts at the shape of Y (0.6 for Y 60) in the Noise family and falls linearly to the tone in the 258 ms of X 40;
- Texture moves through Odd, Full, Pulse and Noise on four steps; Siren reaches 110 Hz and 110 Hz x 2^(0.5 + 4.5 Y / 100) alternately,
  at the end of each step for X 100;
- Gate through the binary (X 55, Y 30): 3.9 cycles per second (expected 3.8), open 30.2 % of the time at 1, 0 or 1 apart from the
  edges (3.5 % of the samples).
