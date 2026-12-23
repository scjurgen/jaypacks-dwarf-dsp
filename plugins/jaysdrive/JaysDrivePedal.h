#pragma once

#include <algorithm>
#include <array>
#include <cstddef>

#include "dsp/Filters/HalfbandFir.h"
#include "dsp/Parameters/ParameterSmoothing.h"
#include "plugins/jaysdrive/JaysDriveCircuit.h"

namespace jp
{

/**
 * @brief A mono overdrive computed from its schematic (JaysDriveCircuit.h), the circuit of the Klon Centaur, with its
 * three controls: Gain (a dual pot that drives the clipper and blends the clean paths away), Treble and Output.
 *
 * 1.0 full scale is c_inputVolts at the input. The input buffer runs at the host's rate; the input network, the gain
 * stage, the clipper with the germanium diodes and the summing amplifier run at four times that rate between two
 * half-band interpolators and two decimators, so the parallel paths stay aligned; tone and output run at the host's
 * rate. Four times rather than twice: at full Gain the worst alias of a note up to 1.3 kHz is 26 dB lower, -72 dB
 * under the fundamental for 0.2 V, and the circuit's lowpasses are read 0.09 dB instead of 0.4 dB low at 8 kHz, for
 * about twice the computing (documentation/JaysDrive/). The buffered signal that bleeds into the output is delayed as
 * much as the filters delay the rest, c_latencySamples, else the two would comb. The delay is not reported to the
 * host.
 *
 * Output: the circuit's voltage over c_outputVolts, the lowest scale at which the default knobs keep a full scale
 * sine within full scale (2.06 V at most, at 200 Hz). Turned up, the pedal boosts far past that: the loudest setting,
 * Gain 0 with full Treble and Output, takes a full scale sine to 10.9 V, 14 dB over. Controls are smoothed with
 * c_smoothingMs and the circuit is solved again every c_controlSamples samples while one moves, counted over the calls,
 * so the output does not depend on the block size. No allocation; setters and process() are real-time safe.
 *
 * Setters take the plugin port values, 0 to 10, and clamp to that.
 */
class JaysDrivePedal
{
  public:
    static constexpr float c_defaultGain{5.0f};
    static constexpr float c_defaultTreble{5.0f};
    static constexpr float c_defaultOutput{5.0f};
    static constexpr float c_inputVolts{1.0f};
    static constexpr float c_outputVolts{2.1f};
    static constexpr float c_smoothingMs{20.0f};
    static constexpr size_t c_controlSamples{4};
    static constexpr size_t c_halfbandTaps{47};
    static constexpr double c_halfbandAttenuationDb{70.0};
    // the outer pair of filters delays c_centre samples at the host's rate, the inner pair and one more sample
    // c_centre + 1 samples at twice the host's rate
    static constexpr size_t c_latencySamples{HalfbandKernel<c_halfbandTaps>::c_centre +
                                             (HalfbandKernel<c_halfbandTaps>::c_centre + 1) / 2};

    JaysDrivePedal()
        : JaysDrivePedal{designHalfband<c_halfbandTaps>(c_halfbandAttenuationDb)}
    {
    }

  private:
    explicit JaysDrivePedal(const HalfbandKernel<c_halfbandTaps>& kernel)
        : m_interpolator2x{kernel}
        , m_interpolator4x{kernel}
        , m_decimator4x{kernel}
        , m_decimator2x{kernel}
    {
        setValues(JaysDriveValues{});
        for (auto* smoother : {&m_gain, &m_treble, &m_output})
        {
            smoother->setTimeMs(c_smoothingMs);
        }
        setGain(c_defaultGain);
        setTreble(c_defaultTreble);
        setOutput(c_defaultOutput);
        setSampleRate(48000.0f);
        reset();
    }

  public:
    void setSampleRate(const float sampleRate) noexcept
    {
        const double rate = sampleRate;
        m_buffer.setSampleRate(rate);
        m_input.setSampleRate(4.0 * rate);
        m_stage.setSampleRate(4.0 * rate);
        m_clipper.setSampleRate(4.0 * rate);
        m_summing.setSampleRate(4.0 * rate);
        m_tone.setSampleRate(rate);
        m_out.setSampleRate(rate);
        for (auto* smoother : {&m_gain, &m_treble, &m_output})
        {
            smoother->setSampleRate(sampleRate / static_cast<float>(c_controlSamples));
        }
        applyControls();
    }

    void setGain(const float value) noexcept
    {
        m_gain.setTarget(position(value));
    }

    void setTreble(const float value) noexcept
    {
        m_treble.setTarget(position(value));
    }

    void setOutput(const float value) noexcept
    {
        m_output.setTarget(position(value));
    }

    void reset() noexcept
    {
        for (auto* smoother : {&m_gain, &m_treble, &m_output})
        {
            smoother->snapTo(smoother->getTarget());
        }
        applyControls();
        m_buffer.reset();
        m_interpolator2x.reset();
        m_interpolator4x.reset();
        m_input.reset();
        m_stage.reset();
        m_clipper.reset();
        m_summing.reset();
        m_decimator4x.reset();
        m_decimator2x.reset();
        m_held2x = 0.0f;
        m_held4x = 0.0f;
        m_late = 0.0f;
        m_tone.reset();
        m_out.reset();
        m_dry.fill(0.0);
        m_dryPos = 0;
        m_controlCount = 0;
    }

    void process(const float* in, float* out, const size_t numSamples) noexcept
    {
        for (size_t i = 0; i < numSamples; ++i)
        {
            if (m_controlCount == 0)
            {
                followControls();
            }
            m_controlCount = (m_controlCount + 1) % c_controlSamples;

            const double buffered = m_buffer.process(static_cast<double>(in[i] * c_inputVolts));
            float first = 0.0f;
            float second = 0.0f;
            m_interpolator2x.process(static_cast<float>(buffered), first, second);
            const float summedFirst = atFourTimes(first);
            const float summedSecond = atFourTimes(second);
            // one sample at twice the rate late, so that the filters' delay is a whole number of samples
            const double summed = m_decimator2x.process(m_held2x, summedFirst);
            m_held2x = summedSecond;

            const double dry = m_dry[m_dryPos];
            m_dry[m_dryPos] = buffered;
            m_dryPos = (m_dryPos + 1) % c_latencySamples;

            const double volts = m_out.process(m_tone.process(summed), dry);
            out[i] = static_cast<float>(volts) / c_outputVolts;
        }
    }

  private:
    [[nodiscard]] static float position(const float value) noexcept
    {
        return std::clamp(value, 0.0f, 10.0f) / 10.0f;
    }

    /// One sample at twice the host's rate: up once more, the circuit, down again.
    [[nodiscard]] float atFourTimes(const float sample) noexcept
    {
        float first = 0.0f;
        float second = 0.0f;
        m_interpolator4x.process(sample, first, second);
        const float summedFirst = drive(first);
        const float summedSecond = drive(second);
        const float out = m_decimator4x.process(m_held4x, summedFirst);
        m_held4x = summedSecond;
        // one more sample at twice the rate, so that this pair delays a whole number of the host's samples
        const float late = m_late;
        m_late = out;
        return late;
    }

    /// The part of the circuit at four times the rate, from the buffer to the summing amplifier's output.
    [[nodiscard]] float drive(const float buffered) noexcept
    {
        const DriveInputNetwork::Out in = m_input.process(buffered);
        const double amplified = m_stage.process(in.gainStageVolts);
        return static_cast<float>(m_summing.process(in.sumAmps + m_clipper.process(buffered, amplified)));
    }

    void setValues(const JaysDriveValues& values) noexcept
    {
        m_buffer.setValues(values);
        m_input.setValues(values);
        m_stage.setValues(values);
        m_clipper.setValues(values);
        m_summing.setValues(values);
        m_tone.setValues(values);
        m_out.setValues(values);
    }

    void applyGain(const double value) noexcept
    {
        m_input.setGain(value);
        m_input.update();
        m_stage.setGain(value);
        m_clipper.setGain(value);
        m_clipper.update();
    }

    void applyOutput(const double value) noexcept
    {
        m_out.setLevel(value);
        m_out.update();
    }

    void applyControls() noexcept
    {
        applyGain(m_gain.getCurrent());
        m_tone.setTreble(m_treble.getCurrent());
        applyOutput(m_output.getCurrent());
    }

    void followControls() noexcept
    {
        if (!m_gain.isSettled())
        {
            applyGain(m_gain.next());
        }
        if (!m_treble.isSettled())
        {
            m_tone.setTreble(m_treble.next());
        }
        if (!m_output.isSettled())
        {
            applyOutput(m_output.next());
        }
    }

    DriveInputBuffer m_buffer;
    HalfbandInterpolator<c_halfbandTaps> m_interpolator2x;
    HalfbandInterpolator<c_halfbandTaps> m_interpolator4x;
    DriveInputNetwork m_input;
    DriveGainStage m_stage;
    DriveClipper m_clipper;
    DriveSummingStage m_summing;
    HalfbandDecimator<c_halfbandTaps> m_decimator4x;
    HalfbandDecimator<c_halfbandTaps> m_decimator2x;
    DriveToneStage m_tone;
    DriveOutputNetwork m_out;
    OnePoleSmoother m_gain;
    OnePoleSmoother m_treble;
    OnePoleSmoother m_output;
    float m_held2x{0.0f};
    float m_held4x{0.0f};
    float m_late{0.0f};
    std::array<double, c_latencySamples> m_dry{};
    size_t m_dryPos{0};
    size_t m_controlCount{0};
};

}
