#pragma once

#include <algorithm>
#include <array>
#include <cstddef>
#include <iterator>

namespace jp
{

/// A note value: its label and its length in beats, a beat being a quarter note.
struct NoteValue
{
    const char* label;
    double beats;
};

// clang-format off
/**
 * @brief Note values from 1/32 triplet to 4/1, ordered by length, as durations at a tempo.
 *
 * A straight value 1/n lasts 4/n beats (a beat is a quarter note, the unit of a tempo in BPM); a dotted value lasts
 * 3/2 of the straight one, a triplet 2/3 of it (three in the time of two). Labels are ASCII: "1/8 D" is a dotted
 * eighth, "1/8 T" an eighth triplet. The order is by length, so a knob over the list never goes backwards in time;
 * 1/32 D (3/16) comes after 1/16 T (1/6), and 2/1 T (16/3) before 1/1 D (6).
 * @see https://en.wikipedia.org/wiki/Dotted_note
 * @see https://en.wikipedia.org/wiki/Tuplet
 */
inline constexpr NoteValue c_noteValues[] = {
    {"1/32 T", 1.0 / 12.0}, {"1/32", 1.0 / 8.0},   {"1/16 T", 1.0 / 6.0}, {"1/32 D", 3.0 / 16.0},
    {"1/16", 1.0 / 4.0},    {"1/8 T", 1.0 / 3.0},  {"1/16 D", 3.0 / 8.0}, {"1/8", 1.0 / 2.0},
    {"1/4 T", 2.0 / 3.0},   {"1/8 D", 3.0 / 4.0},  {"1/4", 1.0},          {"1/2 T", 4.0 / 3.0},
    {"1/4 D", 3.0 / 2.0},   {"1/2", 2.0},          {"1/1 T", 8.0 / 3.0},  {"1/2 D", 3.0},
    {"1/1", 4.0},           {"2/1 T", 16.0 / 3.0}, {"1/1 D", 6.0},        {"2/1", 8.0},
    {"4/1 T", 32.0 / 3.0},  {"2/1 D", 12.0},       {"4/1", 16.0},
};
// clang-format on

inline constexpr size_t c_noteValueCount{std::size(c_noteValues)};

/// The longest note value in beats (the last entry).
inline constexpr double c_longestNoteBeats{c_noteValues[c_noteValueCount - 1].beats};

/// Length of a note value (index into c_noteValues, clamped to the list) at a tempo, in samples, rounded to the
/// nearest whole sample. The tempo must be above 0.
[[nodiscard]] inline size_t noteValueSamples(const size_t index, const double bpm, const double sampleRate) noexcept
{
    const NoteValue& value = c_noteValues[std::min(index, c_noteValueCount - 1)];
    return static_cast<size_t>(value.beats * 60.0 / bpm * sampleRate + 0.5);
}

/// Pitch class names, C to B, sharps written '#'.
inline constexpr std::array<const char*, 12> c_pitchClassNames{"C",  "C#", "D",  "D#", "E",  "F",
                                                               "F#", "G",  "G#", "A",  "A#", "B"};

/**
 * @brief MIDI note number of a pitch class (0 = C .. 11 = B) in an octave of scientific pitch notation.
 *
 * Octaves change at C, and C4 (middle C) is MIDI note 60, so the note is 12 (octave + 1) + pitch class: A4 is 69,
 * C1 is 24, B9 is 131 (above MIDI's 127, which a frequency does not mind).
 * @see https://en.wikipedia.org/wiki/Scientific_pitch_notation
 */
[[nodiscard]] constexpr int pitchToMidiNote(const int pitchClass, const int octave) noexcept
{
    return 12 * (octave + 1) + pitchClass;
}

}
