#pragma once

#include <algorithm>
#include <array>
#include <cmath>
#include <cstddef>

#include "dsp/Filters/TwinCabinet.h"
#include "dsp/Filters/VolumeBright.h"
#include "dsp/NonLinear/KorenTube.h"
#include "dsp/NonLinear/PushPullPowerStage.h"
#include "dsp/NonLinear/TriodeStage.h"
#include "dsp/Reverbs/SpringReverb.h"

namespace jp
{

/**
 * @brief The component values, constants and pure functions of a Fender Twin Reverb (AB763, vibrato channel), in
 * volts, shared by TwinPreampBlock, TwinSpringTankBlock and TwinPowerCabBlock. A struct of statics.
 *
 * The values are those of JaysTwinPedal (its brief has the circuit and the reasoning behind each value); they are
 * kept apart so that the three blocks, cut at V2B's plate and at V4B's grid node, give the amp of JaysTwinPedal when
 * chained. Between blocks that live in different plugins the signal is the circuit's voltage over c_lineVolts.
 */
struct TwinCircuit
{
    static constexpr float c_smoothingMs{20.0f};
    static constexpr size_t c_designInterval{16};
    static constexpr float c_buildRate{48000.0f};
    static constexpr float c_inputVolts{1.0f};
    /// Volts per full scale between the plugins: at Gain 3 V2B's plate swings 24.07 dB above the input for the test
    /// chord (peak 3.85 V for 0.239 at the input), so 16 makes the preamp's defaults as loud as its input. A power of
    /// two: scaling by it and back is exact.
    static constexpr float c_lineVolts{16.0f};
    static constexpr float c_potAtGainZero{0.5f / 9.0f};
    static constexpr float c_elevenGain{1.5f};
    static constexpr float c_maxGain{11.0f};
    /// Output trim per cabinet (Jensen, Bludotone): the amp's defaults (Reverb 0) as loud as its input.
    static constexpr std::array<float, c_twinCabinetTypes> c_outputDb{-42.3f, -43.0f};

    /// The reverb quality setting, in the order of the plugins' port.
    enum class ReverbQuality : size_t
    {
        Off = 0,
        Econ = 1,
        High = 2,
    };
    static constexpr size_t c_reverbQualities{3};
    /// Allpass sections per spring: High as Gamper et al.'s calibrated spring, Econ half.
    static constexpr size_t c_highSections{100};
    static constexpr size_t c_econSections{50};
    static constexpr size_t c_halfbandTaps{23};
    static constexpr double c_halfbandAttenuationDb{90.0};
    static constexpr float c_econTrimDb{-0.8f};
    static constexpr size_t c_springTypes{3};
    /// Tank output volts per volt on the reverb transformer's secondary, set by the author's listening.
    static constexpr float c_tankGain{0.00309f};
    /// Secondary volts per primary volt of the 125A20B (25k:8 ohm).
    static constexpr float c_turnsRatio{0.01788854f};

    /// Input diffuser: J. Dattorro, "Effect Design, Part 1", JAES 1997, figure 1 (lengths in samples at his
    /// 29761 Hz, gains), lengths times c_diffuserStretch.
    static constexpr size_t c_diffuserStages{4};
    static constexpr float c_dattorroRate{29761.0f};
    static constexpr std::array<float, c_diffuserStages> c_diffuserDattorroSamples{142.0f, 107.0f, 379.0f, 277.0f};
    static constexpr std::array<float, c_diffuserStages> c_diffuserGains{0.75f, 0.75f, 0.625f, 0.625f};
    static constexpr float c_diffuserStretch{2.0f};

    // AB763 values (ohm, farad, volt); see JaysTwinPedal.
    static constexpr double c_volumePot{1e6};
    static constexpr double c_mixResistor{220e3};
    static constexpr double c_mixShare{0.5};
    static constexpr double c_inverterGridLeak{1e6};
    static constexpr double c_inverterCap{1e-9};
    static constexpr double c_preampSupply{410.0};
    static constexpr double c_wiperResistanceAtSeven{200e3};
    static constexpr double c_screenSupply{458.0};
    static constexpr double c_sendCap{1.0 / (1.0 / 22e-9 + 1.0 / 500e-12)};
    static constexpr double c_driverGridLeak{1e6};
    static constexpr double c_reverbPrimary{25e3};
    static constexpr double c_reverbSecondary{8.0};
    static constexpr double c_tankOutput{2250.0};
    static constexpr double c_recoveryGridLeak{220e3};
    static constexpr double c_returnCap{3e-9};
    static constexpr double c_reverbPot{100e3};
    static constexpr double c_reverbAttenuation{470e3};
    /// V4B's source resistance over the return's 470k: the wiper's weight against V2B's plate at the grid node.
    static constexpr float c_returnWeight{static_cast<float>((3.3e6 + 32.2e3) / c_reverbAttenuation)};

    [[nodiscard]] static TriodeStageCircuit v2aCircuit() noexcept
    {
        return {{Koren::c_12AX7, c_preampSupply, 100e3, 1.5e3, 1, 100e3}, 25e-6, {0.0, 1.0, 1e6, 68e3, 0.0}, 20.0};
    }

    [[nodiscard]] static TriodeStageCircuit v2bCircuit() noexcept
    {
        return {{Koren::c_12AX7, c_preampSupply, 100e3, 820.0, 2, 88e3},
                25e-6,
                {c_wiperResistanceAtSeven, 1.0, 1e9, 0.0, 0.0},
                40.0};
    }

    [[nodiscard]] static TriodeStageCircuit driverCircuit() noexcept
    {
        return {{Koren::c_12AT7, c_screenSupply, 1.0, 2.2e3, 2, 2.0 * c_reverbPrimary},
                25e-6,
                {32.2e3, c_sendCap, c_driverGridLeak, 0.0, 0.0},
                400.0};
    }

    [[nodiscard]] static TriodeStageCircuit recoveryCircuit() noexcept
    {
        return {{Koren::c_12AX7, c_preampSupply, 100e3, 820.0, 2, 1.0 / (1.0 / 100e3 + 1.0 / c_reverbPot)},
                25e-6,
                {c_tankOutput, 1.0, c_recoveryGridLeak, 0.0, 0.0},
                20.0};
    }

    [[nodiscard]] static TriodeStageCircuit v4bCircuit() noexcept
    {
        return {{Koren::c_12AX7, c_preampSupply, 100e3, 820.0, 2, 81e3},
                25e-6,
                {3.3e6 + 32.2e3, 22e-9, 149.9e3, 0.0, 0.0},
                400.0};
    }

    [[nodiscard]] static PushPullPowerStageCircuit powerCircuit() noexcept
    {
        return {{Koren::c_12AT7, 450.0, 82e3, 100e3, 470.0, 22e3, 47.0, 129e3},
                {Koren::c_6L6GC, 460.0, 458.0, -52.0, 2000.0, 4.0, 2},
                0.1e-6,
                220e3,
                1.5e3,
                820.0,
                47.0,
                40.0,
                500.0};
    }

    /// Plate resistance in parallel with the plate resistor, at the stage's operating point.
    [[nodiscard]] static double plateOutputResistance(const Koren::CommonCathode& stage)
    {
        const auto op = Koren::operatingPoint(stage);
        const double rp = Koren::plateResistance(stage.tube, op.plate - op.cathode, -op.cathode);
        return 1.0 / (1.0 / rp + 1.0 / stage.plateResistor);
    }

    /// Gain knob value 0 to 11 as travel 0 to 1.1 (1 at 10).
    [[nodiscard]] static float gainTravel(const float value) noexcept
    {
        return std::clamp(value, 0.0f, c_maxGain) / 10.0f;
    }

    /// Position of the volume pot (0 to 1) for a travel; it ends at 10.
    [[nodiscard]] static float potForTravel(const float travel) noexcept
    {
        return c_potAtGainZero + (1.0f - c_potAtGainZero) * std::min(travel, 1.0f);
    }

    /// Voltage gain of the volume pot (audio taper, and the drive beyond 10) for a travel.
    [[nodiscard]] static float volumeForTravel(const float travel) noexcept
    {
        const auto taper = static_cast<float>(audioTaper(static_cast<double>(potForTravel(travel))));
        const float beyondTen = std::max(travel - 1.0f, 0.0f) * 10.0f;
        return taper * std::pow(c_elevenGain, beyondTen);
    }

    /// Knob value 0 to 10 as travel 0 to 1.
    [[nodiscard]] static float knob(const float value) noexcept
    {
        return std::clamp(value, 0.0f, 10.0f) / 10.0f;
    }

    /// Length in samples of a diffuser stage at a sample rate.
    [[nodiscard]] static size_t diffuserLength(const size_t stage, const float sampleRate) noexcept
    {
        return static_cast<size_t>(
            std::lround(c_diffuserDattorroSamples[stage] * c_diffuserStretch * sampleRate / c_dattorroRate));
    }

    /// The tank of a spring type with sections allpass sections per spring: 0 two springs, 1 three springs, 2 one
    /// spring (Gamper et al.'s KA-1210 spring; the second 7 % longer with fC 5 % lower, the third 7 % shorter with
    /// fC 5 % higher), every round trip times roundTripScale.
    [[nodiscard]] static SpringReverb::Tank springType(const size_t type, const size_t sections,
                                                       const float roundTripScale = 1.0f) noexcept
    {
        SpringReverb::Spring first{};
        first.lowSections = sections;
        first.highSections = 0;
        first.roundTripSeconds *= roundTripScale;
        SpringReverb::Spring longer = first;
        longer.roundTripSeconds = first.roundTripSeconds * 1.07f;
        longer.transitionHz = first.transitionHz * 0.95f;
        SpringReverb::Spring shorter = first;
        shorter.roundTripSeconds = first.roundTripSeconds * 0.93f;
        shorter.transitionHz = first.transitionHz * 1.05f;
        SpringReverb::Tank tank{};
        tank.springs = {first, longer, shorter, first};
        tank.springCount = type == 0 ? 2 : (type == 1 ? 3 : 1);
        return tank;
    }

    /// Decay of the tank: T60 at low frequencies, the papers' undamped fC, the wide-band series 1.3 times longer.
    [[nodiscard]] static SpringReverb::Decay springDecay(const float seconds) noexcept
    {
        return {seconds, 1.0f, 1.3f};
    }

    /// Clamped, rounded index of an enumeration port value.
    [[nodiscard]] static size_t choice(const float value, const size_t count) noexcept
    {
        return static_cast<size_t>(std::clamp(std::lround(value), 0L, static_cast<long>(count) - 1));
    }
};

}
