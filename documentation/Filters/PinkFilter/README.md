# Pink filter

Chart of `jp::PinkFilter` (`dsp/Filters/PinkFilter.h`): Paul Kellett's "economy" pink noise filter, three
one-pole lowpasses and a direct term, as ported from AbacDsp `Filters/PinkFilter.h`. Dissanova uses it for the
pink part of its Noise carrier. Sources: https://www.musicdsp.org/en/latest/Filters/76-pink-noise-filter.html (the
coefficients are in its linked file `pink.txt`; archive.org snapshot
https://web.archive.org/web/20260518154530/https://www.musicdsp.org/en/latest/Filters/76-pink-noise-filter.html,
both HTTP 200 on 2026-10-24) and https://en.wikipedia.org/wiki/Pink_noise.

Regenerate with `dev-scripts/dev-docs-plots.sh Filters/PinkFilter` (program `PinkFilterExplore.cpp`, data in
`generated/`, rendering in `plots.sh`). All charts at fs = 48 kHz.

![Power density of white and filtered noise, deviation from the ideal slope](pk_spectrum.png)

400 blocks of 16384 samples of uniform white noise from `jp::Random` (seed 1234), Hann window, mean power density
per third-octave band from 50 Hz to 10 kHz. White noise is flat; the filtered noise follows the ideal line of
-3 dB per octave. The level is a convention (the scale of 0.05 is AbacDsp's) and is left free; the slope is judged by the
deviation from the ideal line after removing the mean offset: at most 0.49 dB (at 1270 Hz). That figure contains the scatter of
the measurement (about 0.05 dB per band: another seed gives 0.51 dB at 79 Hz); from the coefficients alone, band by band, the
filter deviates by 0.451 dB at most (at 79 Hz; unit test `TheExactResponseIsWithinHalfADecibelOfThreeDecibelsPerOctave`), which
is the source's own claim of +-0.5 dB for this variant. The deviation is the staircase of the three poles: it swings
above and below the line twice over the band (chart, right). Uniform white noise in [-1, 1]
(RMS 0.577) leaves the filter at an RMS of 0.0858.
