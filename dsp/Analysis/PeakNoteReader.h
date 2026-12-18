#pragma once

#include <algorithm>
#include <cmath>
#include <cstddef>

#include "dsp/Numbers/Convert.h"

namespace jp
{

/// Values of PeakNoteReader; documentation/PeakPitch/ shows what they do.
struct PeakNoteReaderSettings
{
    float minHz{70.f};            ///< lower peaks are ignored
    float maxHz{1500.f};          ///< a note above this is not read
    float strongestMaxHz{5000.f}; ///< the strongest peak is looked for up to here
    float windowDb{10.f};         ///< a peak this far under the strongest still counts
    float gateDb{-50.f};          ///< strongest peak below this (dBFS amplitude): no note
    float holdSemitones{0.65f};   ///< a reading this close to the held note keeps it
    size_t confirmHops{5};        ///< readings of the same new note before it is taken
};

/**
 * @brief Reads the note name of a monophonic signal from the spectral peaks of one analysis frame after the other.
 *
 * The reading is the lowest peak that is within windowDb of the strongest one. That is the fundamental or, when the
 * fundamental is weak, the 2nd harmonic: the note is right in name but may be an octave high, which is enough to
 * choose an interval of a scale. A 3rd harmonic that stands more than windowDb above both reads a fifth high. A wider
 * window takes more of what is not the note: on a bend the bending finger touches the next string, which sounds 11 to
 * 15 dB under the played one. The window must also stay under the first side lobe of the analysis window (-31 dB for
 * Hann). Low notes, whose harmonics are closer together than the main lobe, are read with an error from their
 * neighbours.
 *
 * When a stronger peak stands an octave above (within 2 semitones) the lowest one, it is read instead: the same
 * name, and on low notes a weak fundamental is pulled off its frequency by that very peak.
 *
 * The held note changes when confirmHops readings in a row name the same new note and each is more than
 * holdSemitones from the held one. 5 hops take 13 ms and keep nearly all the mixed frames of a note change from
 * naming a third note (documentation/PeakPitch/). A frame without a reading (gate, range) holds the note. Notes are
 * MIDI numbers with A4 = 69 = 440 Hz.
 *
 * Source: anything with peakCount() and peak(i) giving frequency (radians per sample) and power (squared
 * amplitude), as PhaseVocoderPitchShifter does. Real-time safe; no allocation.
 */
class PeakNoteReader
{
  public:
    static constexpr int c_none{-1};

    explicit PeakNoteReader(const float sampleRate = 48000.f, const PeakNoteReaderSettings& settings = {}) noexcept
        : m_settings(settings)
        , m_window(std::pow(10.f, -settings.windowDb / 10.f))
        , m_gate(std::pow(10.f, settings.gateDb / 10.f))
    {
        setSampleRate(sampleRate);
    }

    void setSampleRate(const float sampleRate) noexcept
    {
        m_hzPerRadian = sampleRate / 6.28318530717958647693f;
    }

    void reset() noexcept
    {
        m_note = c_none;
        m_candidate = c_none;
        m_count = 0;
        m_reading = static_cast<float>(c_none);
    }

    /// Takes the peaks of one frame; returns the held note, or c_none before the first one.
    template <typename Source>
    int update(const Source& source) noexcept
    {
        m_reading = read(source);
        if (m_reading < 0.f ||
            (m_note != c_none && std::abs(m_reading - static_cast<float>(m_note)) <= m_settings.holdSemitones))
        {
            m_count = 0;
            return m_note;
        }
        const auto note = static_cast<int>(std::lround(m_reading));
        m_count = note == m_candidate && m_count > 0 ? m_count + 1 : 1;
        m_candidate = note;
        if (m_count >= m_settings.confirmHops)
        {
            m_note = note;
            m_count = 0;
        }
        return m_note;
    }

    [[nodiscard]] int note() const noexcept
    {
        return m_note;
    }

    /// The reading of the last frame as a fractional MIDI note, negative without one.
    [[nodiscard]] float reading() const noexcept
    {
        return m_reading;
    }

  private:
    template <typename Source>
    [[nodiscard]] float read(const Source& source) const noexcept
    {
        const size_t count = source.peakCount();
        float strongest = 0.f;
        for (size_t i = 0; i < count; ++i)
        {
            const auto peak = source.peak(i);
            const float hz = peak.frequency * m_hzPerRadian;
            if (hz >= m_settings.minHz && hz <= m_settings.strongestMaxHz)
            {
                strongest = std::max(strongest, peak.power);
            }
        }
        if (strongest < m_gate)
        {
            return static_cast<float>(c_none);
        }
        float lowest = m_settings.strongestMaxHz;
        for (size_t i = 0; i < count; ++i)
        {
            const auto peak = source.peak(i);
            const float hz = peak.frequency * m_hzPerRadian;
            if (hz >= m_settings.minHz && hz < lowest && peak.power >= strongest * m_window)
            {
                lowest = hz;
            }
        }
        if (lowest > m_settings.maxHz)
        {
            return static_cast<float>(c_none);
        }
        // a stronger peak an octave up names the same note and is disturbed less by its neighbours
        float chosen = lowest;
        float power = 0.f;
        for (size_t i = 0; i < count; ++i)
        {
            const auto peak = source.peak(i);
            const float hz = peak.frequency * m_hzPerRadian;
            const bool octave = hz > lowest * c_octaveFrom && hz < lowest * c_octaveTo;
            if ((hz == lowest || octave) && peak.power > power)
            {
                chosen = hz;
                power = peak.power;
            }
        }
        return frequencyToNote(chosen);
    }

    static constexpr float c_octaveFrom{1.782f}; // 2 minus and plus 2 semitones
    static constexpr float c_octaveTo{2.245f};

    PeakNoteReaderSettings m_settings;
    float m_window; // power ratios
    float m_gate;
    float m_hzPerRadian{1.f};
    int m_note{c_none};
    int m_candidate{c_none};
    size_t m_count{0};
    float m_reading{static_cast<float>(c_none)};
};

}
