#pragma once

#include <algorithm>
#include <cmath>
#include <cstddef>

#include "dsp/Delays/MultiTapDelay.h"
#include "dsp/Parameters/ParameterSmoothing.h"

namespace jp
{

/**
 * @brief A feedback loop around one delay line with a hold state, written a sample at a time.
 *
 * The line is a MultiTapDelay with one head: the loop is exactly the head's delay in samples long, a time change is
 * a crossfade (no pitch glide). Per sample the caller reads output(), puts it through whatever the return path does
 * and passes the result as `returned` to step(), which writes
 *
 *   feedGain * input + feedbackGain * returned
 *
 * into the line. The two gains are one-pole smoothed (c_rampMs, no clicks) towards their targets:
 *
 *   hold off:  feedGain 1 (0 with the input closed),  feedbackGain = the feedback setting
 *   hold on:   feedGain = the feed setting,          feedbackGain 1
 *
 * Closing the input (setInputOpen) is the echo's send switch: nothing new enters while the repeats die away by the
 * feedback setting (at feedback 1 they stay). It does not act during a hold, where the feed setting says what enters.
 *
 * Hold is a state, not an edit of the feedback setting: the feedback and feed settings are never overwritten, so
 * switching hold on, off, twice in a row or before anything else cannot leave a wrong value behind, and a feedback
 * setting changed during a hold takes effect on release. With feed 0 the held material is the only thing in the
 * loop; with feed above 0 the live input keeps adding to it at that level.
 *
 * Level guard: a loop at unity gain sums whatever is fed into it, so every write goes through softLimit() (identity
 * up to c_limiterThreshold, a tanh knee towards full scale above it) unless the loop is frozen, that is hold is on
 * and the feed setting is exactly 0. A frozen loop cannot grow, and a limiter there would wear loud material down
 * towards the threshold on every pass (the knee's slope is 1 at the threshold, so slowly, but without end): it gets
 * a clamp to [-1, 1] instead, which only catches what the feed ramp still lets in. The rule follows the settings,
 * not the progress of the ramp, so the material is untouched from the moment feed 0 is set. With a return path of
 * gain exactly 1 a frozen loop repeats bit for bit for any number of passes. The smoothers snap to their target, so
 * both gains are exactly 1 and 0 after a few hundred milliseconds (isSettled()).
 *
 * The line is allocated in the constructor; everything else is real-time safe.
 * @see https://ccrma.stanford.edu/~jos/pasp/Soft_Clipping.html
 */
class HoldLoop
{
  public:
    static constexpr float c_limiterThreshold{0.5f};
    static constexpr float c_rampMs{20.0f};

    explicit HoldLoop(const size_t maxDelaySamples)
        : m_line(maxDelaySamples)
    {
        m_line.jumpDelay(0, 1);
        setSampleRate(48000.0f);
        snapGains();
    }

    void setSampleRate(const float sampleRate) noexcept
    {
        m_feedGain.setSampleRate(sampleRate);
        m_feedGain.setTimeMs(c_rampMs);
        m_feedbackGain.setSampleRate(sampleRate);
        m_feedbackGain.setTimeMs(c_rampMs);
    }

    /// Loop length in samples, clamped to [1, maxDelay()]; crossfaded.
    void setDelaySamples(const size_t samples) noexcept
    {
        m_line.setDelay(0, samples);
    }

    /// As setDelaySamples() without the crossfade (a step in the output if the line holds a signal).
    void jumpDelaySamples(const size_t samples) noexcept
    {
        m_line.jumpDelay(0, samples);
    }

    [[nodiscard]] size_t delaySamples() const noexcept
    {
        return m_line.delay(0);
    }

    [[nodiscard]] size_t maxDelaySamples() const noexcept
    {
        return m_line.maxDelay();
    }

    /// Feedback setting, 0 to 1; used while hold is off.
    void setFeedback(const float feedback) noexcept
    {
        m_feedback = std::clamp(feedback, 0.0f, 1.0f);
        updateTargets();
    }

    /// Feed setting, 0 to 1: the level of the live input while hold is on.
    void setFeed(const float feed) noexcept
    {
        m_feed = std::clamp(feed, 0.0f, 1.0f);
        updateTargets();
    }

    /// Whether the live input enters the loop while hold is off.
    void setInputOpen(const bool open) noexcept
    {
        m_inputOpen = open;
        updateTargets();
    }

    void setHold(const bool hold) noexcept
    {
        m_hold = hold;
        updateTargets();
    }

    [[nodiscard]] bool hold() const noexcept
    {
        return m_hold;
    }

    /// Hold on with feed 0: nothing enters the loop and the guard only clamps (see the class comment).
    [[nodiscard]] bool frozen() const noexcept
    {
        return m_hold && m_feed == 0.0f;
    }

    /// The loop's return after its delay, for the sample about to be written.
    [[nodiscard]] float output() const noexcept
    {
        return m_line.read(0);
    }

    /// Writes the next sample of the line and moves it on by one.
    void step(const float input, const float returned) noexcept
    {
        const float feedGain = m_feedGain.next();
        const float feedbackGain = m_feedbackGain.next();
        const float sum = feedGain * input + feedbackGain * returned;
        m_line.write(frozen() ? std::clamp(sum, -1.0f, 1.0f) : softLimit(sum));
    }

    /// Identity up to c_limiterThreshold, then a tanh knee towards 1: the output never reaches full scale.
    [[nodiscard]] static float softLimit(const float x) noexcept
    {
        const float magnitude = std::abs(x);
        if (magnitude <= c_limiterThreshold)
        {
            return x;
        }
        const float room = 1.0f - c_limiterThreshold;
        return std::copysign(c_limiterThreshold + room * std::tanh((magnitude - c_limiterThreshold) / room), x);
    }

    /// Current gains and whether both have reached their targets.
    [[nodiscard]] float feedGain() const noexcept
    {
        return m_feedGain.getCurrent();
    }

    [[nodiscard]] float feedbackGain() const noexcept
    {
        return m_feedbackGain.getCurrent();
    }

    [[nodiscard]] float feedTarget() const noexcept
    {
        return m_feedGain.getTarget();
    }

    [[nodiscard]] float feedbackTarget() const noexcept
    {
        return m_feedbackGain.getTarget();
    }

    [[nodiscard]] bool isSettled() const noexcept
    {
        return m_feedGain.isSettled() && m_feedbackGain.isSettled();
    }

    /// Empties the line and puts both gains on their targets. Touches the whole buffer: not for the audio callback.
    void reset() noexcept
    {
        m_line.reset();
        snapGains();
    }

    /// Empties the line in constant time; the gains keep running.
    void clear() noexcept
    {
        m_line.clear();
    }

  private:
    void updateTargets() noexcept
    {
        m_feedGain.setTarget(m_hold ? m_feed : (m_inputOpen ? 1.0f : 0.0f));
        m_feedbackGain.setTarget(m_hold ? 1.0f : m_feedback);
    }

    void snapGains() noexcept
    {
        updateTargets();
        m_feedGain.snapTo(m_feedGain.getTarget());
        m_feedbackGain.snapTo(m_feedbackGain.getTarget());
    }

    MultiTapDelay<1> m_line;
    OnePoleSmoother m_feedGain;
    OnePoleSmoother m_feedbackGain;
    float m_feedback{0.0f};
    float m_feed{0.0f};
    bool m_hold{false};
    bool m_inputOpen{true};
};

}
