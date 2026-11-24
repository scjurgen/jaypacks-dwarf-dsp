#include <gtest/gtest.h>

#include <cmath>
#include <cstring>
#include <set>
#include <string>

#include "dsp/Numbers/Convert.h"
#include "dsp/Numbers/NoteValue.h"

namespace jp::test
{

namespace
{
/// Beats of a label "1/n", "1/n D" or "1/n T" (or "k/1 ..."), from the label alone.
double beatsFromLabel(const std::string& label)
{
    const size_t slash = label.find('/');
    const double numerator = std::stod(label.substr(0, slash));
    const double denominator = std::stod(label.substr(slash + 1));
    const double straight = 4.0 * numerator / denominator;
    if (label.find(" D") != std::string::npos)
    {
        return straight * 1.5;
    }
    if (label.find(" T") != std::string::npos)
    {
        return straight * 2.0 / 3.0;
    }
    return straight;
}
}

TEST(NoteValue, ListIsOrderedByLengthFrom32ndTripletTo4Over1)
{
    ASSERT_EQ(c_noteValueCount, 23u);
    EXPECT_STREQ(c_noteValues[0].label, "1/32 T");
    EXPECT_STREQ(c_noteValues[c_noteValueCount - 1].label, "4/1");
    EXPECT_DOUBLE_EQ(c_longestNoteBeats, 16.0);
    for (size_t i = 1; i < c_noteValueCount; ++i)
    {
        EXPECT_LT(c_noteValues[i - 1].beats, c_noteValues[i].beats) << c_noteValues[i].label;
    }
}

TEST(NoteValue, EveryLengthFollowsFromItsLabel)
{
    std::set<std::string> labels;
    for (const NoteValue& value : c_noteValues)
    {
        EXPECT_NEAR(value.beats, beatsFromLabel(value.label), 1e-12) << value.label;
        EXPECT_TRUE(labels.insert(value.label).second) << "duplicate " << value.label;
        for (const char* c = value.label; *c != '\0'; ++c)
        {
            EXPECT_TRUE(*c >= ' ' && *c <= '~') << value.label;
        }
    }
}

TEST(NoteValue, SamplesAtATempo)
{
    auto index = [](const char* label)
    {
        for (size_t i = 0; i < c_noteValueCount; ++i)
        {
            if (std::strcmp(c_noteValues[i].label, label) == 0)
            {
                return i;
            }
        }
        return c_noteValueCount;
    };
    EXPECT_EQ(noteValueSamples(index("1/4"), 120.0, 48000.0), 24000u);
    EXPECT_EQ(noteValueSamples(index("1/8 D"), 120.0, 48000.0), 18000u);
    EXPECT_EQ(noteValueSamples(index("1/4 T"), 120.0, 48000.0), 16000u);
    EXPECT_EQ(noteValueSamples(index("1/32 T"), 300.0, 48000.0), 800u);
    EXPECT_EQ(noteValueSamples(index("4/1"), 40.0, 48000.0), 1152000u);
    EXPECT_EQ(noteValueSamples(index("1/16 T"), 100.0, 44100.0), 4410u);
    // 1/8 T at 130 bpm: 0.153846 s = 7384.6 samples, rounded to the nearest
    EXPECT_EQ(noteValueSamples(index("1/8 T"), 130.0, 48000.0), 7385u);
    // an index past the list is the longest value
    EXPECT_EQ(noteValueSamples(100, 40.0, 48000.0), 1152000u);
}

TEST(NoteValue, PitchOfNoteAndOctave)
{
    EXPECT_EQ(pitchToMidiNote(9, 4), 69);
    EXPECT_EQ(pitchToMidiNote(0, 4), 60);
    EXPECT_EQ(pitchToMidiNote(0, 1), 24);
    EXPECT_EQ(pitchToMidiNote(11, 9), 131);
    EXPECT_STREQ(c_pitchClassNames[9], "A");
    EXPECT_STREQ(c_pitchClassNames[1], "C#");
    EXPECT_NEAR(noteToFrequency(static_cast<float>(pitchToMidiNote(9, 4))), 440.0f, 1e-3f);
    EXPECT_NEAR(noteToFrequency(static_cast<float>(pitchToMidiNote(0, 1))), 32.7032f, 1e-3f);
    EXPECT_NEAR(noteToFrequency(static_cast<float>(pitchToMidiNote(0, 8))), 4186.01f, 0.02f);
    EXPECT_NEAR(noteToFrequency(static_cast<float>(pitchToMidiNote(11, 9))), 15804.27f, 0.1f);
}

}
