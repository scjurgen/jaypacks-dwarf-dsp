#pragma once

#include <cmath>
#include <cstddef>
#include <cstdint>
#include <cstring>

#include "dsp/Numbers/FastTrig.h"

namespace jp
{

/**
 * @brief What the two paths of a rotary speaker share: the geometry of its two virtual mics and its base delay.
 *
 * Angles are in turns, 0 the front, midway between the mics; the left mic is at minus half the mic angle, the right one
 * at plus half. A rotor at theta = a mic's angle faces that mic.
 *
 * Both paths delay by the same base delay, the travel time over the largest horn radius plus two samples, so that the
 * horn can shorten its delay by up to that radius and the two bands of a crossover still arrive together.
 */
struct RotaryMics
{
    static constexpr float c_speedOfSound{343.f}; ///< m/s in air at 20 degrees Celsius
    static constexpr float c_maxRadius{0.3f};     ///< m

    [[nodiscard]] static size_t baseDelaySamples(const float sampleRate) noexcept
    {
        return static_cast<size_t>(std::ceil(c_maxRadius / c_speedOfSound * sampleRate)) + 2;
    }

    /// Cosine of the angle between a rotor at theta and a mic at phi, both in turns.
    [[nodiscard]] static float facing(const float theta, const float phi) noexcept
    {
        float turns = theta - phi;
        turns -= std::floor(turns + 0.5f);
        return fastSinCos(6.28318530717958647692f * turns).cosine;
    }

    /// The angle in turns that a control voltage of 0 to 10 V per turn stands for, in [0, 1); 0 for a value that is
    /// not finite. Tested on the bit pattern, so it also holds under -ffast-math.
    [[nodiscard]] static float turnsFromCv(const float volts) noexcept
    {
        uint32_t bits;
        std::memcpy(&bits, &volts, sizeof(bits));
        if ((bits & 0x7f800000u) == 0x7f800000u)
        {
            return 0.f;
        }
        const float turns = 0.1f * volts;
        const float wrapped = turns - std::floor(turns);
        return wrapped < 1.f ? wrapped : 0.f;
    }

    /// Crosstalk between the two mics: 0 leaves them alone, 1 is mono.
    static void mix(float& left, float& right, const float crosstalk) noexcept
    {
        const float scale = 1.f / (1.f + crosstalk);
        const float l = (left + crosstalk * right) * scale;
        right = (right + crosstalk * left) * scale;
        left = l;
    }
};

}
