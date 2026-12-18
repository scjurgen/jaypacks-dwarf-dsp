#pragma once

#include <algorithm>
#include <array>
#include <cmath>
#include <cstddef>
#include <cstdlib>
#include <optional>

namespace jp
{

/// The seven note scales of scaleInterval(); natural minor is the aeolian mode, melodic minor its ascending form.
enum class Scale
{
    Major,
    NaturalMinor,
    HarmonicMinor,
    MelodicMinor,
    Dorian,
    Phrygian,
    Lydian,
    Mixolydian,
    Locrian
};

inline constexpr size_t c_scaleCount{9};
inline constexpr int c_scaleSteps{7}; ///< notes of a scale, and the steps of an octave

namespace detail
{

/// Semitones above the key, per Scale.
inline constexpr std::array<std::array<int, c_scaleSteps>, c_scaleCount> c_scaleNotes{{{0, 2, 4, 5, 7, 9, 11},
                                                                                       {0, 2, 3, 5, 7, 8, 10},
                                                                                       {0, 2, 3, 5, 7, 8, 11},
                                                                                       {0, 2, 3, 5, 7, 9, 11},
                                                                                       {0, 2, 3, 5, 7, 9, 10},
                                                                                       {0, 1, 3, 5, 7, 8, 10},
                                                                                       {0, 2, 4, 6, 7, 9, 11},
                                                                                       {0, 2, 4, 5, 7, 9, 10},
                                                                                       {0, 1, 3, 5, 6, 8, 10}}};

/// 5-limit ratios of 0 to 12 semitones.
inline constexpr std::array<double, 13> c_justRatios{1.0,       16.0 / 15.0, 9.0 / 8.0, 6.0 / 5.0, 5.0 / 4.0,
                                                     4.0 / 3.0, 45.0 / 32.0, 3.0 / 2.0, 8.0 / 5.0, 5.0 / 3.0,
                                                     9.0 / 5.0, 15.0 / 8.0,  2.0};

}

/// The shift in semitones of a pure 5-limit interval of -12 to 12 semitones: 12 * log2 of its ratio, downwards the
/// negative of the same interval upwards.
[[nodiscard]] inline float justSemitones(const int semitones) noexcept
{
    const auto size = static_cast<size_t>(std::min(std::abs(semitones), 12));
    const auto just = static_cast<float>(12.0 * std::log2(detail::c_justRatios[size]));
    return semitones < 0 ? -just : just;
}

/**
 * @brief The shift that takes a played note a number of scale steps up or down, in semitones.
 *
 * @param note played MIDI note
 * @param key pitch class of the scale's first note, 0 = C to 11 = B
 * @param steps scale steps, -7 to 7 (clamped): 2 is a third up, -7 an octave down
 * @param just the shift as a pure 5-limit interval from the played note instead of equal tempered semitones
 * @return nothing when the note is not in the scale (the caller decides what then), else -12 to 12
 *
 * The ratio depends on the number of semitones only: 1/1, 16/15, 9/8, 6/5, 5/4, 4/3, 45/32, 3/2, 8/5, 5/3, 9/5,
 * 15/8, 2/1, so an augmented second tunes as a minor third and a diminished fifth as an augmented fourth. Each shift
 * is pure against the played note; two shifted voices need not be pure against each other (a major or minor third
 * and a fifth are).
 */
[[nodiscard]] inline std::optional<float> scaleInterval(const int note, const int key, const Scale scale,
                                                        const int steps, const bool just = false) noexcept
{
    const auto& notes = detail::c_scaleNotes[static_cast<size_t>(scale)];
    const int pitchClass = ((note - key) % 12 + 12) % 12;
    const auto found = std::find(notes.begin(), notes.end(), pitchClass);
    if (note < 0 || found == notes.end())
    {
        return std::nullopt;
    }
    const int target = static_cast<int>(found - notes.begin()) + std::clamp(steps, -c_scaleSteps, c_scaleSteps);
    const int octave = target < 0 ? -1 : target / c_scaleSteps;
    const int semitones = 12 * octave + notes[static_cast<size_t>(target - octave * c_scaleSteps)] - pitchClass;
    return just ? justSemitones(semitones) : static_cast<float>(semitones);
}

}
