#pragma once

#include "plugins/ghostparts/GhostReverb.h"

namespace jp
{

/// Strangers Ghost: GhostReverb with plain tank lines and the aux input, and the port setters of the latter.
/// process() takes three inputs: left, right, aux.
class StrangersGhostPedal : public GhostReverb<false>
{
  public:
    using GhostReverb<false>::GhostReverb;

    /// Aux level in dB, muted at c_muteDb.
    void setAuxLevel(const float db) noexcept
    {
        setAuxGain(db);
    }

    /// Where the aux enters: c_auxPredelay, c_auxDiffuser or c_auxTank.
    void setAuxInto(const float value) noexcept
    {
        setAuxPoint(value);
    }
};

}
