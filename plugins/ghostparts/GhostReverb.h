#pragma once

#include <algorithm>
#include <array>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <memory>
#include <type_traits>

#include "dsp/BlockProcessors/BlockProcOnePole.h"
#include "dsp/BlockProcessors/BlockProcPitch.h"
#include "dsp/BlockProcessors/BlockProcVibrato.h"
#include "dsp/Delays/ParallelPlainDelay.h"
#include "dsp/Diffuser/SchroederDiffuser.h"
#include "dsp/Numbers/Random.h"
#include "dsp/Parameters/ParameterSmoothing.h"
#include "dsp/Reverbs/FdnTank.h"

namespace jp
{

/**
 * @brief The reverb of Eigenghost and Strangers Ghost: a six-stage Schroeder allpass diffuser feeding a 16-line FDN;
 * mono or stereo in, stereo out. PitchLines selects the plugin: two pitch-shifting tank lines (Eigenghost), or plain
 * lines and an aux input that feeds only the reverb (Strangers Ghost).
 *
 * Inputs: left and right. Input mono (default): the left one is both dry sides and the reverb's feed, the right one is
 * not heard. Input stereo: each dry side is its own input, and the reverb, which stays mono, is fed (left + right) / 2,
 * left or right (setFeed). Opposite phase cancels in the sum, so a source that is wide by inversion (a chorus with
 * cross-feed) is better fed from one side. The same signal on both inputs gives the mono output exactly.
 *
 * Aux (without PitchLines; third input, mono): never in the dry signal and independent of Input and Reverb feed. It is
 * scaled by the aux level and added to the feed path before the pre-delay, between pre-delay and diffuser, or between
 * diffuser and tank. Three smoothed gains (20 ms) select the point, so a change crossfades; what already sits in the
 * pre-delay or the diffuser rings out. At level 0 dB the aux enters as loud as the feed. The point after the diffuser
 * lacks its smearing, so that signal starts as single sharp echoes; it starts earlier only where the allpasses pass
 * little directly (at diffusion 0, by their summed length).
 *
 * Reverb In off closes the reverb's input, the feed and the aux alike: nothing new enters the pre-delay, the diffuser
 * or the tank, what is in them rings out and the dry signal stays. It ramps like the other gains (20 ms).
 *
 * Signal path: feed -> pre-delay (whole samples, 0 to 200 ms) -> diffuser (six allpasses
 * between the diffuser size and 3 times it, spread along a bulge of 0.4, gain up to 0.75) ->
 * x 1 / sqrt(16) into every line of the tank -> left and right taps of all lines -> mid/side
 * width -> wet gain, plus the dry signal of each side. The 1 / sqrt(16) makes
 * the first pass through the 16 lines carry the input's energy; the reverberant part adds
 * with the decay (wet level for noise +0.7, +4.8, +7.8 dB at 0.5, 3, 10 s, default size).
 * An allpass at gain 0 is a pure delay, so at diffusion 0 the diffuser adds the summed stage
 * lengths to the pre-delay (42 ms at the default 1.3 m).
 *
 * Tank lines (index 0 is the shortest): 0 and 1 carry the damping lowpass, 2 and 3 the low
 * cut highpass, 4 and 5 a vibrato (0.5 Hz, 90 degrees apart, peak deviation = mod depth in
 * cents, allpass-interpolated, its nominal delay subtracted from the line so the loop stays
 * exact), 6 and 7 with PitchLines the pitch shifters (pitch 1 and pitch 2, shifted share = pitch amount).
 * Processing on a few lines is enough: the Hadamard feedback spreads every line into all others within a few passes.
 * Line lengths: size (metres, the shortest line) to size x spread, along the bulge curve, at most 0.5 s; size and
 * pre-delay changes crossfade in 50 ms (a pre-delay change during a fade waits for its end, the newest wins).
 *
 * The diffuser and the tank run in blocks of 16 samples behind a FIFO, so the wet signal is
 * 16 samples late and the dry signal is not; the block grid is the pedal's own sample count,
 * so the output does not depend on how the host splits the audio. Smoothing: dry, wet,
 * width, input, feed and aux per sample (20 ms); decay (in log time), pitch amount, diffusion, damping and low cut
 * (in log frequency) per block (20 ms); the mod depth per block over c_modDepthSmoothingMs
 * (500 ms: a fast change would sweep the read position and bend the pitch); size, spread,
 * bulge, pre-delay and the diffuser size through crossfades; pitch and reverse at once.
 *
 * Dry, wet and aux at c_muteDb mute exactly. The constructor and setSampleRate() (when the rate
 * changes) allocate; process() and the setters are real-time safe. Setters take the plugin
 * port values (seconds, dB, metres, semitones, percent, ms, Hz, cents; input 0 mono, 1 stereo; feed 0 both, 1 left, 2
 * right).
 */
template <bool PitchLines>
class GhostReverb
{
  public:
    static constexpr size_t c_order{16};
    static constexpr size_t c_blockSize{16};
    static constexpr size_t c_diffuserStages{6};
    /// Longest diffuser stage at 48 kHz (50 ms); the allpass buffers scale with the rate.
    static constexpr size_t c_diffuserMax48kHz{2400};
    static constexpr float c_maxLineSeconds{0.5f};
    static constexpr std::array<size_t, 2> c_dampedLines{0, 1};
    static constexpr std::array<size_t, 2> c_lowCutLines{2, 3};
    static constexpr std::array<size_t, 2> c_modulatedLines{4, 5};
    static constexpr std::array<size_t, 2> c_pitchLines{6, 7};
    static constexpr float c_maxDiffusionGain{0.75f};
    /// Longest diffuser stage as a multiple of the shortest, and the bulge between them.
    static constexpr float c_diffuserSpread{3.0f};
    static constexpr float c_diffuserBulge{0.4f};
    static constexpr float c_maxPredelayMs{200.0f};
    static constexpr float c_modulationHz{0.5f};
    static constexpr float c_maxModDepthCents{20.0f};
    static constexpr float c_modDepthSmoothingMs{500.0f};
    /// Pre-delay crossfade, as the tank's size fade.
    static constexpr float c_predelayFadeSeconds{0.05f};
    static constexpr float c_muteDb{-60.0f};
    static constexpr float c_smoothingMs{20.0f};
    static constexpr float c_inputScale{0.25f};

    /// Values of the feed port.
    static constexpr int c_feedBoth{0};
    static constexpr int c_feedLeft{1};
    static constexpr int c_feedRight{2};

    /// Port defaults (eigenghost.json).
    static constexpr float c_defaultInput{0.0f};
    static constexpr float c_defaultFeed{0.0f};
    static constexpr float c_defaultDecay{3.0f};
    static constexpr float c_defaultDry{0.0f};
    static constexpr float c_defaultWet{-30.0f};
    static constexpr float c_defaultSize{12.0f};
    static constexpr float c_defaultPitch1{12.0f};
    static constexpr float c_defaultPitch2{-12.0f};
    static constexpr float c_defaultShimmer{50.0f};
    static constexpr float c_defaultReverse{0.0f};
    static constexpr float c_defaultDiffusion{60.0f};
    static constexpr float c_defaultDiffuserSize{1.3f};
    static constexpr float c_defaultSpread{3.0f};
    static constexpr float c_defaultBulge{0.6f};
    static constexpr float c_defaultPredelay{20.0f};
    static constexpr float c_defaultModDepth{4.0f};
    static constexpr float c_defaultDamping{3000.0f};
    static constexpr float c_defaultLowCut{20.0f};
    static constexpr float c_defaultWidth{100.0f};
    static constexpr float c_defaultAuxLevel{0.0f};
    static constexpr float c_defaultAuxInto{0.0f};
    static constexpr float c_defaultReverbIn{1.0f};

    /// Values of the aux-into port.
    static constexpr int c_auxPredelay{0};
    static constexpr int c_auxDiffuser{1};
    static constexpr int c_auxTank{2};

    using Tank = FdnTank<c_order, c_blockSize>;

    explicit GhostReverb(const uint64_t seed = Random::c_defaultSeed)
        : m_seed(seed)
    {
        for (auto* smoother : {&m_dry, &m_wet, &m_width, &m_stereo, &m_feedLeft, &m_feedRight})
        {
            smoother->setTimeMs(c_smoothingMs);
        }
        for (auto* smoother : {&m_decayLog, &m_shimmer, &m_diffusion, &m_dampingLog, &m_lowCutLog})
        {
            smoother->setTimeMs(c_smoothingMs);
        }
        m_modDepth.setTimeMs(c_modDepthSmoothingMs);
        m_auxGain.setTimeMs(c_smoothingMs);
        m_reverbIn.setTimeMs(c_smoothingMs);
        for (auto& smoother : m_auxTo)
        {
            smoother.setTimeMs(c_smoothingMs);
        }
        setAuxGain(c_defaultAuxLevel);
        setAuxPoint(c_defaultAuxInto);
        setDecay(c_defaultDecay);
        setDry(c_defaultDry);
        setWet(c_defaultWet);
        setSize(c_defaultSize);
        if constexpr (PitchLines)
        {
            setPitch(0, c_defaultPitch1);
            setPitch(1, c_defaultPitch2);
            setShimmerShare(c_defaultShimmer);
            setReverseLines(c_defaultReverse);
        }
        setDiffusion(c_defaultDiffusion);
        setDiffuserSize(c_defaultDiffuserSize);
        setPredelay(c_defaultPredelay);
        setModDepth(c_defaultModDepth);
        setSpread(c_defaultSpread);
        setBulge(c_defaultBulge);
        setDamping(c_defaultDamping);
        setLowCut(c_defaultLowCut);
        setWidth(c_defaultWidth);
        setInput(c_defaultInput);
        setFeed(c_defaultFeed);
        setReverbIn(c_defaultReverbIn);
        setSampleRate(48000.0f);
    }

    GhostReverb(const GhostReverb&) = delete;
    GhostReverb& operator=(const GhostReverb&) = delete;

    /// Builds the diffuser and the tank for the rate (allocates when the rate changes), then
    /// applies every setting and clears the state.
    void setSampleRate(const float sampleRate)
    {
        if (!m_engine || sampleRate != m_sampleRate)
        {
            m_sampleRate = sampleRate;
            m_engine = std::make_unique<Engine>(sampleRate, m_seed);
        }
        for (auto* smoother : {&m_dry, &m_wet, &m_width, &m_stereo, &m_feedLeft, &m_feedRight})
        {
            smoother->setSampleRate(sampleRate);
        }
        m_auxGain.setSampleRate(sampleRate);
        m_reverbIn.setSampleRate(sampleRate);
        for (auto& smoother : m_auxTo)
        {
            smoother.setSampleRate(sampleRate);
        }
        for (auto* smoother : {&m_decayLog, &m_shimmer, &m_diffusion, &m_dampingLog, &m_lowCutLog, &m_modDepth})
        {
            smoother->setSampleRate(sampleRate / static_cast<float>(c_blockSize));
        }
        m_engine->tank.setMinSize(m_size);
        m_engine->tank.setMaxSize(m_size * m_spread);
        m_engine->tank.setSpreadBulge(m_bulge);
        if constexpr (PitchLines)
        {
            for (size_t i = 0; i < 2; ++i)
            {
                m_engine->pitch.shifters[i].setPitch(m_pitch[i]);
                m_engine->pitch.shifters[i].setReverse(m_reverse);
            }
        }
        const auto fade = static_cast<size_t>(c_predelayFadeSeconds * sampleRate);
        m_predelayFadeSamples = std::max((fade + c_blockSize - 1) / c_blockSize, size_t{1}) * c_blockSize;
        m_diffuserSizePending = true;
        m_predelayPending = true;
        reset();
    }

    /// T60 in seconds.
    void setDecay(const float seconds) noexcept
    {
        m_decayLog.setTarget(std::log2(std::max(seconds, 0.01f)));
    }

    void setDry(const float db) noexcept
    {
        m_dry.setTarget(dbToGainMuted(db));
    }

    void setWet(const float db) noexcept
    {
        m_wet.setTarget(dbToGainMuted(db));
    }

    /// Shortest line in metres.
    void setSize(const float meters) noexcept
    {
        m_size = std::max(meters, 0.01f);
        if (m_engine)
        {
            m_engine->tank.setMinSize(m_size);
            m_engine->tank.setMaxSize(m_size * m_spread);
        }
    }

    /// Allpass gain in percent of c_maxDiffusionGain.
    void setDiffusion(const float percent) noexcept
    {
        m_diffusion.setTarget(std::clamp(percent, 0.0f, 100.0f) / 100.0f * c_maxDiffusionGain);
    }

    /// Shortest diffuser stage in metres (333.3 m/s, as the tank); the longest is
    /// c_diffuserSpread times longer.
    void setDiffuserSize(const float meters) noexcept
    {
        m_diffuserSizeM = std::max(meters, 0.0f);
        m_diffuserSizePending = true;
    }

    /// Pre-delay before the diffuser in ms (0 to c_maxPredelayMs).
    void setPredelay(const float ms) noexcept
    {
        m_predelayMs = std::clamp(ms, 0.0f, c_maxPredelayMs);
        m_predelayPending = true;
    }

    /// Peak pitch deviation of the modulated lines in cents (0 to c_maxModDepthCents).
    void setModDepth(const float cents) noexcept
    {
        m_modDepth.setTarget(std::clamp(cents, 0.0f, c_maxModDepthCents));
    }

    /// Longest line as a multiple of the size.
    void setSpread(const float factor) noexcept
    {
        m_spread = std::max(factor, 1.0f);
        setSize(m_size);
    }

    void setBulge(const float value) noexcept
    {
        m_bulge = std::clamp(value, -1.0f, 1.0f);
        if (m_engine)
        {
            m_engine->tank.setSpreadBulge(m_bulge);
        }
    }

    /// Cutoff of the lowpass in the damped lines, Hz.
    void setDamping(const float hz) noexcept
    {
        m_dampingLog.setTarget(std::log2(std::max(hz, 1.0f)));
    }

    /// Cutoff of the highpass in the low-cut lines, Hz.
    void setLowCut(const float hz) noexcept
    {
        m_lowCutLog.setTarget(std::log2(std::max(hz, 1.0f)));
    }

    /// Stereo width of the wet signal in percent (100: as the tank's taps, 0: mono).
    void setWidth(const float percent) noexcept
    {
        m_width.setTarget(std::max(percent, 0.0f) / 100.0f);
    }

    /// Above one half: stereo, each input on its own dry side; else the left input only.
    void setInput(const float value) noexcept
    {
        m_stereo.setTarget(value > 0.5f ? 1.0f : 0.0f);
    }

    /// What feeds the reverb in stereo: c_feedBoth, c_feedLeft or c_feedRight (rounded).
    void setFeed(const float value) noexcept
    {
        const auto feed = static_cast<int>(std::lround(value));
        m_feedLeft.setTarget(feed == c_feedRight ? 0.0f : feed == c_feedLeft ? 1.0f : 0.5f);
        m_feedRight.setTarget(feed == c_feedLeft ? 0.0f : feed == c_feedRight ? 1.0f : 0.5f);
    }

    /// Above one half: the feed and the aux enter the reverb; else nothing new does.
    void setReverbIn(const float value) noexcept
    {
        m_reverbIn.setTarget(value > 0.5f ? 1.0f : 0.0f);
    }

    /// Clears all signal state, snaps the smoothed settings to their targets and applies
    /// pending size changes at once.
    void reset() noexcept
    {
        for (auto* smoother : {&m_dry, &m_wet, &m_width, &m_stereo, &m_feedLeft, &m_feedRight})
        {
            smoother->snapTo(smoother->getTarget());
        }
        for (auto* smoother : {&m_decayLog, &m_shimmer, &m_diffusion, &m_dampingLog, &m_lowCutLog, &m_modDepth})
        {
            smoother->snapTo(smoother->getTarget());
        }
        m_auxGain.snapTo(m_auxGain.getTarget());
        m_reverbIn.snapTo(m_reverbIn.getTarget());
        for (auto& smoother : m_auxTo)
        {
            smoother.snapTo(smoother.getTarget());
        }
        applyControlRate(true);
        applyDiffuserSize();
        m_engine->diffuser.snapSizes();
        m_engine->diffuser.clear();
        m_engine->predelay.clear();
        m_engine->predelay.setSize(0, predelaySamples());
        m_predelayPending = false;
        m_engine->tank.reset();
        m_input.fill(0.0f);
        m_auxToDiffuser.fill(0.0f);
        m_auxToTank.fill(0.0f);
        m_wetLeft.fill(0.0f);
        m_wetRight.fill(0.0f);
        m_position = 0;
    }

    void process(const float* const* in, float* const* out, const size_t numSamples) noexcept
    {
        for (size_t i = 0; i < numSamples; ++i)
        {
            // in mono the right side is the left input; both are read before the outputs are written (in place)
            const float left = in[0][i];
            const float stereo = m_stereo.next();
            const float right = stereo * in[1][i] + (1.0f - stereo) * left;
            const float wetLeft = m_wetLeft[m_position];
            const float wetRight = m_wetRight[m_position];
            const float open = m_reverbIn.next();
            m_input[m_position] = open * (m_feedLeft.next() * left + m_feedRight.next() * right);
            if constexpr (!PitchLines)
            {
                const float aux = open * in[2][i] * m_auxGain.next();
                m_input[m_position] += aux * m_auxTo[c_auxPredelay].next();
                m_auxToDiffuser[m_position] = aux * m_auxTo[c_auxDiffuser].next();
                m_auxToTank[m_position] = aux * m_auxTo[c_auxTank].next();
            }
            if (++m_position == c_blockSize)
            {
                processBlock();
                m_position = 0;
            }
            const float mid = 0.5f * (wetLeft + wetRight);
            const float side = 0.5f * (wetLeft - wetRight) * m_width.next();
            const float dry = m_dry.next();
            const float wet = m_wet.next();
            out[0][i] = dry * left + wet * (mid + side);
            out[1][i] = dry * right + wet * (mid - side);
        }
    }

    /// Wet delay against the dry signal, samples.
    [[nodiscard]] static constexpr size_t getLatency() noexcept
    {
        return c_blockSize;
    }

    [[nodiscard]] const Tank& getTank() const noexcept
    {
        return m_engine->tank;
    }

    [[nodiscard]] size_t getDiffuserStageSize(const size_t index) const noexcept
    {
        return m_engine->diffuser.getStageSize(index);
    }

    /// Pre-delay in samples the delay line is set to (after a running fade).
    [[nodiscard]] size_t getPredelaySamples() const noexcept
    {
        return m_engine->predelay.getSize(0);
    }

    /// Swing of a modulated line's vibrato in samples.
    [[nodiscard]] float getModulationSwing(const size_t index) const noexcept
    {
        return m_engine->vibrato[index].getSwing();
    }

    /// Seconds after which a silent input and output leave nothing the output would show later
    /// (dsp/Analysis/SilenceGate.h): what sits in the pre-delay, the diffuser stages (at their longest) and the longest
    /// tank line, plus c_silenceMarginSeconds for the block FIFO, the size and pre-delay crossfades and the pitch
    /// shifters. The aux enters the same path, at one of these places or later. The decay is not in it: while the
    /// reverb sounds the output keeps the gate open.
    [[nodiscard]] float silenceTail() const noexcept
    {
        const float diffuser =
            static_cast<float>(c_diffuserStages) * m_diffuserSizeM * c_diffuserSpread / Tank::c_speedOfSound;
        const float longestLine = std::min(m_size * m_spread / Tank::c_speedOfSound, c_maxLineSeconds);
        return m_predelayMs * 0.001f + diffuser + longestLine + c_silenceMarginSeconds;
    }

  protected:
    ~GhostReverb() = default;

    void setPitch(const size_t index, const float semitones) noexcept
    {
        m_pitch[index] = semitones;
        if (m_engine)
        {
            m_engine->pitch.shifters[index].setPitch(semitones);
        }
    }

    /// Share of the shifted signal in the two pitch lines, percent.
    void setShimmerShare(const float percent) noexcept
    {
        m_shimmer.setTarget(std::clamp(percent, 0.0f, 100.0f) / 100.0f);
    }

    void setReverseLines(const float toggle) noexcept
    {
        m_reverse = toggle >= 0.5f;
        if (m_engine)
        {
            for (auto& pitch : m_engine->pitch.shifters)
            {
                pitch.setReverse(m_reverse);
            }
        }
    }

    /// Aux level in dB, muted at c_muteDb.
    void setAuxGain(const float db) noexcept
    {
        m_auxGain.setTarget(dbToGainMuted(db));
    }

    /// c_auxPredelay, c_auxDiffuser or c_auxTank (rounded).
    void setAuxPoint(const float value) noexcept
    {
        const int point = std::clamp(static_cast<int>(std::lround(value)), c_auxPredelay, c_auxTank);
        for (int i = 0; i < static_cast<int>(m_auxTo.size()); ++i)
        {
            m_auxTo[static_cast<size_t>(i)].setTarget(i == point ? 1.0f : 0.0f);
        }
    }

  private:
    static constexpr float c_silenceMarginSeconds{0.1f};

    struct PitchShifters
    {
        PitchShifters(const float sampleRate, const uint64_t seed)
            : shifters{{BlockPitch<c_blockSize>(sampleRate, seed + 1), BlockPitch<c_blockSize>(sampleRate, seed + 2)}}
        {
        }

        std::array<BlockPitch<c_blockSize>, 2> shifters;
    };

    struct NoPitchShifters
    {
        NoPitchShifters(float, uint64_t) {}
    };

    struct Engine
    {
        Engine(const float sampleRate, const uint64_t seed)
            : tank(sampleRate, c_maxLineSeconds, seed)
            , predelay(static_cast<size_t>(std::ceil(c_maxPredelayMs * 0.001f * sampleRate)) + c_blockSize)
            , diffuser(sampleRate)
            , pitch(sampleRate, seed)
            , damping{{BlockLowpass<c_blockSize>(sampleRate), BlockLowpass<c_blockSize>(sampleRate)}}
            , lowCut{{BlockHighpass<c_blockSize>(sampleRate), BlockHighpass<c_blockSize>(sampleRate)}}
            , vibrato{{BlockVibrato<c_blockSize>(sampleRate, maxSwingSeconds()),
                       BlockVibrato<c_blockSize>(sampleRate, maxSwingSeconds())}}
        {
            diffuser.setBulge(c_diffuserBulge);
            for (size_t i = 0; i < 2; ++i)
            {
                tank.setDelayCallback(c_dampedLines[i], &damping[i]);
                tank.setDelayCallback(c_lowCutLines[i], &lowCut[i]);
                vibrato[i].setRate(c_modulationHz);
                vibrato[i].setPhase(0.25f * static_cast<float>(i));
                tank.setDelayCallback(c_modulatedLines[i], &vibrato[i], vibrato[i].getLatency());
                if constexpr (PitchLines)
                {
                    tank.setDelayCallback(c_pitchLines[i], &pitch.shifters[i]);
                }
            }
        }

        /// Swing that c_maxModDepthCents needs at c_modulationHz, seconds.
        [[nodiscard]] static float maxSwingSeconds() noexcept
        {
            return BlockVibrato<c_blockSize>::swingSamplesFor(c_maxModDepthCents, c_modulationHz, 1.0f);
        }

        Engine(const Engine&) = delete;
        Engine& operator=(const Engine&) = delete;

        Tank tank;
        ParallelPlainDelay<c_blockSize, 1> predelay;
        SchroederDiffuser<c_diffuserMax48kHz, c_diffuserStages, c_blockSize> diffuser;
        std::conditional_t<PitchLines, PitchShifters, NoPitchShifters> pitch;
        std::array<BlockLowpass<c_blockSize>, 2> damping;
        std::array<BlockHighpass<c_blockSize>, 2> lowCut;
        std::array<BlockVibrato<c_blockSize>, 2> vibrato;
    };

    [[nodiscard]] static float dbToGainMuted(const float db) noexcept
    {
        return db <= c_muteDb ? 0.0f : std::pow(10.0f, db / 20.0f);
    }

    // per-block parameters: step the smoothers once per block and apply what moved
    void applyControlRate(const bool force) noexcept
    {
        Engine& engine = *m_engine;
        if (force || !m_decayLog.isSettled())
        {
            engine.tank.setDecay(1000.0f * std::exp2(m_decayLog.next()));
        }
        if constexpr (PitchLines)
        {
            if (force || !m_shimmer.isSettled())
            {
                const float share = m_shimmer.next();
                for (auto& pitch : engine.pitch.shifters)
                {
                    pitch.setPitchMix(share);
                }
            }
        }
        if (force || !m_diffusion.isSettled())
        {
            engine.diffuser.setFeedback(m_diffusion.next());
        }
        if (force || !m_dampingLog.isSettled())
        {
            const float hz = std::exp2(m_dampingLog.next());
            for (auto& filter : engine.damping)
            {
                filter.setCutoff(hz);
            }
        }
        if (force || !m_lowCutLog.isSettled())
        {
            const float hz = std::exp2(m_lowCutLog.next());
            for (auto& filter : engine.lowCut)
            {
                filter.setCutoff(hz);
            }
        }
        if (force || !m_modDepth.isSettled())
        {
            const float cents = m_modDepth.next();
            for (auto& vibrato : engine.vibrato)
            {
                vibrato.setDepthCents(cents);
            }
        }
    }

    [[nodiscard]] size_t predelaySamples() const noexcept
    {
        return static_cast<size_t>(std::lround(m_predelayMs * 0.001f * m_sampleRate));
    }

    // a new pre-delay crossfades once the running fade (if any) has ended; the newest wins
    void applyPredelay() noexcept
    {
        if (!m_predelayPending || m_engine->predelay.isFading())
        {
            return;
        }
        m_predelayPending = false;
        static_cast<void>(m_engine->predelay.startFade({predelaySamples()}, m_predelayFadeSamples));
    }

    void applyDiffuserSize() noexcept
    {
        if (!m_diffuserSizePending)
        {
            return;
        }
        m_diffuserSizePending = false;
        const float bottom = m_diffuserSizeM / Tank::c_speedOfSound * m_sampleRate;
        const auto bottomSamples = static_cast<size_t>(std::max(bottom, 1.0f));
        const auto topSamples = static_cast<size_t>(std::max(bottom * c_diffuserSpread, 1.0f));
        m_engine->diffuser.setSizes(bottomSamples, topSamples);
    }

    void processBlock() noexcept
    {
        applyControlRate(false);
        applyDiffuserSize();
        applyPredelay();
        Engine& engine = *m_engine;
        m_predelayIn[0] = m_input;
        engine.predelay.processBlock(m_predelayIn, m_predelayOut);
        if constexpr (!PitchLines)
        {
            for (size_t i = 0; i < c_blockSize; ++i)
            {
                m_predelayOut[0][i] += m_auxToDiffuser[i];
            }
        }
        engine.diffuser.processBlock(m_predelayOut[0].data(), m_diffused.data());
        if constexpr (!PitchLines)
        {
            for (size_t i = 0; i < c_blockSize; ++i)
            {
                m_diffused[i] += m_auxToTank[i];
            }
        }
        for (auto& x : m_diffused)
        {
            x *= c_inputScale;
        }
        engine.tank.processBlockSplit(m_diffused.data(), m_wetLeft.data(), m_wetRight.data());
    }

    uint64_t m_seed;
    float m_sampleRate{0.0f};
    std::unique_ptr<Engine> m_engine;

    OnePoleSmoother m_dry;
    OnePoleSmoother m_wet;
    OnePoleSmoother m_width;
    OnePoleSmoother m_stereo;
    OnePoleSmoother m_feedLeft;
    OnePoleSmoother m_feedRight;
    OnePoleSmoother m_decayLog;
    OnePoleSmoother m_shimmer;
    OnePoleSmoother m_diffusion;
    OnePoleSmoother m_dampingLog;
    OnePoleSmoother m_lowCutLog;
    OnePoleSmoother m_modDepth;
    OnePoleSmoother m_auxGain;
    std::array<OnePoleSmoother, 3> m_auxTo;
    OnePoleSmoother m_reverbIn;

    float m_size{c_defaultSize};
    float m_spread{c_defaultSpread};
    float m_bulge{c_defaultBulge};
    float m_diffuserSizeM{c_defaultDiffuserSize};
    bool m_diffuserSizePending{true};
    float m_predelayMs{c_defaultPredelay};
    bool m_predelayPending{true};
    size_t m_predelayFadeSamples{2400};
    bool m_reverse{false};
    std::array<float, 2> m_pitch{c_defaultPitch1, c_defaultPitch2};

    std::array<float, c_blockSize> m_input{};
    std::array<float, c_blockSize> m_auxToDiffuser{};
    std::array<float, c_blockSize> m_auxToTank{};
    std::array<std::array<float, c_blockSize>, 1> m_predelayIn{};
    std::array<std::array<float, c_blockSize>, 1> m_predelayOut{};
    std::array<float, c_blockSize> m_diffused{};
    std::array<float, c_blockSize> m_wetLeft{};
    std::array<float, c_blockSize> m_wetRight{};
    size_t m_position{0};
};

}
