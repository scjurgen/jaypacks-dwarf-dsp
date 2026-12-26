# DSP modules used by the documentation programs

Which project headers each explore program in `documentation/` includes (directly), so a
change to a header shows which charts to regenerate. Idea from AbacDsp
`documentation/DSP_MODULES_USED.md`. All targets are built by
`dev-scripts/dev-docs-plots.sh` (target `docs_explore`).

| Header | Used by | CMake target |
|---|---|---|
| `dsp/Filters/ChebyshevBiquad.h` (with `RampedBiquad.h`, `Biquad.h`) | `Filters/Chebyshev/ChebyshevExplore.cpp` | `ChebyshevExplore` |
| `dsp/Filters/HalfbandFir.h` | `Filters/Halfband/HalfbandExplore.cpp` | `HalfbandExplore` |
| `dsp/Generators/DissanovaCarrier.h`, `RingModulator.h`, `PulseCarrierSource.h`, `CarrierPhase.h`, `dsp/Wavetables/BankCarrierSource.h`, `WaveTableBank.h`, `WaveTableOscillator.h`, `dsp/Filters/ChebyshevBiquad.h` (through the chain) | `Dissanova/DissanovaExplore.cpp` | `DissanovaExplore` |
| `dsp/Filters/PinkFilter.h` | `Filters/PinkFilter/PinkFilterExplore.cpp` | `PinkFilterExplore` |
| `dsp/Filters/OnePoleLowpass.h` | `Filters/PoleMixing/PoleMixingExplore.cpp`, `Analysis/AnalysisExplore.cpp` | `PoleMixingExplore`, `AnalysisExplore` |
| `dsp/Analysis/GoertzelBand.h`, `ToneFit.h`, `ZeroCrossingFrequency.h` | `Analysis/AnalysisExplore.cpp` | `AnalysisExplore` |
| `dsp/Generators/OrnsteinUhlenbeck.h` | `OrnsteinUhlenbeck/OrnsteinUhlenbeckExplore.cpp` | `OrnsteinUhlenbeckExplore` |
| `dsp/Numbers/PanLaw.h` | `ShipAhoy/ShipAhoyExplore.cpp` | `ShipAhoyExplore` |
| `dsp/Filters/PoleMixingFilter.h` | `Filters/PoleMixing/PoleMixingExplore.cpp`, `ShipAhoy/ShipAhoyExplore.cpp`, `Chronochroma/ChronochromaExplore.cpp` | `PoleMixingExplore`, `ShipAhoyExplore`, `ChronochromaExplore` |
| `dsp/Numbers/Random.h` | `OrnsteinUhlenbeck/OrnsteinUhlenbeckExplore.cpp`, `ShipAhoy/ShipAhoyExplore.cpp`, `Analysis/AnalysisExplore.cpp`, `Chronochroma/ChronochromaExplore.cpp` | `OrnsteinUhlenbeckExplore`, `ShipAhoyExplore`, `AnalysisExplore`, `ChronochromaExplore` |
| `plugins/shipahoy/ShipAhoyEngine.h`, `tests/unit/ShipAhoyClockedEngine.h` (the engine, and the reference hopper with the hop clock that the plugin had in its knob mode before the scripts took over; its algorithms live on in the factory scripts) | `OrnsteinUhlenbeckExplore.cpp`, `PoleMixingExplore.cpp`, `ShipAhoyExplore.cpp` | `OrnsteinUhlenbeckExplore`, `PoleMixingExplore`, `ShipAhoyExplore` |
| `dsp/Reverbs/FdnTank.h` | `Eigenghost/EigenghostExplore.cpp` | `EigenghostExplore` |
| `plugins/siggen/SigGenPedal.h` (as the plugin on the Dwarf, not included) | `Recorder/recorder.py` | none (Python, needs the hardware) |
| `plugins/eigenghost/EigenghostPedal.h` (on `plugins/ghostparts/GhostReverb.h`), `dsp/BlockProcessors/BlockProcVibrato.h`, `dsp/Analysis/ZeroCrossingFrequency.h` | `Eigenghost/EigenghostExplore.cpp` | `EigenghostExplore` |
| `plugins/jaystwin/JaysTwinPedal.h` with `dsp/NonLinear/TriodeStage.h`, `PushPullPowerStage.h` (with `KorenTube.h`, `GridCoupling.h`, `TabulatedCurve.h`), `dsp/Reverbs/SpringReverb.h` (with `dsp/Filters/SpectralDelayFilter.h`, `SpectralDelayBank.h`, `Biquad.h`), `dsp/Diffuser/SchroederAllpass.h` (the input diffuser), `dsp/Generators/TankKick.h` (the kick, with `dsp/Numbers/Random.h`), `dsp/Filters/HalfbandFir.h` (reverb quality Econ), `dsp/Filters/FenderToneStack.h`, `VolumeBright.h`, `OnePoleHighpass.h`, `BiquadCascade.h`, `TwinCabinet.h` (with `Biquad.h`), `dsp/NonLinear/AtanDrive.h` (the previous pedal, for comparison) | `JaysTwin/JaysTwinExplore.cpp` | `JaysTwinExplore` |
| `plugins/jaystwinpreamp/JaysTwinPreampPedal.h`, `plugins/jaysspringtank/JaysSpringTankPedal.h`, `plugins/jaystwincab/JaysTwinCabPedal.h` (on `plugins/twinparts/`), `plugins/jaystwin/JaysTwinPedal.h` (the chain check), `dsp/Filters/TwinCabinet.h` (the sides), `BiquadCascade.h`, `RampedBiquad.h`, `dsp/Numbers/Random.h`, `tests/unit/Plugins/TwinTestSignals.h` | `JaysTwin/TwinSplitExplore.cpp` | `TwinSplitExplore` |
| `dsp/Filters/FenderToneStack.h` (with `RampedBiquad.h`, `Biquad.h`, `BilinearTransform.h`), `BassmanCabinet.h`, `BiquadCascade.h`, `dsp/NonLinear/AtanDrive.h` | `JaysBman/JaysBmanExplore.cpp` | `JaysBmanExplore` |
| `dsp/Dynamics/Compressor.h`, `dsp/Analysis/EnvelopeFollower.h` (with `dsp/Filters/Biquad.h`) | `Compressor/CompressorExplore.cpp` | `CompressorExplore` |
| `dsp/Dynamics/Compressor.h`, `plugins/jayscomp/JaysCompPedal.h` (with `dsp/Filters/Biquad.h`, `dsp/Parameters/ParameterSmoothing.h`) | `JaysComp/JaysCompExplore.cpp` | `JaysCompExplore` |
| `dsp/Dynamics/NoiseGate.h`, `plugins/jaysgate/JaysGatePedal.h`, `dsp/Numbers/Random.h` | `JaysGate/JaysGateExplore.cpp` | `JaysGateExplore` |
| `plugins/jayshorsekick/JaysHorsekickPedal.h` (with `dsp/Sequencing/Meter.h`, `BarClock.h`, `dsp/Sampler/WavFile.h`, `RoundRobinVoices.h`, `dsp/Numbers/Interpolation.h`) | `JaysHorsekick/JaysHorsekickExplore.cpp` | `JaysHorsekickExplore` |
| `dsp/Numbers/ThreePointCurve.h`, `plugins/jaysvca/JaysVcaPedal.h`, `plugins/jayscomp/JaysCompPedal.h` | `JaysVca/JaysVcaExplore.cpp` | `JaysVcaExplore` |
| `dsp/Numbers/Taper.h`, `dsp/Filters/PoleMixingBandpassFilter.h` (with `PoleMixingFilter.h`, `PoleMixingCorrections.h`), `dsp/Numbers/Random.h`, `plugins/jayswah/JaysWahPedal.h`, `plugins/jayscomp/JaysCompPedal.h` | `JaysWah/JaysWahExplore.cpp` | `JaysWahExplore` |
| `dsp/Graph/` (`GraphCompiler.h`, `Nodes/StandardNodes.h`, with `dsp/Generators/SynthLfo.h`, `dsp/Analysis/EnvelopeFollower.h`, `dsp/Numbers/Random.h`) | `Lab/LabExplore.cpp` | `LabExplore` |
| `dsp/Analysis/SilenceGate.h`, `plugins/jaysbman/JaysBmanPedal.h`, `plugins/eigenghost/EigenghostPedal.h` (on `plugins/ghostparts/GhostReverb.h`), `dsp/Numbers/Random.h` | `SilenceGate/SilenceGateExplore.cpp` | `SilenceGateExplore` |
| `dsp/Synthesizer/StealFade.h`, `MorphexsynthVoice.h` | `VoiceSteal/VoiceStealExplore.cpp` | `VoiceStealExplore` |
| `dsp/Wavetables/WaveTableBank.h`, `WaveTableOscillator.h` | `Wavetables/WavetablesExplore.cpp` | `WavetablesExplore` |
| `dsp/Delays/MultiTapDelay.h` (also `clear()`), `dsp/Numbers/NoteValue.h`, `dsp/Filters/TunedComb.h`, `dsp/Wavetables/BankCarrierSource.h` and `WaveTableBank.h` (also in the Dissanova and Wavetables rows), `plugins/chronochroma/ChronochromaPedal.h` (also `midi()`) | `Chronochroma/ChronochromaExplore.cpp` | `ChronochromaExplore` |
| `dsp/Spectral/PhaseVocoderPitchShifter.h`, `dsp/Analysis/ToneFit.h`, `tests/unit/TestHelpers.h` | `PhaseVocoder/PhaseVocoderExplore.cpp` | `PhaseVocoderExplore` |
| `dsp/Analysis/PeakNoteReader.h`, `dsp/Spectral/PhaseVocoderPitchShifter.h`, `dsp/Numbers/Random.h`, `tests/unit/TestHelpers.h` | `PeakPitch/PeakPitchExplore.cpp` | `PeakPitchExplore` |
| `dsp/Modulation/DimensionChorus.h` (with `dsp/Filters/OnePoleHighpass.h`, `dsp/Numbers/Interpolation.h`), `dsp/Numbers/Random.h` | `DimensionChorus/DimensionChorusExplore.cpp` | `DimensionChorusExplore` |
| `dsp/Filters/LinkwitzRileySplit.h` (with `dsp/Filters/Biquad.h`) | `LinkwitzRiley/LinkwitzRileyExplore.cpp` | `LinkwitzRileyExplore` |
| `dsp/Delays/HoldLoop.h` (with `MultiTapDelay.h`, `dsp/Parameters/ParameterSmoothing.h`), `dsp/Filters/TapeRepeat.h` (with `OnePoleLowpass.h`, `OnePoleHighpass.h`, `dsp/NonLinear/AtanDrive.h`), `dsp/Diffuser/SchroederDiffuser.h`, `dsp/Numbers/NoteValue.h`, `PanLaw.h`, `Random.h`, `plugins/jayscopycat/JaysCopycatPedal.h`, `tests/unit/TestHelpers.h` | `JaysCopycat/JaysCopycatExplore.cpp` | `JaysCopycatExplore` |
| `dsp/Modulation/RotorMotor.h`, `RotaryHorn.h`, `RotaryDrum.h`, `RotaryMics.h` (with `dsp/Numbers/FastTrig.h`, `Interpolation.h`, `dsp/Parameters/ParameterSmoothing.h`), `dsp/Filters/LinkwitzRileySplit.h` | `Rotary/RotaryExplore.cpp` | `RotaryExplore` |
| `plugins/strangersghost/StrangersGhostPedal.h` (on `plugins/ghostparts/GhostReverb.h`), `tests/unit/TestHelpers.h` | `StrangersGhost/StrangersGhostExplore.cpp` | `StrangersGhostExplore` |
| `tests/unit/TestHelpers.h` | `Filters/PoleMixing/PoleMixingExplore.cpp`, `Eigenghost/EigenghostExplore.cpp`, `Wavetables/WavetablesExplore.cpp`, `Chronochroma/ChronochromaExplore.cpp` | `PoleMixingExplore`, `EigenghostExplore`, `WavetablesExplore`, `ChronochromaExplore` |
| `plugins/jaysorgan/JaysOrganEngine.h` (with `dsp/Generators/TonewheelBank.h`, `KeyClick.h`, `PercussionDecay.h`, `dsp/SynthHandling/SustainPedalHandler.h`), `dsp/Analysis/ToneFit.h` | `JaysOrgan/JaysOrganExplore.cpp` | `JaysOrganExplore` |
| `dsp/Delays/ParticleDelay.h` (with `dsp/Numbers/Interpolation.h` and `dsp/Numbers/Approximation.h`), `dsp/Numbers/Random.h`, `tests/unit/TestHelpers.h` | `Particklelay/ParticklelayExplore.cpp`, `Particklelay/ParticklelayBench.cpp` (cost table only) | `ParticklelayExplore`, `ParticklelayBench` |

`dsp/Analysis/SignalStats.h` has no chart (its results are exact sums, covered by
`tests/unit/Analysis/SignalAnalysis_test.cpp`). `dsp/Parameters/ParameterSmoothing.h` has no chart of its own yet; it is exercised through
`ShipAhoyEngine.h` (smoothed controls) and its unit tests. `dsp/Generators/CutoffTrajectory.h` (the glide) is included by
`ShipAhoyEngine.h`, so the `ShipAhoy/` glide chart (`sa_glide.png`) covers it; its exact endpoints are in
`tests/unit/Generators/CutoffTrajectory_test.cpp`. `dsp/Generators/TonewheelBank.h`, `KeyClick.h` and `PercussionDecay.h` have no
chart here yet: AbacDsp `documentation/Generators/` has them, and the ports give the same output bit for bit. The folder of the
Jays Organ plugin will include them.
| `plugins/jaysdrive/JaysDrivePedal.h` (with `JaysDriveCircuit.h`, `dsp/Circuit/LinearNetwork.h`, `DiodePort.h`, `DiodeClosedForm.h`, `dsp/Numbers/FastExp.h`, `WrightOmega.h`, `dsp/Filters/HalfbandFir.h`, `dsp/Parameters/ParameterSmoothing.h`) | `JaysDrive/JaysDriveExplore.cpp`, `JaysDrive/JaysDriveBench.cpp` (also `dsp/Numbers/Random.h`), `JaysDrive/JaysDriveQuality.cpp` | `JaysDriveExplore`, `JaysDriveBench`, `JaysDriveQuality` |
