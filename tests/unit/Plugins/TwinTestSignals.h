#pragma once

#include <algorithm>
#include <cmath>
#include <cstddef>
#include <vector>

#include "tests/unit/TestHelpers.h"

namespace jp::test::twin
{

/// The test chord of the Jays Twin tests (six open strings, eight harmonics each) at this peak and rate.
inline std::vector<float> chord(const size_t length, const double peak, const double sampleRate = 48000.0)
{
    const double notes[] = {82.41, 110.0, 146.83, 196.0, 246.94, 329.63};
    std::vector<double> s(length);
    double top = 0.0;
    for (size_t i = 0; i < length; ++i)
    {
        for (const double f : notes)
        {
            for (int k = 1; k <= 8; ++k)
            {
                s[i] += std::sin(2.0 * c_pi * f * k * static_cast<double>(i) / sampleRate + k) / (0.5 * k * k + 0.5);
            }
        }
        top = std::max(top, std::abs(s[i]));
    }
    std::vector<float> out(length);
    for (size_t i = 0; i < length; ++i)
    {
        out[i] = static_cast<float>(s[i] * peak / top);
    }
    return out;
}

/// RMS level in dB of x[from, to).
inline double rmsDb(const std::vector<float>& x, const size_t from, const size_t to)
{
    double sum = 0.0;
    for (size_t i = from; i < to; ++i)
    {
        sum += static_cast<double>(x[i]) * x[i];
    }
    return 10.0 * std::log10(sum / static_cast<double>(to - from));
}

}
