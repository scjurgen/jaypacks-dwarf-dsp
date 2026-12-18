#pragma once

#include <array>

#include "plugins/voiceparts/VoiceShifterPedal.h"

namespace jp
{

/**
 * @brief The four-voice plugin Khans Voice: VoiceShifterPedal with delay lines for 1/1 at 40 bpm
 * (6 s), its own defaults (-3, -5, -8, -10 semitones spread across the image, -6 dB each, dry at
 * 0 dB) and the port setters of its description.
 */
class KhansVoicePedal : public VoiceShifterPedal<4, 6000>
{
  public:
    KhansVoicePedal()
    {
        constexpr std::array<float, 4> pitches{-3.f, -5.f, -8.f, -10.f};
        constexpr std::array<float, 4> pans{-60.f, -20.f, 20.f, 60.f};
        for (size_t v = 0; v < pitches.size(); ++v)
        {
            setPitch(v, pitches[v]);
            setPan(v, pans[v]);
            setWet(v, -6.f);
        }
        setDry(0.f);
        reset();
    }

    void setPitch1(const float semitones) noexcept
    {
        setPitch(0, semitones);
    }
    void setOn1(const float on) noexcept
    {
        setVoice(0, on);
    }
    void setDelay1(const float ms) noexcept
    {
        setDelay(0, ms);
    }
    void setSync1(const float index) noexcept
    {
        setSync(0, index);
    }
    void setWet1(const float db) noexcept
    {
        setWet(0, db);
    }
    void setPan1(const float percent) noexcept
    {
        setPan(0, percent);
    }
    void setPitch2(const float semitones) noexcept
    {
        setPitch(1, semitones);
    }
    void setOn2(const float on) noexcept
    {
        setVoice(1, on);
    }
    void setDelay2(const float ms) noexcept
    {
        setDelay(1, ms);
    }
    void setSync2(const float index) noexcept
    {
        setSync(1, index);
    }
    void setWet2(const float db) noexcept
    {
        setWet(1, db);
    }
    void setPan2(const float percent) noexcept
    {
        setPan(1, percent);
    }
    void setPitch3(const float semitones) noexcept
    {
        setPitch(2, semitones);
    }
    void setOn3(const float on) noexcept
    {
        setVoice(2, on);
    }
    void setDelay3(const float ms) noexcept
    {
        setDelay(2, ms);
    }
    void setSync3(const float index) noexcept
    {
        setSync(2, index);
    }
    void setWet3(const float db) noexcept
    {
        setWet(2, db);
    }
    void setPan3(const float percent) noexcept
    {
        setPan(2, percent);
    }
    void setPitch4(const float semitones) noexcept
    {
        setPitch(3, semitones);
    }
    void setOn4(const float on) noexcept
    {
        setVoice(3, on);
    }
    void setDelay4(const float ms) noexcept
    {
        setDelay(3, ms);
    }
    void setSync4(const float index) noexcept
    {
        setSync(3, index);
    }
    void setWet4(const float db) noexcept
    {
        setWet(3, db);
    }
    void setPan4(const float percent) noexcept
    {
        setPan(3, percent);
    }
};

}
