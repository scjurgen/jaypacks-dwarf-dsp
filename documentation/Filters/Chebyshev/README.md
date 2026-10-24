# Chebyshev lowpass

Charts of `jp::designChebyshev4` and `jp::ChebyshevBiquad` (`dsp/Filters/ChebyshevBiquad.h`): the
type 1 lowpass of order 4 (two biquads, 24 dB per octave) that Dissanova uses before and after
its multiplier. The design follows the closed-form poles of AbacDsp's `ChebyshevBiquad`
(`Filters/Biquad.h`) without `std::complex`; the program checks it against the closed-form
magnitude 1 / (1 + eps^2 T4(x)^2), x = tan(pi f / fs) / tan(pi fc / fs), which is independent
of the pole code. Reference: https://en.wikipedia.org/wiki/Chebyshev_filter (HTTP 200 on 2026-10-24).

Regenerate with `dev-scripts/dev-docs-plots.sh Filters/Chebyshev` (program `ChebyshevExplore.cpp`,
data in `generated/`, rendering in `plots.sh`). All charts at fs = 48 kHz.

## Response and ripple

![Response at three ripples, cutoff 2 kHz](ch_response.png)

The cutoff is the edge of the ripple band, not the -3 dB point. An even order peaks at 0 dB inside
the passband, so DC sits at -ripple dB and the response touches both limits twice (order 4: two
peaks, one dip between, one dip at DC). Measured on the stored float sections: ripple set 0.1, 1
and 3 dB measures 0.100003, 1.00001 and 3.00003 dB of ripple, the passband peak within 1e-5 dB of 0 dB
and DC at -0.100011, -0.999984 and -2.99996 dB.

## Stopband

![Stopband against a Butterworth of order 4](ch_stopband.png)

At 1.5 times the cutoff a 1 dB ripple gives -21.92 dB (closed form -21.92 dB; the textbook -21.6 dB
of the analog prototype is at x = 1.5, the bilinear transform warps 1.5 times the cutoff in Hz to
x = 1.511). A Butterworth of order 4 with its -3 dB point at the same frequency gives -14.50 dB.
0.1 dB ripple gives -11.73 dB, 3 dB gives -27.74 dB: more ripple, steeper skirt. At 2 times the
cutoff: -24.12, -34.57 and -40.41 dB (Butterworth -24.70 dB).

## Float or double

![Design error against the closed form](ch_precision.png)

Largest dB difference between a design (coefficients stored as float, response evaluated exactly in
double) and the closed form, over 5 Hz to 0.499 fs wherever the reference is above -70 dB, per
cutoff. A design in float arithmetic is worse than one in double arithmetic (stored as float in both
cases). The cause at low cutoffs is the DC gain of a section, 4 g / (1 + a1 + a2): the sum 1 + a1 + a2
is about 7e-6 at 20 Hz and the float digits near 2 are 1.2e-7 apart, so the stored section is
off by about 1.7 %. The threshold is 0.05 dB; the cutoff above which every cutoff meets it:

| Ripple | float design | double design |
|---|---|---|
| 0.1 dB | 48.6 Hz | 34.2 Hz |
| 1 dB | 72.3 Hz | 44.3 Hz |
| 3 dB | 107.5 Hz | 53.3 Hz |

Decision: the design runs in double (once per change, never per sample), the coefficients and the
processing are float, and the cutoff has a floor of 0.00125 of the sample rate (60 Hz at 48 kHz).
At the floor, over ripples 0.1, 0.5, 1, 2 and 3 dB, the unit test finds at most 0.041 dB (limit 0.05).
The error is in the DC gain, not in the shape, so below the floor the passband is level but a
fraction of a dB too loud or quiet.

## Sweeps

`tests/unit/Filters/ChebyshevBiquad_test.cpp`: a 20 ms cutoff sweep from 20 kHz to 200 Hz on a chord,
updated in blocks of 128, makes steps 1.05 times the steady step with the coefficient ramps
(`RampedBiquad`) and 3.2 times when the coefficients are applied at once; a 1 s sweep with blocks of 16: 1.07.
