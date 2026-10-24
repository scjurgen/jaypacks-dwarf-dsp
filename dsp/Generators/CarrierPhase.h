#pragma once

#include <algorithm>
#include <cmath>
#include <cstddef>
#include <cstdint>

#include "dsp/Generators/CutoffTrajectory.h"
#include "dsp/Generators/OrnsteinUhlenbeck.h"
#include "dsp/Numbers/Convert.h"
#include "dsp/Numbers/Random.h"
#include "dsp/Parameters/ParameterSmoothing.h"

namespace jp
{

/**
 * @brief The frequency of a carrier in Hz, per sample: a base that glides linearly in semitones, plus a drift.
 *
 * The base is a MIDI note number (69 is 440 Hz) on a CutoffTrajectory, so a glide is linear in semitones, halfway
 * between 200 and 800 Hz it is at 400 Hz, a command during a glide continues from the present value, and the end of a
 * glide is exactly the target. The drift is an Ornstein-Uhlenbeck process in semitones, independent of the base and
 * added to it: depth is its standard deviation (0 = off, 0 to 12), rate its corner frequency in Hz (0.05 to 20); it
 * is stepped on a grid of c_driftGrid samples counted from reset() and interpolated, so it does not depend on block
 * sizes, and a depth change is smoothed over 20 ms. The sum is clamped to [c_minFrequency, c_maxFrequencyRatio of the
 * sample rate]: down to 0.1 Hz (a gate with a period of ten seconds) and up to a quarter of the sample rate, where
 * the bank's band limit (highest harmonic at 0.3 of the sample rate at most) still leaves the first harmonic below
 * Nyquist. The exp2 of the conversion to Hz runs only on samples where the note or the drift moved. Setting a value
 * outside the range clamps it, setFrequency() reports that. Real-time safe.
 */
class CarrierFrequencyPath
{
  public:
    static constexpr float c_minFrequency{0.1f};
    static constexpr float c_maxFrequencyRatio{0.25f};
    static constexpr float c_defaultFrequency{440.0f};
    static constexpr float c_driftSigma{0.1f};
    static constexpr float c_driftTheta{c_driftSigma * 20.0f + 1.0f};
    static constexpr size_t c_driftGrid{16};
    static constexpr float c_minDriftRate{0.05f};
    static constexpr float c_maxDriftRate{20.0f};
    static constexpr float c_maxDriftDepth{12.0f};
    static constexpr float c_defaultDriftRate{1.0f};
    static constexpr float c_driftSmoothingMs{20.0f};

    explicit CarrierFrequencyPath(const uint64_t seedValue = Random::c_defaultSeed) noexcept
        : m_drift(1.0f)
    {
        m_drift.setSigma(c_driftSigma);
        m_depth.setTimeMs(c_driftSmoothingMs);
        seed(seedValue);
        reset();
    }

    void setSampleRate(const float sampleRate) noexcept
    {
        m_sampleRate = sampleRate;
        m_depth.setSampleRate(sampleRate);
        updateDriftRate();
        updateHz();
    }

    void seed(const uint64_t seedValue) noexcept
    {
        m_driftSeed = seedValue + 2u;
    }

    /// Back to 440 Hz with no glide and no drift; the drift restarts from its seed.
    void reset() noexcept
    {
        m_note.setValue(frequencyToNote(c_defaultFrequency));
        m_depth.snapTo(0.0f);
        m_driftRateHz = c_defaultDriftRate;
        updateDriftRate();
        m_drift.seed(m_driftSeed);
        m_drift.setValue(m_drift.getMu());
        m_driftValue = 0.0f;
        m_driftTo = 0.0f;
        m_driftSlope = 0.0f;
        m_driftPhase = 0;
        m_driftSemitones = 0.0f;
        updateHz();
    }

    /// Clamps a frequency to the range of the carrier at this sample rate.
    [[nodiscard]] float clampFrequency(const float hz) const noexcept
    {
        return std::clamp(hz, c_minFrequency, c_maxFrequencyRatio * m_sampleRate);
    }

    /// Glides to hz in glideSamples samples (0 or fewer: at once), linear in semitones. Returns true if hz had to be
    /// clamped (a NaN counts as clamped and becomes the lower limit).
    bool setFrequency(const float hz, const int64_t glideSamples) noexcept
    {
        const float clamped = std::isnan(hz) ? c_minFrequency : clampFrequency(hz);
        m_note.retarget(frequencyToNote(clamped), glideSamples);
        if (glideSamples <= 0)
        {
            updateHz();
        }
        return clamped != hz;
    }

    /// Drift depth in semitones (0 to 12, smoothed) and rate in Hz (0.05 to 20), both clamped.
    void setDrift(const float depthSemitones, const float rateHz) noexcept
    {
        m_depth.setTarget(std::clamp(depthSemitones, 0.0f, c_maxDriftDepth));
        m_driftRateHz = std::clamp(rateHz, c_minDriftRate, c_maxDriftRate);
        updateDriftRate();
    }

    /// The frequency of the next sample.
    [[nodiscard]] float next() noexcept
    {
        bool moved = false;
        if (m_note.isGliding())
        {
            static_cast<void>(m_note.next());
            moved = true;
        }
        const float before = m_driftSemitones;
        advanceDrift();
        moved |= m_driftSemitones != before;
        if (moved)
        {
            updateHz();
        }
        return m_hz;
    }

    /// The frequency of the last sample returned by next() (or what reset() and setFrequency() put in place).
    [[nodiscard]] float frequency() const noexcept
    {
        return m_hz;
    }

    [[nodiscard]] float targetFrequency() const noexcept
    {
        return noteToFrequency(m_note.target());
    }

    [[nodiscard]] bool isGliding() const noexcept
    {
        return m_note.isGliding();
    }

    /// The drift added to the base at present, in semitones.
    [[nodiscard]] float driftSemitones() const noexcept
    {
        return m_driftSemitones;
    }

  private:
    void advanceDrift() noexcept
    {
        const bool settled = m_depth.isSettled();
        if (settled && m_depth.getTarget() == 0.0f)
        {
            m_driftSemitones = 0.0f;
            return;
        }
        if (m_driftPhase == c_driftGrid)
        {
            m_driftPhase = 0;
            m_driftValue = m_driftTo;
            m_driftTo = (m_drift.step() - m_drift.getMu()) / m_drift.getStationaryDeviation();
            m_driftSlope = (m_driftTo - m_driftValue) * (1.0f / static_cast<float>(c_driftGrid));
        }
        ++m_driftPhase;
        m_driftValue += m_driftSlope;
        const float depth = settled ? m_depth.getTarget() : m_depth.next();
        m_driftSemitones = depth * m_driftValue;
    }

    void updateDriftRate() noexcept
    {
        constexpr float cornerPerTimeUnit = c_driftTheta / (2.0f * 3.14159265358979f);
        const float timeUnitsPerSecond = m_driftRateHz / cornerPerTimeUnit;
        m_drift.setStepRate(m_sampleRate / static_cast<float>(c_driftGrid) / timeUnitsPerSecond);
    }

    void updateHz() noexcept
    {
        m_hz = clampFrequency(noteToFrequency(m_note.value() + m_driftSemitones));
    }

    float m_sampleRate{48000.0f};
    CutoffTrajectory m_note;
    OrnsteinUhlenbeck m_drift;
    OnePoleSmoother m_depth;
    uint64_t m_driftSeed{0};
    float m_driftRateHz{c_defaultDriftRate};
    float m_driftValue{0.0f};
    float m_driftTo{0.0f};
    float m_driftSlope{0.0f};
    size_t m_driftPhase{0};
    float m_driftSemitones{0.0f};
    float m_hz{c_defaultFrequency};
};

/**
 * @brief The phase of a carrier in cycles, [0, 1), accumulated in double so the pitch is exact to rounding.
 *
 * advance(hz) returns the phase of the present sample and then moves on by hz / sampleRate, so the first sample after
 * reset() has phase 0 exactly: a script that resets the phase at an event gets the start of the cycle on the sample
 * that the event is applied to. One phase serves every source of the carrier, which is what lets two sources
 * crossfade without a phase jump. Real-time safe.
 */
class CarrierPhase
{
  public:
    void setSampleRate(const float sampleRate) noexcept
    {
        m_sampleRate = static_cast<double>(sampleRate);
    }

    /// The phase of this sample; the next one follows hz later.
    [[nodiscard]] double advance(const float hz) noexcept
    {
        const double phase = m_phase;
        m_phase += static_cast<double>(hz) / m_sampleRate;
        m_phase -= m_phase >= 1.0 ? std::floor(m_phase) : 0.0;
        return phase;
    }

    /// The next sample has phase 0.
    void reset() noexcept
    {
        m_phase = 0.0;
    }

    [[nodiscard]] double phase() const noexcept
    {
        return m_phase;
    }

  private:
    double m_sampleRate{48000.0};
    double m_phase{0.0};
};

}
