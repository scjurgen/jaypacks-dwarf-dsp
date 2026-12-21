#pragma once

#include <algorithm>
#include <cmath>
#include <cstddef>

#include "dsp/Parameters/ParameterSmoothing.h"
#include "dsp/Spectral/PhaseVocoderPitchShifter.h"

namespace jp
{

/**
 * @brief One voice of the phase vocoder as a per-sample stage: process(x) returns the shifted signal, delayed by
 * delayAt() samples.
 *
 * The vocoder works in hops of c_hop samples; this stage feeds it a sample at a time and runs a hop when one is
 * complete, so it can sit inside a feedback loop whatever the host's block size (the output does not depend on how
 * the audio is split).
 *
 * Delay: at 0 semitones the stage is a pure delay of latency() = c_hop * frames samples. Shifted, the delay of what
 * comes out moves with the ratio r = 2^(semitones / 12): measured on bursts through a loop it is
 * (latency / 2) (1 + 1 / r), so a shift down delays more (+0.5 latency at -12) and a shift up less (-0.25 latency at
 * +12). The measured delay scatters around that by about +-1 ms (the hop grid and the edge of the burst). A loop that
 * contains the stage is that much longer than its delay line: lineSamplesFor() gives the line length that makes the
 * whole loop a wanted number of samples at the shift set now (during a glide of the shift the loop time glides with
 * it), and minLoopSamples() the shortest loop that can hold the stage (the line needs one sample).
 *
 * The shift is in semitones, fractions included, within the vocoder's range. It is smoothed once per hop with a
 * one-pole of c_pitchSmoothingMs in the semitone domain (the logarithm of the ratio), so a knob turned during playing
 * glides. An inactive stage is not computed and returns 0; it starts again from silence when it is made active, as
 * a vocoder with the history of an earlier signal would add that to the new one.
 *
 * The analysis resolves partials only when they are about three bins apart, so low notes lose harmonics: a clean
 * octave needs a fundamental from about 110 Hz at 10 frames and 165 Hz at 8 (documentation/PhaseVocoder/). In a
 * loop every pass analyses what the pass before made.
 *
 * The vocoder is allocated in the constructor; everything else is real-time safe.
 */
class PitchStage
{
  public:
    static constexpr size_t c_hop{PhaseVocoderPitchShifter<1>::c_hop};
    static constexpr float c_pitchSmoothingMs{5.0f};

    /// @param frames overlapping frames of the vocoder: 6, 8 or 10
    explicit PitchStage(const size_t frames)
        : m_shifter(frames)
    {
        setSampleRate(48000.0f);
    }

    void setSampleRate(const float sampleRate) noexcept
    {
        m_pitch.setSampleRate(sampleRate / static_cast<float>(c_hop));
        m_pitch.setTimeMs(c_pitchSmoothingMs);
    }

    /// Takes effect over the next hops (smoothed); clamped to the vocoder's range.
    void setSemitones(const float semitones) noexcept
    {
        m_pitch.setTarget(std::clamp(semitones, PhaseVocoderPitchShifter<1>::c_minSemitones,
                                     PhaseVocoderPitchShifter<1>::c_maxSemitones));
    }

    /// Puts the shift on its target at once, without the glide.
    void snapSemitones() noexcept
    {
        m_pitch.snapTo(m_pitch.getTarget());
        m_shifter.setSemitones(0, m_pitch.getTarget());
    }

    [[nodiscard]] float semitones() const noexcept
    {
        return m_pitch.getTarget();
    }

    void setActive(const bool active) noexcept
    {
        if (active && !m_active)
        {
            reset();
        }
        m_active = active;
    }

    [[nodiscard]] bool isActive() const noexcept
    {
        return m_active;
    }

    /// Samples by which the output lags the input at 0 semitones.
    [[nodiscard]] size_t latency() const noexcept
    {
        return m_shifter.latency();
    }

    /// Delay of the stage at a shift: (latency / 2) (1 + 2^(-semitones / 12)).
    [[nodiscard]] float delayAt(const float semitones) const noexcept
    {
        const auto half = 0.5f * static_cast<float>(latency());
        return half * (1.0f + std::exp2(-semitones / 12.0f));
    }

    /// The shortest loop that contains the stage at the shift set now and a line of one sample.
    [[nodiscard]] size_t minLoopSamples() const noexcept
    {
        return static_cast<size_t>(std::lround(delayAt(m_pitch.getTarget()))) + 1;
    }

    /// Length of the delay line that makes a loop with the stage `loopSamples` long (at least one sample).
    [[nodiscard]] size_t lineSamplesFor(const size_t loopSamples) const noexcept
    {
        const auto stage = static_cast<size_t>(std::lround(delayAt(m_pitch.getTarget())));
        return loopSamples > stage ? loopSamples - stage : 1;
    }

    [[nodiscard]] float process(const float input) noexcept
    {
        if (!m_active)
        {
            return 0.0f;
        }
        const float out = m_shifter.output(0);
        if (m_shifter.push(input))
        {
            m_shifter.setSemitones(0, m_pitch.next());
            m_shifter.processHop();
        }
        return out;
    }

    /// Clears the signal state; the shift stays.
    void reset() noexcept
    {
        m_shifter.reset();
        snapSemitones();
    }

  private:
    PhaseVocoderPitchShifter<1> m_shifter;
    OnePoleSmoother m_pitch;
    bool m_active{true};
};

}
