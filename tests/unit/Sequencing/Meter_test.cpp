#include <gtest/gtest.h>

#include <cstddef>
#include <string>
#include <vector>

#include "dsp/Sequencing/Meter.h"

namespace jp::test
{

namespace
{
/// One bar as letters: S strong, M medium, w weak.
std::string pattern(const Meter& meter)
{
    std::string text;
    for (size_t i = 0; i < clicksPerBar(meter); ++i)
    {
        const Accent accent = accentOf(meter, i);
        text += accent == Accent::Strong ? 'S' : accent == Accent::Medium ? 'M' : 'w';
    }
    return text;
}
}

TEST(Meter, EveryEntryHasItsAccents)
{
    const std::vector<std::pair<std::string, std::string>> expected{{"2/4", "Sw"},
                                                                    {"3/4", "Sww"},
                                                                    {"4/4", "SwMw"},
                                                                    {"5/4", "Swwww"},
                                                                    {"3+2/4", "SwwMw"},
                                                                    {"2+3/4", "SwMww"},
                                                                    {"6/4", "Swwwww"},
                                                                    {"3+3/4", "SwwMww"},
                                                                    {"7/4", "Swwwwww"},
                                                                    {"4+3/4", "SwwwMww"},
                                                                    {"3+4/4", "SwwMwww"},
                                                                    {"2+2+3/4", "SwMwMww"},
                                                                    {"2+3+2/4", "SwMwwMw"},
                                                                    {"3+2+2/4", "SwwMwMw"},
                                                                    {"6/8", "SwwMww"},
                                                                    {"9/8", "SwwMwwMww"},
                                                                    {"4+4+3/8", "SwwwMwwwMww"},
                                                                    {"12/8", "SwwMwwMwwMww"},
                                                                    {"4+3+3+3/8", "SwwwMwwMwwMww"}};
    ASSERT_EQ(c_meterCount, expected.size());
    for (size_t i = 0; i < c_meterCount; ++i)
    {
        EXPECT_EQ(meterAt(i).label, expected[i].first);
        EXPECT_EQ(pattern(meterAt(i)), expected[i].second) << expected[i].first;
    }
}

TEST(Meter, EighthMetersCountThreeClicksPerBeat)
{
    for (const Meter& meter : c_meters)
    {
        const bool eighth = std::string{meter.label}.find("/8") != std::string::npos;
        EXPECT_EQ(meter.clicksPerBeat, eighth ? 3 : 1) << meter.label;
    }
}

TEST(Meter, AnIndexPastTheListIsTheLastEntry)
{
    EXPECT_EQ(&meterAt(1000), &meterAt(c_meterCount - 1));
}

}
