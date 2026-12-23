#pragma once

#include <algorithm>
#include <array>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <cstring>

namespace jp
{

/**
 * @brief exp and natural log for per sample use, cheaper than the math library and accurate to about 1e-6 or better.
 *
 * Both split a double into its exponent bits and its mantissa (IEEE 754 binary64). fastExp() rounds x log2(e) to the
 * nearest integer k and multiplies 2^k with a polynomial of degree 5 for 2^f, f in [-1/2, 1/2]; the coefficients (from
 * documentation/JaysDrive/fit_approximations.py) are a near minimax fit with p(0) = 1 and p(1/2) = 2 p(-1/2), so exp(0)
 * is exactly 1 and there is no step between two octaves. Relative error below 1e-7. tableExp() looks up 2^(j / 256)
 * instead and interpolates linearly: relative error below 1e-6 (the chord's (h ln 2)^2 / 8), 2 kB of table. Arguments
 * outside [-708, 708] are held at the ends; a NaN gives a number near 0.
 *
 * fastLog() takes a positive normal number: ln x = k ln 2 + 2 atanh((m - 1) / (m + 1)) with the mantissa m in
 * [sqrt(1/2), sqrt(2)), the series cut after s^7. Absolute error below 5e-8. Real-time safe.
 * @see https://en.wikipedia.org/wiki/Double-precision_floating-point_format
 * @see https://en.wikipedia.org/wiki/Natural_logarithm#High_precision
 */
namespace fastexp
{
constexpr double c_log2e{1.4426950408889634};
constexpr double c_ln2{0.69314718055994531};
constexpr double c_sqrt2{1.4142135623730951};
constexpr double c_limit{708.0};
constexpr int c_mantissaBits{52};
constexpr int64_t c_bias{1023};
constexpr size_t c_tableSize{256};

/// x held inside the range of a double's exponent, as a power of two.
[[nodiscard]] inline double powerOfTwo(const double x) noexcept
{
    const double held = x > -c_limit ? std::min(x, c_limit) : -c_limit;
    return held * c_log2e;
}

/// 2^k for k inside the range of normal numbers.
[[nodiscard]] inline double twoTo(const int64_t k) noexcept
{
    const uint64_t bits = static_cast<uint64_t>(k + c_bias) << c_mantissaBits;
    double value = 0.0;
    std::memcpy(&value, &bits, sizeof(value));
    return value;
}

inline std::array<double, c_tableSize + 1> makeTable() noexcept
{
    std::array<double, c_tableSize + 1> table{};
    for (size_t j = 0; j <= c_tableSize; ++j)
    {
        table[j] = std::exp2(static_cast<double>(j) / static_cast<double>(c_tableSize));
    }
    return table;
}

inline const std::array<double, c_tableSize + 1> c_table = makeTable();
}

[[nodiscard]] inline double fastExp(const double x) noexcept
{
    const double y = fastexp::powerOfTwo(x);
    const double k = std::floor(y + 0.5);
    const double f = y - k;
    const double p =
        1.0 + f * (0.69314697757017119 +
                   f * (0.2402224202558487 +
                        f * (0.055507337518554856 + f * (0.0096715165851521592 + f * 0.0013264738754058603))));
    return p * fastexp::twoTo(static_cast<int64_t>(k));
}

[[nodiscard]] inline double tableExp(const double x) noexcept
{
    const double y = fastexp::powerOfTwo(x) * static_cast<double>(fastexp::c_tableSize);
    const double whole = std::floor(y);
    const double f = y - whole;
    const auto n = static_cast<int64_t>(whole);
    const auto j = static_cast<size_t>(n) & (fastexp::c_tableSize - 1);
    const int64_t k = (n - static_cast<int64_t>(j)) / static_cast<int64_t>(fastexp::c_tableSize);
    const double low = fastexp::c_table[j];
    return (low + f * (fastexp::c_table[j + 1] - low)) * fastexp::twoTo(k);
}

[[nodiscard]] inline double fastLog(const double x) noexcept
{
    uint64_t bits = 0;
    std::memcpy(&bits, &x, sizeof(bits));
    int64_t k = static_cast<int64_t>(bits >> fastexp::c_mantissaBits) - fastexp::c_bias;
    bits = (bits & 0x000fffffffffffffULL) | 0x3ff0000000000000ULL;
    double m = 0.0;
    std::memcpy(&m, &bits, sizeof(m));
    if (m > fastexp::c_sqrt2)
    {
        m *= 0.5;
        ++k;
    }
    const double s = (m - 1.0) / (m + 1.0);
    const double s2 = s * s;
    const double series = 1.0 + s2 * (1.0 / 3.0 + s2 * (1.0 / 5.0 + s2 * (1.0 / 7.0)));
    return static_cast<double>(k) * fastexp::c_ln2 + 2.0 * s * series;
}

}
