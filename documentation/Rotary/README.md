# Rotary speaker

Checks `dsp/Modulation/RotorMotor.h`, `RotaryHorn.h` and `RotaryDrum.h`, the blocks of the plugins JP Rotor Motor, Horn
and Drum. 48 kHz; numbers from `generated/summary.txt` of `RotaryExplore` (`dev-scripts/dev-docs-plots.sh Rotary`).

JP Rotary is the same blocks in one plugin (`plugins/rotary/`); `tests/unit/Modulation/RotaryPedal_test.cpp` checks that
it equals the chain of these blocks, so the charts here apply to it unchanged.

## Speed

![speed](rotor_speed.png)

Default speeds and times: the horn reaches the fast speed in about a second, the drum in about five (from the slow
speed, a part of the full-range times 1.2 and 6 s); both brake linearly.

## Ramp curve

![ramp curve](rotor_curve.png)

JP Rotor Motor's Ramp Curve blends the linear ramp (0) with a first-order lag (1), time constant t / 5 so that the lag
is at 99.3 percent after the ramp time. The horn from rest, defaults 1.2 s up and 1.8 s down: 99 percent of fast after
1.19 s at 0, 0.84 s at 0.5 and 1.11 s at 1: the lag starts five times faster than the line and has a long tail, the
blend keeps the line's floor and arrives first. The angle is the integral of the speed in every case. The aligned stop
is not curved: its landing at the stop angle needs its constant deceleration. No measured spin-up curve of a real
Leslie is known (only rise and fall times, `docs/references.md`), so the shape is a choice by ear.

## Aligned stop

![aligned stop](rotor_stop.png)

From fast with a stop angle of 90 degrees: each rotor keeps its speed until braking at its brake rate ends at that
angle. Both rest at 90.000 degrees, the horn after 1.83 s, the drum after 7.05 s.

## The horn over one turn

![one turn](horn_turn.png)

Delay and gain of the two mics at a mic angle of 90 degrees: the delay is shortest and the gain 1 when the horn faces
the mic. The base delay is 0.917 ms.

## Doppler shift

![Doppler](horn_doppler.png)

A 2 kHz tone at 6.7 Hz and 0.15 m: measured +-36.83 Hz, radius * 2π * f_rot / c gives +-36.82 Hz.

## The horn's angle filter

![angle filter](horn_filter.png)

JP Rotor Horn's Angle Filter: a one-pole lowpass per mic whose coefficient moves linearly with how far the horn has
turned away (0 facing the mic, the full setting directly away), at the full setting reaching a cutoff of 2 kHz. Turned
directly away it takes -0.05 dB at 200 Hz, -3.5 dB at 2 kHz and -12.9 dB at 8 kHz on top of the amplitude modulation
(the chart is relative to the same angle without the filter); facing the mic it is transparent. The numbers are a
choice by ear, not a measured horn.

## The horn's reflections

![reflections](horn_reflections.png)

The cabinet as three bounces per mic (rear, left, right of the horn), each leaving the horn along its own direction, so
that the horn's amplitude modulation and Doppler act on it: a box 0.7 m wide and 0.5 m deep, the horn at its centre, a
mic 0.75 m away, wall reflection 0.5, the sum through a 4 kHz one-pole lowpass (`docs/references.md`: the image
method of Allen and Berkley is the model for paths and weights). At the front the level between 300 Hz and 6 kHz runs
from -7.2 to +2.9 dB around the -0.7 dB of the direct sound alone (a comb with a spacing of about 1 kHz, the rear bounce
adding 1.46 ms), with the horn turned away down to -21.5 dB in the notches. This is strong: the three bounces sum to
weights summing to 0.82 against the direct sound's gain of 0.7 at the default depth. The constants are experimental; the setting is off by default.

## The drum's Doppler

![drum Doppler](drum_doppler.png)

A 1 kHz tone through the drum at 5.7 Hz: the peak pitch deviation is within 0.007 percent of f 2 π f_rot swing for
settings of 0.05 to 0.75 ms (the plugin's range, default 0). At 0.75 ms and 1 kHz that is +-26.8 Hz (46 cents).

## The two bands together

![band sum](band_sum.png)

JP LR4 at 800 Hz, horn and drum at rest at the front, both at 0 dB, depths 0, left mic. The drum is at the base delay;
the horn's mic, 45 degrees off, hears it earlier, by more the larger the radius. Around the crossover this costs
0.38 dB at 0.05 m and 3.6 dB at 0.15 m, and at 0.3 m it cancels (35 dB). Turning, the offset moves through zero twice
per turn. This is the geometry of two sources at different distances, not an error of the split.

With the horn's reflections on (radius 0.15 m, depth 0, rest at the front) the deepest point of the sum falls to
-13.0 dB: the comb of the reflections lands on the crossover region. With the drum's Doppler at 0.31 ms the drum's delay
moves to where the 0.15 m horn's is, and the deepest point is -0.29 dB instead of -3.6 dB; this holds at rest at the
front only, as the offset between the two moves with the rotors.
