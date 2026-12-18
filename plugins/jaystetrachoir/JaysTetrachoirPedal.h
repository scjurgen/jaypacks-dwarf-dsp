#pragma once

#include <algorithm>
#include <array>
#include <cmath>
#include <cstddef>

#include "dsp/Analysis/PeakNoteReader.h"
#include "dsp/Numbers/ScaleInterval.h"
#include "plugins/voiceparts/FourVoicePorts.h"
#include "plugins/voiceparts/VoiceShifterPedal.h"

namespace jp
{

/**
 * @brief Shifts of four voices as scale intervals from the played note (VoiceShifterPedal's Shifts).
 *
 * PeakNoteReader reads the note from the peaks of the frame that is about to be shifted, scaleInterval() gives
 * each voice its shift. A note outside the scale, and silence, keep the shifts of the last note of the scale; before
 * the first one, and after a change of key or scale that leaves it outside, they are those of the key note.
 */
class ScaleShifts
{
  public:
    static constexpr size_t c_voices{4};

    void setSampleRate(const float sampleRate) noexcept
    {
        m_reader.setSampleRate(sampleRate);
    }

    void reset() noexcept
    {
        m_reader.reset();
        m_note = PeakNoteReader::c_none;
    }

    void setKey(const int key) noexcept
    {
        m_key = std::clamp(key, 0, 11);
    }
    void setScale(const int scale) noexcept
    {
        m_scale = static_cast<Scale>(std::clamp(scale, 0, static_cast<int>(c_scaleCount) - 1));
    }
    void setSteps(const size_t v, const int steps) noexcept
    {
        m_steps[v] = steps;
    }
    void setJust(const bool just) noexcept
    {
        m_just = just;
    }

    template <typename Set>
    void apply(Set&& set) noexcept
    {
        const bool known = m_note != PeakNoteReader::c_none && inScale(m_note);
        const int note = known ? m_note : 60 + m_key;
        for (size_t v = 0; v < c_voices; ++v)
        {
            set(v, *scaleInterval(note, m_key, m_scale, m_steps[v], m_just));
        }
    }

    template <typename Shifter, typename Set>
    void update(const Shifter& shifter, Set&& set) noexcept
    {
        const int note = m_reader.update(shifter);
        if (note != PeakNoteReader::c_none && inScale(note))
        {
            m_note = note;
        }
        apply(set);
    }

  private:
    [[nodiscard]] bool inScale(const int note) const noexcept
    {
        return scaleInterval(note, m_key, m_scale, 0).has_value();
    }

    PeakNoteReader m_reader;
    std::array<int, c_voices> m_steps{2, 4, -7, -3};
    int m_key{0};
    Scale m_scale{Scale::Major};
    bool m_just{false};
    int m_note{PeakNoteReader::c_none};
};

/**
 * @brief The harmonizer Jays Tetrachoir: VoiceShifterPedal with ScaleShifts, delay lines for 1/1 at 40 bpm (6 s),
 * its own defaults (a third and a fifth above, an octave below, the fourth voice off; -6 dB each, dry at 0 dB) and
 * the port setters of its description. An interval port counts 0 to 14, 7 being unison.
 */
class JaysTetrachoirPedal : public FourVoicePorts<VoiceShifterPedal<4, 6000, ScaleShifts>>
{
  public:
    JaysTetrachoirPedal()
    {
        constexpr std::array<float, 4> pans{-60.f, -20.f, 20.f, 60.f};
        for (size_t v = 0; v < pans.size(); ++v)
        {
            setPan(v, pans[v]);
            setWet(v, -6.f);
        }
        setVoice(3, 0.f);
        setDry(0.f);
        reset();
    }

    void setKey(const float key) noexcept
    {
        m_shifts.setKey(static_cast<int>(std::lround(key)));
    }
    void setScale(const float scale) noexcept
    {
        m_shifts.setScale(static_cast<int>(std::lround(scale)));
    }
    void setJust(const float on) noexcept
    {
        m_shifts.setJust(on > 0.5f);
    }
    void setInterval1(const float index) noexcept
    {
        setInterval(0, index);
    }
    void setInterval2(const float index) noexcept
    {
        setInterval(1, index);
    }
    void setInterval3(const float index) noexcept
    {
        setInterval(2, index);
    }
    void setInterval4(const float index) noexcept
    {
        setInterval(3, index);
    }

  private:
    void setInterval(const size_t v, const float index) noexcept
    {
        m_shifts.setSteps(v, static_cast<int>(std::lround(index)) - c_scaleSteps);
    }
};

}
