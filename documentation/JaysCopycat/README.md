# Jays Copycat

Charts of Jays Copycat (plan in `docs/roadmap.md`, section "Jays Copycat"; the plugin in `docs/plugins/jayscopycat.md`).
They run the pedal itself (`plugins/jayscopycat/JaysCopycatPedal.h`) on its blocks: the hold loop
(`dsp/Delays/HoldLoop.h`) and the analog repeat stage (`dsp/Filters/TapeRepeat.h`). The pedal uses no pitch stage
(`dsp/Spectral/PitchStage.h` is kept for other projects and has no chart here). `JaysCopycatExplore.cpp` writes the data
and `summary.txt`; all numbers here are from that summary (48 kHz). Regenerate with
`dev-scripts/dev-docs-plots.sh JaysCopycat`.

## One Analog pass

![gain of one pass per Age, and through the pedal](jc_age.png)

Top: the transfer function of one pass (highpass and lowpass, `TapeRepeat::response()`) at Age 0, 25, 50, 75 and 100.
The highpass runs from 20 to 150 Hz and the lowpass from 16 kHz down to 2 kHz, both logarithmic over Age, so even Age 0
takes 3 dB at 20 Hz and 2 dB at 20 kHz; in the mid band Age 0 is transparent. Bottom: a 1/3 octave sweep of sine bursts
through the pedal, a held loop at Feedback 100 and Repeats Analog, the level of the second pass against the first at
Age 50 and 100 (0.05 amplitude, so the saturation does not act). The pedal follows the transfer function to within
0.19 dB (Age 50) and 0.20 dB (Age 100) from 25 Hz to 12.5 kHz; the remainder is the finite burst. Age 70 at 9 kHz is
-7.83 dB per pass.

## Ageing of a held loop

![level per pass](jc_ageing.png)

Top: noise through a 20 ms loop at Feedback 100, the level per pass against the first. Repeats 1:1 repeats bit for bit
(the largest sample difference between pass 1 and pass 16 is 0). Analog costs (pass 16 against pass 1) 8.2 dB at Age 25,
9.3 dB at 50, 11.3 dB at 75 and 17.0 dB at 100; the first passes lose the most, because what is left after them sits in
the middle of the band, where the filters are flat. The loss is the transfer function to the n-th power, checked in
`tests/unit/Filters/TapeRepeat_test.cpp` to 0.05 dB per pass.

## The level guard, Feed and a frozen loop

![guard](jc_guard.png)

Middle of the chart above: a 1 kHz tone of 0.05, 0.1 and 0.2 layered into the loop on every pass (Hold, Feed 100). The sum
would reach 3, 6 and 12 after 60 passes; the guard (the curve here: identity up to 0.5, then a tanh knee, 0.75 gives
0.73, 1 gives 0.88, 10 gives 1.00) holds the peaks at 0.81, 0.87 and 0.92. Bottom: Hold with Feed 0 (frozen), noise that
peaked at 0.83 at the input: it entered at Feed 100, so the guard took it down to a peak of 0.698 on the way in, and
then it stays at 0.698 for 300 passes with a largest sample difference of 0: a frozen loop only clamps and does not wear
the material down. Loud playing into a held loop at Feed above 0 is therefore limited on entry.

## Diffusion

![energy of the first repeat per ms](jc_diffusion.png)

An impulse through the loop at Time 100 ms, Feedback 0, the energy of the first repeat per millisecond against its
total. Diffusion crossfades the input between the plain and the diffused signal, so at 0 all the energy is in the first
millisecond (a single click at Time); at 25 the first millisecond still holds over 90 % of it, at 50 it holds 57 % (the
plain half and the start of the diffused half) and the rest spreads over tens of ms, and at 100 the repeat is a tail that
holds 90 % of its energy within 65 ms after Time. Nothing arrives before Time.

## Stereo wet

![correlation and level over Width](jc_stereo.png)

The wet is crossfaded between the mono wet (Width 0) and two allpass chains of different lengths (Width 100). The
correlation of left and right falls from 1.00 at Width 0 to -0.01 at Width 100. The level does not stay: because the
crossfade mixes signals that are partly correlated, the power of the wet dips by up to 3.6 dB at Width 50 (0 dB at 0 and
100). A power-preserving fade would remove the dip; this is a finding for the author's listening, not changed here.

## Time

![first repeat minus Time](jc_time.png)

The first repeat of an impulse arrives at Time to the sample from 20 ms to 8 s (17 settings, error 0 samples). The note
values (20 values, 1/32 T to 2/1) at 60, 120 and 180 bpm map to the same sample counts as `noteValueSamples()`,
clamped to 8 s (60 of 60); this checks the setter and the clamp, the audio path is the one above.

## Loop FX

![Serial and Parallel against their theory](jc_loopfx.png)

An external effect is simulated by a gain g and one sample of delay between Send and Return. Top, Serial: the repeats
fall by exactly g per pass (0.8, 0.95 and 1.0; the measured and theory lines are the same, the difference over 60 passes
is 0.000 dB), and the loop is one sample longer than Time. Bottom, Parallel: a held 1 kHz tone grows by the loop gain
|1 + g e^-jw| per pass, 0.82, 2.27 and 3.51 dB for g 0.1, 0.3 and 0.5 (measured the same over passes 1 to 8) until the
guard takes over. The tone settles at 44.6 and 46.1 dB above its start of 0.01 (g 0.3 and 0.5), an amplitude of about 2.0
in the wet: the guard bounds what is written back into the line, while the wet is the sum of the repeat and the Return,
so it can reach about +6 dBFS. On the Dwarf the loop through a cable is one JACK period (128 frames) longer, and through
Jays Basement at 0 semitones 1280 samples more (`docs/device.md`); that is measured on the device, not here.

## Echo In and Feed In

![what the switches keep out](jc_switches.png)

The wet level per 100 ms loop pass. Top: Echo In with Hold off, a noise burst at 0 s and another at 1 s, the switch off
at 0.6 s: the repeats of the first burst go on falling by the Feedback (-3.098 dB per pass at 70), nothing of the second
burst enters (the largest sample difference to a run without it is 0). Bottom: Feed In under Hold, noise played all the
time at Feed 50, the switch off from 1 to 2 s: the loop stands still (the passes at 1.5 and 2 s differ by 0, -26.977 dB
against -25.272 dB with the switch on at 1.5 s), and layering goes on when the switch returns.

## Not covered here

The Age corners and the drive are choices for the sound, not theory; the author's listening decides them. The silence
gate is in `documentation/SilenceGate/`.
