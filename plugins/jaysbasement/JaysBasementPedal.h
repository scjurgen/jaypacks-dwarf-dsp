#pragma once

#include "plugins/voiceparts/VoiceShifterPedal.h"

namespace jp
{

/// The one-voice plugin Jays Basement: VoiceShifterPedal with the port setters of its description.
/// The third output is the wet signal alone, at the Wet level, centred (not panned, no dry).
class JaysBasementPedal : public VoiceShifterPedal<1>
{
  public:
    void process(const float* const* in, float* const* out, const size_t numSamples) noexcept
    {
        VoiceShifterPedal<1>::process(in, out, numSamples, out[2]);
    }

    void setPitch1(const float semitones) noexcept
    {
        setPitch(0, semitones);
    }
    void setDelay1(const float ms) noexcept
    {
        setDelay(0, ms);
    }
    void setWet1(const float db) noexcept
    {
        setWet(0, db);
    }
    void setPan1(const float percent) noexcept
    {
        setPan(0, percent);
    }
};

}
