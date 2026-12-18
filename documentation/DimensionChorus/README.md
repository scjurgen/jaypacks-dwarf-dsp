# Dimension chorus

Checks `dsp/Modulation/DimensionChorus.h`, a stereo chorus routed like the Roland Dimension D (SDD-320):

    outL = inL + g (a - hp(b))      a: inL delayed by 9 ms + depth * lfo
    outR = inR + g (b - hp(a))      b: inR delayed by 14 ms - depth * lfo

The dry path goes around the delays, each side's delayed signal is added to it, and also to the other side, inverted
and high passed at 200 Hz; g is -1 dB. Nothing goes back into a delay. One triangle LFO drives both delays in
antiphase. The routing is that of the block diagram in the owner's manual; polarity and high pass of the cross path
are from secondary sources, delays and levels are AbacDsp's (`docs/references.md`). Speed and Depth here are the knobs
of AbacDsp's Jays Twin: 0.1 to 4 Hz, geometric, and up to 3 ms. 48 kHz; numbers from `generated/summary.txt` of
`DimensionChorusExplore` (`dev-scripts/dev-docs-plots.sh DimensionChorus`).

## Delays

![tap delays](dc_taps.png)

## Response

![response](dc_response.png)

With the delays at rest. From one input, its own output is a comb and the other output gets the inverted signal
without the lows. A mono source (both inputs) gives two different combs, and their sum is
1 + g (1 - hp)(a + b) / 2: the cross path cancels the delayed signals except where the high pass holds it back, so the
colour of the sum is at low frequencies only. Measured and theory differ by 0.00001 (linear gain).

## Fractional reads

![level of a read](dc_interpolation.png)

The delay is read with a cubic (Hermite) interpolation. Half way between two samples it loses 0.5 dB at 10 kHz, 2.5 dB
at 15 kHz and 8.4 dB at 20 kHz, on the delayed signal only.

## Width and level

![correlation and level over depth](dc_stereo.png)

Mono white noise: left and right correlate by -0.12, their sum by 1.00 with the input and at its level. Each side is
3.6 dB louder than the input. The wet part rises over the first 0.25 ms of depth (Depth 0.8); Depth 0 passes both
inputs bit for bit.

## Pitch movement

![pitch shift](dc_pitch.png)

A triangle moves a delay at one speed, so the pitch shift is constant and changes sign at the turns: up on one side
while down on the other. The delay's slope is 4 x speed x depth; the shift it gives:

| Speed | Depth 2 | Depth 5 | Depth 10 |
|---|---|---|---|
| 0 (0.1 Hz) | 0.4 cent | 1.0 cent | 2.1 cent |
| 5 (0.63 Hz) | 2.6 cent | 6.6 cent | 13 cent |
| 10 (4 Hz) | 17 cent | 41 cent | 81 to 85 cent |
