# Half-band filter

Charts of `jp::designHalfband`, `jp::HalfbandDecimator` and `jp::HalfbandInterpolator`
(`dsp/Filters/HalfbandFir.h`): a linear-phase FIR lowpass with its cutoff at a quarter of the rate,
used to halve the rate and to double it again. Jays Twin's reverb quality Econ runs its spring tank
at half the rate between the two (`documentation/JaysTwin/README.md`, "Reverb quality").

Regenerate with `dev-scripts/dev-docs-plots.sh Filters/Halfband` (program `HalfbandExplore.cpp`,
data in `generated/`, rendering in `plots.sh`). All charts at fs = 48 kHz.

## Design

A half-band filter has every second tap zero except the centre tap (1/2), and its amplitude meets
A(w) + A(pi - w) = 1: pass-band and stop-band ripple are equal, and the pass edge and the stop edge
lie symmetric around fs / 4 (Wikipedia, "Half-band filter"). The taps are the ideal half-band
response sin(pi m / 2) / (pi m) under a Kaiser window. Kaiser's formulas (Oppenheim and Schafer,
"Discrete-Time Signal Processing", pp. 475-476) give the window's beta from the attenuation A,
beta = 0.1102 (A - 8.7) above 50 dB, and the length, N - 1 = (A - 7.95) / (2.285 dw), dw the
transition width in radians per sample. The odd taps are scaled so that the DC gain is exactly 1;
that keeps the half-band symmetry, so the Nyquist gain is exactly 0.

The requirement comes from the tank: what it returns is lowpassed at its fC of 4.3 kHz, so the pass
band must reach 5 kHz, and what folds below 5 kHz at half the rate (19 to 24 kHz) must be
attenuated: pass edge 5 kHz, stop edge 19 kHz, symmetric around 12 kHz, dw = 2 pi 14 / 48. Kaiser's
estimate for 90 dB is 21 taps; a half-band filter with nonzero end taps has 4 k - 1, so 23.

## Response

![Amplitude in theory for three lengths, the running decimator measured, and the pass band](hb_response.png)

Left: the amplitude in theory for 15 taps at 70 dB, 19 at 80 dB and 23 at 90 dB, and the running
23-tap decimator measured with sines (above 12 kHz the level of what folds). Right: the pass band.
From the summary:

| Taps, A | Pass ripple to 5 kHz | Stop band from 19 kHz | Delay | Multiplications per output |
|---|---|---|---|---|
| 15, 70 dB | 0.015 dB | -55.3 dB | 7 samples | 5 |
| 19, 80 dB | 0.0012 dB | -76.9 dB | 9 samples | 6 |
| 23, 90 dB | 0.0003 dB | -89.4 dB | 11 samples | 7 |

Kaiser's length estimate is a guide, not a promise: 15 taps (estimate for 70 dB: 15.8) reach
55.3 dB, 19 taps (80 dB: 18.2) 76.9 dB, 23 taps (90 dB: 20.6) 89.4 dB. The decimator measured with sines agrees with the theory within
4.4e-5 dB wherever the theory is above -80 dB. The decimator computes only the nonzero taps: the
centre and 6 symmetric pairs per output sample at 24 kHz; the interpolator's second output of each
pair is a delayed input sample (its phase has only the centre tap, 2 x 1/2).

## Down and up

![Gain and image or alias of a tone through the decimator and the interpolator](hb_pair.png)

A tone at 48 kHz through the decimator and the interpolator: its gain (red) and the tone at
24 kHz - f (blue), the image of a tone below 12 kHz or the alias of one above it. Up to 5 kHz the
gain is within 0.0006 dB and the image at most -89.6 dB; from 19 kHz on the alias is at most
-89.6 dB. Between 5 and 19 kHz the pair has its transition: there the tank has nothing to return.
The pair delays by 21 samples at 48 kHz (twice 11, less one: the decimator's output stands for the
second of its two inputs, the interpolator puts it at the first of its two outputs), 0.44 ms.

Tests: `tests/unit/Filters/HalfbandFir_test.cpp` (half-band symmetry, unit DC and zero Nyquist, pass
and stop band, decimator and interpolator against the theory with sines, the pair as a delay, reset).
