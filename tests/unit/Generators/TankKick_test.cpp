#include <algorithm>
#include <cmath>
#include <cstdint>
#include <gtest/gtest.h>
#include <vector>

#include "dsp/Generators/TankKick.h"

namespace jp::test
{

namespace
{
constexpr float c_fs{48000.0f};

std::vector<float> run(TankKick& kick, const size_t length)
{
    std::vector<float> out(length);
    for (float& x : out)
    {
        x = kick.next();
    }
    return out;
}

bool within(const float value, const TankKick::Range& range, const float slack)
{
    return value >= range.low - slack && value <= range.high + slack;
}
}

TEST(TankKickTest, SilentWithoutAKick)
{
    TankKick kick{c_fs};
    const auto out = run(kick, 48000);
    EXPECT_TRUE(std::all_of(out.begin(), out.end(), [](const float x) { return x == 0.0f; }));
    EXPECT_FALSE(kick.active());
}

TEST(TankKickTest, EpisodesFollowTheirRanges)
{
    // many seeds: the main bump at once, rattles 20 to 60 ms after it, the rock back 0.3 to 0.6 s after it with the
    // opposite sign; strengths and lengths in their ranges (one sample of slack for the rounding of times)
    const float sample = 1.0f / c_fs;
    size_t rattleCounts[TankKick::c_maxRattles + 1] = {};
    for (uint64_t seed = 1; seed <= 500; ++seed)
    {
        TankKick kick{c_fs, seed};
        static_cast<void>(run(kick, 100));
        kick.kick();
        ASSERT_GE(kick.pulseCount(), 2u);
        ASSERT_LE(kick.pulseCount(), TankKick::c_episodePulses);
        const TankKick::Pulse& main = kick.pulse(0);
        EXPECT_EQ(main.start, 100u);
        EXPECT_TRUE(within(std::abs(main.strength), TankKick::c_mainStrength, 0.0f)) << seed;
        const TankKick::Pulse& back = kick.pulse(kick.pulseCount() - 1);
        const auto backDelay = static_cast<float>(back.start - main.start) / c_fs;
        EXPECT_TRUE(within(backDelay, TankKick::c_rockBackDelay, sample)) << seed;
        EXPECT_LT(back.strength * main.strength, 0.0f) << seed;
        EXPECT_TRUE(within(std::abs(back.strength / main.strength), TankKick::c_rockBackStrength, 1e-6f)) << seed;
        for (size_t i = 1; i + 1 < kick.pulseCount(); ++i)
        {
            const TankKick::Pulse& rattle = kick.pulse(i);
            const auto delay = static_cast<float>(rattle.start - main.start) / c_fs;
            EXPECT_TRUE(within(delay, TankKick::c_rattleDelay, sample)) << seed;
            EXPECT_TRUE(within(std::abs(rattle.strength / main.strength), TankKick::c_rattleStrength, 1e-6f)) << seed;
        }
        for (size_t i = 0; i < kick.pulseCount(); ++i)
        {
            const auto length = static_cast<float>(kick.pulse(i).length) / c_fs;
            EXPECT_TRUE(within(length, TankKick::c_pulseSeconds, sample)) << seed;
        }
        ++rattleCounts[kick.pulseCount() - 2];
    }
    // every rattle count occurs
    for (const size_t count : rattleCounts)
    {
        EXPECT_GT(count, 100u);
    }
}

TEST(TankKickTest, PulsesAreHalfSinesAndTheEpisodeEnds)
{
    TankKick kick{c_fs, 7};
    kick.kick();
    const TankKick::Pulse main = kick.pulse(0);
    const auto out = run(kick, static_cast<size_t>(0.7f * c_fs));
    // starts at zero, peaks at the strength in the middle, ends at zero
    EXPECT_EQ(out[0], 0.0f);
    const auto peak = std::max_element(out.begin(), out.begin() + static_cast<long>(main.length),
                                       [](const float a, const float b) { return std::abs(a) < std::abs(b); });
    EXPECT_NEAR(*peak, main.strength, 0.002f);
    EXPECT_NEAR(static_cast<double>(peak - out.begin()), 0.5 * static_cast<double>(main.length), 1.0);
    // the last sample of a pulse of n samples is sin(pi / n) of its strength (n >= 144 at 48 kHz)
    EXPECT_NEAR(out[main.length - 1], 0.0f, 0.025f);
    // nothing after the rock back
    EXPECT_FALSE(kick.active());
    const auto after = run(kick, 48000);
    EXPECT_TRUE(std::all_of(after.begin(), after.end(), [](const float x) { return x == 0.0f; }));
}

TEST(TankKickTest, AKickDuringAPulseLetsItEndAndDropsTheWaitingOnes)
{
    TankKick kick{c_fs, 3};
    kick.kick();
    const TankKick::Pulse first = kick.pulse(0);
    std::vector<float> out = run(kick, first.length / 2);
    kick.kick();
    // the running main bump stays, the previous rattles and rock back are gone, a new episode follows
    ASSERT_GE(kick.pulseCount(), 3u);
    EXPECT_EQ(kick.pulse(0).start, first.start);
    EXPECT_EQ(kick.pulse(1).start, first.length / 2);
    for (size_t i = 2; i < kick.pulseCount(); ++i)
    {
        EXPECT_GT(kick.pulse(i).start, kick.pulse(1).start);
    }
    const auto rest = run(kick, 400);
    out.insert(out.end(), rest.begin(), rest.end());
    // no step: half-sines start and end at zero, so neighbouring samples differ by at most pi / n of a strength
    // (n >= 144), two overlapping pulses twice that; a jump would be 0.6 or more
    float largestStep = 0.0f;
    for (size_t i = 1; i < out.size(); ++i)
    {
        largestStep = std::max(largestStep, std::abs(out[i] - out[i - 1]));
    }
    EXPECT_LT(largestStep, 0.05f);
}

TEST(TankKickTest, ResetRepeatsTheKicksAndSeedsDiffer)
{
    TankKick kick{c_fs, 11};
    kick.kick();
    const auto first = run(kick, 30000);
    kick.reset();
    kick.kick();
    EXPECT_EQ(run(kick, 30000), first);
    TankKick other{c_fs, 12};
    other.kick();
    EXPECT_NE(run(other, 30000), first);
}

}
