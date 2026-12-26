# jaypacks-dwarf-dsp

LV2 audio plugins for the [MOD Dwarf](https://mod.audio/dwarf/), developed on
a Mac: DSP with unit tests, a JSON description per plugin, one LV2 adapter,
builds for the Mac (listening in Reaper) and for the Dwarf (cross-compiled in
docker), and automated tests on the device.

## Goals

- **Organic design for highly creative use.** The plugins are instruments for
  playing, not replicas of gear: sounds that move and breathe (random walks,
  glides, resonances that sing), controls that stay expressive on stage and
  smooth under the foot and the knob, and room for happy accidents. As in
  AbacDsp, the author's DSP library from which this project borrows its
  algorithms, realistic simulation of specific pedals, amps or rooms is not the
  point; the point is to go beyond what a physical device can do, using what
  digital audio makes possible.
- **Working with an LLM.** How this way of working is set up, and why, is
  described in the [AbacDsp](https://github.com/scjurgen/AbacDsp) library, where
  the method lives. Here it is applied: the repository states current facts, a
  roadmap, finished plans and measured results so that a session can continue the work
  (`docs/genai-development.md`, `docs/working-with-claude-code.md`).
- **Trust through measurement.** Every claim about the sound is checked against
  theory and measured, on the Mac and on the Dwarf itself, so creative freedom
  rests on plugins that behave: no clicks, no NaNs, no xruns.

## Plugins

The pedal faces are shown as mod-ui renders them (half size). Status of every plan and outlook:
`docs/roadmap.md`, finished plans in `docs/plans/`.

### Ship Ahoy

<a href="docs/plugins/shipahoy.md"><img src="docs/plugins/images/shipahoy.png" width="131" alt="shipahoy in mod-ui" align="left" hspace="12"></a>

A resonant pole-mixing filter named after Frank Zappa's "Ship Ahoy", steered by a Lua
script. The default script hops the frequency to a random value on every step of a tempo
clock (about 7 per second) and glides there, with strong resonance; others play sequences
or follow what is played into it. Five knobs: Mix, Tempo, Script, and X and Y, whose
meaning each script decides.

Page: `docs/plugins/shipahoy.md`

**Status:** Mac tests pass, device test passes (`tools/jp.py test-device shipahoy`).

<br clear="left">

### Dissanova

<a href="docs/plugins/dissanova.md"><img src="docs/plugins/images/dissanova.png" width="131" alt="dissanova in mod-ui" align="left" hspace="12"></a>

A ring modulator whose carrier a Lua script steers: frequency, shape (sine to square, saw,
pulse widths, noise) and an offset that turns the ring into a gate (stutter, tremolo). The
carrier can follow the note you play at a ratio of its pitch (intervals), and two lowpasses
around the product tame or shape the sidebands. Same face as Ship Ahoy: Mix, Tempo, Script,
and X and Y, whose meaning each script decides.

Page: `docs/plugins/dissanova.md`, charts: `documentation/Dissanova/`

**Status:** Mac tests, Dwarf build, device test and performance are done; listening is open (`docs/plans/dissanova.md`).

<br clear="left">

### Eigenghost

<a href="docs/plugins/eigenghost.md"><img src="docs/plugins/images/eigenghost.png" width="131" alt="eigenghost in mod-ui" align="left" hspace="12"></a>

A diffused FDN reverb with two pitch-shifting lines, mono or stereo in, stereo out: in stereo the dry signal stays on
its side and the mono reverb is fed by both inputs, the left or the right one. A Reverb In switch for the feet stops
the feed and lets the tail ring out.

Page: `docs/plugins/eigenghost.md`, charts: `documentation/Eigenghost/`

**Status:** Mac tests pass, device test passes (`tools/jp.py test-device eigenghost`).

<br clear="left">

### Strangers Ghost

<a href="docs/plugins/strangersghost.md"><img src="docs/plugins/images/strangersghost.png" width="131" alt="strangersghost in mod-ui" align="left" hspace="12"></a>

The reverb of Eigenghost without the pitch lines, with a third input that goes into the reverb only: patch a pitch
shifter, delays or distortion there, before the pre-delay, before the diffuser or straight into the tank. A Reverb In
switch for the feet stops feed and aux and lets the tail ring out.

Page: `docs/plugins/strangersghost.md`, charts: `documentation/StrangersGhost/`

**Status:** Mac tests pass, device test passes (`tools/jp.py test-device strangersghost`); listening is open.

<br clear="left">

### Chronochroma

<a href="docs/plugins/chronochroma.md"><img src="docs/plugins/images/chronochroma.png" width="131" alt="chronochroma in mod-ui" align="left" hspace="12"></a>

A tempo delay with four taps at note values of the board tempo (dotted and triplets
included), each coloured by its own module tuned to a note: a resonant lowpass, a ring
modulator morphing from sine to square, or a comb that rings at the note (or at its odd
harmonics only). The tap times follow one another, so the taps always come in order. Mono in,
stereo out, a pan per tap. Four knobs: Input, Fb Time, Feedback, Mix, and a Delay In switch for the feet. A MIDI
input: the notes of a chord tune the taps when they are released (velocity is the level), CC 16 to 31 set Color,
Amount, Time and Pan of each tap, CC 120 clears the repeats.

Page: `docs/plugins/chronochroma.md`, charts: `documentation/Chronochroma/`

**Status:** Mac tests pass, device test passes (`tools/jp.py test-device chronochroma`: exact taps at the board tempo, module levels against the Mac, notes, control changes and All Sound Off over MIDI); the author's listening test of 0.2 (consecutive times, MIDI) is open (`docs/plans/chronochroma.md`, Chronochroma MIDI).

<br clear="left">

### Jays Copycat

<a href="docs/plugins/jayscopycat.md"><img src="docs/plugins/images/jayscopycat.png" width="131" alt="jayscopycat in mod-ui" align="left" hspace="12"></a>

A delay for solo playing that can hold what you played: Hold keeps the loop repeating, Feed layers new playing over
it (0 freezes it). Repeats come back 1:1, bit for bit, or ageing like a tape (a highpass, a lowpass and a soft
saturation by Age). An input diffuser, a soft limiter as the level guard, a decorrelated stereo wet. Time is 20 ms to
8 s, a note value or 1/2 to 8 bars at the board's tempo and beats per bar. A send and return (Loop FX: None, Serial,
Parallel) takes any effect into the loop, such as an octave down. Six knobs: Time, Feedback, Feed, Diffusion, Age, Mix.
Switches for the feet: Hold, Echo In (off: the repeats ring out) and Feed In (off: nothing layers onto the held loop).

Page: `docs/plugins/jayscopycat.md`, charts: `documentation/JaysCopycat/`

**Status:** 0.1.0 alpha. Mac tests and device test pass, performance measured, listened to on the Dwarf.

<br clear="left">

### Jays Twin

<a href="docs/plugins/jaystwin.md"><img src="docs/plugins/images/jaystwin.png" width="156" alt="jaystwin in mod-ui" align="left" hspace="12"></a>

A Fender Twin Reverb amp and 2x12 cabinet for guitar: the AB763's three preamp triodes, real tone stack,
bright switch, phase inverter and 6L6GC power tubes with their feedback and the bias shift after loud chords (the
gain goes up to eleven), the spring reverb with its tube driver and recovery (chirping springs, mixed in before the
power tubes, a kick switch that makes the springs crash, and a Reverb In switch that lets the tail ring out), and two
cabinets (a Twin with Jensens, a Bludotone oval back) fitted to measured cabinet responses. A Reverb quality setting (High, Econ, Off) trades the reverb's
detail for CPU.

Page: `docs/plugins/jaystwin.md`, charts: `documentation/JaysTwin/`

**Status:** Mac tests pass, device test passes (`tools/jp.py test-device jaystwin`); the spring reverb (0.3.0)
has the level and diffuser from the author's listening; the kick's stronger level, the two cabinets (0.4.0) and the
reverb quality Econ (0.5.0) wait for the next listening test on the Dwarf.

<br clear="left">

### Jays TwinPreamp

<a href="docs/plugins/jaystwinpreamp.md"><img src="docs/plugins/images/jaystwinpreamp.png" width="156" alt="jaystwinpreamp in mod-ui" align="left" hspace="12"></a>

The preamp of Jays Twin as a plugin of its own: the AB763's first two 12AX7 stages, the real tone stack and the
bright cap, with a Level knob. The first of three plugins that together are Jays Twin (TwinPreamp, SpringTank,
TwinCab): chained at Level 0 dB they give Jays Twin's output sample for sample, and with two SpringTanks and the
stereo TwinCab they make a stereo amp.

Page: `docs/plugins/jaystwinpreamp.md`, charts: `documentation/JaysTwin/` ("The split")

**Status:** 0.1.0 alpha. Mac tests pass, device test passes (`tools/jp.py test-device jaystwinpreamp`); the author's
listening is open (`docs/plans/jays-twin.md`, Jays Twin split).

<br clear="left">

### Jays SpringTank

<a href="docs/plugins/jaysspringtank.md"><img src="docs/plugins/images/jaysspringtank.png" width="156" alt="jaysspringtank in mod-ui" align="left" hspace="12"></a>

The spring reverb of Jays Twin as a reverb plugin, with the face of Fender's reverb unit (Dwell, Tone, Reverb): the
tube driver, the chirping spring tank and the recovery tube, mixed with the dry signal as the amp mixes it. Tone takes
the sparkle (towards 0) or the low end (towards 10) out of the reverb; Decay (0.5 to 10 s) and the springs' Length
(-50 to +100 %) go beyond a real tank. Two of them at Length -3 and +3 % give two different tails for a stereo amp.
A second output, Wet, carries the reverb alone (independent of the Reverb knob, with a Wet level setting), for a
separate output or another effect. A Reverb In switch for the feet takes the signal from the tank and lets the tail
ring out.

Page: `docs/plugins/jaysspringtank.md`, charts: `documentation/JaysTwin/` ("The split")

**Status:** 0.2.0 alpha. Mac tests pass, device test passes (`tools/jp.py test-device jaysspringtank`); the author's
listening (the Tone corners, the stereo pair, the Wet output) is open (`docs/plans/jays-twin.md`, Jays Twin split).

<br clear="left">

### Jays TwinCab

<a href="docs/plugins/jaystwincab.md"><img src="docs/plugins/images/jaystwincab.png" width="156" alt="jaystwincab in mod-ui" align="left" hspace="12"></a>

The output of Jays Twin for two channels: per side the third preamp stage, the phase inverter, the 6L6GC power tubes
with their feedback and one speaker of the 2x12 cabinet (Jensen or Bludotone). The two speakers differ a little, as
real ones do (Spread): left lower and deeper, right higher and shallower, each at the cabinet's level.

Page: `docs/plugins/jaystwincab.md`, charts: `documentation/JaysTwin/` ("The split")

**Status:** 0.1.0 alpha. Mac tests pass, device test passes (`tools/jp.py test-device jaystwincab`, with the stereo
graph of the three against the Mac); the author's listening is open (`docs/plans/jays-twin.md`, Jays Twin split).

<br clear="left">

### Jays Bman

<a href="docs/plugins/jaysbman.md"><img src="docs/plugins/images/jaysbman.png" width="156" alt="jaysbman in mod-ui" align="left" hspace="12"></a>

A simple Fender Bassman 5F6-A amp and 4x10 cabinet from biquads, for bass: the real 5F6-A tone
stack with the amp's source and load, an atan drive, and a cabinet fitted to the Jensen P10R
curve (open back assumed), with a compressor in front of the amp (controls in the settings, not on
the face) and a Reggae preset (bass full, no mids, no treble, compressed).

Page: `docs/plugins/jaysbman.md`, charts: `documentation/JaysBman/`

**Status:** Mac tests pass, device test passes (`tools/jp.py test-device jaysbman`); the author's listening test with a bass on the Dwarf (the cabinet's low end, the compressor, the Reggae preset) is open (`docs/plans/jays-bman.md`, Jays Bman and Jays Bman compressor).

<br clear="left">

### Jays Gate

<a href="docs/plugins/jaysgate.md"><img src="docs/plugins/images/jaysgate.png" width="131" alt="jaysgate in mod-ui" align="left" hspace="12"></a>

A mono noise gate with Threshold and Release, to go first behind the input. It opens in 1 ms, closes 6 dB below the
threshold after at least 100 ms, gives digital silence when closed and adds no latency.

Page: `docs/plugins/jaysgate.md`, charts: `documentation/JaysGate/`

**Status:** alpha. Mac tests pass, device test passes (`tools/jp.py test-device jaysgate`); listening is open.

<br clear="left">

### Jays Comp

<a href="docs/plugins/jayscomp.md"><img src="docs/plugins/images/jayscomp.png" width="156" alt="jayscomp in mod-ui" align="left" hspace="12"></a>

A mono compressor for guitar: Threshold, Ratio, Attack, Release, Blend and Level on the face, Knee, Auto Gain, a
detector Low Cut and the Detector switch in the settings. A second input works as a side chain, two control voltage
outputs carry the detector's envelope and the gain reduction, and a GR meter on the face shows the reduction.

Page: `docs/plugins/jayscomp.md`, charts: `documentation/JaysComp/`

**Status:** alpha. Mac tests pass, device test passes (`tools/jp.py test-device jayscomp`), listened to on the Dwarf.

<br clear="left">

### Jays VCA

<a href="docs/plugins/jaysvca.md"><img src="docs/plugins/images/jaysvca.png" width="131" alt="jaysvca in mod-ui" align="left" hspace="12"></a>

A stereo gain steered by a control voltage, through a smooth curve of three gains (at the start, middle and end of the
voltage range), with a Smooth time. Behind the wet signal of a delay or reverb and fed by Jays Comp's Gain Reduction
output it ducks the effect while you play.

Page: `docs/plugins/jaysvca.md`, charts: `documentation/JaysVca/`

**Status:** alpha. Mac tests pass, device test passes (`tools/jp.py test-device jaysvca`); listening is open.

<br clear="left">

### Jays Wah

<a href="docs/plugins/jayswah.md"><img src="docs/plugins/images/jayswah.png" width="156" alt="jayswah in mod-ui" align="left" hspace="12"></a>

A resonant four pole filter swept from Start to Stop by a control voltage (an auto-wah with the Envelope output of Jays
Comp) or by a MIDI controller: Resonance and Level on the face, seven taper curves and five filter types (lowpass,
highpass, bandpass, notch, phaser) in the settings. A Sweep meter on the face shows where the sweep is.

Page: `docs/plugins/jayswah.md`, charts: `documentation/JaysWah/`

**Status:** alpha. Mac tests pass, device test passes (`tools/jp.py test-device jayswah`); listening is open.

<br clear="left">

### Jays Drive

<a href="docs/plugins/jaysdrive.md"><img src="docs/plugins/images/jaysdrive.png" width="131" alt="jaysdrive in mod-ui" align="left" hspace="12"></a>

A germanium overdrive with Gain, Treble and Output, computed part by part from the schematic of the Klon Centaur:
clean paths around the clipping, a double pot for Gain, the diodes solved inside their network at four times the
sample rate.

Page: `docs/plugins/jaysdrive.md`, charts: `documentation/JaysDrive/`

**Status:** alpha. Mac tests pass, the smoke test on the Dwarf passes; listening, the output level and the device test
are open.

<br clear="left">

### Jays Basement

<a href="docs/plugins/jaysbasement.md"><img src="docs/plugins/images/jaysbasement.png" width="131" alt="jaysbasement in mod-ui" align="left" hspace="12"></a>

A pitch shifter from an octave down to an octave up, mainly an octaver: a phase vocoder shifting the mono input by up to
12 semitones (fractions included), with a delay for the shifted signal, dry and wet levels, pan and an Economy switch
(27 ms of latency, 21 ms with Economy, taken out of the delay). The dry signal is not delayed. A third output carries the
wet signal alone at the Wet level.

Page: `docs/plugins/jaysbasement.md`, charts: `documentation/PhaseVocoder/`

**Status:** 0.2.0 alpha. Mac tests pass, device test passes, performance measured and listened to on the Dwarf
(`docs/plans/pitch-shifters.md`, Jays Basement).

<br clear="left">

### Khans Voice

<a href="docs/plugins/khansvoice.md"><img src="docs/plugins/images/khansvoice.png" width="131" alt="khansvoice in mod-ui" align="left" hspace="12"></a>

Four pitch shifted voices on one phase vocoder, after the harmonizer chords of Steve Khan: per voice the interval
(an octave down to an octave up), a switch, a delay in ms or note values, level and pan, with one dry level.

Page: `docs/plugins/khansvoice.md`, charts: `documentation/PhaseVocoder/`

**Status:** 0.1.0 alpha. Mac tests pass, device test passes, performance measured and listened to on the Dwarf; MIDI
input is open (`docs/plans/pitch-shifters.md`, Jays Basement).

<br clear="left">

### Jays Tetrachoir

<a href="docs/plugins/jaystetrachoir.md"><img src="docs/plugins/images/jaystetrachoir.png" width="131" alt="jaystetrachoir in mod-ui" align="left" hspace="12"></a>

A four voice scale harmonizer for single notes: each voice is an interval in scale steps in a chosen key and scale,
following the played note, optionally in just intonation.

Page: `docs/plugins/jaystetrachoir.md`, charts: `documentation/PeakPitch/`

**Status:** 0.1.0 alpha. Mac tests and device test pass, performance measured, listened to on the Dwarf.

<br clear="left">

### Jays Chorus

<a href="docs/plugins/jayschorus.md"><img src="docs/plugins/images/jayschorus.png" width="131" alt="jayschorus in mod-ui" align="left" hspace="12"></a>

A stereo chorus after the Roland Dimension D: a delay per channel, each delayed signal added to its own side and,
high passed and inverted, to the other, one triangle LFO driving both in antiphase. Speed and Depth, and Input for a
stereo or a mono source.

Page: `docs/plugins/jayschorus.md`, charts: `documentation/DimensionChorus/`

**Status:** 0.1.0 alpha. Mac tests and device test pass, performance measured; not yet listened to.

<br clear="left">

### JP LR4

<a href="docs/plugins/jplr4.md"><img src="docs/plugins/images/jplr4.png" width="131" alt="jplr4 in mod-ui" align="left" hspace="12"></a>

A Linkwitz-Riley band split with a Low and a High output, so that a chorus, ring modulator or rotary simulation works on
the upper frequencies and the bass stays dry. Cutoff and a level per band; 12 or 24 dB per octave and a delay per output
(for an effect's latency) in the settings.

Page: `docs/plugins/jplr4.md`, charts: `documentation/LinkwitzRiley/`

**Status:** 0.1.0 alpha. Mac tests and device test pass, performance measured, ready.

<br clear="left">

### JP Rotor Motor

<a href="docs/plugins/rotormotor.md"><img src="docs/plugins/images/rotormotor.png" width="131" alt="rotormotor in mod-ui" align="left" hspace="12"></a>

The motor of a rotary speaker: the angles of horn and drum as two control voltages, with stop, slow and fast, the
acceleration and braking of each rotor (linear or curved), and a stop at a chosen angle.

Page: `docs/plugins/rotormotor.md`, charts: `documentation/Rotary/`

**Status:** 0.2.0 alpha. device test and performance measured, not listened to.

<br clear="left">

### JP Rotor Horn

<a href="docs/plugins/rotorhorn.md"><img src="docs/plugins/images/rotorhorn.png" width="131" alt="rotorhorn in mod-ui" align="left" hspace="12"></a>

The treble horn of a rotary speaker heard by two mics: Doppler shift and amplitude modulation, optionally with an
angle-dependent lowpass and the cabinet's reflections, turned by a control voltage. Behind the High output of JP LR4.

Page: `docs/plugins/rotorhorn.md`, charts: `documentation/Rotary/`

**Status:** 0.2.0 alpha. device test and performance measured, not listened to.

<br clear="left">

### JP Rotor Drum

<a href="docs/plugins/rotordrum.md"><img src="docs/plugins/images/rotordrum.png" width="131" alt="rotordrum in mod-ui" align="left" hspace="12"></a>

The bass drum of a rotary speaker heard by two mics: amplitude modulation, optionally with a Doppler shift, turned by a
control voltage. Behind the
Low output of JP LR4.

Page: `docs/plugins/rotordrum.md`, charts: `documentation/Rotary/`

**Status:** 0.2.0 alpha. device test and performance measured, not listened to.

<br clear="left">

### JP Rotary

<a href="docs/plugins/rotary.md"><img src="docs/plugins/images/rotary.png" width="131" alt="rotary in mod-ui" align="left" hspace="12"></a>

A whole rotary speaker in one plugin: the split, the turning horn and drum with their motors, heard by two mics, with
speed, radius, depths, mic angle and level on the face. The same blocks as the four modular plugins above, without
their control voltages.

Page: `docs/plugins/rotary.md`, charts: `documentation/Rotary/`

**Status:** 0.1.0 alpha. Mac tests and device test pass, performance measured, not listened to.

<br clear="left">

### Morphexsynth

<a href="docs/plugins/morphexsynth.md"><img src="docs/plugins/images/morphexsynth.png" width="156" alt="morphexsynth in mod-ui" align="left" hspace="12"></a>

An MPE subtractive synth after AbacDsp's: 12 voices of three wavetable oscillators through
a resonant filter, envelopes, LFO, distortion and a routing matrix for the per-note
controllers, with a phaser, chorus and reverb and ten factory patches.

Page: `docs/plugins/morphexsynth.md`, patches: `docs/plugins/morphexsynth-patches.md`

**Status:** Mac tests pass, device test passes (`tools/jp.py test-device morphexsynth`: level and pitch against the same pedal on the Mac, MIDI from the ALSA sequencer like a USB controller).

<br clear="left">

### Jays Organ

<a href="docs/plugins/jaysorgan.md"><img src="docs/plugins/images/jaysorgan.png" width="156" alt="jaysorgan in mod-ui" align="left" hspace="12"></a>

A tonewheel organ: pedal, lower and upper area on one keyboard, eight drawbars each, key click and percussion. Lua
scripts make the sounds and decide what Colour and Shape do: seventeen of them, from jazz, gospel, rock and reggae over
morphs between registrations to sounds that open with the pressure and position of each finger (MPE). On
request a finger that slides moves its note in semitones. No rotary speaker inside: `rotary` goes behind it.

Page: `docs/plugins/jaysorgan.md`, scripting: `docs/scripting.md`, charts: `documentation/JaysOrgan/`

**Status:** alpha. Mac tests pass, device test passes (`tools/jp.py test-device jaysorgan`), performance measured; the sound is not judged by ear yet.

<br clear="left">

### Jays Horsekick

<a href="docs/plugins/jayshorsekick.md"><img src="docs/plugins/images/jayshorsekick.png" width="156" alt="jayshorsekick in mod-ui" align="left" hspace="12"></a>

A metronome with drum takes: bass drum, snare, soft hi-hat, wood block or bass drum with hi-hat, four takes of each
in turn, three accent levels and 19 meters up to composed ones such as 3+2/4 and 4+3+3+3/8. It follows the board's
transport or runs at its own tempo, with a Start/Stop button on the face.

Page: `docs/plugins/jayshorsekick.md`, charts: `documentation/JaysHorsekick/`

**Status:** alpha. Mac tests pass, device test passes (`tools/jp.py test-device jayshorsekick`), performance measured, heard on the Dwarf.

<br clear="left">

### MIDI Script

<a href="docs/plugins/midiscript.md"><img src="docs/plugins/images/midiscript.png" width="131" alt="midiscript in mod-ui" align="left" hspace="12"></a>

A MIDI effect whose logic is a Lua script: arpeggiator, chord player, scale quantiser,
octave doubler, CC remap, or your own. Exact-sample clock, no hung notes.

Page: `docs/plugins/midiscript.md`, scripting: `docs/scripting.md`

**Status:** Mac tests pass, device test passes (`tools/jp.py test-device midiscript`: the arpeggio keeps the board's tempo, reload, panic, broken files).

<br clear="left">

### Particklelay

<a href="docs/plugins/particklelay.md"><img src="docs/plugins/images/particklelay.png" width="131" alt="particklelay in mod-ui" align="left" hspace="12"></a>

An experimental particle delay: mono in, stereo out, one 16 second line that is never fed back, read by 1 to 64
particles. Each particle has a distance, a read rate (an octave up, down or backwards), a life with fades, a level and a
pan that moves; when it has finished, a Lua script decides where the next one goes. Eight factory scripts (dense
layers, occasional echoes, reverse, pitched layers, chaos, spreading and converging distances, a ping-pong grid). Six
knobs: Taps, Script, X, Y, Dry and Wet, and a Delay In switch for the feet (off: the particles play what is in the
line).

Page: `docs/plugins/particklelay.md`, scripting: `docs/scripting.md`

**Status:** alpha. Mac tests pass; the engine costs 48 % of a block at 64 taps on the Dwarf (13.5 % at 16); device test and listening are open.

<br clear="left">

### Lab

<a href="docs/plugins/lab.md"><img src="docs/plugins/images/lab.png" width="131" alt="lab in mod-ui" align="left" hspace="12"></a>

A test and utility plugin whose signal path is a Lua script: it makes, changes and measures audio, control voltages
and MIDI. A voltage source, MIDI to CV and CV to MIDI, an envelope to CV, test tones, or your own wiring.

Page: `docs/plugins/lab.md`, scripting: `docs/scripting.md`

**Status:** alpha. Mac tests pass, device test passes (`tools/jp.py test-device lab`).

<br clear="left">

### Test plugins

`probe`, `siggen` and `meter` measure inside the device's graph and report through
mod-ui; `lab` gives them control voltages and MIDI (`docs/test-plugins.md`).

## Performance on the Dwarf

Measured on the device with `tools/jp.py perf` (`docs/device.md`); CPU in percentage points
of mod-ui's DSP load (one period of 128 frames at 48 kHz is 100 %). Details per setting on
each plugin's page. The figures include the host's cost: changing control outputs cost more than
the DSP itself (probe). Memory is what the plugin allocates when it is created (at 48 kHz,
counted on the Mac by its memory probe, `docs/testing.md`): the device cannot show it
(`docs/device.md`, "Performance measurement").

<!-- perf:begin -->
| Plugin | Version | CPU, highest setting | Memory | Binary |
|---|---|---|---|---|
| `chronochroma` | 0.2.1 | 9 % (preset Ring cascade) | 4909 kB | 74 kB |
| `dissanova` | 0.1.1 | 5 % (preset Pentatonic Follow) | 500 kB | 419 kB |
| `eigenghost` | 0.2.0 | 11 % (preset Shimmer) | 1648 kB | 62 kB |
| `jaysbasement` | 0.3.0 | 12 % (preset Doubler) | 319 kB | 82 kB |
| `jaysbman` | 0.1.0 | 4 % (preset Reggae) | 1.1 kB | 26 kB |
| `jayschorus` | 0.1.0 | 2 % (defaults) | 16 kB | 14 kB |
| `jayscomp` | 0.1.0 | 10 % (defaults) | 0.6 kB | 18 kB |
| `jayscopycat` | 0.1.0 | 6 % (preset Dotted eighth) | 1568 kB | 46 kB |
| `jaysdrive` | 0.1.0 | 20 % (defaults) | 5.5 kB | 42 kB |
| `jaysgate` | 0.1.0 | 1 % (defaults) | 0.3 kB | 10 kB |
| `jayshorsekick` | 0.1.0 | 5 % (running, BD, 12/8 at 300 bpm) | 1592 kB | 30 kB |
| `jaysorgan` | 0.1.0 | 9 % (10 notes, Drawbar steps) | 120 kB | 423 kB |
| `jaysspringtank` | 0.2.0 | 28 % (defaults, three springs) | 626 kB | 86 kB |
| `jaystetrachoir` | 0.1.0 | 27 % (preset Four Voices) | 4774 kB | 98 kB |
| `jaystwin` | 0.5.0 | 44 % (defaults, three springs) | 1106 kB | 114 kB |
| `jaystwincab` | 0.1.0 | 21 % (defaults) | 580 kB | 58 kB |
| `jaystwinpreamp` | 0.1.0 | 5 % (defaults) | 258 kB | 34 kB |
| `jaysvca` | 0.1.0 | 2 % (silent input, defaults) | 0.4 kB | 14 kB |
| `jayswah` | 0.1.0 | 3 % (defaults) | 0.7 kB | 22 kB |
| `jplr4` | 0.1.0 | 2 % (defaults) | 20 kB | 18 kB |
| `khansvoice` | 0.1.0 | 26 % (preset Detune Echo) | 4774 kB | 98 kB |
| `lab` | 0.1.0 | 7 % (Tones) | 64 kB | 527 kB |
| `meter` | 0.1.0 | 5 % (defaults) | 3.6 kB | 26 kB |
| `midiscript` | 0.1.0 | 5 % (Arpeggiator, 8 keys held) | 50 kB | 367 kB |
| `morphexsynth` | 0.1.5 | 33 % (12 notes, Warm Bass) | 2229 kB | 529 kB |
| `particklelay` | 0.1.0 | 35 % (defaults, 64 taps, filters on) | 3116 kB | 367 kB |
| `probe` | 0.2.0 | 9 % (defaults) | 4.6 kB | 22 kB |
| `rotary` | 0.1.0 | 9 % (defaults, everything on, Speed Fast) | 3.8 kB | 26 kB |
| `rotordrum` | 0.2.0 | 2 % (defaults, Doppler 0.75 ms) | 0.9 kB | 14 kB |
| `rotorhorn` | 0.2.0 | 6 % (defaults, angle filter 1 and reflections on) | 2.5 kB | 18 kB |
| `rotormotor` | 0.2.0 | 1 % (defaults) | 0.6 kB | 14 kB |
| `shipahoy` | 0.3.0 | 5 % (preset Slow drift) | 71 kB | 379 kB |
| `siggen` | 0.2.0 | 3 % (defaults) | 0.5 kB | 18 kB |
| `strangersghost` | 0.1.0 | 10 % (preset Hall) | 1610 kB | 62 kB |
<!-- perf:end -->

## Quick start

Requirements: CMake 3.21+, Ninja, Apple clang (C++17), Python 3, docker with
the image `dwarf-new` for the Dwarf build (`docker/Dockerfile`, about 15
minutes to build), network access for the first configure (GoogleTest is
fetched; the venv `.venv` with Pillow, numpy and matplotlib is created by
`dev-scripts/dev-venv.sh`, which the scripts below call). Details in
`docs/building.md`.

```
dev-scripts/dev-test.sh           # configure build-tests/, build everything, run all tests
dev-scripts/dev-warnings.sh       # clean rebuild, list warnings
tools/jp.py build-mac --install   # release bundles into ~/Library/Audio/Plug-Ins/LV2
tools/jp.py build-dwarf           # cross-build in docker (image dwarf-new)
tools/jp.py deploy shipahoy       # install on the Dwarf (DWARF_HOST, default 192.168.51.1)
tools/jp.py test-device shipahoy  # device integration test (deploys siggen, meter, shipahoy)
tools/jp.py test-device --quick   # smoke test of every plugin on the Dwarf (about 4 minutes)
tools/jp.py test-device --all     # every device test, one after the other (--open: the status page)
tools/jp.py perf                  # CPU and memory of every plugin on the Dwarf, updates the tables (--open)
tools/modui.py status             # read-only: device reachable, pedalboard, jaypacks bundles
dev-scripts/dev-docs-plots.sh     # regenerate the charts in documentation/
```

## The development loop

```
edit dsp/ or plugins/<name>/        unit tests next to the change (tests/unit/)
  -> dev-scripts/dev-test.sh        unit + host tests through the built .so (seconds)
  -> tools/jp.py build-mac --install, listen in Reaper (docs/reaper.md)
  -> tools/jp.py build-dwarf <name> GCC 9.4, binary checks
  -> tools/jp.py test-device --quick <name>  smoke test on the Dwarf (seconds)
  -> tools/jp.py test-device <name> deploy and measure on the Dwarf (minutes)
  -> play it
```

## Device tests

The tests on the Dwarf come in three levels: a smoke test of every plugin (`test-device --quick`), one plugin's own
test (`test-device <name>`) and all of them (`test-device --all`, about 1.5 hours). Each writes a status page,
`build-dwarf/scratch/test_status.html`, and `--open` opens it in the browser: when the run will finish (worked out
again after every step, from measured times), which tests and steps are done, their checks and what failed, and the
CPU each plugin added against its baseline. CPU is reported and never fails a test (`docs/testing.md`, L3).
A performance run (`tools/jp.py perf --open`) shows the same page with its plugins and measurement cycles: the finish
time is there from the start, planned from the measurement method and then corrected by measured durations.

<img src="docs/images/device-test-status.png" width="700" alt="The device test status page during a run">

## Documentation

| Document | Content |
|---|---|
| `docs/architecture.md` | How JSON, generator, adapter and pedal fit together; naming, versions, builds |
| `docs/building.md` | Prerequisites, Mac and Dwarf builds, deploy |
| `docs/testing.md` | Test layers, generic host tests, thresholds, adding tests |
| `docs/device.md` | The MOD Dwarf: access, mod-ui API and websocket, logs, pedalboards |
| `docs/test-plugins.md` | Measuring on the device: probe, siggen, meter, lab and the measure protocol |
| `docs/caveats-and-limits.md` | Pitfalls: compiler, floating point, real time, mod-ui |
| `docs/plugin-json.md` | The plugin description format and how to add a plugin |
| `docs/plugins/` | One page per plugin: how it works, techniques, performance on the Dwarf |
| `docs/reaper.md` | Listening and testing in REAPER on the Mac |
| `docs/genai-development.md` | How the project is developed with an LLM |
| `docs/working-with-claude-code.md` | How an LLM session continues the work |
| `docs/outlook-lua.md` | Lua scripting on the Dwarf: options, measurements, the decided design |
| `docs/scripting.md`, `docs/scripting-plugins.md` | The scripting core (sandbox, commands, host, reload, logs, the user's loop) and the checklist for adding it to a plugin |
| `docs/roadmap.md`, `docs/plans/`, `docs/references.md` | Status index and outlook, finished plans; AbacDsp sources and provenance |
| `documentation/` | Charts and analysis of the algorithms; `Recorder/` measures through the Dwarf's outputs with an audio interface |

## Layout

| Path | Content |
|---|---|
| `dsp/` | Header-only DSP blocks, C++17, namespace `jp`, in AbacDsp's categories: `Filters/`, `NonLinear/`, `Generators/`, `Numbers/`, `Parameters/`, `Delays/`, `Diffuser/`, `Modulation/`, `Reverbs/`, `BlockProcessors/`, `Dynamics/`, `Spectral/` (phase vocoder), `Analysis/` (measurement blocks for tests and the meter); and, not from AbacDsp, `Sequencing/` (meters and the bar clock) and `Sampler/` (WAV reader, round robin voices) |
| `plugins/<name>/` | Plugin description (`<name>.json`) and pedal class (`<Name>Pedal.h`): `shipahoy`, `dissanova`, `eigenghost`, `chronochroma`, `jayscopycat`, `jaystwin`, `jaystwinpreamp`, `jaysspringtank`, `jaystwincab`, `jaysbman`, `jayscomp`, `jaysgate`, `jaysvca`, `jayswah`, `jaysdrive`, `morphexsynth`, `midiscript`, `jaysbasement`, `khansvoice`, `jaystetrachoir`, `jayschorus`, `strangersghost`, `jplr4`, `rotormotor`, `rotorhorn`, `rotordrum`, `rotary`, `particklelay`, `jayshorsekick`, `jaysorgan`, and the test plugins `probe`, `siggen`, `meter`, `lab` |
| `lv2/` | The LV2 adapter, the services it gives a pedal (MIDI output, worker), the plugin entry point, the denormal guard |
| `scripting/` | The scripting core shared by plugins: sandboxed Lua runtime, command bindings, script host with hot reload (`docs/scripting.md`) |
| `generator/` | `jpgen.py`: JSON -> `ports.h`, TTL and modgui files, face layout; `graphics.py` and `style.py`: pedal face, knob filmstrip, footswitch, screenshot, thumbnail; templates, assets (Inter font, OFL), tests |
| `third_party/lv2/` | Vendored LV2 headers (ISC) |
| `third_party/lua/` | Lua 5.4.8 as released (MIT) |
| `third_party/pffft/` | PFFFT, float transforms, unmodified (BSD-like) |
| `tests/unit/` | GoogleTest unit tests (one `unit_tests` executable), in the folders of `dsp/` plus `Plugins/` (pedals), `Lv2/` and `Scripting/` |
| `tests/host/` | Minimal LV2 host, generic tests for every built bundle and integration tests per plugin (`host_tests`), modgui check, `shipahoy_expected`, `eigenghost_expected`, `strangersghost_expected` (the integration tests of `dissanova` and the others are in the same folder) |
| `tools/` | `jp.py`: generate, build on the Mac and the Dwarf, install, deploy, test-device; `modui.py`: device client; `test_status.py` and `.html`: the status page of a test or performance run; `device_tests/`: tests on the Dwarf |
| `docker/` | Dockerfile of the cross build image (moddwarf-new, GCC 9.4) |
| `dev-scripts/` | One-step wrappers for configure, build, test, warnings, explore, venv, charts |
| `docs/` | The documentation above |
| `documentation/` | Charts and analysis of the algorithms (`dev-scripts/dev-docs-plots.sh`), the recorder (`Recorder/`) |
| `CLAUDE.md` | Rules for development sessions |
| `LICENSE`, `ARTWORK-LICENSE.txt`, `BRANDING.md` | MIT for the code; reserved terms for the pedal artwork; reserved brand names |

## Licence

The code is MIT, see `LICENSE`. The look of the pedals (modgui artwork, generator graphics,
snapshots) and the brand names are not MIT: see `ARTWORK-LICENSE.txt` and `BRANDING.md`.

- Build the plugins and use them on your own devices: allowed, artwork included.
- Fork the code under MIT: allowed; replace the artwork and do not use the brand names
  (`jaypack`, `Krachpedal`, `Krachpedale`).
- Redistribute or sell built bundles that contain the artwork: needs written permission.
- The example scripts of the scripted plugins are freely copyable.

Third-party files (`third_party/`, the Inter font) keep their own licences. This split
applies from the commit that introduced it; earlier copies keep the terms they were
obtained under.
