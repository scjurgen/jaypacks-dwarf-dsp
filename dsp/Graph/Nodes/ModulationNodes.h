#pragma once

#include <algorithm>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <utility>
#include <vector>

#include "dsp/Analysis/EnvelopeFollower.h"
#include "dsp/Generators/SynthLfo.h"
#include "dsp/Graph/Node.h"

namespace jp::graph
{

/// Takes in on each rising edge of trigger through 0.5 and holds it (AbacDsp's SampleHold node).
class SampleHoldNode : public Node
{
  public:
    void process(const float* const* inputs, float* const* outputs, const size_t numSamples) noexcept override
    {
        for (size_t i = 0; i < numSamples; ++i)
        {
            const float trigger = inputs[1][i];
            if (trigger >= 0.5f && m_previous < 0.5f)
            {
                m_held = inputs[0][i];
            }
            m_previous = trigger;
            outputs[0][i] = m_held;
        }
    }

    void restart() noexcept override
    {
        m_held = 0.0f;
        m_previous = 0.0f;
    }

  private:
    float m_held{0.0f};
    float m_previous{0.0f};
};

/// A one-pole lag that covers 90 % of a step in the given time (the meaning of AbacDsp's Slew node).
class SlewNode : public Node
{
  public:
    explicit SlewNode(const float sampleRate) noexcept
        : m_sampleRate(sampleRate)
    {
    }

    void process(const float* const* inputs, float* const* outputs, const size_t numSamples) noexcept override
    {
        for (size_t i = 0; i < numSamples; ++i)
        {
            m_state = inputs[0][i] + m_pole * (m_state - inputs[0][i]);
            outputs[0][i] = m_state;
        }
    }

    void setParameter(size_t, const float milliseconds) noexcept override
    {
        const float samples = std::max(milliseconds, 0.0f) * 0.001f * m_sampleRate;
        m_pole = samples > 0.0f ? std::exp(-2.302585093f / samples) : 0.0f;
    }

    void restart() noexcept override
    {
        m_state = 0.0f;
    }

  private:
    float m_sampleRate;
    float m_pole{0.0f};
    float m_state{0.0f};
};

/// offset + amplitude * one of the eight waveforms of LfoGenerators (dsp/Generators/SynthLfo.h, unsmoothed) at rate
/// Hz. Parameters: rate, wave, amplitude, offset.
class LfoNode : public Node
{
  public:
    LfoNode(const float sampleRate, const uint64_t seed) noexcept
        : m_sampleRate(sampleRate)
        , m_seed(seed)
        , m_lfo(sampleRate, seed)
    {
    }

    void process(const float* const*, float* const* outputs, const size_t numSamples) noexcept override
    {
        for (size_t i = 0; i < numSamples; ++i)
        {
            outputs[0][i] = m_offset + m_amplitude * m_lfo.step();
        }
    }

    void setParameter(const size_t index, const float value) noexcept override
    {
        switch (index)
        {
            case 0:
                m_rate = value;
                m_lfo.setFrequency(m_rate);
                break;
            case 1:
                m_wave = static_cast<LfoType>(std::clamp(static_cast<int>(value), 0, 7));
                m_lfo.setWaveForm(m_wave);
                break;
            case 2:
                m_amplitude = value;
                break;
            case 3:
                m_offset = value;
                break;
            default:
                break;
        }
    }

    void restart() noexcept override
    {
        m_lfo = LfoGenerators(m_sampleRate, m_seed);
        m_lfo.setWaveForm(m_wave);
        m_lfo.setFrequency(m_rate);
    }

  private:
    float m_sampleRate;
    uint64_t m_seed;
    float m_rate{1.0f};
    float m_amplitude{1.0f};
    float m_offset{0.0f};
    LfoType m_wave{LfoType::Sine};
    LfoGenerators m_lfo;
};

/// The peak envelope of in (dsp/Analysis/EnvelopeFollower.h, times over 60 dB), linear. Parameters: attack, release
/// in ms.
class EnvelopeNode : public Node
{
  public:
    explicit EnvelopeNode(const float sampleRate) noexcept
    {
        m_follower.setSampleRate(sampleRate);
    }

    void process(const float* const* inputs, float* const* outputs, const size_t numSamples) noexcept override
    {
        for (size_t i = 0; i < numSamples; ++i)
        {
            outputs[0][i] = m_follower.process(inputs[0][i]);
        }
    }

    void setParameter(const size_t index, const float milliseconds) noexcept override
    {
        if (index == 0)
        {
            m_follower.setAttackMs(milliseconds);
        }
        else
        {
            m_follower.setReleaseMs(milliseconds);
        }
    }

    void restart() noexcept override
    {
        m_follower.reset();
    }

  private:
    PeakEnvelopeFollower<60> m_follower;
};

/// A gate with hysteresis: high once in reaches on, 0 again once it falls below off. Parameters: on, off, high.
class ThresholdNode : public Node
{
  public:
    void process(const float* const* inputs, float* const* outputs, const size_t numSamples) noexcept override
    {
        for (size_t i = 0; i < numSamples; ++i)
        {
            m_open = m_open ? inputs[0][i] >= m_off : inputs[0][i] >= m_on;
            outputs[0][i] = m_open ? m_high : 0.0f;
        }
    }

    void setParameter(const size_t index, const float value) noexcept override
    {
        (index == 0 ? m_on : index == 1 ? m_off : m_high) = value;
    }

    void restart() noexcept override
    {
        m_open = false;
    }

  private:
    float m_on{1.0f};
    float m_off{0.5f};
    float m_high{10.0f};
    bool m_open{false};
};

/**
 * @brief Straight lines between points of time and value, from the start (or the last restart).
 *
 * Before the first point the output is the first value, after the last it is the last one; with loop set, time
 * starts again at 0 when it reaches the time of the last point. No points: 0. Points may come in any order; two at
 * one time make a step (the later one wins from that time on).
 */
class TimelineNode : public Node
{
  public:
    explicit TimelineNode(const float sampleRate) noexcept
        : m_samplesPerMs(static_cast<double>(sampleRate) * 0.001)
    {
    }

    void addPoint(const float milliseconds, const float value) override
    {
        const auto sample = static_cast<uint64_t>(std::llround(std::max(0.0f, milliseconds) * m_samplesPerMs));
        const auto after = std::upper_bound(m_points.begin(), m_points.end(), sample,
                                            [](const uint64_t s, const Point& p) { return s < p.sample; });
        m_points.insert(after, {sample, value});
    }

    void process(const float* const*, float* const* outputs, const size_t numSamples) noexcept override
    {
        for (size_t i = 0; i < numSamples; ++i)
        {
            outputs[0][i] = next();
        }
    }

    void setParameter(size_t, const float value) noexcept override
    {
        m_loop = value >= 0.5f;
    }

    void restart() noexcept override
    {
        m_position = 0;
        m_segment = 0;
    }

  private:
    struct Point
    {
        uint64_t sample;
        float value;
    };

    [[nodiscard]] float next() noexcept
    {
        if (m_points.empty())
        {
            return 0.0f;
        }
        const uint64_t end = m_points.back().sample;
        if (m_loop && end > 0 && m_position >= end)
        {
            m_position = 0;
            m_segment = 0;
        }
        const uint64_t now = m_position++;
        while (m_segment + 1 < m_points.size() && m_points[m_segment + 1].sample <= now)
        {
            ++m_segment;
        }
        const Point& from = m_points[m_segment];
        if (now <= from.sample || m_segment + 1 >= m_points.size())
        {
            return from.value;
        }
        const Point& to = m_points[m_segment + 1];
        const double t = static_cast<double>(now - from.sample) / static_cast<double>(to.sample - from.sample);
        return static_cast<float>(from.value + t * (static_cast<double>(to.value) - from.value));
    }

    double m_samplesPerMs;
    std::vector<Point> m_points;
    uint64_t m_position{0};
    size_t m_segment{0};
    bool m_loop{false};
};

}
