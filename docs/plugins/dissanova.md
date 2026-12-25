# dissanova: ring modulator steered by scripts

`plugins/dissanova/` (plugin `jp::DissanovaPedal`, DSP `jp::DissanovaEngine`), bundle `jaypacks-dissanova.lv2`, URI
`https://github.com/scjurgen/jaypacks-dwarf-dsp/plugins/dissanova`. Mono in, mono out. The input is multiplied by a
carrier whose frequency, family, shape and offset a Lua script decides, on every step of a tempo clock or when something
is played into it, between two lowpasses of 24 dB per octave that the script also sets. The default script (Classic) is a
free ring modulator: X is the carrier frequency, Y its shape. The face has five knobs: Mix, Tempo, Script, and X and Y,
whose meaning each script decides.

![dissanova pedal face in mod-ui](images/dissanova.png)

## Background

Ring modulation multiplies two signals. A product of two sines of the frequencies f and c is two sines at f + c and
|f - c|: neither of the two stays, and a tone with partials gives the sum and the difference of every partial with the
carrier, which is why a ring modulator sounds metallic and inharmonic unless the carrier follows the note [1]. Here that
is measured on the plugin: a 1 kHz sine times a 300 Hz sine gives two lines of 0.2015 at 700 and 1300 Hz and everything
else is 96 dB below them (`documentation/Dissanova/`). With a carrier at a whole or half multiple of the played pitch
the lines fall on a harmonic series (see Interval below); anywhere else they do not.

The idea is Ship Ahoy's: a script steers one thing, here the carrier instead of a filter cutoff. The sound is different
and its musical possibilities (intervals, a stutter, noise bursts) do not fit a filter, so the two plugins are separate
and Ship Ahoy stays as it is. A chord is several instances in parallel on the pedalboard, each script following the
played note at its own ratio; one carrier per plugin.

The name is a blend of Bossa Nova and Dissonance, brainstormed with no historical reason; the author's search for the name
found no product of that name (no source to cite for that).

## How it works

```mermaid
flowchart LR
    in([in]) --> prelp["pre lowpass (Chebyshev, order 4, open = bypass)"]
    prelp --> mult(("x"))
    carrier["CARRIER (c)"] --> mult
    mult --> postlp["post lowpass (Chebyshev, order 4, open = bypass)"]
    postlp -- wet --> mix["mix (constant power)"]
    in -- dry --> mix
    mix --> out([out])
```

Mix takes its dry signal before the pre lowpass, so Mix 0 % is the untouched input (bit for bit). The pre lowpass limits
what enters the product and so what can alias (the products of input and carrier land in the audible band after the
multiplier); the post lowpass is a tone control. A cutoff at the top of its range (0.45 of the sample rate) bypasses a
filter exactly, and both start open.

### The carrier

```mermaid
flowchart TB
    freq["SetFrequency, SetDrift: glide in semitones, drift"] --> fp["1 frequency path"]
    reset["ResetPhase"] --> ph
    fp -- f --> ph["2 phase (double)"]
    ph -- phase --> src["3 SOURCE of the family (a second one is alive during a change)"]
    fam["SetFamily"] --> src
    shape["SetShape"] --> src
    src --> xf["4 family crossfade (15 ms)"]
    xf --> ob["5 offset blend"]
    dc["SetDCOffset"] --> ob
    ob -- c --> out([carrier c])
```

Every source ends zero-mean with the same RMS at every shape and pitch, so the blocks after it (crossfade, offset blend,
multiplier, lowpasses) never know the family. A new family is one new source.

- **Frequency** (`SetFrequency`, in Hz): 0.1 Hz to a quarter of the sample rate. A glide is linear in semitones and a
  command during a glide continues from where the frequency is. Below about 20 Hz it is no tone but amplitude modulation:
  a gate with a period of up to ten seconds.
- **Families.** Each is a row of three anchors that one shape value (0 to 100 %) moves along, mixing the neighbours in
  between:

| Family | Shape 0 | Shape 50 | Shape 100 | Source |
|---|---|---|---|---|
| Odd | sine | triangle | square | the wavetable bank (band-limited, 16 mipmap levels) |
| Full | sine | rounded saw (rise 80 %, fall 20 %) | saw | the bank |
| Pulse | duty 50 % | duty 20 % | duty 5 % | a sigmoid comparator on a sine: a true width sweep with soft edges |
| Noise | sine | pink noise | white noise | seeded `jp::Random`, pink by Kellett's filter; the frequency acts only on the tone part |

- **Offset** (`SetDCOffset`, 0 to 1): `c' = (1 - d) c_r + d (c_p + 1) / 2`, with `c_r` the equal-RMS carrier and `c_p` the
  same morph at a peak of 1. At 0 the plugin is a ring modulator, at 1 a gate of 0 and 1 that opens at unity gain; in
  between the dry input bleeds through. A square at 4 Hz with offset 1 is exactly 0 and 1 apart from the edges of its
  band-limited square (23980 samples at each, 40 on the edges in a second).
- **Family change.** The weights of the families move linearly in 15 ms on one shared phase, always adding up to 1, so a
  change during a fade continues from where it is; only families with weight are computed (one in steady state, two
  during a change). The largest step during a change is the largest step of the steady carriers (1.0 x; 1.5 x allowed).
- **Level.** RMS 0.57 for every family and shape (0.019 dB apart for Odd, Full and Pulse at 100 Hz and 2 kHz), a convention
  fixed by a measurement: at 0.5 the gate of Odd and Full was 1.14 dB louder than the ring modulator on average, at 0.57
  the two are equally loud on average (-0.9 to +1.8 dB). The Pulse gate follows the square root of its duty (+1.8 dB at 50 %,
  -8.6 dB at 5 %). The wet level of the plugin is 0.57 times the RMS of the input for a ring modulator (offset 0) and an input that is uncorrelated with the carrier.
- **Lowpasses** (`SetPreLowpass`, `SetPostLowpass`): Chebyshev type 1, order 4 as two biquads, cutoff from 60 Hz (0.00125 of the
  sample rate) to 0.45 of it, ripple 0.1 to 3 dB (default 1 dB). The cutoff is the edge of the ripple band, not the -3 dB
  point; a larger ripple gives a steeper skirt and a bump near the cutoff. At 1.5 times the cutoff and 1 dB ripple the
  attenuation is 21.9 dB (a Butterworth of the same order: 14.5 dB). Cutoff and ripple move through coefficient ramps of 16
  samples; the design runs in double, once per 16 samples while something moves. The floor of 60 Hz comes from a
  measurement: below it a float coefficient cannot hold the DC gain of a section within 0.05 dB
  (`documentation/Filters/Chebyshev/`).
- **Drift** (`SetDrift(depth, { rate })`): an Ornstein-Uhlenbeck wobble in semitones added to the frequency, as in Ship Ahoy
  (depth 0 to 12, rate 0.05 to 20 Hz); at depth 2 its standard deviation is 1.97 semitones.
- **Phase reset** (`ResetPhase()`): the carrier starts its cycle on the next sample; from `OnNewPitch` it gives every note
  the same attack (the phase after each reset is the same).
- **Aliasing.** The bank limits the carrier to 0.3 of the sample rate, so a sine up to 0.2 of the sample rate times an Odd
  or Full carrier cannot fold: the largest component that does not belong there (an image of
  the table reading) is at least 76.7 dB below the strongest sideband (spec: 60 dB).
  Not covered, and measured in `documentation/Dissanova/`: a 5 % pulse (edges of two samples) is -95 dB at 100 Hz, -45 dB at
  250 Hz, -29 dB at 1 kHz and about -5 dB above 5 kHz; a bright input at 0.4 of the sample rate against a square is -27 dB at
  250 Hz and 0 dB above 5 kHz. Aliasing left in is a sound. With a whole number of samples per period a folded harmonic of
  a narrow pulse can land on DC (2.2e-4 of the peak at 2 kHz, 1e-2 at 8 kHz).
- **Smoothing and mix.** Mix is smoothed per sample (20 ms one-pole), a constant-power crossfade from dry (0 %) to wet (100 %).

Charts and the method: `documentation/Dissanova/` (carrier), `documentation/Filters/Chebyshev/`,
`documentation/Filters/PinkFilter/`, `documentation/Wavetables/` (the rounded saw).

## Timing

The clock is Ship Ahoy's (`docs/plugins/shipahoy.md`, Timing) without the speed ratio:

`steps per second = tempo / 60 x steps per beat`

- **Tempo** (the face's second knob, 20 to 300 BPM): the tempo of the clock in free run; **Step** (settings): the length of a
  step, 8/1 down to 1/64, default 1/16; **Sync** (settings): Free run or Transport (the board's tempo, the clock runs only
  while the transport rolls). Tempo, Step and Sync act only on a script that uses the clock (`OnStep`, timers); Classic does not,
  and its knob moves take a fixed 20 ms whatever the tempo.
- The script runs in the host's worker thread, a block or two behind the audio. A command of a clock hook lands at the
  sample of its event plus its delay plus the lead (two blocks of the largest block seen); a command answering a played
  note, a move of X or Y or the load of a script is applied at the first block boundary after it arrives, without the lead.
  A command that comes too late is applied and counted (output Late). Details as in Ship Ahoy.
- **Played notes.** While the script defines `OnNewPitch` or `OnPitchEnd` the input is read by the YIN pitch detector (80 Hz to
  1 kHz, a reading every 20 ms); a note arrives about 80 ms after its start (here 81 ms), the carrier then follows it within
  0.107 cent (a 220 Hz sine gives a carrier of 440.027 Hz at ratio 2). One voice: a chord has no single pitch.

## Scripting

Select the script with the Script knob (nine factory scripts, then User 1 to 8); a user script is a file `user-1.lua` to
`user-8.lua` in `/data/jaypacks/scripts/dissanova/` on the Dwarf (`tools/jp.py push-script dissanova user-1 my.lua`,
`tools/jp.py script-log dissanova user-1`), reloaded within a second of every save. The bundle's `scripts/` folder has
`API.md` (generated from the command table: every command, hook, constant, range and default; what to hand an LLM that writes
scripts), `constants.lua` (`Family.Noise`, `Ticks.Sixteenth` ...), `AGENTS.md` (a guide for an AI assistant: the loop, the
rules, the mistakes seen most, a prompt to paste) and the library `notes.lua` (`import "notes"`: the played notes, a
fallback pentatonic scale and `Notes.hz(note)` for `SetFrequency`). The sandbox, the budgets and the logs are those of the
other scripted plugins (`docs/scripting.md`). A value outside its range is clamped and the log says so
(`SetShape: 'percent' = 250 is outside 0..100, clamped to 100`).

| Command | What |
|---|---|
| `SetFrequency(hz, { ticks, ms, glide, delayTicks, delayMs })` | Glide the carrier to `hz` (0.1 to 12000, default 440) in `glide` (0 to 1, default 0.05) of the step: `ticks` plus `ms`, or the present step length when both are 0 |
| `SetFamily(family)` | A `Family` constant (Odd, Full, Pulse, Noise); a crossfade of 15 ms |
| `SetShape(percent, { ... })` | The shape 0 to 100 along the row of the family, with a glide as `SetFrequency` |
| `SetDCOffset(offset, { ... })` | 0 (ring modulator) to 1 (gate), with a glide |
| `SetPreLowpass(hz, { ripple, ... })`, `SetPostLowpass(hz, { ripple, ... })` | Cutoff 60 to 21600 Hz (21600 = open), ripple 0.1 to 3 dB (default 1), with a glide |
| `ResetPhase({ delayTicks, delayMs })` | The carrier starts its cycle |
| `SetDrift(depth, { rate })` | The drift: depth in semitones 0 to 12 (0 = off), rate in Hz 0.05 to 20 (default 1) |
| `SetTimer`, `StopTimer` | The timers of the scripting core |

| Hook | When |
|---|---|
| `OnStart()` | Once, after the script is loaded; its commands apply at once |
| `OnStep(step)` | A step of the clock; `step` counts from 0 at the start of the clock |
| `OnNewPitch(note, hz, pitch, periodicity, level)` | A note was played into the plugin |
| `OnPitchEnd(note)` | The note that was playing has ended |
| `OnControl(x, y)` | X or Y was moved (0 to 100), at most once per block and only on a change; `GetX()` and `GetY()` read the same values |
| `GetStepRate()` | Steps per second at the present tempo and Step setting (7 at 105 bpm and 1/16): the rate of `OnStep`, to set a frequency that keeps time with the tempo (a getter, not a hook) |
| `OnTick`, `OnTimer`, `OnTransportStart`, `OnTransportStop` | The clock of the scripting core, 96 ticks per quarter note |

A new script starts with a sine at 440 Hz, family Odd, shape 0, offset 0, both lowpasses open (ripple 1 dB) and no drift,
reached with 20 ms glides, and calls the commands only for what it wants different. A script that sets nothing is a ring
modulator at 440 Hz.

```lua
-- a carrier that follows the played note an octave up, every note starting at the same phase
function OnNewPitch(note, hz, pitch, periodicity, level)
    ResetPhase()
    SetFrequency(2 * hz, { glide = 0 })
end
```

- **X and Y.** The two knobs are labelled X and Y only; what they do is decided by the running script and written in its
  header comment, in two lines (`-- X: ...`, `-- Y: ...`). By convention Y is the shape unless the header says otherwise. The
  table is generated from those lines (`tools/script_headers.py update dissanova`, checked by
  `tools/test_script_headers.py`). The defaults X = 56 % and Y = 0 % are Classic at 440 Hz with a sine.

<!-- xy:begin -->
| Script | X | Y |
|---|---|---|
| Classic (`classic.lua`) | carrier frequency, 20 Hz to 5 kHz on a logarithmic scale (about 56 is 440 Hz) | shape of the carrier in the Odd family, 0 to 100 (sine, triangle at 50, square at 100) |
| Pentatonic Hop (`pentatonic-hop.lua`) | glide in percent of the step, 1 to 100 (5 = a short glide, 100 = arrives as the step ends) | shape of the carrier in the Odd family, 0 to 100 (sine, triangle at 50, square at 100) |
| Interval (`interval.lua`) | the ratio, eight zones from 0 to 100: 1/2, 1, 3/2, 2, 5/2, 3, 4, 5 (see below what each sounds like) | shape of the carrier in the Odd family, 0 to 100 (sine, triangle at 50, square at 100) |
| Pentatonic Follow (`pentatonic-follow.lua`) | glide in percent of the step, 1 to 100 (70 is a flowing line) | shape of the carrier in the Odd family, 0 to 100 (sine, triangle at 50, square at 100) |
| Noise Breath (`noise-breath.lua`) | settle time, 50 ms to 3 s on a logarithmic scale (about 50 is 390 ms) | how much noise the note starts with, 0 to 100 (0 = no breath, 50 = pink noise, 100 = white noise) |
| Texture (`texture.lua`) | glide of the note in percent of the step, 1 to 100 (the family always crossfades in 15 ms) | shape of the carrier in the family of the step, 0 to 100 (the second anchor at 50, the third at 100) |
| Siren (`siren.lua`) | glide in percent of the step, 1 to 100 (100 = it is always on its way) | range of the swing, 0 to 100 (half an octave at 0, five octaves at 100) |
| Dive (`dive.lua`) | dive time, 50 ms to 2 s on a logarithmic scale (about 40 is 220 ms) | start height, 0 to 100 (0 = it starts on the pitch, 100 = three octaves above it) |
| Gate (`gate.lua`) | length of a cycle in steps, six zones from 0 to 100: 16, 8, 4, 2, 1, 1/2 (a bar down to a 32nd at 1/16; 55 is 2 steps) | how short the gate is, 0 to 100 (0 = open for half of each cycle, 100 = open for a twentieth of it: staccato) |
<!-- xy:end -->

- **Factory scripts.** `classic` (a free ring modulator, no clock), `pentatonic-hop` (a random note of A minor pentatonic over
  three octaves on every step), `interval` (the carrier is the played pitch times a ratio: 1/2, 1, 3/2, 2, 5/2, 3, 4, 5),
  `pentatonic-follow` (the pentatonic degrees 0, 3, 5, 7, 10, 12 above the played note, one per step), `noise-breath` (a note
  starts as noise and settles into the tone), `texture` (every step moves to the next family and a new note), `siren`
  (long glides between 110 Hz and a distant high note), `dive` (a note starts the carrier above its pitch and drops it
  onto it), `gate` (a slow Pulse carrier with offset 1: stutter and tremolo). The presets are one per script.
- **Interval ratios.** For a harmonic tone, ratios 1, 2, 3, 4 and 5 put 100 % of the power on the harmonic series of the note
  (the line at f0 is 2.5, 0, 4.1, 6.6 and 8.5 dB below the strongest); ratios 1/2, 3/2 and 5/2 put 100 % on odd multiples of
  f0 / 2 with no line at f0, the lowest strong one at f0 / 2: an octave lower, odd harmonics only. Every ratio in between
  puts it on neither (`documentation/Dissanova/`). How they sound is for the listening test.
- **Dive, Noise Breath, Gate** measured: Dive starts at 622.23 Hz for a played 220 Hz with Y 50 (an octave and a half above) and
  is on the pitch after the 219 ms of X 40; Noise Breath starts at the shape of Y in the Noise family and falls linearly to
  the tone in the 258 ms of X 40; Gate with X 55 (a cycle of 2 steps) and Y 30 makes 3.5 cycles per second at 105 bpm and 1/16, in time with the tempo, open about 30 % of the time.

## Techniques

| Technique | Where | Charts and theory |
|---|---|---|
| Ring modulation: the product of the input and a carrier, between two lowpasses | `dsp/Generators/RingModulator.h` | `documentation/Dissanova/` (lines, level) |
| Chebyshev type 1 lowpass of order 4 in closed form, as `RampedBiquad` sections (coefficient ramps) | `dsp/Filters/ChebyshevBiquad.h` | `documentation/Filters/Chebyshev/` |
| Carrier: families, crossfade on one phase, offset blend ring to gate | `dsp/Generators/DissanovaCarrier.h` | `documentation/Dissanova/` |
| Frequency path (glide linear in semitones, Ornstein-Uhlenbeck drift) and a double phase | `dsp/Generators/CarrierPhase.h`, `CutoffTrajectory.h`, `OrnsteinUhlenbeck.h` | `documentation/Dissanova/`, `documentation/OrnsteinUhlenbeck/` |
| Bank sources (Odd, Full): a mix of two tables with the gain that keeps the RMS at every pitch and shape | `dsp/Wavetables/BankCarrierSource.h`, `WaveTableBank.h` (the rounded saw) | `documentation/Wavetables/`, `documentation/Dissanova/` |
| Pulse source: sigmoid comparator, mean and RMS of the soft pulse tabulated by quadrature | `dsp/Generators/PulseCarrierSource.h` | `documentation/Dissanova/` (against the exact pulse width) |
| Noise source: sine, pink and white noise mixed with cos and sin weights (constant RMS), pink by Kellett's filter | `dsp/Generators/NoiseCarrierSource.h`, `dsp/Filters/PinkFilter.h` | `documentation/Filters/PinkFilter/` |
| Steps of a tempo clock, a lead ahead of the audio; YIN pitch detection of played notes | `plugins/dissanova/DissanovaPedal.h`, `scripting/`, `dsp/Analysis/YinPitchDetector.h` | `docs/scripting.md`, `documentation/YinPitch/` |
| Constant-power dry/wet crossfade, one-pole smoothing | `dsp/Numbers/PanLaw.h`, `dsp/Parameters/ParameterSmoothing.h` | |

Common to every plugin (the LV2 adapter, `lv2/Lv2Adapter.h`): any host block size, flush-to-zero for denormal floats while
`run()` executes (`lv2/FlushDenormals.h`), NaN control values ignored, no allocation, locks or I/O in `run()` (the memory
probe: the 377 kB wavetable bank and the tables of the Pulse source are built when the plugin is created).

## Controls

| Control | Range | Default | Notes |
|---|---|---|---|
| Mix | 0 to 100 % | 100 | On the pedal face; 0 dry, 100 wet |
| Tempo | 20 to 300 BPM | 105 | On the pedal face; the clock's tempo in free run |
| Script | Classic, Pentatonic Hop, Interval, Pentatonic Follow, Noise Breath, Texture, Siren, Dive, Gate, User 1 to 8 | Classic | On the pedal face |
| X | 0 to 100 % | 56 | On the pedal face; what it does is decided by the script (table above) |
| Y | 0 to 100 % | 0 | On the pedal face; the same |
| Sync | Free run, Transport | Free run | Settings |
| Step | 8/1 to 1/64 | 1/16 | Settings; the length of a step |
| Board tempo | 20 to 300 BPM | 120 | Settings; filled by the host (`time:beatsPerMinute`), used with Sync = Transport |
| Transport | off, on | off | Settings; filled by the host (`time:speed`) |
| Script status, Late, Dropped | outputs | | As in Ship Ahoy |

Frequency, family, shape, offset, lowpasses and drift are not controls: a script sets them (or X and Y do). Presets set
the script, Mix, Tempo, X and Y and nothing else, so recalling one leaves Sync and Step alone.

## Performance

The figures are statistics, not requirements: no ceiling is tested, and nothing is optimised unless it is really needed.
Measured on the Dwarf with `tools/jp.py perf dissanova`; the tables below are rewritten by `tools/performance.py update`.

<!-- perf:begin -->
| Settings | CPU (points of mod-ui's DSP load) | Range over the cycles |
|---|---|---|
| defaults | 3.4 | 3.2 to 3.4 |
| preset Pentatonic Hop | 3.5 | 3.4 to 3.7 |
| preset Interval fifth | 4.1 | 3.9 to 4.2 |
| preset Pentatonic Follow | 4.6 | 4.4 to 4.8 |
| preset Noise Breath | 3.8 | 3.8 to 3.9 |
| preset Texture | 4.3 | 4.0 to 4.7 |
| preset Siren | 4.3 | 4.0 to 4.5 |
| preset Dive | 3.9 | 3.6 to 4.0 |
| preset Gate | 3.8 | 3.5 to 3.8 |
| silent input, defaults | 2.9 | 2.7 to 3.2 |

Memory: the plugin allocates 500 kB when it is created (at 48 kHz, peak 723 kB, nothing while it runs; counted by its memory probe on 2026-12-25); the binary is 419 kB. Xruns while processing: 0.

Measured 2026-12-25 with tools/jp.py perf: plugin 0.1.1, commit dfb45e7+changes, MOD OS v1.13.5.3315, jackd 48000 Hz, 128 frames; input siggen white noise at -12 dBFS; median of 3 cycles of 6 s with and without the plugin.
<!-- perf:end -->

More, with `tools/device_tests/perf_dissanova_extra.py` (the same method, 3 cycles of 6 s, 2026-10-24, no xruns in any window):

| Settings | CPU (points of mod-ui's DSP load) | Range over the cycles |
|---|---|---|
| 1 instance, defaults (Classic) | 3.1 | 3.1 to 3.5 |
| 2 instances, defaults (Classic) | 4.1 | 3.9 to 4.4 |
| 1 instance, Pentatonic Follow (the YIN pitch detector runs) | 4.4 | 3.8 to 4.7 |
| 2 instances, Pentatonic Follow (two pitch detectors) | 5.9 | 5.6 to 6.4 |
| 1 instance, Odd family, shape 100 %, 220 Hz | 3.2 | 3.0 to 3.3 |
| 1 instance, Full family, shape 100 %, 220 Hz | 3.1 | 3.0 to 3.3 |
| 1 instance, Pulse family, shape 100 %, 220 Hz | 3.3 | 3.2 to 3.4 |
| 1 instance, Noise family, shape 100 %, 220 Hz | 2.3 | 2.3 to 2.5 |

The figures of two runs of the same scenario differ by a few tenths (the first run of the table measured one instance at 2.7),
and part of a cheap plugin's figure is mod-ui's readback of its outputs (`docs/plans/lua-scripting.md`, Lua scripting, step 2). The families lie within 1 point of
each other (Noise lowest at 2.3); a pitch detector adds about 1.3 points; a second instance adds 1.0 (Classic) or 1.5
(Pentatonic Follow). Device test: `tools/device_tests/test_dissanova.py` (162 checks, below).

### On the device

`tools/jp.py test-device dissanova` deploys siggen, meter and dissanova and runs 162 checks with 0 xruns over the whole run: the
lines of a 1 kHz sine times a carrier (Odd sine, Odd square, Full saw, Pulse at duty 20 %, the offset at 0.5, Classic at X 25, 50
and 75 and Y 100) agree with the Mac within a few thousandths of a dB (for example -19.8928 dBFS on the Dwarf against -19.8928
dBFS at 700 and 1300 Hz), the Gate switches a 1 kHz sine with an RMS 0.1 dB from the Mac, a played A3 and E3 give the carrier at
twice the pitch and the factory script Interval its ratios 2 and 3/2 (the lines within 0.001 dB of the Mac), every factory script
and every control extreme gives no non-finite and no denormal sample with nothing late or dropped, a broken script keeps the old
one playing, and Mix 0 and bypass are bit-exact. A played note above about 400 Hz moves the lines of a product by the detector's
error twice over (it is within 3 cent below 760 Hz, `documentation/YinPitch/`), which the test avoids by playing 220 and 165 Hz.

On the Mac the plugin is tested through its binary (`tests/host/Dissanova_test.cpp`: 14 tests), on the pedal
(`tests/unit/Plugins/DissanovaPedal_test.cpp`: 26) and block by block (`tests/unit/Generators/`, `tests/unit/Wavetables/`,
`tests/unit/Filters/`).

## References

1. Ring modulation (the product of two signals, sum and difference frequencies):
   https://en.wikipedia.org/wiki/Ring_modulation (HTTP 200, 2026-10-24).
2. Chebyshev filter, pink noise, Kellett's filter, the trapezoidal rule and the other sources of the blocks:
   `docs/references.md`, section 2.
