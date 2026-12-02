#pragma once

#include <array>
#include <cstddef>

#include "dsp/Filters/BilinearTransform.h"
#include "dsp/Filters/Biquad.h"
#include "dsp/Filters/BiquadCascade.h"

namespace jp
{

/// Jensen P10R, 8 ohm, on an IEC baffle: seven cookbook sections fitted at 48 kHz by
/// documentation/JaysBman/fit_cabinet.py to the curve of Jensen's product page
/// (documentation/JaysBman/p10r_8ohm.csv): 1.15 dB rms over 30 Hz to 8 kHz, at most 4.5 dB off
/// up to 6 kHz (the narrow dip at 1.8 kHz and the 10 dB step above it, which the sections do not
/// follow). Two resonance highpasses, the dip at 405 Hz, the broad presence region around
/// 2.7 kHz, a cut at the top of the data and two lowpasses for the fall above 4 kHz. Below 30 Hz
/// (outside the fit) and above 10 kHz the chain falls faster than the speaker. Designed at
/// another rate the sections keep their centre frequencies (the designs prewarp) and differ
/// only near Nyquist.
inline constexpr std::array<BiquadDesign, 7> c_jensenP10RSections{{
    {BiquadFilterType::HighPass, 104.6f, 1.834f, 0.0f},
    {BiquadFilterType::HighPass, 38.0f, 0.500f, 0.0f},
    {BiquadFilterType::Peak, 405.5f, 2.696f, -5.51f},
    {BiquadFilterType::Peak, 2666.8f, 1.529f, 6.45f},
    {BiquadFilterType::Peak, 10000.0f, 4.000f, -4.32f},
    {BiquadFilterType::LowPass, 4223.4f, 2.000f, 0.0f},
    {BiquadFilterType::LowPass, 9398.8f, 1.500f, 0.0f},
}};

/// The open back of the Bassman's 4x10 cabinet as a first-order highpass at this frequency. An
/// assumption, not a measurement, and the value of the Twin's (TwinCabinet.h): the baffle curve
/// has no rear wave, and an open back loses low end where the rear wave reaches the front in
/// antiphase. To be replaced by a measurement.
inline constexpr double c_bassmanOpenBackHighpassHz{80.0};

/// Number of sections of the Bassman cabinet: the speaker and the open back.
inline constexpr size_t c_bassmanCabinetSections{c_jensenP10RSections.size() + 1};

/**
 * Sets a cascade to the Fender Bassman 5F6-A's 4x10 open-back cabinet with Jensen P10R
 * speakers: the fitted speaker sections followed by the open-back highpass. The four speakers
 * are taken as one (same response, no interference between them). Call outside the audio path.
 */
inline void designBassmanCabinet(BiquadCascade<c_bassmanCabinetSections>& cascade, const float sampleRate)
{
    for (size_t i = 0; i < c_jensenP10RSections.size(); ++i)
    {
        cascade.setSection(i, designBiquad(c_jensenP10RSections[i], sampleRate));
    }
    cascade.setSection(c_jensenP10RSections.size(),
                       firstOrderHighpassSection(c_bassmanOpenBackHighpassHz, static_cast<double>(sampleRate)));
}

}
