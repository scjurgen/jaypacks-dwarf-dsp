#include <cmath>
#include <cstddef>
#include <gtest/gtest.h>

#include "dsp/Delays/CrossfadeDelay.h"

namespace jp
{

TEST(CrossfadeDelay, DelaysByWholeSamplesAndZeroPasses)
{
    for (const size_t delay : {0u, 1u, 37u, 100u})
    {
        CrossfadeDelay line;
        line.setDelaySamples(delay);
        line.setMaxDelaySamples(100, 10);
        for (size_t i = 0; i < 500; ++i)
        {
            const float out = line.step(static_cast<float>(i + 1));
            ASSERT_EQ(out, i < delay ? 0.f : static_cast<float>(i - delay + 1)) << delay << " " << i;
        }
    }
}

TEST(CrossfadeDelay, ALongerDelayThanTheLineIsLimited)
{
    CrossfadeDelay line;
    line.setDelaySamples(1000);
    line.setMaxDelaySamples(8, 4);
    float out = 0.f;
    for (size_t i = 0; i < 20; ++i)
    {
        out = line.step(static_cast<float>(i));
    }
    EXPECT_EQ(out, 11.f);
}

TEST(CrossfadeDelay, AChangeFadesAndTheLatestValueWins)
{
    CrossfadeDelay line;
    line.setMaxDelaySamples(200, 100);
    float previous = 0.f;
    float largestStep = 0.f;
    float out = 0.f;
    for (size_t i = 0; i < 2000; ++i)
    {
        if (i == 500)
        {
            line.setDelaySamples(120);
        }
        if (i == 520)
        {
            line.setDelaySamples(60);
        }
        const auto in = static_cast<float>(std::sin(0.05 * static_cast<double>(i)));
        out = line.step(in);
        if (i > 200)
        {
            largestStep = std::max(largestStep, std::abs(out - previous));
        }
        previous = out;
    }
    EXPECT_LT(largestStep, 0.07f); // the sine's own step is 0.05, a hard switch would be up to 2
    EXPECT_FLOAT_EQ(out, static_cast<float>(std::sin(0.05 * (1999.0 - 60.0))));
}

}
