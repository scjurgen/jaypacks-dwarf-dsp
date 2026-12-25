# Plan: Dissanova

A finished plan moved out of `docs/roadmap.md`. Its sections keep their names; the state of every plan is in the index of `docs/roadmap.md`.

## Dissanova

A ring modulator steered by a Lua script (OpenSpec change `add-dissanova-pedal`, 2026-10-24,
`openspec/changes/add-dissanova-pedal/`): mono in, mono out, one carrier whose frequency, family (Odd, Full, Pulse,
Noise), shape and DC offset (ring to gate) the script sets, with a pre and a post Chebyshev lowpass (order 4) around the
product. Same face as Ship Ahoy (Mix, Tempo, Script, X, Y) on the shared `scripting/` layer; Ship Ahoy stays untouched.
Chords come from parallel instances on the board. Specs: `dissanova-carrier`, `dissanova-script-engine`,
`dissanova-surface`; the tasks of the change are numbered as the steps below.

| Step | Content | Status |
|---|---|---|
| 1 | This section | done |
| 2 | `dsp/Filters/ChebyshevBiquad.h` (port, order 4) with coefficient ramps, tests, `documentation/Filters/Chebyshev/`, provenance | done |
| 3 | `dsp/Filters/PinkFilter.h` (port, Kellett) with `documentation/Filters/PinkFilter/`, `BasicWave::RoundedSaw` in the wavetable bank | done |
| 4 | Carrier: frequency path and phase, Odd and Full sources, Pulse source (sigmoid comparator), Noise source, header briefs | done |
| 5 | Carrier assembly: family crossfade, offset blend, multiplier chain with mix, `documentation/Dissanova/` | done |
| 6 | Plugin and script engine: `plugins/dissanova/`, command table and hooks, host tests, Ship Ahoy unchanged, API reference and `notes` copy | done |
| 7 | Factory scripts (Classic, Pentatonic Hop, Interval, Pentatonic Follow, Noise Breath, Texture, Siren, Dive, Gate) and presets | done |
| 8 | Face (modgui, graphics, artwork list), snapshot, plugin page, README | done |
| 9 | Dwarf: build-dwarf, device test, perf (also two instances), sanitizer build | done |
| 10 | Definition of done (done, 2026-10-24), the author's listening test on the Dwarf (rounded saw ramp, Interval ratios, noise mix, default ripple, the ranges of the factory scripts) | open: the listening test |

Measured in step 2: `ChebyshevBiquad` (order 4, type 1 lowpass, two `RampedBiquad` sections, design in double, float coefficients,
open = bypass) has 11 unit tests, no warnings. Ripple set 0.1, 1 and 3 dB measures 0.100003, 1.00001 and 3.00003 dB, DC at
-ripple; 1.5 x cutoff at 1 dB ripple is -21.92 dB (the -21.6 dB of the analog prototype, warped by the bilinear transform;
Butterworth order 4: -14.50 dB). **Finding:** a float design, and even a double design stored as float, misses 0.05 dB at low
cutoffs (the DC gain of a section depends on 1 + a1 + a2, about 7e-6 at 20 Hz against float digits of 1.2e-7); the design runs
in double and the cutoff has a floor of 0.00125 fs (60 Hz at 48 kHz; 0.041 dB at most from there, five ripples), so the
carrier spec's lowpass range is 60 Hz to 21.6 kHz, not 20 Hz. A 20 ms cutoff sweep on a chord makes steps 1.05 times the
steady step with the ramps and 3.2 times without. Charts and numbers: `documentation/Filters/Chebyshev/`.

Measured in step 3: `PinkFilter` (Kellett's economy version, three poles) falls by -3 dB per octave within 0.49 dB over 50 Hz
to 10 kHz (third-octave bands of 400 blocks of white noise, offset removed; the source claims +-0.5 dB), uniform white noise in
[-1, 1] leaves at an RMS of 0.0858; 4 tests, `documentation/Filters/PinkFilter/`. `BasicWave::RoundedSaw` (rise 80 %, fall 20 %)
is the twelfth waveform of the bank (131200 bytes more, 1574400 for all, built in 3.4 ms on the Mac): RMS 0.5, no DC, peak at
0.8 of the cycle, harmonics falling with 1/k^2 (the fifth is zero), band-limited per level; the charts of
`documentation/Wavetables/` are regenerated and unchanged in their numbers (-60.9 dB, 1.69).

Measured in step 4: the carrier's blocks, each with a contract (zero mean, RMS 0.5 at every shape and pitch) and unit tests.
`CarrierFrequencyPath` and `CarrierPhase` (`dsp/Generators/CarrierPhase.h`): a glide of 200 to 800 Hz is 0.0003 cent from 400 Hz
halfway and from 800 Hz at the end, the drift at depth 2 has a standard deviation of 1.97 semitones, the phase is exact to 1e-8
after 100 s and a reset gives phase 0 on the next sample. `BankCarrierSource` (Odd and Full rows on the bank): RMS 0.49991 to 0.50000
over shapes 0 to 100 % and 40 Hz to 11 kHz (0.0016 dB; the bare tables lose 0.3 dB or more with the pitch, a saw of five
harmonics against a thousand), mean below 4e-6 of the peak. `PulseCarrierSource`: duty 0.5000, 0.2000 and 0.0500 at the anchors,
monotonic without a staircase, edges of equal speed at every duty, RMS within 0.0008 dB and mean below 1.3e-5 from 0.5 Hz to
11 kHz; the closed forms of the design (mean, RMS) do not hold for soft edges, so both are tabulated by quadrature (66 kB per
instance, 3.4 ms to build on the Mac) and the design text says so. `NoiseCarrierSource`: sine, pink (0.45 dB from -3 dB per
octave from the filter's coefficients, 0.51 dB measured with scatter) and white from two independent streams mixed with cos and
sin weights: RMS 0.49997 to 0.50183 (0.03 dB). Findings: the waveforms of the bank are not aligned in phase, so a mix of sine and
triangle or rounded saw peaks lower (0.47 of the peak at the lowest) and shifts in phase; a measurement of RMS by sampling a period
of four samples (a quarter of the sample rate) cannot see a second harmonic. `documentation/Dissanova/` starts with the Pulse
source against the exact pulse width (within 0.72 dB for the low harmonics, the soft edges lower harmonics 60 to 135 by about 8 dB).

Measured in step 5: `DissanovaCarrier` (family weights that move linearly in 15 ms and always sum to 1, only families with weight are
computed; shape and offset on linear trajectories) and `RingModulator` (pre lowpass, product, post lowpass, constant-power mix before which
the dry signal is taken), 25 new tests, a counting `operator new` shows that `next()` and the setters allocate nothing. Two sines
(1 kHz times 300 Hz): lines at 700 and 1300 Hz of 0.17678 each, everything else 96.1 dB below (spec 80 dB); Mix 0 % gives the input bit for bit;
open lowpasses leave the product bit-identical; Mix 50 % output power 0.051970 against 0.051977; a pre lowpass sweep from open to 200 Hz in 100
ms on a guitar-like chord makes steps of 0.73 x the steady ones, and on bare sines an instant change makes 3.7 x those of the glide. A family
change makes no step beyond the steady ones (1.0 x). Aliasing of a sine at 0.2 fs: Odd, Full and triangle -76.7 dB or lower (spec -60 dB; -99.8 dB before the smaller wavetables of 2026-12-25); 5 %
pulse -45 dB at 250 Hz and -29 dB at 1 kHz, bright input at 0.4 fs against a square -27 dB at 250 Hz (allowed and documented). **Decision from the
measurement:** the carrier RMS is 0.57, not the bank's 0.5, so that the gate (offset 1) and the ring modulator (offset 0) are equally loud on average
(Odd and Full: -0.90 to +1.84 dB, mean 0.004 dB; at 0.5 the gate was 1.14 dB louder). **Open for the author:** the carrier spec asks for a mean below
1e-4 of the peak at every frequency, family and shape; a narrow pulse above about 1 kHz folds a harmonic onto DC when its period is a whole number of
samples (2.2e-4 at 2 kHz, 1e-2 at 8 kHz), which edges up to four samples wide do not remove. The source contract holds for the waveform before
sampling (1.3e-5), and a generic frequency has the folded content as tones, not DC. The tests measure the Pulse family up to 1 kHz; whether the spec should
say "except where aliasing folds onto DC" is the author's decision.

Measured in step 6: `plugins/dissanova/` (blueprint, `DissanovaPedal`, `DissanovaEngine`, `DissanovaScript.h` with 8 commands, the timers and the hooks of Ship Ahoy,
the script `classic.lua`, the library `notes.lua` with `Notes.hz()`, `AGENTS.md`, generated `API.md` and `constants.lua`), the face of five knobs as Ship Ahoy's;
the pedal is Ship Ahoy's with the speed ratio left out (a guitar pedal mostly has no transport) and the engine replaced. 41 new tests (9 plus 14 host tests
through the binary, 17 pedal tests; 1149 in all), also under ASan and UBSan for the unit tests; the generic host tests and the memory probe (no allocation in `run()`, nothing
left after `cleanup()`) pass for the bundle. Classic: X from 20 Hz to 5 kHz is exact at 0, 25, 50, 75 and 100 % (20, 79.53, 316.2, 1257.4, 5000 Hz), Y 0 is a sine and Y 100
a square (crest factor 1.414 and 1.188: a square of 27 harmonics overshoots by 9 % of its step), a script that sets nothing runs at 440.00 Hz, a glide
from a command in a glide continues without a jump (476.974 Hz before the second command, 476.958 after), a played 220 Hz sine gives a carrier of 440.027 Hz
(0.107 cent), `ResetPhase` from `OnNewPitch` resets once per note about 81 ms after its start and every note then has the same phase, steps keep their
distance and their sample exactly as in Ship Ahoy, a script that is broken keeps the previous one. **Core change:** a number outside its range was clamped
silently, the spec asks for a message: `scripting/LuaRuntime.cpp` now writes `SetShape: 'percent' = 250 is outside 0..100, clamped to 100` into the script log
(a bounded ring of 64 lines; one test; Ship Ahoy, Morphexsynth, MIDI Script and the core tests pass unchanged). **Finding:** the default glide is a fraction of the
step, which depends on Tempo and Step, so the first Classic smoothed the knobs with a time that followed the Tempo knob; Classic now asks for 20 ms (`ms = 20,
glide = 1`), and a test shows that tempo, sync and step change nothing for it; the generic host test exempts the clock controls of dissanova as it does for MIDI Script.
Not yet: the plugin page and the snapshot (step 8), the Dwarf (step 9).

Measured in step 7: the nine factory scripts (`plugins/dissanova/scripts/`, X and Y in every header) and nine factory presets (script, Mix, Tempo, X and
Y only; a test reads `presets.ttl`). 12 new tests (9 on the pedal against the carrier, 3 through the binary: all nine load with status ok, the
presets, the gate); 1161 in all. Interval follows a played A3 at all eight ratios within 0.107 cent (the detector's error on a sine); Pentatonic Follow
visits exactly the six degrees 0, 3, 5, 7, 10, 12 above the played note, Pentatonic Hop only the fifteen notes of A minor pentatonic over three octaves;
Dive starts at 622.23 Hz for a played 220 Hz with Y 50 (-0.065 cent from an octave and a half) and is on the pitch after the 219 ms of X 40, three
quarters of an octave above it halfway; Noise Breath starts at the shape Y (0.6) in the Noise family and falls linearly to 0 in the 258 ms of X 40; Texture
changes family on every step; Siren swings between 110 Hz and 110 Hz x 2^(0.5 + 4.5 Y / 100); Gate through the binary (since the tempo fix below: 3.5 cycles per second for X 55 at 105 bpm and 1/16; it was 3.9 at a rate in Hz)
(3.8 expected), 0 or 1 apart from 3.5 % of the samples on the edges. **Interval (measurement of 7.4):** a harmonic tone times a sine carrier at r f0 puts 100 %
of the power on the harmonic series of f0 for r = 1, 2, 3, 4, 5 (the line at f0 is 2.5, 0, 4.1, 6.6 and 8.5 dB below the strongest) and 100 % on odd
multiples of f0 / 2 for r = 1/2, 3/2, 5/2 (no line at f0, the lowest strong one at f0 / 2); every quarter ratio between puts the power on neither series
(`documentation/Dissanova/`, the header of `interval.lua` says the same). Findings: a first test of Dive passed for the wrong reason (an octave above 220 Hz
is the 440 Hz the carrier has before any note, so the highest frequency was found at sample 0); the chart of the ratios first joined the eight offered
ratios by straight lines, which suggested 50/50 mixtures between them: it now measures every quarter. The ratio list, the scale of Pentatonic Hop, the
ranges of Siren, Dive and Gate are the first choices for the author's listening test (step 10).

Done in step 8: the face is the generated one (five knobs, three over two, the Ringmod red, no new artwork file: `docs/plugins/images/` and the modgui folders are
already in `ARTWORK-LICENSE.txt`), the snapshot `docs/plugins/images/dissanova.png`, the plugin page `docs/plugins/dissanova.md` (background, the signal path
and the carrier as diagrams, the families, the measurements, timing, the commands, hooks and factory scripts, the techniques, the controls) with the X and Y table
generated from the script headers (`tools/script_headers.py` now takes a plugin, default both; `tools/test_script_headers.py` checks both pages), the README
section and the layout rows, a reference row for the ring modulation article. `build-mac` warns about no out-of-date snapshot of dissanova. It does warn about the
snapshots of eigenghost, jaystwin, midiscript and morphexsynth: they were out of date before this work (nothing of them or of the generator changed here) and are
left as they are. Performance on the page: "not measured yet" until step 9. The Lua editor (`lua-editor/`, completion for the commands and hooks of a plugin) has
no API file for dissanova: a candidate for later, not part of this plan.

Measured in step 9 (Dwarf, 2026-10-24, MOD OS 1.13.5.3315, 128 frames at 48 kHz): `tools/jp.py build-dwarf dissanova` passes at the first try (GCC 9.4, exports
only `lv2_descriptor`, symbol versions within the device's, modgui ok); the bundle is 415 kB and the plugin allocates 772 kB when it is created (peak 996 kB),
nothing while it runs. `tools/jp.py test-device dissanova` (`tools/device_tests/test_dissanova.py`, new, with the Mac helper `dissanova_expected`): 162 checks pass
with 0 xruns over the whole run: the lines of a 1 kHz sine times a carrier on the device equal the Mac's within a few thousandths of a dB for Odd (sine, square),
Full (saw), Pulse (duty 20 %), the offset at 0.5 and Classic at X 25, 50, 75 and Y 100 (-19.8928 dBFS against -19.8928 at 700 and 1300 Hz); the Gate's RMS is 0.1 dB from
the Mac; a played A3 and E3 and the factory script Interval at ratios 2 and 3/2 put the carrier where the Mac does (lines within 0.001 dB); all nine factory
scripts and every control extreme give no non-finite or denormal sample, nothing late or dropped; Mix 0 and bypass are bit-exact; a broken script keeps the old one
playing; the addressing is confirmed. `tools/jp.py perf dissanova` (3 cycles of 6 s): 3.0 points of mod-ui's DSP load at the defaults, 3.1 to 5.1 over the nine presets
(the highest is Pentatonic Follow, the one with the YIN pitch detector); `tools/device_tests/perf_dissanova_extra.py`: 2 instances 4.1 against 3.1 for one, two
Pentatonic Follow 5.9 against 4.4 for one, the families 2.3 (Noise) to 3.3 (Pulse); 0 xruns in every window. **Rule from the author (2026-10-24): performance is
statistics only**: no ceilings in tests (the device test reports the CPU as information; its first ceiling of 5 points failed by 0.1 to 2.3 points on a device
whose baseline moves), no optimising unless the author says it is needed; `CLAUDE.md` says so now. Findings: the played-note lines of the first test missed by
up to 31 dB because the carrier follows the detected pitch, whose error grows with the pitch (the Mac: 0.1 cent at 220 Hz, 1.0 at 440, 2.5 at 660, a line moves by
twice that times the ratio) and a fitted sine of 2 s has a resolution of 0.5 Hz; the checks now use the meter's 2.9 Hz bands and notes of 220 and 165 Hz; mod-ui's
readback went silent after many runs in a row (mod-host: `Failed to get data: Cannot assign requested address`), recovered by itself after minutes, and a reboot of the
device, which the author allows (2026-10-24), cleared it at once. The sanitizer build over everything (`cmake --build build-mac-asan`, all 1161 tests including the host
tests on the Dissanova bundle and its memory probe) is green.
