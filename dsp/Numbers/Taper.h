#pragma once

#include <cmath>

#include "dsp/Synthesizer/MpeCurve.h"

namespace jp
{

/// How a position from 0 to 1 moves a frequency from one end of a sweep to the other.
enum class Taper
{
    Linear,       ///< equal steps in Hz
    Log,          ///< equal frequency ratios
    LogSlowStart, ///< ratios, the position squared
    LogFastStart, ///< ratios, the square root of the position
    LogS,         ///< ratios, slow at both ends (smoothstep)
    Square,       ///< Hz, the position squared
    SquareRoot,   ///< Hz, the square root of the position
};

inline constexpr int c_taperCount{7};

/// The position bent by the taper, 0 to 1 with both ends fixed; t is clamped to [0, 1].
[[nodiscard]] inline float taperShape(const Taper taper, const float t) noexcept
{
    const float position = curveOf(CtrlCurve::Linear, t);
    switch (taper)
    {
        case Taper::LogSlowStart:
        case Taper::Square:
            return curveOf(CtrlCurve::Square, position);
        case Taper::LogFastStart:
        case Taper::SquareRoot:
            return curveOf(CtrlCurve::SquareRoot, position);
        case Taper::LogS:
            return position * position * (3.0f - 2.0f * position);
        case Taper::Linear:
        case Taper::Log:
            break;
    }
    return position;
}

/// True for the tapers that move in frequency ratios (exponentially), false for those that move in Hz.
[[nodiscard]] inline bool taperIsGeometric(const Taper taper) noexcept
{
    return taper == Taper::Log || taper == Taper::LogSlowStart || taper == Taper::LogFastStart || taper == Taper::LogS;
}

/**
 * @brief The frequency of a sweep from start to stop (both above 0; stop may lie below start) at a position t.
 *
 * Every taper gives exactly start at t <= 0 and exactly stop at t >= 1, and is monotonic between them.
 * Geometric tapers give start * (stop / start)^s, the others start + (stop - start) * s, s = taperShape(taper, t).
 */
[[nodiscard]] inline float taperedFrequency(const Taper taper, const float start, const float stop,
                                            const float t) noexcept
{
    const float shape = taperShape(taper, t);
    if (shape <= 0.0f)
    {
        return start;
    }
    if (shape >= 1.0f)
    {
        return stop;
    }
    return taperIsGeometric(taper) ? start * std::pow(stop / start, shape) : start + (stop - start) * shape;
}

/**
 * @brief Position of a sweep control of 0 to 127, the range of a MIDI controller: 0, 64 and 127 give exactly 0, the
 * centre 0.5 and 1 (v / 128 up to 64, 0.5 + (v - 64) / 126 above); values in between follow linearly.
 */
[[nodiscard]] inline float sweepPosition(const float value) noexcept
{
    if (!(value > 0.0f))
    {
        return 0.0f;
    }
    if (value <= 64.0f)
    {
        return value / 128.0f;
    }
    return value >= 127.0f ? 1.0f : 0.5f + (value - 64.0f) / 126.0f;
}

}
