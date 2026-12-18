#pragma once

#include <algorithm>
#include <array>
#include <cmath>
#include <cstddef>
#include <utility>
#include <vector>

#include "dsp/Filters/OnePoleHighpass.h"
#include "dsp/Numbers/Interpolation.h"

namespace jp
{

/**
 * @brief Stereo chorus routed like the Roland Dimension D (SDD-320): a modulated delay per channel, cross-fed.
 *
 *     outL = inL + g (a - hp(b))      a: inL delayed by c_baseDelayMs[0] + depth * lfo
 *     outR = inR + g (b - hp(a))      b: inR delayed by c_baseDelayMs[1] - depth * lfo
 *
 * The dry path goes around the delays, a side's own delayed signal is added as it is, and the other side's is added
 * inverted through a one-pole high-pass, which keeps the low end from cancelling. Nothing goes back into a delay. One
 * triangle LFO drives both delays in antiphase, so one side shifts up by as much as the other shifts down. A mono
 * source is given to both inputs; it comes out wide, and the sum of the outputs stays close to the input.
 *
 * Depth 0 is off: both outputs equal their inputs bit for bit, and the wet level rises over the first
 * c_wetRampDepthMs of depth. Speed and depth are taken as they are set; a caller that moves them smooths them.
 * The routing is the block diagram of the owner's manual; polarity and high-pass of the cross path are from
 * secondary sources (docs/references.md). Delays, high-pass frequency and level are AbacDsp's. The original's
 * compander, emphasis and bass boost are not modelled. documentation/DimensionChorus/ shows what it does.
 *
 * setSampleRate() and the constructor allocate; everything else is real-time safe.
 * @see https://en.wikipedia.org/wiki/Chorus_effect
 */
class DimensionChorus
{
  public:
    static constexpr std::array<float, 2> c_baseDelayMs{9.f, 14.f};
    static constexpr float c_maxDepthMs{4.f};
    static constexpr float c_highpassHz{200.f};
    static constexpr float c_wetGainDb{-1.f};
    static constexpr float c_wetRampDepthMs{0.25f};
    static constexpr float c_maxSpeedHz{10.f};
    static constexpr float c_defaultSpeedHz{0.5f};

    explicit DimensionChorus(const float sampleRate = 48000.f)
        : m_wetGain(std::pow(10.f, c_wetGainDb / 20.f))
    {
        setSampleRate(sampleRate);
    }

    void setSampleRate(const float sampleRate)
    {
        m_sampleRate = sampleRate;
        const auto needed =
            static_cast<size_t>((c_baseDelayMs[1] + c_maxDepthMs) * 0.001f * sampleRate) + c_guardSamples;
        m_ringSize = 1;
        while (m_ringSize < needed)
        {
            m_ringSize *= 2;
        }
        for (std::vector<float>& buffer : m_buffers)
        {
            buffer.assign(2 * m_ringSize, 0.f);
        }
        for (OnePoleHighpass& filter : m_highpass)
        {
            filter.setPole(onePoleLowpassPole(c_highpassHz, sampleRate));
        }
        setSpeedHz(m_speedHz);
        reset();
    }

    void setSpeedHz(const float speedHz) noexcept
    {
        m_speedHz = std::clamp(speedHz, 0.f, c_maxSpeedHz);
        m_phaseStep = m_speedHz / m_sampleRate;
    }

    void setDepthMs(const float depthMs) noexcept
    {
        m_depthMs = std::clamp(depthMs, 0.f, c_maxDepthMs);
    }

    void reset() noexcept
    {
        for (std::vector<float>& buffer : m_buffers)
        {
            std::fill(buffer.begin(), buffer.end(), 0.f);
        }
        m_writePos = 0;
        m_phase = 0.f;
        for (OnePoleHighpass& filter : m_highpass)
        {
            filter.reset();
        }
    }

    /// Returns {left, right}.
    [[nodiscard]] std::pair<float, float> step(const float left, const float right) noexcept
    {
        // written twice, so that a read never has to wrap
        const std::array<float, 2> in{left, right};
        for (size_t side = 0; side < in.size(); ++side)
        {
            m_buffers[side][m_writePos] = in[side];
            m_buffers[side][m_writePos + m_ringSize] = in[side];
        }
        const size_t newest = m_writePos;
        m_writePos = m_writePos + 1 == m_ringSize ? 0 : m_writePos + 1;
        if (m_depthMs == 0.f)
        {
            return {left, right};
        }
        const float wet = m_wetGain * std::min(1.f, m_depthMs / c_wetRampDepthMs);
        const float swing = m_depthMs * triangle(m_phase);
        const float a = readTap(newest, 0, swing);
        const float b = readTap(newest, 1, -swing);
        const float crossA = m_highpass[0].process(a);
        const float crossB = m_highpass[1].process(b);
        m_phase += m_phaseStep;
        m_phase -= std::floor(m_phase);
        return {left + wet * (a - crossB), right + wet * (b - crossA)};
    }

    /// Delay in ms of the last sample's read of a tap (0 = left, 1 = right), for tests.
    [[nodiscard]] float getTapDelayMs(const size_t tap) const noexcept
    {
        return m_lastDelayMs[tap];
    }

  private:
    static constexpr size_t c_guardSamples{8};

    /// -1 to 1, 0 and rising at phase 0.
    [[nodiscard]] static float triangle(const float phase) noexcept
    {
        const float shifted = phase < 0.75f ? phase + 0.25f : phase - 0.75f;
        return 1.f - 4.f * std::abs(shifted - 0.5f);
    }

    [[nodiscard]] float readTap(const size_t newest, const size_t side, const float swingMs) noexcept
    {
        const float delayMs = c_baseDelayMs[side] + swingMs;
        m_lastDelayMs[side] = delayMs;
        const float delaySamples = delayMs * 0.001f * m_sampleRate;
        const auto whole = static_cast<size_t>(delaySamples);
        const float fraction = delaySamples - static_cast<float>(whole);
        const size_t first = (newest + m_ringSize * 2 - whole - 2) % m_ringSize;
        return hermite43x(&m_buffers[side][first], 1.f - fraction);
    }

    float m_sampleRate{48000.f};
    size_t m_ringSize{1};
    std::array<std::vector<float>, 2> m_buffers;
    std::array<OnePoleHighpass, 2> m_highpass{};
    float m_wetGain;
    float m_speedHz{c_defaultSpeedHz};
    float m_phaseStep{0.f};
    float m_depthMs{0.f};
    float m_phase{0.f};
    std::array<float, 2> m_lastDelayMs{c_baseDelayMs};
    size_t m_writePos{0};
};

}
