#pragma once

#include <algorithm>
#include <cmath>
#include <complex>

#include "dsp/Filters/OnePoleHighpass.h"
#include "dsp/Filters/OnePoleLowpass.h"
#include "dsp/NonLinear/AtanDrive.h"

namespace jp
{

/**
 * @brief What one pass through an analog delay loop takes away: a one-pole highpass, a one-pole lowpass and a soft
 * saturation, all set by one Age value from 0 to 1.
 *
 * Age 0 is nearly transparent (highpass 20 Hz, lowpass 16 kHz, saturation drive 1e-3), Age 1 is worn (highpass
 * 150 Hz, lowpass 2 kHz, drive 3); cutoffs move on a logarithmic scale, the drive linearly. The numbers are a
 * design choice for the sound, not a model of a particular device, and are set by listening.
 *
 * Every pass multiplies a repeat's spectrum by the stage's transfer function, so after n passes it is the n-th
 * power: response() returns the linear part (highpass times lowpass) for analysis and tests. The two filters are
 * 6 dB per octave each, with unity gain between the corners and at DC (lowpass) and Nyquist (highpass).
 *
 * The saturation is y = atan(d x) / d: unity gain for small signals whatever the drive (so Age takes level only
 * from large peaks, and a loop stays at unity gain in its pass band), compressing peaks towards pi / (2 d). It is
 * memoryless, so the harmonics it creates are not band-limited (the same trade as AtanDrive).
 *
 * Setters act at once; the caller smooths Age. A cascade of passes is stateful per instance: one instance is one
 * pass in a loop. The order is highpass, lowpass, saturation.
 * @see https://ccrma.stanford.edu/~jos/filters/One_Pole.html
 * @see https://ccrma.stanford.edu/~jos/pasp/Soft_Clipping.html
 * @see https://en.wikipedia.org/wiki/Delay_(audio_effect)
 */
class TapeRepeat
{
  public:
    TapeRepeat() noexcept
    {
        update();
    }

    static constexpr float c_highpassFreeHz{20.0f};
    static constexpr float c_highpassAgedHz{150.0f};
    static constexpr float c_lowpassFreeHz{16000.0f};
    static constexpr float c_lowpassAgedHz{2000.0f};
    static constexpr float c_minDrive{1e-3f};
    static constexpr float c_agedDrive{3.0f};

    void setSampleRate(const float sampleRate) noexcept
    {
        m_sampleRate = sampleRate;
        update();
    }

    /// 0 (nearly transparent) to 1 (worn); values outside are clamped.
    void setAge(const float age) noexcept
    {
        m_age = std::clamp(age, 0.0f, 1.0f);
        update();
    }

    [[nodiscard]] float age() const noexcept
    {
        return m_age;
    }

    [[nodiscard]] float highpassHz() const noexcept
    {
        return m_highpassHz;
    }

    [[nodiscard]] float lowpassHz() const noexcept
    {
        return m_lowpassHz;
    }

    [[nodiscard]] float drive() const noexcept
    {
        return m_driveValue;
    }

    [[nodiscard]] float process(const float in) noexcept
    {
        const float filtered = m_lowpass.process(m_highpass.process(in));
        return m_drive.process(filtered) * m_makeup;
    }

    void reset() noexcept
    {
        m_highpass.reset();
        m_lowpass.reset();
    }

    /// Transfer function of the two filters at a frequency (the saturation is not linear and is left out).
    [[nodiscard]] std::complex<double> response(const double frequencyHz) const noexcept
    {
        return onePoleHighpassResponse(m_highpass.getPole(), frequencyHz, m_sampleRate) *
               onePoleLowpassResponse(m_lowpass.getPole(), frequencyHz, m_sampleRate);
    }

  private:
    [[nodiscard]] static float logInterpolate(const float from, const float to, const float t) noexcept
    {
        return from * std::pow(to / from, t);
    }

    void update() noexcept
    {
        m_highpassHz = logInterpolate(c_highpassFreeHz, c_highpassAgedHz, m_age);
        m_lowpassHz = logInterpolate(c_lowpassFreeHz, c_lowpassAgedHz, m_age);
        m_highpass.setPole(onePoleLowpassPole(m_highpassHz, m_sampleRate));
        m_lowpass.setPole(onePoleLowpassPole(m_lowpassHz, m_sampleRate));
        m_driveValue = std::max(c_minDrive, c_agedDrive * m_age);
        m_drive.setDrive(m_driveValue);
        m_makeup = 1.0f / m_drive.getSmallSignalGain();
    }

    float m_sampleRate{48000.0f};
    float m_age{0.0f};
    float m_highpassHz{c_highpassFreeHz};
    float m_lowpassHz{c_lowpassFreeHz};
    float m_driveValue{c_minDrive};
    float m_makeup{1.0f};
    OnePoleHighpass m_highpass;
    OnePoleLowpass m_lowpass;
    AtanDrive m_drive;
};

}
