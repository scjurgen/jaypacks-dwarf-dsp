#pragma once

namespace jp
{

/**
 * @brief One sample of a carrier source: the morph at an equal RMS and the same morph at a peak of 1.
 *
 * equalRms has no DC and the same RMS at every family, shape and pitch (the contract of a source), so the blocks
 * after a source never need to know which family it is; peakNormalised lies in [-1, 1] and is what the offset blend
 * turns into a gate: (peakNormalised + 1) / 2 lies in [0, 1].
 */
/// The RMS of every carrier source, in the units of the carrier (1 is the peak of the plateau of a gate). It is fixed
/// by a measurement (documentation/Dissanova): at 0.5 the gate of the Odd and Full families (offset 1) is on
/// average 1.14 dB louder than the ring modulator (offset 0), 0.23 to 2.98 dB over the shapes; 0.57 makes the two
/// equally loud on average, between -0.9 and +1.8 dB. The bank tables have an RMS of 0.5 of their own, which is not
/// this value.
inline constexpr float c_carrierRms{0.57f};

struct CarrierSample
{
    float equalRms{0.0f};
    float peakNormalised{0.0f};
};

}
