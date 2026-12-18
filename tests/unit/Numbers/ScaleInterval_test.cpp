#include <gtest/gtest.h>

#include <array>
#include <cmath>
#include <cstddef>
#include <string>
#include <vector>

#include "dsp/Numbers/ScaleInterval.h"

namespace
{

/// The scales written as their steps in semitones, independent of the table in the header.
const std::array<std::string, jp::c_scaleCount> c_stepPattern{"2212221", "2122122", "2122131", "2122221", "2122212",
                                                              "1222122", "2221221", "2212212", "1221222"};

/// MIDI notes of the scale over ten octaves, ascending.
std::vector<int> scaleNotes(const size_t scale, const int key)
{
    std::vector<int> notes;
    int note = key;
    for (size_t i = 0; note < 128; ++i)
    {
        notes.push_back(note);
        note += c_stepPattern[scale][i % 7] - '0';
    }
    return notes;
}

TEST(ScaleInterval, EveryKeyScaleAndStepCountsScaleNotes)
{
    for (size_t s = 0; s < jp::c_scaleCount; ++s)
    {
        for (int key = 0; key < 12; ++key)
        {
            const auto notes = scaleNotes(s, key);
            for (size_t i = 14; i < 35; ++i)
            {
                for (int steps = -7; steps <= 7; ++steps)
                {
                    const auto shift = jp::scaleInterval(notes[i], key, static_cast<jp::Scale>(s), steps);
                    ASSERT_TRUE(shift.has_value()) << s << " " << key << " " << notes[i];
                    const int expected = notes[static_cast<size_t>(static_cast<int>(i) + steps)] - notes[i];
                    ASSERT_EQ(*shift, static_cast<float>(expected)) << s << " " << key << " " << i << " " << steps;
                }
            }
        }
    }
}

TEST(ScaleInterval, NotesOutsideTheScaleGiveNothing)
{
    for (size_t s = 0; s < jp::c_scaleCount; ++s)
    {
        for (int key = 0; key < 12; ++key)
        {
            const auto notes = scaleNotes(s, key);
            int inside = 0;
            for (int note = 60; note < 72; ++note)
            {
                inside += jp::scaleInterval(note, key, static_cast<jp::Scale>(s), 2).has_value() ? 1 : 0;
            }
            EXPECT_EQ(inside, 7) << s << " " << key;
        }
    }
    EXPECT_FALSE(jp::scaleInterval(61, 0, jp::Scale::Major, 2).has_value());
    EXPECT_FALSE(jp::scaleInterval(-1, 11, jp::Scale::Major, 2).has_value());
}

TEST(ScaleInterval, TriadOfCMajor)
{
    const std::array<int, 7> played{60, 62, 64, 65, 67, 69, 71};
    const std::array<float, 7> third{4.f, 3.f, 3.f, 4.f, 4.f, 3.f, 3.f};
    const std::array<float, 7> fifth{7.f, 7.f, 7.f, 7.f, 7.f, 7.f, 6.f};
    for (size_t i = 0; i < played.size(); ++i)
    {
        EXPECT_EQ(*jp::scaleInterval(played[i], 0, jp::Scale::Major, 2), third[i]) << i;
        EXPECT_EQ(*jp::scaleInterval(played[i], 0, jp::Scale::Major, 4), fifth[i]) << i;
    }
}

TEST(ScaleInterval, StepsAreClampedToAnOctave)
{
    EXPECT_EQ(*jp::scaleInterval(60, 0, jp::Scale::Major, 9), 12.f);
    EXPECT_EQ(*jp::scaleInterval(60, 0, jp::Scale::Major, -9), -12.f);
}

TEST(ScaleInterval, JustRatiosInCentUpAndDown)
{
    // five-limit tuning, cent above the played note
    const std::array<double, 13> cents{0.0,    111.73, 203.91, 315.64, 386.31,  498.04, 590.22,
                                       701.96, 813.69, 884.36, 1017.6, 1088.27, 1200.0};
    for (int semitones = 0; semitones <= 12; ++semitones)
    {
        const double expected = cents[static_cast<size_t>(semitones)];
        EXPECT_NEAR(100.0 * jp::justSemitones(semitones), expected, 0.01) << semitones;
        EXPECT_NEAR(100.0 * jp::justSemitones(-semitones), -expected, 0.01) << semitones;
    }
}

TEST(ScaleInterval, JustSwitchTunesTheScaleInterval)
{
    EXPECT_NEAR(*jp::scaleInterval(60, 0, jp::Scale::Major, 2, true), 12.0 * std::log2(5.0 / 4.0), 1e-5);
    EXPECT_NEAR(*jp::scaleInterval(62, 0, jp::Scale::Major, 2, true), 12.0 * std::log2(6.0 / 5.0), 1e-5);
    EXPECT_NEAR(*jp::scaleInterval(60, 0, jp::Scale::Major, -3, true), -12.0 * std::log2(4.0 / 3.0), 1e-5);
    EXPECT_EQ(*jp::scaleInterval(60, 0, jp::Scale::Major, 7, true), 12.f);
    EXPECT_FALSE(jp::scaleInterval(61, 0, jp::Scale::Major, 2, true).has_value());
}

}
