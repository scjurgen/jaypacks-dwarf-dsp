#pragma once

#include <array>
#include <cstddef>
#include <cstdint>

#include "dsp/Generators/RingModulator.h"
#include "dsp/Numbers/Random.h"
#include "dsp/Wavetables/WaveTableBank.h"

namespace jp
{

/**
 * @brief The DSP of Dissanova: a RingModulator with the settings a script makes, in the units of its commands.
 *
 * The engine knows nothing of scripts and clocks: the pedal applies the commands at their samples, the engine moves
 * the values. Every continuous setter takes the glide in samples (0 or fewer: at once); the frequency and the lowpass
 * cutoffs glide linear in semitones, the shape, the offset and the ripple linearly in their own units. Values are
 * limited to their ranges (the script layer clamps them first and says so in the log; the engine also limits them to
 * the sample rate of the host: the carrier to a quarter of it, the lowpass cutoffs from 0.00125 to 0.45 of it).
 *
 * A script that has been loaded starts from setScriptDefaults(): the carrier a sine at 440 Hz of the Odd family, shape
 * 0, offset 0, no drift, both lowpasses open with a ripple of 1 dB. The values move there with short glides, so a
 * change of script does not click, and the Mix is not touched (it is a control of the plugin). The carrier's phase,
 * its noise and the filter states are those of the running audio.
 *
 * The wavetable bank is shared and must outlive the engine. Construction allocates (the tables of the sources);
 * nothing after it does. Real-time safe.
 */
class DissanovaEngine
{
  public:
    static constexpr float c_defaultFrequency{CarrierFrequencyPath::c_defaultFrequency};
    static constexpr float c_defaultRippleDb{RingModulator::c_defaultRippleDb};
    /// The glide of the defaults a new script starts from, in seconds.
    static constexpr float c_defaultGlideSeconds{0.02f};

    explicit DissanovaEngine(const WaveTableBank& bank, const uint64_t seedValue = Random::c_defaultSeed)
        : m_ring(bank, seedValue)
    {
    }

    void setSampleRate(const float sampleRate) noexcept
    {
        m_sampleRate = sampleRate;
        m_ring.setSampleRate(sampleRate);
    }

    /// Back to the state of a new instance: the carrier restarts (phase, noise, drift), the filters are cleared. The
    /// mix is the one that was set.
    void reset() noexcept
    {
        m_ring.reset();
    }

    /// The settings a new script starts from, reached with short glides.
    void setScriptDefaults() noexcept
    {
        const auto glide = static_cast<int64_t>(c_defaultGlideSeconds * m_sampleRate);
        DissanovaCarrier& carrier = m_ring.carrier();
        static_cast<void>(carrier.setFrequency(c_defaultFrequency, glide));
        carrier.setFamily(CarrierFamily::Odd);
        carrier.setShape(0.0f, glide);
        carrier.setDcOffset(0.0f, glide);
        carrier.setDrift(0.0f, CarrierFrequencyPath::c_defaultDriftRate);
        m_ring.setPreLowpass(RingModulator::c_openCutoff, c_defaultRippleDb, glide);
        m_ring.setPostLowpass(RingModulator::c_openCutoff, c_defaultRippleDb, glide);
    }

    /// Mix in percent, 0 (dry only) to 100 (wet only), constant power.
    void setMix(const float percent) noexcept
    {
        m_ring.setMix(percent);
    }

    // --- what the commands of a script do ---

    void frequency(const float hz, const int64_t glideSamples) noexcept
    {
        static_cast<void>(m_ring.carrier().setFrequency(hz, glideSamples));
    }

    /// The family as the Family constants number them (0 Odd, 1 Full, 2 Pulse, 3 Noise); another value changes nothing.
    void family(const float index) noexcept
    {
        const auto value = static_cast<long>(index + 0.5f);
        if (value >= 0 && value < static_cast<long>(DissanovaCarrier::c_familyCount))
        {
            m_ring.carrier().setFamily(static_cast<CarrierFamily>(value));
        }
    }

    /// The shape in percent, 0 to 100.
    void shape(const float percent, const int64_t glideSamples) noexcept
    {
        m_ring.carrier().setShape(percent * 0.01f, glideSamples);
    }

    void dcOffset(const float offset, const int64_t glideSamples) noexcept
    {
        m_ring.carrier().setDcOffset(offset, glideSamples);
    }

    void preLowpass(const float cutoffHz, const float rippleDb, const int64_t glideSamples) noexcept
    {
        m_ring.setPreLowpass(cutoffHz, rippleDb, glideSamples);
    }

    void postLowpass(const float cutoffHz, const float rippleDb, const int64_t glideSamples) noexcept
    {
        m_ring.setPostLowpass(cutoffHz, rippleDb, glideSamples);
    }

    void resetPhase() noexcept
    {
        m_ring.carrier().resetPhase();
    }

    void drift(const float depthSemitones, const float rateHz) noexcept
    {
        m_ring.carrier().setDrift(depthSemitones, rateHz);
    }

    /// Processes numSamples samples; in place (in == out) is allowed.
    void process(const float* in, float* out, const size_t numSamples) noexcept
    {
        for (size_t i = 0; i < numSamples; ++i)
        {
            out[i] = m_ring.process(in[i]);
        }
    }

    // --- for tests and tools ---

    [[nodiscard]] const RingModulator& ring() const noexcept
    {
        return m_ring;
    }

    /// The carrier frequency in Hz at the last sample.
    [[nodiscard]] float carrierFrequency() const noexcept
    {
        return m_ring.carrier().frequency();
    }

    /// The frequency the carrier has right now, including a command that was applied after the last sample (the
    /// carrier's own frequency() is that of the last sample).
    [[nodiscard]] float carrierFrequencyNow() const noexcept
    {
        return m_ring.carrier().frequencyPath().frequency();
    }

    [[nodiscard]] float carrierShape() const noexcept
    {
        return m_ring.carrier().shape();
    }

    [[nodiscard]] float carrierOffset() const noexcept
    {
        return m_ring.carrier().dcOffset();
    }

    [[nodiscard]] CarrierFamily carrierFamily() const noexcept
    {
        return m_ring.carrier().family();
    }

  private:
    float m_sampleRate{48000.0f};
    RingModulator m_ring;
};

}
