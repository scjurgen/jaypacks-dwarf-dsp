#pragma once

#include <cmath>

namespace jp
{

/**
 * @brief Sine, cosine and arctangent as short polynomials without branches, so that a loop over
 * them is vectorised (four at a time with NEON).
 *
 * The polynomials are those of Abramowitz and Stegun, Handbook of Mathematical Functions (1964),
 * 4.3.97 (sine), 4.3.99 (cosine) and 4.4.49 (arctangent on 0 .. 1); their errors are below the
 * rounding of float.
 * @see https://en.wikipedia.org/wiki/Abramowitz_and_Stegun
 */
struct SinCos
{
    float sine;
    float cosine;
};

/// Sine and cosine of an angle within -pi .. pi (a little outside is fine).
[[nodiscard]] inline SinCos fastSinCos(const float angle) noexcept
{
    constexpr float pi = 3.14159265358979323846f;
    // fold into -pi/2 .. pi/2, where the sine stays and the cosine changes its sign
    const bool folded = std::fabs(angle) > 0.5f * pi;
    const float x = folded ? std::copysign(pi, angle) - angle : angle;
    const float x2 = x * x;
    const float sine =
        x * (1.f + x2 * (-0.1666666664f +
                         x2 * (0.0083333315f + x2 * (-0.0001984090f + x2 * (0.0000027526f - x2 * 0.0000000239f)))));
    const float cosine =
        1.f + x2 * (-0.4999999963f +
                    x2 * (0.0416666418f + x2 * (-0.0013888397f + x2 * (0.0000247609f - x2 * 0.0000002605f))));
    return {sine, folded ? -cosine : cosine};
}

/// std::atan2(y, x), -pi .. pi; 0 for (0, 0).
[[nodiscard]] inline float fastAtan2(const float y, const float x) noexcept
{
    constexpr float pi = 3.14159265358979323846f;
    const float ax = std::fabs(x);
    const float ay = std::fabs(y);
    const float high = ax > ay ? ax : ay;
    const float low = ax > ay ? ay : ax;
    const float z = low / (high > 0.f ? high : 1.f);
    const float z2 = z * z;
    float angle =
        z *
        (1.f + z2 * (-0.3333314528f +
                     z2 * (0.1999355085f +
                           z2 * (-0.1420889944f +
                                 z2 * (0.1065626393f +
                                       z2 * (-0.0752896400f +
                                             z2 * (0.0429096138f + z2 * (-0.0161657367f + z2 * 0.0028662257f))))))));
    angle = ay > ax ? 0.5f * pi - angle : angle;
    angle = x < 0.f ? pi - angle : angle;
    return std::copysign(angle, y);
}

}
