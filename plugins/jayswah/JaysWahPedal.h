#pragma once

#include <algorithm>
#include <array>
#include <cmath>
#include <cstddef>

#include "dsp/Filters/PoleMixingBandpassFilter.h"
#include "dsp/Numbers/Taper.h"
#include "dsp/Parameters/ParameterSmoothing.h"

namespace jp
{

/**
 * @brief A resonant four-pole filter swept between two frequencies, by a control voltage (an envelope filter with the
 * Envelope output of Jays Comp) or by one control a MIDI controller is assigned to.
 *
 * Control picks the source of the position t from 0 to 1: CV, t = (cv - CV at Start) / (CV at Stop - CV at Start)
 * clamped (the CV itself to 0..c_cvMaxVolts), or Sweep, t = jp::sweepPosition(value), where 0, 64 and 127 give 0,
 * 0.5 and 1. The two are crossfaded on a switch, and the sweep position is smoothed so that controller steps do not
 * show. The cutoff is jp::taperedFrequency(taper, start, stop, t); stop below start sweeps downwards. The default
 * sweep of 300 to 2500 Hz reaches a little below the published 350 Hz to 2.5 kHz of the Dunlop GCB95 wah (Effects
 * Database, https://www.effectsdatabase.com/model/dunlop/crybaby/gcb95).
 *
 * The filter is jp::PoleMixingBandpassFilter: the cutoff is the frequency of its resonance peak and resonance 100 %
 * the onset of self oscillation, both fitted at 48 kHz (other rates are detuned). Its loop saturates, so loud input
 * is coloured even without resonance. The type picks a mix of its stages (c_typePresets); a change crossfades from a
 * copy of the filter with the old mix over c_fadeMs.
 *
 * Level follows a resonance compensation: a fixed gain per type and resonance (c_compensationDb, measured on guitar
 * recordings, documentation/JaysWah) that keeps the loudness about where it is without resonance. It does not follow
 * the signal, so it fits guitar-like material: on white noise Highpass and Phaser drop by up to 9 dB at resonance
 * 100 %.
 *
 * getSweepPosition() is where the sweep is, from the CV or from Sweep, before the taper: 0 % at Start and 100 % at
 * Stop, whichever is higher in frequency. It is held for the meter as Jays Comp holds its reduction: it follows a rise
 * at once and falls by c_meterFallPercentPerSecond (the full bar in half a second), so a short opening is still seen by
 * a host that reads it some tens of times per second.
 *
 * The position, the frequency and the compensation are worked out every c_designInterval samples, counted per sample,
 * so the output does not depend on how the host splits the audio into blocks; the filter smooths pole and resonance
 * between. Real-time safe after construction; works in place.
 *
 * Setters take the plugin port values: start and stop in Hz, resonance in percent, sweep 0 to 127, level in dB,
 * source 0 (CV) or 1 (sweep), taper and type as their menus, CV ends in volts.
 */
class JaysWahPedal
{
  public:
    static constexpr size_t c_typeCount{5};
    static constexpr size_t c_resonanceSteps{5};
    static constexpr std::array<size_t, c_typeCount> c_typePresets{
        findPoleMixingPreset("4 pole lp"), findPoleMixingPreset("* 4 pole hp"), findPoleMixingPreset("4 pole bp"),
        findPoleMixingPreset("* 4 pole notch"), findPoleMixingPreset("* 4 pole phaser")};
    /// Compensation in dB per type (rows as c_typePresets) at resonance 0, 25, 50, 75 and 100 %.
    static constexpr std::array<std::array<float, c_resonanceSteps>, c_typeCount> c_compensationDb{
        {{0.0f, -0.19f, -0.46f, -1.04f, -3.54f},
         {0.0f, -0.84f, -1.93f, -3.65f, -8.87f},
         {0.0f, -1.42f, -3.29f, -6.15f, -13.0f},
         {0.0f, 0.13f, 0.28f, 0.47f, 0.73f},
         {0.0f, -0.86f, -2.22f, -4.63f, -10.9f}}};

    static constexpr float c_smoothingMs{20.0f};
    static constexpr float c_compensationSmoothingMs{3.0f};
    static constexpr float c_fadeMs{20.0f};
    static constexpr float c_cvMaxVolts{10.0f};
    static constexpr float c_minSpanVolts{0.01f};
    static constexpr float c_minFrequency{50.0f};
    static constexpr float c_maxFrequency{8000.0f};
    static constexpr size_t c_designInterval{16};
    static constexpr float c_meterFallPercentPerSecond{200.0f};

    static constexpr float c_defaultStart{300.0f};
    static constexpr float c_defaultStop{2500.0f};
    static constexpr float c_defaultResonance{70.0f};
    static constexpr float c_defaultSweep{0.0f};
    static constexpr float c_defaultLevel{0.0f};
    static constexpr float c_defaultSource{0.0f};
    static constexpr float c_defaultTaper{1.0f};
    static constexpr float c_defaultType{2.0f};
    static constexpr float c_defaultCvStart{3.0f};
    static constexpr float c_defaultCvStop{7.0f};

    JaysWahPedal() noexcept
    {
        for (auto* smoother : smoothers())
        {
            smoother->setTimeMs(c_smoothingMs);
        }
        m_compensation.setTimeMs(c_compensationSmoothingMs);
        setStart(c_defaultStart);
        setStop(c_defaultStop);
        setResonance(c_defaultResonance);
        setSweep(c_defaultSweep);
        setLevel(c_defaultLevel);
        setSource(c_defaultSource);
        setTaper(c_defaultTaper);
        setType(c_defaultType);
        setCvStart(c_defaultCvStart);
        setCvStop(c_defaultCvStop);
        setSampleRate(48000.0f);
        reset();
    }

    void setSampleRate(const float sampleRate) noexcept
    {
        for (auto* smoother : smoothers())
        {
            smoother->setSampleRate(sampleRate);
        }
        m_compensation.setSampleRate(sampleRate);
        m_filter = PoleMixingBandpassFilter(sampleRate);
        m_filter.setPreset(c_typePresets[m_type]);
        m_old = m_filter;
        m_fadeStep = 1.0f / (c_fadeMs * 0.001f * sampleRate);
        m_meterFall = c_meterFallPercentPerSecond * static_cast<float>(c_designInterval) / sampleRate;
    }

    void setStart(const float hz) noexcept
    {
        m_logStart.setTarget(std::log(std::clamp(hz, c_minFrequency, c_maxFrequency)));
    }

    void setStop(const float hz) noexcept
    {
        m_logStop.setTarget(std::log(std::clamp(hz, c_minFrequency, c_maxFrequency)));
    }

    void setResonance(const float percent) noexcept
    {
        m_resonance.setTarget(std::clamp(percent, 0.0f, 100.0f) / 100.0f);
    }

    void setSweep(const float value) noexcept
    {
        m_sweep.setTarget(sweepPosition(value));
    }

    void setLevel(const float db) noexcept
    {
        m_level.setTarget(std::pow(10.0f, db / 20.0f));
    }

    void setSource(const float source) noexcept
    {
        m_useSweep.setTarget(source > 0.5f ? 1.0f : 0.0f);
    }

    void setTaper(const float index) noexcept
    {
        m_taper = static_cast<Taper>(menuIndex(index, static_cast<size_t>(c_taperCount)));
    }

    void setType(const float index) noexcept
    {
        m_requestedType = menuIndex(index, c_typeCount);
    }

    void setCvStart(const float volts) noexcept
    {
        m_cvStart.setTarget(std::clamp(volts, 0.0f, c_cvMaxVolts));
    }

    void setCvStop(const float volts) noexcept
    {
        m_cvStop.setTarget(std::clamp(volts, 0.0f, c_cvMaxVolts));
    }

    /// Snaps the knobs to their targets and clears the filter and the meter.
    void reset() noexcept
    {
        for (auto* smoother : smoothers())
        {
            smoother->snapTo(smoother->getTarget());
        }
        m_type = m_requestedType;
        m_filter.setPreset(c_typePresets[m_type]);
        m_fade = 1.0f;
        design(0.0f);
        m_meter = 0.0f;
        m_compensation.snapTo(m_compensation.getTarget());
        m_filter.reset();
        m_old = m_filter;
        m_countdown = 0;
    }

    /// in[0] the audio, in[1] the CV; out[0] the audio.
    void process(const float* const* in, float* const* out, const size_t numSamples) noexcept
    {
        for (size_t i = 0; i < numSamples; ++i)
        {
            const float input = in[0][i];
            const float cv = in[1][i];
            advanceKnobs();
            if (m_countdown == 0)
            {
                m_countdown = c_designInterval;
                startFadeIfTheTypeChanged();
                design(cv);
            }
            --m_countdown;

            float output = m_filter.process(input) * m_compensation.next();
            if (m_fade < 1.0f)
            {
                const float before = m_old.process(input) * m_oldCompensation;
                m_fade = std::min(1.0f, m_fade + m_fadeStep);
                output = before + m_fade * (output - before);
            }
            out[0][i] = output * m_level.next();
        }
    }

    /// The cutoff of the last design step in Hz.
    [[nodiscard]] float getCutoffHz() const noexcept
    {
        return m_cutoff;
    }

    /// The held sweep position in percent, for the meter.
    [[nodiscard]] float getSweepPosition() const noexcept
    {
        return m_meter;
    }

    /// The compensation of a type at a resonance from 0 to 1, linear in dB between the table's steps.
    [[nodiscard]] static float compensationDb(const size_t type, const float resonance) noexcept
    {
        const float position = std::clamp(resonance, 0.0f, 1.0f) * static_cast<float>(c_resonanceSteps - 1);
        const size_t step = std::min(static_cast<size_t>(position), c_resonanceSteps - 2);
        const float fraction = position - static_cast<float>(step);
        const auto& row = c_compensationDb[std::min(type, c_typeCount - 1)];
        return row[step] + fraction * (row[step + 1] - row[step]);
    }

  private:
    [[nodiscard]] std::array<OnePoleSmoother*, 8> smoothers() noexcept
    {
        return {&m_logStart, &m_logStop, &m_resonance, &m_sweep, &m_level, &m_useSweep, &m_cvStart, &m_cvStop};
    }

    [[nodiscard]] static size_t menuIndex(const float value, const size_t count) noexcept
    {
        const float clamped = std::max(0.0f, std::min(value, static_cast<float>(count - 1)));
        return static_cast<size_t>(clamped + 0.5f);
    }

    void advanceKnobs() noexcept
    {
        for (auto* smoother : {&m_logStart, &m_logStop, &m_resonance, &m_sweep, &m_useSweep, &m_cvStart, &m_cvStop})
        {
            static_cast<void>(smoother->next());
        }
    }

    void startFadeIfTheTypeChanged() noexcept
    {
        if (m_requestedType == m_type || m_fade < 1.0f)
        {
            return;
        }
        // the states of the stages do not depend on the mix, so the copy carries on where this filter is
        m_old = m_filter;
        m_oldCompensation = m_compensation.getCurrent();
        m_type = m_requestedType;
        m_filter.setPreset(c_typePresets[m_type]);
        m_compensation.snapTo(std::pow(10.0f, compensationDb(m_type, m_resonance.getCurrent()) / 20.0f));
        m_fade = 0.0f;
    }

    /// Position from the CV or the sweep control, and what follows from it and the knobs.
    void design(const float cv) noexcept
    {
        const float volts = std::max(0.0f, std::min(cv, c_cvMaxVolts));
        const float low = m_cvStart.getCurrent();
        float span = m_cvStop.getCurrent() - low;
        if (std::fabs(span) < c_minSpanVolts)
        {
            span = c_minSpanVolts;
        }
        const float fromCv = std::clamp((volts - low) / span, 0.0f, 1.0f);
        const float position = fromCv + m_useSweep.getCurrent() * (m_sweep.getCurrent() - fromCv);
        m_meter = std::max(std::clamp(100.0f * position, 0.0f, 100.0f), m_meter - m_meterFall);
        m_cutoff =
            taperedFrequency(m_taper, std::exp(m_logStart.getCurrent()), std::exp(m_logStop.getCurrent()), position);
        const float resonance = m_resonance.getCurrent();
        m_filter.setCutoffFrequency(m_cutoff);
        m_filter.setResonance(resonance);
        if (m_fade < 1.0f)
        {
            m_old.setCutoffFrequency(m_cutoff);
            m_old.setResonance(resonance);
        }
        m_compensation.setTarget(std::pow(10.0f, compensationDb(m_type, resonance) / 20.0f));
    }

    PoleMixingBandpassFilter m_filter{48000.0f};
    PoleMixingBandpassFilter m_old{48000.0f};
    OnePoleSmoother m_logStart;
    OnePoleSmoother m_logStop;
    OnePoleSmoother m_resonance;
    OnePoleSmoother m_sweep;
    OnePoleSmoother m_level;
    OnePoleSmoother m_useSweep;
    OnePoleSmoother m_cvStart;
    OnePoleSmoother m_cvStop;
    OnePoleSmoother m_compensation;
    Taper m_taper{Taper::Log};
    size_t m_type{2};
    size_t m_requestedType{2};
    size_t m_countdown{0};
    float m_oldCompensation{1.0f};
    float m_fade{1.0f};
    float m_fadeStep{1.0f};
    float m_cutoff{c_defaultStart};
    float m_meter{0.0f};
    float m_meterFall{0.0f};
};

}
