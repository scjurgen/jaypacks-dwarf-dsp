# Jays Organ

Charts of the organ engine (`plugins/jaysorgan/JaysOrganEngine.h`) against the tables and laws it is built on. The wheels, the
click and the decay by themselves are charted in AbacDsp (`documentation/Generators/`), from where they are ported bit for bit.
`JaysOrganExplore.cpp` writes the data and `summary.txt`; all numbers here are from that summary (48 kHz). Regenerate with
`dev-scripts/dev-docs-plots.sh JaysOrgan`.

## Level over the keyboard

![levels](jo_levels.png)

One full drawbar alone, every key of a manual (MIDI notes 36 to 96), measured with a tone fit at the frequency of its wheel, against
the level of the contact in the instrument (level of the wheel over the taper resistor, `Tonewheel::contactGain()`). The curves
lie on each other: the largest difference is 0.07 dB. The steps are those of the resistor values. At the top of the
keyboard the high drawbars fold back an octave, which is why 1' and 2 2/3' rise again at the end.

## A key

![key](jo_key.png)

Middle C with all eight drawbars, pressed at 0 and released at 50 ms, without and with the key click. The contacts close one
after another over the first 7 ms, so the wave builds up in pieces. The click is the roughness between 2 and 6 ms.
After the release the output is exactly 0 at the latest after 4.6 ms.

## Percussion

![percussion](jo_percussion.png)

The 3rd harmonic of a held middle C with the fast and the slow decay, in windows of 10 ms, against the law
`exp(-(t / T)^1.75)`: at most 0.04 dB off, down to -40 dB.

## Pressure on a drawbar

![expression](jo_expression.png)

A drawbar that full pressure moves to 8, from four positions at rest. Above position 1 the level is 3 dB per position (within
0.09 dB), below it fades linearly to nothing. With a negative position the drawbar waits: at -8 it only comes in above half
of the pressure. The small steps are those of the controller's 7 bits.

## Many keys

![keys](jo_keys.png)

The peak of the output for 1 to 16 keys, four semitones apart from C2 up, all eight drawbars full out. Without a limit 16 keys
would reach 3.2. The output is linear up to 0.7 and then bends towards 1, which in this registration starts with the
first low key and is complete from the third on: at Vol 0 dB a full organ is driven into the soft limit. About 13 dB less Vol
keep 16 such keys clean.
