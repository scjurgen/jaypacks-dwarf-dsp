#pragma once

#include <algorithm>
#include <array>
#include <cstddef>
#include <cstdint>
#include <iterator>

namespace jp
{

/// How loud a click of a bar is.
enum class Accent : uint8_t
{
    Strong, ///< the first click of the bar
    Medium, ///< the first click of every further group
    Weak,   ///< every other click
};

/// A time signature as a metronome plays it: its groups in clicks (unused entries 0) and the clicks per beat of the
/// tempo, 1 where the click is a quarter note and 3 where it is an eighth note and the tempo counts dotted quarters.
struct Meter
{
    const char* label;
    std::array<uint8_t, 4> groups;
    uint8_t clicksPerBeat;
};

// clang-format off
/**
 * @brief Simple, additive and compound time signatures.
 *
 * In x/4 the click is a quarter note and the tempo counts quarter notes. In x/8 the click is an eighth note and the
 * tempo counts dotted quarter notes in every entry, also where the groups are not all three, so that one beat of the
 * tempo is always three clicks. 4/4 is grouped 2+2, which gives it its second accent on beat 3; the other plain
 * signatures are one group.
 * @see https://en.wikipedia.org/wiki/Time_signature
 */
inline constexpr Meter c_meters[] = {
    {"2/4", {2}, 1},           {"3/4", {3}, 1},           {"4/4", {2, 2}, 1},        {"5/4", {5}, 1},
    {"3+2/4", {3, 2}, 1},      {"2+3/4", {2, 3}, 1},      {"6/4", {6}, 1},           {"3+3/4", {3, 3}, 1},
    {"7/4", {7}, 1},           {"4+3/4", {4, 3}, 1},      {"3+4/4", {3, 4}, 1},      {"2+2+3/4", {2, 2, 3}, 1},
    {"2+3+2/4", {2, 3, 2}, 1}, {"3+2+2/4", {3, 2, 2}, 1}, {"6/8", {3, 3}, 3},        {"9/8", {3, 3, 3}, 3},
    {"4+4+3/8", {4, 4, 3}, 3}, {"12/8", {3, 3, 3, 3}, 3}, {"4+3+3+3/8", {4, 3, 3, 3}, 3},
};
// clang-format on

inline constexpr size_t c_meterCount{std::size(c_meters)};

/// The meter at an index, clamped to the list.
[[nodiscard]] inline const Meter& meterAt(const size_t index) noexcept
{
    return c_meters[std::min(index, c_meterCount - 1)];
}

/// Clicks in one bar.
[[nodiscard]] inline size_t clicksPerBar(const Meter& meter) noexcept
{
    size_t clicks = 0;
    for (const uint8_t group : meter.groups)
    {
        clicks += group;
    }
    return clicks;
}

/// The accent of a click, counted from 0 at the start of the bar.
[[nodiscard]] inline Accent accentOf(const Meter& meter, const size_t clickInBar) noexcept
{
    if (clickInBar == 0)
    {
        return Accent::Strong;
    }
    size_t start = 0;
    for (const uint8_t group : meter.groups)
    {
        if (group != 0 && clickInBar == start)
        {
            return Accent::Medium;
        }
        start += group;
    }
    return Accent::Weak;
}

}
