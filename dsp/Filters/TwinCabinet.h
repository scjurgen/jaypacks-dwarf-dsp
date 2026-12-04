#pragma once

#include <array>
#include <cmath>
#include <cstddef>

#include "dsp/Filters/Biquad.h"
#include "dsp/Filters/BiquadCascade.h"

namespace jp
{

/// Number of sections of a Twin cabinet: both cabinets run the same chain (HighPass, HighPass,
/// four Peak, LowPass, LowPass), so a switch only exchanges coefficients.
inline constexpr size_t c_twinCabinetSections{8};

/// The cabinets of the Jays Twin, in the order of the plugin's Cabinet port.
enum class TwinCabinetType : size_t
{
    Jensen = 0,
    Bludotone = 1,
};

inline constexpr size_t c_twinCabinetTypes{2};

/// A fitted cabinet: its sections and the level that puts the chain at 0 dB on the target's
/// 500 Hz to 2 kHz level.
struct TwinCabinetFit
{
    std::array<BiquadDesign, c_twinCabinetSections> sections;
    float levelDb;
};

/// A 2x12 Twin with Jensen-type speakers: the power average of four recordings of FM3 cab IRs,
/// "2x12 DOUBLE VERB" MIX (factory slots 091 and 123), R121 and M160 (the mic positions),
/// smoothed to 1/6 octave (documentation/JaysTwin/fm3_jensen.csv, fm3_target.py), fitted at
/// 48 kHz by documentation/JaysTwin/fit_cabinet.py: 0.94 dB rms over 35 Hz to 8 kHz (worst
/// 4.75 dB at 7.1 kHz, where the target is jagged), 1.62 dB rms to 16 kHz (worst 8.0 dB at
/// 16 kHz, 40 dB down). Two highpasses for the deep low end (-10 dB near 34 Hz), peaks for the
/// bass hump at 83 Hz and the plateau at 350 Hz, the dip at 1.6 kHz and the presence near
/// 4 kHz, two lowpasses for the fall above 4 kHz. Designed at another rate the sections keep
/// their centre frequencies (the designs prewarp) and differ only near Nyquist.
inline constexpr TwinCabinetFit c_twinJensen{{{
                                                 {BiquadFilterType::HighPass, 47.6f, 1.107f, 0.0f},
                                                 {BiquadFilterType::HighPass, 22.3f, 1.406f, 0.0f},
                                                 {BiquadFilterType::Peak, 82.6f, 1.456f, 6.46f},
                                                 {BiquadFilterType::Peak, 347.4f, 0.933f, 7.22f},
                                                 {BiquadFilterType::Peak, 1607.4f, 5.528f, -5.96f},
                                                 {BiquadFilterType::Peak, 3860.0f, 0.814f, 8.64f},
                                                 {BiquadFilterType::LowPass, 3000.0f, 0.795f, 0.0f},
                                                 {BiquadFilterType::LowPass, 16064.6f, 0.500f, 0.0f},
                                             }},
                                             -4.00f};

/// A Bludotone open oval-back 2x12 with two Austin Speaker Works speakers (in Fractal's words "special
/// Bludotone-designed KTS-style"; not a Fender cabinet): the power average of four recordings of FM3 cab IRs,
/// "2x12 Bludo ASW 57" A, B, B Off-axis and D, smoothed to 1/6 octave
/// (documentation/JaysTwin/fm3_bludotone.csv), fitted like the Jensen: 1.07 dB rms over 35 Hz
/// to 8 kHz (worst 4.38 dB at 1.4 kHz, a narrow dip), 1.12 dB rms to 16 kHz. Two highpasses
/// for the earlier low cut (-10 dB near 60 Hz), the notch at 115 Hz against the hump at 155 Hz,
/// the peak at 790 Hz, the dip at 6.8 kHz and two lowpasses that leave the shelf at 8 to
/// 10 kHz (about -16 dB).
inline constexpr TwinCabinetFit c_twinBludotone{{{
                                                    {BiquadFilterType::HighPass, 85.6f, 0.978f, 0.0f},
                                                    {BiquadFilterType::HighPass, 44.0f, 0.606f, 0.0f},
                                                    {BiquadFilterType::Peak, 115.0f, 4.627f, -15.0f},
                                                    {BiquadFilterType::Peak, 155.4f, 1.830f, 14.26f},
                                                    {BiquadFilterType::Peak, 786.9f, 6.841f, 5.30f},
                                                    {BiquadFilterType::Peak, 6834.0f, 5.123f, -14.91f},
                                                    {BiquadFilterType::LowPass, 5251.5f, 1.641f, 0.0f},
                                                    {BiquadFilterType::LowPass, 10898.3f, 0.899f, 0.0f},
                                                }},
                                                -2.06f};

[[nodiscard]] inline const TwinCabinetFit& twinCabinetFit(const TwinCabinetType type) noexcept
{
    return type == TwinCabinetType::Bludotone ? c_twinBludotone : c_twinJensen;
}

/// The sections of a Twin cabinet at a sample rate, with the fit's level folded into the first
/// section's numerator.
using TwinCabinetDesign = std::array<BiquadSection, c_twinCabinetSections>;

[[nodiscard]] inline TwinCabinetDesign designTwinCabinet(const TwinCabinetType type, const float sampleRate)
{
    const TwinCabinetFit& fit = twinCabinetFit(type);
    TwinCabinetDesign design{};
    for (size_t i = 0; i < c_twinCabinetSections; ++i)
    {
        design[i] = designBiquad(fit.sections[i], sampleRate);
    }
    const auto level = static_cast<float>(std::pow(10.0, static_cast<double>(fit.levelDb) / 20.0));
    design[0].b0 *= level;
    design[0].b1 *= level;
    design[0].b2 *= level;
    return design;
}

/**
 * Sets a cascade to a 2x12 open-back Twin cabinet. The measured curves hold the speakers, the
 * open back, the microphones and the room, so there is no separate open-back section; the two
 * speakers are one response. Real-time safe (copies coefficients, keeps the state: reset the
 * cascade after a switch).
 */
inline void setTwinCabinet(BiquadCascade<c_twinCabinetSections>& cascade, const TwinCabinetDesign& design) noexcept
{
    for (size_t i = 0; i < c_twinCabinetSections; ++i)
    {
        cascade.setSection(i, design[i]);
    }
}

}
