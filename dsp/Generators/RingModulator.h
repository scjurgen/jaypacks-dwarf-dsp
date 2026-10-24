#pragma once

#include <algorithm>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <limits>

#include "dsp/Filters/ChebyshevBiquad.h"
#include "dsp/Generators/CutoffTrajectory.h"
#include "dsp/Generators/DissanovaCarrier.h"
#include "dsp/Numbers/Convert.h"
#include "dsp/Numbers/PanLaw.h"
#include "dsp/Parameters/ParameterSmoothing.h"

namespace jp
{

/**
 * @brief The multiplier chain of Dissanova: input, pre lowpass, product with the carrier, post lowpass, and a
 * constant-power mix with the dry input.
 *
 *   in --> pre lowpass --> x carrier --> post lowpass --> wet --+
 *   in -------------------------------------------------------> mix --> out
 *
 * The wet signal is the lowpassed input times the DissanovaCarrier, lowpassed again. Both lowpasses are
 * ChebyshevBiquad (type 1, order 4, 24 dB per octave); a cutoff at the top of their range is open and bypasses the
 * filter bit for bit, which is how they start. The pre lowpass limits the bandwidth of what enters the product (the
 * only place where aliasing can be prevented: the products of input and carrier land in the audible band after the
 * multiplier), the post lowpass is a tone control. Cutoff and ripple move by linear trajectories (the cutoff in
 * semitones, so a glide sounds even; the ripple in dB) and reach the filters every c_controlBlock (16) samples as
 * coefficient ramps of that length, so sweeps do not click and the design (double arithmetic) costs one per 16 samples
 * only while something moves.
 *
 * Mix, 0 to 100 %, is the constant-power law of constantPowerMix() with the one-pole smoothing of the other plugins;
 * the dry signal is taken before the pre lowpass, so at 0 % the output is the input, bit for bit (the dry gain is
 * exactly 1 and the wet gain exactly 0 once the smoother has settled). The chain does not flush denormals: the
 * filter tails decay through them, which the plugin adapter flushes around its run(). Real-time safe after the
 * construction of the carrier.
 */
class RingModulator
{
  public:
    static constexpr size_t c_controlBlock{16};
    static constexpr float c_smoothingMs{20.0f};
    static constexpr float c_defaultRippleDb{1.0f};
    static constexpr float c_openCutoff{std::numeric_limits<float>::max()};

    explicit RingModulator(const WaveTableBank& bank, const uint64_t seedValue = Random::c_defaultSeed)
        : m_carrier(bank, seedValue)
    {
        m_dry.setTimeMs(c_smoothingMs);
        m_wet.setTimeMs(c_smoothingMs);
        setSampleRate(48000.0f);
        setMix(100.0f);
        reset();
    }

    void setSampleRate(const float sampleRate) noexcept
    {
        m_sampleRate = sampleRate;
        m_carrier.setSampleRate(sampleRate);
        m_dry.setSampleRate(sampleRate);
        m_wet.setSampleRate(sampleRate);
        for (Lowpass* lowpass : {&m_pre, &m_post})
        {
            lowpass->filter.setSampleRate(sampleRate);
            lowpass->filter.setRampSamples(c_controlBlock);
        }
    }

    /// The carrier and the chain as a new instance finds them: 440 Hz sine, both lowpasses open, ripple 1 dB. The mix
    /// keeps the value it was set to (100 % in a new instance).
    void reset() noexcept
    {
        m_carrier.reset();
        for (Lowpass* lowpass : {&m_pre, &m_post})
        {
            lowpass->note.setValue(topNote());
            lowpass->ripple.setValue(c_defaultRippleDb);
            lowpass->filter.reset();
            lowpass->filter.set(c_openCutoff, c_defaultRippleDb, true);
            lowpass->moved = false;
        }
        m_dry.snapTo(m_dry.getTarget()); // the mix is the one that was set: only its smoothing restarts
        m_wet.snapTo(m_wet.getTarget());
        m_tick = 0;
        m_lastWet = 0.0f;
    }

    [[nodiscard]] DissanovaCarrier& carrier() noexcept
    {
        return m_carrier;
    }

    [[nodiscard]] const DissanovaCarrier& carrier() const noexcept
    {
        return m_carrier;
    }

    /// Cutoff in Hz (a value at or above 0.45 of the sample rate opens the filter, one below the floor is clamped)
    /// and ripple in dB (0.1 to 3), reached in glideSamples samples (0 or fewer: at once).
    void setPreLowpass(const float cutoffHz, const float rippleDb, const int64_t glideSamples) noexcept
    {
        setLowpass(m_pre, cutoffHz, rippleDb, glideSamples);
    }

    void setPostLowpass(const float cutoffHz, const float rippleDb, const int64_t glideSamples) noexcept
    {
        setLowpass(m_post, cutoffHz, rippleDb, glideSamples);
    }

    /// Mix in percent, 0 (dry only) to 100 (wet only), constant power, smoothed per sample.
    void setMix(const float percent) noexcept
    {
        const DryWet gains = constantPowerMix(std::clamp(percent, 0.0f, 100.0f) / 50.0f - 1.0f);
        m_dry.setTarget(gains.dry);
        m_wet.setTarget(gains.wet);
    }

    [[nodiscard]] float process(const float in) noexcept
    {
        if (m_tick == 0)
        {
            updateLowpass(m_pre);
            updateLowpass(m_post);
        }
        m_tick = m_tick + 1 == c_controlBlock ? 0 : m_tick + 1;
        advance(m_pre);
        advance(m_post);
        const float carrier = m_carrier.next();
        const float wet = m_post.filter.process(m_pre.filter.process(in) * carrier);
        m_lastWet = wet;
        return m_dry.next() * in + m_wet.next() * wet;
    }

    /// The wet signal of the last sample (before the mix).
    [[nodiscard]] float lastWet() const noexcept
    {
        return m_lastWet;
    }

    [[nodiscard]] bool preIsOpen() const noexcept
    {
        return m_pre.filter.isOpen();
    }

    [[nodiscard]] bool postIsOpen() const noexcept
    {
        return m_post.filter.isOpen();
    }

  private:
    struct Lowpass
    {
        ChebyshevBiquad filter;
        CutoffTrajectory note;   ///< the cutoff as a MIDI note number, so a glide is linear in semitones
        CutoffTrajectory ripple; ///< dB
        bool moved{false};
    };

    [[nodiscard]] float topNote() const noexcept
    {
        return frequencyToNote(ChebyshevBiquad::c_maxCutoffRatio * m_sampleRate);
    }

    [[nodiscard]] float bottomNote() const noexcept
    {
        return frequencyToNote(ChebyshevBiquad::c_minCutoffRatio * m_sampleRate);
    }

    void setLowpass(Lowpass& lowpass, const float cutoffHz, const float rippleDb, const int64_t glideSamples) noexcept
    {
        // NaN and anything at or above the top is open; below the floor is the floor
        const float targetNote = std::isnan(cutoffHz) || cutoffHz >= ChebyshevBiquad::c_maxCutoffRatio * m_sampleRate
                                     ? topNote()
                                     : std::clamp(frequencyToNote(std::max(cutoffHz, 1e-3f)), bottomNote(), topNote());
        const float targetRipple =
            std::isnan(rippleDb) ? c_defaultRippleDb
                                 : std::clamp(rippleDb, ChebyshevBiquad::c_minRippleDb, ChebyshevBiquad::c_maxRippleDb);
        lowpass.note.retarget(targetNote, glideSamples);
        lowpass.ripple.retarget(targetRipple, glideSamples);
        if (glideSamples <= 0)
        {
            lowpass.filter.set(designCutoff(lowpass), lowpass.ripple.value(), true);
            lowpass.moved = false;
        }
        else
        {
            lowpass.moved = true;
        }
    }

    /// The cutoff in Hz for the filter: the top of the range (within a tenth of a cent) means open.
    [[nodiscard]] float designCutoff(const Lowpass& lowpass) const noexcept
    {
        return lowpass.note.value() >= topNote() - 1e-3f ? c_openCutoff : noteToFrequency(lowpass.note.value());
    }

    void advance(Lowpass& lowpass) noexcept
    {
        if (lowpass.note.isGliding() || lowpass.ripple.isGliding())
        {
            static_cast<void>(lowpass.note.next());
            static_cast<void>(lowpass.ripple.next());
            lowpass.moved = true;
        }
    }

    void updateLowpass(Lowpass& lowpass) noexcept
    {
        if (lowpass.moved)
        {
            lowpass.filter.set(designCutoff(lowpass), lowpass.ripple.value());
            lowpass.moved = lowpass.note.isGliding() || lowpass.ripple.isGliding();
        }
    }

    float m_sampleRate{48000.0f};
    DissanovaCarrier m_carrier;
    Lowpass m_pre;
    Lowpass m_post;
    OnePoleSmoother m_dry;
    OnePoleSmoother m_wet;
    size_t m_tick{0};
    float m_lastWet{0.0f};
};

}
