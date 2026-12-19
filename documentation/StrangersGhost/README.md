# strangersghost

Charts of `jp::StrangersGhostPedal` (`plugins/strangersghost/StrangersGhostPedal.h`), the aux input of the reverb
`plugins/ghostparts/GhostReverb.h`. Everything is measured on the running class at 48 kHz with the plugin defaults
(diffusion 60 %, pre-delay 20 ms, size 12 m), dry muted and wet at 0 dB, the signal on the aux alone, left output.
What the reverb itself does (decay, damping, size, modulation) is charted in `documentation/Eigenghost/`; both
plugins run the same code.

Regenerate with `dev-scripts/dev-docs-plots.sh StrangersGhost` (program `StrangersGhostExplore.cpp`, data in
`generated/`, rendering in `plots.sh`).

## The three entry points

![Impulse on the aux at its three entry points](sg_impulse.png)

| Aux into | First sample | Peak of the response | Echo density reaches 0.9 |
|---|---|---|---|
| Pre-delay | 55.4 ms | -19.3 dBFS | 140.0 ms |
| Diffuser | 35.4 ms | -19.2 dBFS | 122.5 ms |
| Tank | 35.4 ms | -12.0 dBFS | 280.0 ms |

Before the diffuser the pre-delay of 20 ms is skipped, nothing else changes. Into the tank the response starts with
the single echoes of the 16 lines: sparse, sharp and 7 dB higher, and it takes twice as long to become dense. It does
not start earlier than before the diffuser at this diffusion, because each allpass passes part of its input directly.
At diffusion 0 the allpasses are pure delays, and the tank point is then earlier by their summed length (42 ms at
1.3 m; unit test `AuxIntoTheTankSkipsTheDiffuserToo`).

![Echo density per entry point](sg_density.png)

The normalised echo density (Abel and Huang) is the share of samples beyond one standard deviation in a 20 ms window,
divided by the share for Gaussian noise.

## Changing the entry point

![A tone on the aux while the entry point changes](sg_switch.png)

Three smoothed gains (20 ms) move the aux from one point to the next. A 237 Hz tone on the aux keeps sounding through
the changes at 1, 2 and 3 s; the slow swells are the reverb finding a new steady state. The energy above 5 kHz through
two changes is -121.6 dB: no click.
