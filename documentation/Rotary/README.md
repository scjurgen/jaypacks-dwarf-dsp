# Rotary speaker

Checks `dsp/Modulation/RotorMotor.h`, `RotaryHorn.h` and `RotaryDrum.h`, the blocks of the plugins JP Rotor Motor, Horn
and Drum. 48 kHz; numbers from `generated/summary.txt` of `RotaryExplore` (`dev-scripts/dev-docs-plots.sh Rotary`).

## Speed

![speed](rotor_speed.png)

Default speeds and times: the horn reaches the fast speed in about a second, the drum in about five (from the slow
speed, a part of the full-range times 1.2 and 6 s); both brake linearly.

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

## The two bands together

![band sum](band_sum.png)

JP LR4 at 800 Hz, horn and drum at rest at the front, both at 0 dB, depths 0, left mic. The drum is at the base delay;
the horn's mic, 45 degrees off, hears it earlier, by more the larger the radius. Around the crossover this costs
0.38 dB at 0.05 m and 3.6 dB at 0.15 m, and at 0.3 m it cancels (35 dB). Turning, the offset moves through zero twice
per turn. This is the geometry of two sources at different distances, not an error of the split.
