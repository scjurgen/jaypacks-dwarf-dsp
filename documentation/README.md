# Documentation: charts and analysis

Charts that check the DSP code against theory and show what it does, one folder per
algorithm or plugin. Same layout as AbacDsp `documentation/`: a small C++17
explore program writes plain text series, `Plot/PyConPlot.py` renders them, the PNGs are
checked in next to a README that explains them. Prose about design and usage lives in
`docs/`, not here.

Kinds (as in AbacDsp):

- **documentation**: verification charts against theory (response, distribution, decay).
- **exploration**: an offline harness for tuning or understanding behaviour.
- **measurement**: a program that measures with the hardware (the Dwarf and an audio
  interface); not part of `dev-docs-plots.sh`.
- **generation**: a tool that produces source code from a design process
  (`JaysTwin/fit_cabinet.py` prints the cabinet tables of `dsp/Filters/TwinCabinet.h`;
  `JaysBman/derive_tonestack.py` prints the loaded tone stack's coefficients).

## Folders

| Folder | Kind | Covers |
|---|---|---|
| `OrnsteinUhlenbeck/` | documentation | `dsp/Generators/OrnsteinUhlenbeck.h`: timelines, autocorrelation and stationary distribution at four sigma speeds; exact transition against Euler-Maruyama at slow step rates; the walk of shipahoy's `slow-drift.lua` (brown) |
| `Filters/PoleMixing/` | documentation, exploration | `dsp/Filters/PoleMixingFilter.h`, `dsp/Filters/OnePoleLowpass.h`: the 15 shipahoy filter types (theory and measured), phaser phase, the menu mapping fix, the stage across sample rates, oscillation threshold and peak tuning (with AbacDsp's measured correction), resonance up to self-oscillation, jumps and glides, the stage clamp |
| `Dissanova/` | documentation | the carrier and the ring modulator of Dissanova (`dsp/Generators/DissanovaCarrier.h`, `RingModulator.h` and the sources): the Pulse source against the exact pulse width, level and mean of the four families across the shape, the family crossfade, the sum and difference lines of two sines, the offset gate, aliasing (a sine at 0.2 fs against Odd, Full, triangle, narrow pulses and a bright input), the loudness of a gate against the ring modulator (which sets the carrier RMS) |
| `Filters/PinkFilter/` | documentation | `dsp/Filters/PinkFilter.h`: power density of white and filtered noise per third octave against the ideal -3 dB per octave line, and the deviation |
| `Filters/Chebyshev/` | documentation | `dsp/Filters/ChebyshevBiquad.h`: response at three ripples, stopband against a Butterworth of order 4, the error of a float and of a double design against the closed form over the cutoff range (decides the cutoff floor) |
| `Filters/Halfband/` | documentation | `dsp/Filters/HalfbandFir.h`: the half-band FIR in theory for three lengths with the running decimator measured, the pass band, and the decimator and interpolator in a pair (gain, image and alias, delay), as Jays Twin's reverb quality Econ uses them |
| `Analysis/` | documentation | `dsp/Analysis/`: zero-crossing frequency error, Hann Goertzel band around a tone, ToneFit against one Goertzel block, TransferBand block length and coherence (the meter's 16384-sample bands) |
| `ShipAhoy/` | documentation | `plugins/shipahoy/ShipAhoyEngine.h` and the reference hopper `tests/unit/ShipAhoyClockedEngine.h`: the classic sound at work, the hop algorithms of the factory scripts, glide, mix law, the additive drift; background on the name |
| `YinPitch/` | documentation | `dsp/Analysis/YinPitchDetector.h` and `PitchNoteTracker.h`: the CMNDF of three tones, error over the range for the decimation options, a step of pitch, vibrato, broadband noise, the tracker's notes over a phrase; the cost on the Dwarf |
| `Eigenghost/` | documentation | `plugins/ghostparts/GhostReverb.h` with pitch lines, `dsp/Reverbs/FdnTank.h`: impulse response and echo density per diffusion, energy decay per decay setting, decay time per octave band per damping setting, shimmer partials, size change by fade against a hard change, line lengths per bulge, the modulation (pitch deviation, late tail per depth) |
| `StrangersGhost/` | documentation | `plugins/ghostparts/GhostReverb.h` with the aux input: response and echo density of an impulse at the three entry points, a change of the entry point under a tone |
| `JaysTwin/` | documentation, exploration, generation | `plugins/jaystwin/JaysTwinPedal.h` on `dsp/NonLinear/TriodeStage.h`, `PushPullPowerStage.h`, `dsp/Filters/FenderToneStack.h`, `VolumeBright.h`, `TwinCabinet.h`: tone stack per knob, bright lift per volume, the two cabinets against their targets and the FM3 recordings behind them, the linear chain, THD per stage against Gain, burst and recovery, level against Gain, intermodulation of a fifth (each against the previous atan pedal, `dsp/NonLinear/AtanDrive.h`), the spring reverb (`dsp/Reverbs/SpringReverb.h`: wet against dry over the input level and the dwell, the tail against the decay, the tank's repeat without and with the input diffuser, the pulses and the crash of a kick, `dsp/Generators/TankKick.h`; the reverb quality Econ against High: one pass of the cascade, a short note's wet, the tail, level and cost); `fm3_target.py` (the cabinets' 1/6-octave targets from the local `Recorder` recordings) and `fit_cabinet.py` (the cabinets' biquad tables); `twin_stages.py` (the AB763's gain stages with Koren's tube models: static curves, where each stage distorts against the volume, harmonics, time constants; targets of the overdrive); `TwinSplitExplore.cpp` and `split_tanks.py` (the split into Jays TwinPreamp, Jays SpringTank and Jays TwinCab, `plugins/twinparts/`: TwinPreamp's level against Gain, SpringTank's Tone shelves and the wet per Tone, two tanks at Length -3 and +3 % (coherence, correlation against the distance, levels), the echo period and T60 against Length, TwinCab's speakers per side and Spread, the chain against Jays Twin) |
| `JaysBman/` | documentation, generation | `dsp/Filters/FenderToneStack.h` (Bassman 5F6-A set, with the amp's source and load), `BassmanCabinet.h`, `dsp/NonLinear/AtanDrive.h`: tone stack per knob, what the source and load do, the closed form against the YATSC model (`yatsc_bassman_5f6a.csv`), cabinet against the Jensen P10R curve (`p10r_8ohm.csv`), a low note through a highpass and the drive, the linear chain; `fit_cabinet.py` (the cabinet's biquad table) and `derive_tonestack.py` (the loaded stack's coefficients, sympy) |
| `Compressor/` | documentation | `dsp/Dynamics/Compressor.h`, `dsp/Analysis/EnvelopeFollower.h`: the static curve with its soft knee, attack and release as the gain change over time, gain ripple and harmonics of a 40 Hz and a 98 Hz sine for a peak and for the RMS detector, the mean gain change by frequency with and without a sidechain highpass (which decided the detector) |
| `JaysComp/` | documentation | `plugins/jayscomp/JaysCompPedal.h` on `dsp/Dynamics/Compressor.h`: which detector window a guitar needs (ripple and harmonics of low notes, attack times, how much of the pick escapes on a recording), knee, auto gain and its reference level, the detector's low cut |
| `JaysDrive/` | documentation | the Klon Centaur schematic solved in numpy (`reference.py`, the yardstick of `plugins/jaysdrive/`): diode models, small signal response over Gain and Treble, the tone stage, the coupled clipper network against KlonCentaur's split, waveforms; the pedal against it (`JaysDriveExplore.cpp`): response, waveforms, harmonics, aliasing at 1x, 2x and 4x oversampling, cost, level at the extremes; the cost of each block on the Dwarf (`JaysDriveBench.cpp`); cheaper ways to solve the diode pair, with cost, error and what they do to the sound (`JaysDriveQuality.cpp`) |
| `JaysGate/` | documentation | `plugins/jaysgate/JaysGatePedal.h` on `dsp/Dynamics/NoiseGate.h`: what passes of a sine while the gate opens and closes (hysteresis), the gain over time for three release times, the attack on a played note, a phrase with hiss under it |
| `JaysHorsekick/` | documentation | `plugins/jayshorsekick/JaysHorsekickPedal.h` on `dsp/Sequencing/` and `dsp/Sampler/`: click timing free running and on the board, the accents of the 19 meters, a transport that starts, changes tempo and stops, the takes at three sample rates and before and after they were prepared |
| `JaysVca/` | documentation | `plugins/jaysvca/JaysVcaPedal.h` on `dsp/Numbers/ThreePointCurve.h`: the gain curve through three points, Smooth on a jumping control voltage, an echo's wet signal ducked by Jays Comp's Gain Reduction |
| `JaysWah/` | documentation | `plugins/jayswah/JaysWahPedal.h` on `dsp/Numbers/Taper.h` and `dsp/Filters/PoleMixingBandpassFilter.h`: the tapers, the five filter types and the 4 pole notch, where the resonance peak sits, loudness against resonance and its compensation, the envelope voltage of guitar recordings |
| `JaysOrgan/` | documentation | `plugins/jaysorgan/JaysOrganEngine.h` on `dsp/Generators/TonewheelBank.h`, `KeyClick.h`, `PercussionDecay.h`: level of every key per drawbar against the contacts of the instrument, start and end of a key, the percussion against its law, drawbars lifted by pressure, the soft limit under many keys |
| `Lab/` | documentation | `dsp/Graph/`, the signal graph of the lab plugin: LFO waveforms, timeline with slew and threshold, envelope follower, controller to voltage, block size independence |
| `SilenceGate/` | documentation | `dsp/Analysis/SilenceGate.h` behind `lv2/Lv2Adapter.h` and in `MorphexsynthEffects`: what the gate does, the hold time of each plugin and why, Jays Bman's compressor (the difference of the next burst against the hold, 12 dB per release time, 9 release times chosen), Eigenghost's tail below the threshold, the shipped plugins against a build without the gate at four settings |
| `VoiceSteal/` | documentation | `dsp/Synthesizer/StealFade.h` with `MorphexsynthVoice`: the output around a stolen note with and without the fade, the spectrum of the end of a note for fades of 0 to 512 samples |
| `Wavetables/` | documentation | `dsp/Wavetables/`: the shapes, harmonics per mipmap level, non-harmonic power with the chosen level against one table, pitch-bend headroom of a level, pulse-width modulation spectra |
| `Chronochroma/` | documentation | the blocks of Chronochroma as the plugin uses them (`dsp/Delays/MultiTapDelay.h`, `dsp/Numbers/NoteValue.h`, `dsp/Filters/TunedComb.h`, the LP24 of `PoleMixingFilter.h`, `BankCarrierSource.h`): feedback head arrivals, a tempo change (crossfade against a jump, the level dip of a linear fade), Comb and Comb Odd against the closed form, LP24 at four Amounts, ring carrier and product across the morph, feedback decay per percent and the clamp of the line; the pedal (`plugins/chronochroma/ChronochromaPedal.h`): consecutive tap times (the defaults at three tempos, a chain with a silent and a shorter tap, 444 arrivals on their exact sample), stereo spread of the defaults, the Filter with its gain, BS.1770 loudness of each module against Amount on two guitar recordings (`samples/`), which the level curves are fitted to, All Sound Off (fade and empty line) |
| `PhaseVocoder/` | documentation | `dsp/Spectral/PhaseVocoderPitchShifter.h`: pitch error against a rounded frame distance, signal to residual over the shift, level over frequency, which harmonics of low notes survive per frame count, latency |
| `PeakPitch/` | documentation | `dsp/Analysis/PeakNoteReader.h` on the peaks of the phase vocoder: peaks of low and middle notes, pitch error over the range, weak fundamental and strong 3rd harmonic, noise, note changes and the time they take; octave, wrong names and level for a MIDI output |
| `DimensionChorus/` | documentation | `dsp/Modulation/DimensionChorus.h`: the two delays in antiphase, response against theory (own and cross path, a mono source and its sum), level lost by a fractional read, correlation and level over the depth, pitch movement |
| `LinkwitzRiley/` | documentation | `dsp/Filters/LinkwitzRileySplit.h`: bands and sum in both slopes against the bilinear transform of the analog crossover, phase of the sum, the sum with one output late |
| `Rotary/` | documentation | `dsp/Modulation/RotorMotor.h`, `RotaryHorn.h`, `RotaryDrum.h`: rotor speeds, ramp curve and aligned stop, delay and gain over one turn, Doppler shift against theory, the horn's angle filter and reflections, the drum's Doppler, sum of the two bands behind the crossover |
| `JaysCopycat/` | documentation | `plugins/jayscopycat/JaysCopycatPedal.h` on `dsp/Delays/HoldLoop.h` and `dsp/Filters/TapeRepeat.h`: one Analog pass against the transfer function, ageing of a held loop per Age, the level guard, Feed layering and a frozen loop, diffusion of the input, the stereo wet over Width, the first repeat over Time and note values, Serial and Parallel Loop FX against their loop gain, what Echo In and Feed In keep out of the loop |
| `Particklelay/` | documentation | `dsp/Delays/ParticleDelay.h`: the fades against the raised cosine, level and residual of a tone read at other rates (the Hermite kernel's price), the guard on the path of a request (a million random ones), constant power pan over a life, the loudness of a cloud over the number of taps, the cost per block on the Dwarf for 8 to 64 taps |
| `Recorder/` | measurement | `recorder.py`: siggen on the Dwarf plays one log sweep (`plugins/siggen/SigGenPedal.h`, one shot), a UMC202HD records the Dwarf's outputs on the Mac; levels and the raw recording as 32-bit float WAV; `sweep_analysis.py`: Farina's deconvolution, the response at 24 points per octave, harmonics 2 to 9 relative to the fundamental, the SNR of the measurement, as csv or chart (level, spectrogram); IR mode: the linear impulse response as csv, chart and WAV; a first chain check, the Dwarf through an FM3 and a mixer into the UMC202HD (level, harmonics, SNR, IR, spectrogram: within 0.53 dB from 30 Hz to 12 kHz, H2 at -45 dB); `--midi PORT` also records siggen's SysEx status messages on a Mac MIDI port and compares their arrival with the sweep in the audio (latency, jitter, lost messages); checked on synthetic recordings in ctest `documentation.recorder` |
| `Graphics/` | exploration | the modgui look: knob filmstrip, footswitch and pedal face rendered with the generator's code plus design variants, contrast measurement, interactive pages on mod-ui's wood background (`GraphicsDesign.py`, output in `generated/`, not part of `dev-docs-plots.sh`) |
| `Plot/` | shared tooling | `PyConPlot.py`, the matplotlib wrapper, copied unchanged from AbacDsp |

`DSP_MODULES_USED.md` lists which header each explore program uses.

For algorithms that are not ported here, AbacDsp's own `documentation/` tree is the
reference (https://github.com/scjurgen/AbacDsp, see `docs/references.md` section 1).

## Regenerating

```
dev-scripts/dev-docs-plots.sh                       # every folder
dev-scripts/dev-docs-plots.sh Filters/PoleMixing    # one folder
```

The script configures `build-docs/` (Release, `JP_BUILD_DOCS=ON`, no tests), builds the
`docs_explore` target, creates or updates the repository venv `.venv` from the root
`requirements.txt` (`dev-scripts/dev-venv.sh`, needs network once), then runs each folder's
`plots.sh`.
The explore program writes its text data and a `summary.txt` with the key numbers into the
folder's `generated/` (gitignored); `plots.sh` renders the PNGs and prints the summary.
Numbers quoted in the READMEs come from these summaries.

Conventions that differ from AbacDsp:

- One shared venv and one `requirements.txt` for all folders, shared with the modgui
  images (AbacDsp has one per folder); versions pinned as in AbacDsp (numpy 2.5.2,
  matplotlib 3.10.8).
- One script, `dev-scripts/dev-docs-plots.sh`, builds and renders; each folder has only a
  `plots.sh` with its render commands (AbacDsp has a self-contained `generate.sh` per
  folder).
- Smaller figures (about 900 pixels per column, 150 dpi as fixed in `PyConPlot.py`), so
  the PNGs stay between about 50 and 450 KB.

## Adding a folder

1. Write `<Folder>/<Name>Explore.cpp` (C++17, includes from the repo root such as
   `dsp/...` and `plugins/...`; `tests/unit/TestHelpers.h` has a sine probe). Take the
   output directory as the first argument and write a `summary.txt` with the numbers the
   README quotes.
2. Add it to `documentation/CMakeLists.txt` with `jp_docs_explore(<Name>Explore ...)`.
3. Write `<Folder>/plots.sh` (copy one, it receives the build dir and the venv python).
4. Write `<Folder>/README.md`: what is shown, what to read from each chart, the numbers.
5. Add rows here and in `DSP_MODULES_USED.md`.
