#pragma once

#include <cmath>
#include <cstddef>

namespace jp
{

/**
 * @brief Decides when a plugin may stop processing because nothing audible goes in or comes out, and when it must
 * start again.
 *
 * The gate counts the consecutive samples at which every measured channel (all inputs and all outputs of the plugin)
 * is at or below c_thresholdDb. A sample above the threshold on any channel restarts the count. When the count
 * reaches the hold time the gate closes. Inputs and outputs are measured separately and are never compared: the
 * output meter keeps the gate open for as long as a decay, a delay repeat or a dry path is audible, so the hold time
 * only has to cover state the output cannot show (audio stored in a delay line that has not come out yet, a
 * compressor's envelope).
 *
 * While the gate is closed the owner does not run its DSP and passes the input on. firstLoud() finds the sample at
 * which the input rises above the threshold; the owner processes from there on, so waking is sample exact. open()
 * restarts the count. The gate never resets the DSP and never smooths: the signal is silent when it closes and
 * (bar the first samples of an attack) when it opens, so nothing is audible.
 *
 * Measuring: a sample counts as quiet only if |x| <= threshold, so NaN counts as loud and keeps the gate open. The
 * input must be measured before the DSP runs (hosts may pass the same buffer for input and output), the output after.
 * trailingQuiet() of both are combined with the minimum, which is the trailing quiet run of the union.
 *
 * A hold time of 0 disables the gate: it never closes. The hold is a lower bound: the gate closes at the end of the
 * update() call in which the count reaches it, which may be up to one block late. Real-time safe, no allocation.
 */
class SilenceGate
{
  public:
    /// Silence threshold in dBFS, one value for all plugins (10 dB below abGate's lowest threshold).
    static constexpr float c_thresholdDb{-80.0f};
    /// The same as an amplitude, 10^(-80/20).
    static constexpr float c_threshold{1.0e-4f};

    void setSampleRate(const float sampleRate) noexcept
    {
        m_sampleRate = sampleRate;
        updateHold();
    }

    /// Hold time in seconds; 0 or less disables the gate. Re-read every block by the owner, so a control-dependent
    /// hold follows its control.
    void setHoldSeconds(const float seconds) noexcept
    {
        m_holdSeconds = seconds;
        updateHold();
    }

    /// Open, count restarted. A disabled gate stays open.
    void reset() noexcept
    {
        m_closed = false;
        m_quietSamples = 0;
    }

    bool isClosed() const noexcept
    {
        return m_closed;
    }

    /// Hold time in samples (0: disabled).
    size_t holdSamples() const noexcept
    {
        return m_holdSamples;
    }

    /// Opens the gate and restarts the count (the owner found a loud input sample).
    void open() noexcept
    {
        m_closed = false;
        m_quietSamples = 0;
    }

    /// Number of samples at the end of the block, counted back from the last frame, at which every channel is at or
    /// below the threshold; frames if the whole block is quiet.
    static size_t trailingQuiet(const float* const* channels, const size_t channelCount, const size_t frames) noexcept
    {
        size_t quiet = frames;
        for (size_t channel = 0; channel < channelCount && quiet > 0; ++channel)
        {
            const float* data = channels[channel];
            size_t run = 0;
            // the run of this channel is only of interest up to the shortest run found so far
            while (run < quiet && isQuiet(data[frames - 1 - run]))
            {
                ++run;
            }
            quiet = run;
        }
        return quiet;
    }

    /// Index of the first frame at which any channel is above the threshold; frames if there is none.
    static size_t firstLoud(const float* const* channels, const size_t channelCount, const size_t frames) noexcept
    {
        size_t first = frames;
        for (size_t channel = 0; channel < channelCount && first > 0; ++channel)
        {
            const float* data = channels[channel];
            for (size_t i = 0; i < first; ++i)
            {
                if (!isQuiet(data[i]))
                {
                    first = i;
                    break;
                }
            }
        }
        return first;
    }

    /// Adds a processed block of `frames` samples whose trailing quiet run (input and output combined) is `quiet`.
    /// Closes the gate when the count reaches the hold time.
    void update(const size_t frames, const size_t quiet) noexcept
    {
        if (m_holdSamples == 0)
        {
            m_quietSamples = 0;
            return;
        }
        m_quietSamples = quiet >= frames ? m_quietSamples + frames : quiet;
        if (m_quietSamples >= m_holdSamples)
        {
            m_closed = true;
        }
    }

  private:
    static bool isQuiet(const float x) noexcept
    {
        return std::fabs(x) <= c_threshold;
    }

    void updateHold() noexcept
    {
        m_holdSamples = m_holdSeconds > 0.0f && m_sampleRate > 0.0f
                            ? static_cast<size_t>(std::ceil(m_holdSeconds * m_sampleRate))
                            : 0;
        if (m_holdSamples == 0)
        {
            reset();
        }
    }

    float m_sampleRate{48000.0f};
    float m_holdSeconds{0.0f};
    size_t m_holdSamples{0};
    size_t m_quietSamples{0};
    bool m_closed{false};
};

}
