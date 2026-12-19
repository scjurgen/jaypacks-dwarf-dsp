#pragma once

#include "plugins/ghostparts/GhostReverb.h"

namespace jp
{

/// Eigenghost: GhostReverb with its two pitch-shifting tank lines, and the port setters of these.
class EigenghostPedal : public GhostReverb<true>
{
  public:
    using GhostReverb<true>::GhostReverb;

    void setPitch1(const float semitones) noexcept
    {
        setPitch(0, semitones);
    }

    void setPitch2(const float semitones) noexcept
    {
        setPitch(1, semitones);
    }

    /// Share of the shifted signal in the two pitch lines, percent.
    void setShimmer(const float percent) noexcept
    {
        setShimmerShare(percent);
    }

    void setReverse(const float toggle) noexcept
    {
        setReverseLines(toggle);
    }
};

}
