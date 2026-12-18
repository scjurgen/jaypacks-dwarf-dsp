#pragma once

#include <array>

#include "plugins/voiceparts/FourVoicePorts.h"
#include "plugins/voiceparts/VoiceShifterPedal.h"

namespace jp
{

/**
 * @brief The four-voice plugin Khans Voice: VoiceShifterPedal with delay lines for 1/1 at 40 bpm
 * (6 s), its own defaults (-3, -5, -8, -10 semitones spread across the image, -6 dB each, dry at
 * 0 dB) and the port setters of its description.
 */
class KhansVoicePedal : public FourVoicePorts<VoiceShifterPedal<4, 6000>>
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
    void setPitch2(const float semitones) noexcept
    {
        setPitch(1, semitones);
    }
    void setPitch3(const float semitones) noexcept
    {
        setPitch(2, semitones);
    }
    void setPitch4(const float semitones) noexcept
    {
        setPitch(3, semitones);
    }
};

}
