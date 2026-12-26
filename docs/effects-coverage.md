# Effect coverage: the classic effects against what the plugins do

The plugins serve the author's own pedalboard on the Dwarf. Each has a special purpose, so this page does not list
"missing" effects. It lists the classic effect types, which plugin answers each one, and where that answer departs from
the classic circuit or algorithm. A row marked "not covered" is a fact for planning, not a defect.

How to read the table: "Classic" is the textbook or pedal form of the effect. "Here" names the plugin and the mechanism.
"Deviation" says what is different, in both directions (what the classic form has that this one lacks, and what this one
has that the classic form lacks). The descriptions of the plugins are those of their pages in `docs/plugins/`; numbers
are quoted there with their measurements.

## 1. Modulation

| Effect | Classic | Here | Deviation |
|---|---|---|---|
| Chorus | One short delay (about 10 to 30 ms) swept by a LFO, mixed with the dry signal; mono or two delays for stereo | Jays Chorus (`jayschorus`): two delays (9 and 14 ms) swept in antiphase by one triangle LFO, each side's delay also fed to the other side through a 200 Hz highpass, inverted: the routing of the Roland Dimension D | Stereo cross-feed with polarity inversion instead of a plain stereo chorus. No feedback, no wet/dry control, no level control (each output about 3.6 dB louder on white noise), only Speed, Depth and Input. Depth swings at most 3 ms. Mono source is wide (correlation -0.12) |
| Flanger | A very short delay (0.1 to 10 ms) swept by a LFO with feedback (regeneration), giving a moving comb | Not covered as a plugin. Nearest: the comb colour of Chronochroma (`TunedComb`, static, tuned to a note); `dsp/Delays/ModulationDelay.h` as a building block | Jays Chorus has no feedback and delays of 9 ms and up, so it is no flanger. A tuned comb stands still; it is not swept |
| Phaser | A chain of allpass stages swept by a LFO, mixed with the dry signal, optional feedback | Ship Ahoy (`shipahoy`): the filter types Phaser2, Phaser3, Phaser4, notch mixes of the pole-mixing filter whose notches follow the filter frequency; steered by a script (a LFO-like sweep is a script such as Slow drift, or the X knob from an expression pedal). Also inside Morphexsynth: two Phaser24 per channel (eight poles) on the synth bus | Notches come from mixing the poles of a resonant filter, not from allpass stages summed with the dry signal (the plugin's own words: "notch mixes, not allpasses"); with Mix near 0 % only the notches are heard. The sweep is a script, so tempo-synced, stepped, random or played-note movement is possible, a free-running smooth LFO is not a built-in. The Morphexsynth phaser is only on the synth |
| Vibrato | A delay swept by a LFO, 100 % wet, no dry signal | Not covered as a plugin. Jays Basement (`jaysbasement`) shifts pitch but has no LFO, so it is no vibrato; `dsp/BlockProcessors/BlockProcVibrato.h` is the block inside Eigenghost's tank | Eigenghost's vibrato (two lines, 0.5 Hz, up to 20 cents) is reverb modulation, not an effect at the input |
| Tremolo (amplitude) | Gain swept by a LFO (sine, triangle, square), optional harmonic (band-split) variant, optional tap tempo | Partly. Dissanova (`dissanova`) below 20 Hz is amplitude modulation; its Gate script uses a slow Pulse carrier with offset 1 (a gate of 0 and 1) in time with the tempo. Rotor Horn and Rotor Drum (and Rotary) modulate the amplitude with the turning speaker | The tremolo of a Twin Reverb is explicitly left out (Jays Twin: "No tremolo"). Dissanova's gate is one tempo-synced pulse with a cycle length and a duty, not a smooth sine tremolo with depth and shape controls. The rotary's amplitude modulation comes with Doppler and angle filtering |
| Rotary speaker (Leslie) | Two rotors (horn and drum) with their own motors, a crossover, Doppler shift, amplitude modulation, two mics | JP Rotary (`rotary`) in one plugin, or the modular set JP LR4, Rotor Motor, Rotor Horn, Rotor Drum (CV ports for the phases) | Modular by design: the motor is a separate plugin that outputs two control voltages (phase of horn and drum), so one motor can drive several rotors or other modules. Ramp curve, drum Doppler, horn angle filter and cabinet reflections are options. Both plugins are not yet listened to |
| Auto-pan | Gain of left and right swept in antiphase | Not covered | Jays Basement and Khans Voice pan their voices statically |
| Ring modulator | Input multiplied by a sine carrier | Dissanova (`dissanova`): carrier families (sine to square, noise, pulse), shape morph, DC offset that blends ring modulator into a gate, two 24 dB Chebyshev lowpasses around the multiplier, carrier frequency steered by a Lua script (fixed, hopping, following the played note at a ratio) | Far beyond the classic: the carrier can follow the played pitch (YIN) at an interval ratio, and a script moves it on every tempo step. One carrier per instance; a chord is several instances in parallel |
| Frequency shifter | Single-sideband shift, inharmonic | Not covered | Dissanova's ring modulation keeps both sidebands |
| Dimension / stereo widener | Delays and filters that widen a mono source | Jays Chorus is exactly this routing; Eigenghost and StrangersGhost have a Width control (mid/side) | No stand-alone mid/side or widener plugin |

## 2. Delay and looping

| Effect | Classic | Here | Deviation |
|---|---|---|---|
| Tempo delay (digital) | One delay line, time set as a note value, feedback | Chronochroma (`chronochroma`): four taps, each a note value counted from the tap before it (1/32 T up to 1/1), level and pan per tap, feedback from a head at its own Fb Time | Taps, not one delay. Every tap has a colour module: resonant 24 dB lowpass, ring modulator (sine to square), comb tuned to a note, odd-harmonic comb. The feedback reads the line, not the coloured taps, so a colour is applied once per tap and does not pile up. MIDI chords tune the taps and set their levels; CC changes Color, Amount, Time and Pan. A repeat can hold bit for bit at 100 % feedback; the line clips at 100 % with live input instead of growing |
| Analog / tape delay | Bucket brigade or tape loop: repeats lose highs, saturate and wobble | Jays Copycat (`jayscopycat`, planned: loop and the tape repeat stage exist as tested blocks): repeats are 1:1 or Analog (highpass, lowpass, saturation, Age) | No wobble (flutter) by decision. A level guard instead of a runaway. Hold, Feed and Loop FX (send and return) go beyond a delay |
| Hold / freeze / sustain | A looper or a freeze that holds a grain or the input | Jays Copycat: Hold on freezes the loop (feedback 1, optional live Feed layered on top) | Held material is not smeared again by the diffuser; the loop is at most 8 s |
| Looper (record and overdub) | Record a phrase, play it back, overdub | Partly: Jays Copycat Hold plus Feed gives layering over a loop of at most 8 s | No record, undo or stop buttons; it is a delay that can be held, not a looper |
| Multitap / rhythmic delay | Several taps at rhythmic positions | Chronochroma | See tempo delay |
| Slapback, doubler | One delay of 40 to 120 ms | Jays Basement presets (Doubler -0.05 semitone at 51 ms, Detune down -0.1 at 36 ms), Chronochroma tap | The shifted signal is the delayed one, the dry signal is not delayed, so a detune is also a short delay |
| Reverse delay | Repeats played backwards | Particklelay (`particklelay`): particles read the 16 s line at a negative rate; the Reverse script plays reversed phrases with a swell, and a user script can mix forward and reversed ones | No feedback: reversed repeats are not fed back, each is a read of the line. A reversed phrase starts at the newest sound and runs back for its life; read at -1 the distance grows by 2 samples per sample |
| Granular or cloud delay | Many short enveloped reads of a buffer at scattered positions and pitches | Particklelay: up to 64 particles with a distance, a constant rate (transposition, reverse), a life with fades, a pan that moves and a level, placed by a Lua script each time one finishes (Dense cloud, Occasional, Pitch layers, Chaos, Spread, Converge, Ping-pong grid) | Experimental. The rate is constant for a life (no modulated read); no oversampling, so material above 24 kHz / rate folds back at a rate above 1; the script is asked after a particle has finished, a block (3 ms) before the next starts |

## 3. Reverb

| Effect | Classic | Here | Deviation |
|---|---|---|---|
| Hall / room / plate reverb | Schroeder, FDN or plate network, decay and damping | Eigenghost (`eigenghost`): pre-delay, six Schroeder allpass diffusers, 16-line FDN with a Hadamard matrix, per-line gains for one decay time, damping, low cut | Size in metres, diffusion measured as echo density, a bulge curve for the line lengths. Two lines vibrato at 0.5 Hz (up to 20 cents). Mono in or stereo in with one mono reverb feed; stereo out by per-line left and right taps |
| Shimmer | A pitch shifter (usually an octave up) in the reverb's feedback | Eigenghost: two lines shift the pitch on every pass (granular, two crossfaded read heads, 100 ms buffer), "the tail can climb or fall in intervals" | A granular shifter in the loop with a mixed amount of shifted and plain signal; interval error +0.9 to +6.0 cents. Not a phase vocoder |
| Reverb with a send (aux in) | A reverb fed from a send, so the source is heard through it only | StrangersGhost (`strangersghost`): the Eigenghost reverb without the shifting lines, with an Aux input that goes into the reverb only | Meant to be fed by another plugin (a pitch shifter, say) without hearing it dry |
| Spring reverb | One or more springs, dispersive, a chirp | Jays SpringTank (`jaysspringtank`), also inside Jays Twin: one loop per spring with a stretched allpass cascade (spectral delay filter), two to four springs on a near-identity matrix, 12AT7 driver and recovery stage, Kick to "rock the amp", Out (as the amp mixes) and Wet outputs | The spring structure is an explicit model (echo period, chirps, T60 against frequency match theory), not an FDN. Kick is a trigger, not a classic control |
| Gated or reverse reverb | Reverb cut by a gate, or reversed | Not covered | |

## 4. Pitch

| Effect | Classic | Here | Deviation |
|---|---|---|---|
| Whammy (pitch bend with a pedal) | Pitch shifter with an expression pedal, usually two octaves | Jays Basement (`jaysbasement`): phase vocoder from -12 to +12 semitones, the Pitch glides in 5 ms so a knob or an assigned expression pedal works as a whammy | One octave up or down only (not two). 27 ms latency (21 ms Economy), taken out of the Delay setting. Low notes lose harmonics when shifted down (from about 110 Hz an octave down keeps the first eight; low E is incomplete). Nothing above 12 kHz is heard an octave up |
| Octaver | Analog octave down by frequency division, or a digital shifter | Jays Basement presets Octave down, Fourth down, Fifth down | A polyphonic phase vocoder, not a monophonic tracking divider: it takes chords but at a cost in low-note quality and latency |
| Detune / micro-pitch | Two voices a few cents apart with a delay | Jays Basement presets Detune down and Doubler (fractions of a semitone with a delay) | The delay is the shifter's own latency plus the setting |
| Fixed-interval harmonizer | Voices at fixed intervals | Khans Voice (`khansvoice`): four voices on one phase vocoder, each with pitch, delay (or a note value), level, pan, on/off. After the chords of Steve Khan (the played note on top, the other voices below) | One analysis feeds four voices (saves CPU); the dry signal stays in the centre |
| Intelligent harmonizer | Voices that follow the key and scale | Jays Tetrachoir (`jaystetrachoir`): four voices follow the played note in a key and a scale (major, minor forms, church modes), just intonation, note read from spectral peaks of the same frame that is shifted | For single notes only; no chord mode yet (the plan `docs/plans/pitch-shifters.md` marks it for later) |
| Shimmer | See Reverb | Eigenghost | |
| Pitch following effects | A filter or oscillator that follows the played pitch | Ship Ahoy Follow and Answer scripts, Dissanova Interval, Pentatonic Follow and Dive scripts, all with the YIN pitch detector (80 Hz up) | A note is read by YIN and given to a script, not an envelope or an analogue tracker |

## 5. Filter

| Effect | Classic | Here | Deviation |
|---|---|---|---|
| Wah | Resonant bandpass swept by a foot treadle | Jays Wah (`jayswah`) with a MIDI controller on Sweep: four pole resonant filter from Start to Stop, seven tapers, five types. Ship Ahoy (`shipahoy`): bandpass 6 and 12 dB in its 15 pole-mixing types, the frequency steered by X from an expression pedal or MIDI with a script that holds the note `GetX()` says ("playing the frequency") | No treadle of its own and no inductor model: the Dwarf's expression input or a MIDI controller moves it |
| Auto-wah / envelope filter | Filter frequency driven by the input level | Jays Wah (`jayswah`) with the Envelope output of Jays Comp on its CV input | Two plugins instead of one: the follower is Jays Comp's detector, so attack and release are set there, and Start and Stop may lie either way round |
| Sample and hold filter | Random voltage sampled by a clock sets a filter | Ship Ahoy Hop script: the classic Ship Ahoy sound of Zappa (random hop on every step of a tempo clock, resonance up) | Pole-mixing filter types (the Oberheim Xpander set with additions); also sequences, trills, answers, echoes |
| Step filter / sequenced filter | Filter steps through a pattern | Ship Ahoy Sequence, Alternating, Toggle trill scripts | Patterns are scripts |
| Equalizer | Graphic or parametric bands | Not covered as a plugin. The Biquad, BiquadCascade, Chebyshev, One-pole blocks exist | Tone controls exist only inside amps (Twin, Bman) as the real tone stack with component values |
| Crossover / band split | Linkwitz-Riley split | JP LR4 (`jplr4`): LR4 split, level, polarity and delay per output | A utility for the rotary and for parallel effects on the highs only |
| Comb / tuned resonator | Feedback comb at a pitch | Chronochroma colour modules (comb, odd comb), tuned to a note | Not swept (see flanger) |
| Vocoder / talk box | Band-pass filter bank on a carrier | Not covered | Morphexsynth's filters are voice filters, not a vocoder |

## 6. Dynamics

| Effect | Classic | Here | Deviation |
|---|---|---|---|
| Compressor | Threshold, ratio, attack, release, makeup | Jays Comp (`jayscomp`) for guitar: feed-forward with knee, auto gain, blend, detector low cut, side chain input, CV outputs of envelope and reduction. Also inside Jays Bman (`jaysbman`), in front of the amp | Jays Comp: 1 ms mean square detector (the pick is shaped by Attack), fixed auto gain. Jays Bman: 20 ms, for bass, so attack cannot be faster than the RMS stage. Both on `dsp/Dynamics/Compressor.h` |
| Noise gate | Mutes below a threshold, with attack, hold, release and often a range and a side chain | Jays Gate (`jaysgate`), mono: Threshold and Release; 1 ms attack, 100 ms hold, 6 dB hysteresis and full mute are fixed | No attack, hold or range knob, no side chain or key input |
| Limiter, expander, sustainer | | Not covered | |
| Slicer (extreme tremolo, rhythmic gate) | Gain steps through a sequenced on/off or level pattern at note values of the tempo, with attack/release smoothing, often with a pattern editor | Not covered. Nearest: Dissanova Gate script (one pulse per cycle, cycle length from a bar down to a 32nd, duty from half to a twentieth of the cycle, tempo-synced); Chronochroma taps with levels; MIDI Script can sequence notes | The gate has one pulse shape per cycle, not a per-step pattern, no per-step level, no smoothing time, and it is a ring-modulator carrier with the filters around it, so the input is also band-limited. See "Gaps" |
| Volume pedal / boost | Gain | Level knobs on most plugins; Jays VCA (`jaysvca`), a stereo gain steered by a control voltage, for ducking and swells | A CV input, not a treadle |
| Ducking delay / reverb | The effect steps back while you play and comes up in the pauses | Jays VCA (`jaysvca`) behind the wet signal of a delay or reverb, steered by the Gain Reduction output of Jays Comp (`docs/plugins/jaysvca.md`) | Two extra plugins around the effect instead of a switch in it; any effect with a wet-only output or Dry off |

## 7. Distortion, amps and cabinets

| Effect | Classic | Here | Deviation |
|---|---|---|---|
| Overdrive / distortion / fuzz pedal | A clipping stage in the feedback or shunt of an op-amp or a transistor, tone control, level | Jays Drive (`jaysdrive`): germanium overdrive computed from the Klon Centaur's circuit. Else the drive exists only inside amp models: Jays Twin and Jays TwinPreamp (tube stages), Jays Bman (soft atan drive) | No distortion and no fuzz pedal (op-amp clipping in the feedback, fuzz transistor pair). `dsp/NonLinear/` holds an atan drive and tabulated shapers (31 shaper curves in Morphexsynth), `dsp/Circuit/` a solver for diodes in a network |
| Tube amp (Fender Twin Reverb) | Three preamp triodes, tone stack, phase inverter, four 6L6GC with feedback, spring reverb | Jays Twin (`jaystwin`), or the same in three plugins: Jays TwinPreamp, Jays SpringTank, Jays TwinCab (chained at neutral settings they give Jays Twin sample for sample) | Real component values and Koren tube models; the tubes react to the playing (states, crossover gap, recovery). The gain goes to 11 (volume pot 1.5 to 10, 11 = x1.5). No tremolo. Fixed order of stages |
| Bass amp (Fender Bassman) | Tone stack, preamp, power, 4x10 | Jays Bman (`jaysbman`): TMB stack with real values and the load of the amp, soft atan drive, 4x10 cabinet | "Simple model": no bright channel, no presence control, no power amp, an atan drive instead of tubes |
| Cabinet simulation | Impulse response convolution | Two cabinets fitted to FM3 measurements as a few biquads inside Twin and TwinCab; the P10R fit in Bman | Biquad fits (0.68 dB rms from 30 Hz to 8 kHz for the C12K fit), not IRs; no IR loader. By decision no IRs or recordings of other devices are in the repository |
| Bit crusher / sample rate reducer | Quantise and decimate | Not covered | |
| Preamp / DI / tone shaper | | Jays TwinPreamp covers a tube preamp | |

## 8. Synthesis, MIDI and tools

| Effect | Classic | Here | Deviation |
|---|---|---|---|
| Synthesizer | Voices, filter, envelopes | Morphexsynth (`morphexsynth`): MPE subtractive synth, 12 voices of three wavetable oscillators, resonant filter, 10 routing slots from the MPE controllers, phaser, chorus, reverb on the bus, patches as Lua scripts | MPE (X, Y, Z, velocity) is the control surface; effects are inside the plugin |
| Electric organ | Tonewheels, drawbars, key click, percussion, rotary speaker | Jays Organ (`jaysorgan`): one bank of 91 wheels, three areas of eight drawbars, click, percussion, sounds and knobs from Lua scripts, pressure and Y per key | Drawbars sit on any semitone; no vibrato scanner; the rotary speaker is a plugin of its own (`rotary`) |
| Arpeggiator, scale quantiser | MIDI processor | MIDI Script (`midiscript`): six shipped scripts, eight user slots in Lua | Notes only, no audio |
| Metronome, drum machine | A click or drum patterns at a tempo | Jays Horsekick (`jayshorsekick`): a metronome with drum takes, three accent levels, 19 meters, on the board's transport or at its own tempo | One drum per click, or bass drum on the group starts and hi-hat elsewhere: no free patterns, no subdivisions |
| Tuner, pitch display | Reads the pitch | Not covered as a plugin; the YIN detector and the peak reader exist | |
| Test and measurement | | Probe, SigGen, Meter (test plugins, `docs/test-plugins.md`) | Not for performance |

## 9. Gaps, ranked by what a pedalboard like this would want

The table above holds each row's reasoning. Here only the rows that are not covered or only partly:

1. **Slicer.** Not covered. The Dissanova Gate script is the nearest, but a slicer needs a per-step pattern (steps of a
   note value at the board tempo, on/off or a level per step, a smoothing time per edge, maybe swing and a probability
   per step), applied to the clean input. Chronochroma's taps and MIDI Script already show how this project holds a
   tempo-bound pattern. The DSP is small (a gain with ramped steps); the interface (many steps on the Dwarf's face and
   settings) and the Lua option (as in Ship Ahoy, Dissanova) are the design questions.
2. **Smooth tremolo.** Partly (Dissanova gate, the rotary's amplitude modulation). A sine or triangle tremolo with depth
   and rate, probably the same plugin as the slicer in a lower setting, with a sync to the board tempo.
3. **Flanger.** Not covered. Chorus delay without feedback is no flanger; the swept short comb with regeneration is
   missing.
4. **Distortion and fuzz pedals.** One overdrive (Jays Drive); else only inside amp models.
5. **Stand-alone EQ.** The blocks exist (biquads); no plugin of its own.
6. **Auto-pan, vibrato, frequency shifter, bit crusher, tuner, IR loader.** Not covered.

Rows that are covered but differ from the classic form on purpose (Particklelay as a delay of particles, Ship Ahoy as a phaser with notch mixes, Jays Basement
as a whammy with one octave, Eigenghost as the shimmer, Dissanova and Ship Ahoy steered by scripts, the modular rotary)
are not gaps; they are the author's choices.

## Keeping this page current

With a new plugin or a changed behaviour, change its rows here in the same step (the rule of `CLAUDE.md`, "Keep these
current"). A plugin that closes a gap is moved from section 9 into its table.
