#include <gtest/gtest.h>

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <vector>

#include "dsp/Delays/MultiTapDelay.h"
#include "tests/unit/TestHelpers.h"

namespace jp::test
{

namespace
{
/// Index at which each head first reads the impulse written at sample 0, or -1.
template <size_t Heads>
std::array<long, Heads> arrivals(MultiTapDelay<Heads>& sut, const size_t samples)
{
    std::array<long, Heads> found{};
    found.fill(-1);
    for (size_t n = 0; n < samples; ++n)
    {
        for (size_t h = 0; h < Heads; ++h)
        {
            if (found[h] < 0 && sut.read(h) == 1.0f)
            {
                found[h] = static_cast<long>(n);
            }
        }
        sut.write(n == 0 ? 1.0f : 0.0f);
    }
    return found;
}

float sine(const size_t n, const double hz = 237.0)
{
    return static_cast<float>(std::sin(2.0 * c_pi * hz * static_cast<double>(n) / 48000.0));
}
}

TEST(MultiTapDelay, EveryHeadReadsTheImpulseAfterItsDelay)
{
    MultiTapDelay<4> sut(5000);
    sut.jumpDelay(0, 1);
    sut.jumpDelay(1, 480);
    sut.jumpDelay(2, 4999);
    sut.jumpDelay(3, 5000);
    const auto found = arrivals(sut, 6000);
    EXPECT_EQ(found[0], 1);
    EXPECT_EQ(found[1], 480);
    EXPECT_EQ(found[2], 4999);
    EXPECT_EQ(found[3], 5000);
}

TEST(MultiTapDelay, DelayIsClampedToOneAndTheMaximum)
{
    MultiTapDelay<2> sut(100);
    sut.jumpDelay(0, 0);
    sut.jumpDelay(1, 1000);
    EXPECT_EQ(sut.delay(0), 1u);
    EXPECT_EQ(sut.delay(1), 100u);
    const auto found = arrivals(sut, 200);
    EXPECT_EQ(found[0], 1);
    EXPECT_EQ(found[1], 100);
}

TEST(MultiTapDelay, AHeadFeedingTheWriteMakesALoopOfExactlyItsDelay)
{
    MultiTapDelay<1> sut(1000);
    sut.jumpDelay(0, 300);
    std::vector<size_t> peaks;
    for (size_t n = 0; n < 1300; ++n)
    {
        const float fed = sut.read(0);
        if (fed != 0.0f)
        {
            EXPECT_FLOAT_EQ(fed, std::pow(0.5f, static_cast<float>(peaks.size())));
            peaks.push_back(n);
        }
        sut.write((n == 0 ? 1.0f : 0.0f) + 0.5f * fed);
    }
    EXPECT_EQ(peaks, (std::vector<size_t>{300, 600, 900, 1200}));
}

TEST(MultiTapDelay, AFadeMixesOldAndNewLinearly)
{
    MultiTapDelay<1> sut(4000);
    sut.setFadeSamples(100);
    sut.jumpDelay(0, 1000);
    std::vector<float> written;
    for (size_t n = 0; n < 3000; ++n)
    {
        written.push_back(sine(n));
        sut.write(written.back());
    }
    sut.setDelay(0, 1500);
    EXPECT_TRUE(sut.isFading(0));
    for (size_t k = 0; k <= 120; ++k)
    {
        const size_t n = written.size();
        const float old = written[n - 1000];
        const float now = written[n - 1500];
        const float gain = k < 100 ? static_cast<float>(k) / 100.0f : 1.0f;
        EXPECT_NEAR(sut.read(0), old + (now - old) * gain, 1e-6f) << "k " << k;
        written.push_back(sine(n));
        sut.write(written.back());
    }
    EXPECT_FALSE(sut.isFading(0));
}

TEST(MultiTapDelay, RequestsDuringAFadeAreHeldAndOnlyTheLastIsApplied)
{
    MultiTapDelay<1> sut(4000);
    sut.setFadeSamples(50);
    sut.jumpDelay(0, 1000);
    sut.setDelay(0, 2000);
    sut.setDelay(0, 2500);
    sut.setDelay(0, 3000);
    EXPECT_EQ(sut.delay(0), 2000u);
    for (size_t n = 0; n < 50; ++n)
    {
        sut.write(0.0f);
    }
    EXPECT_TRUE(sut.isFading(0));
    EXPECT_EQ(sut.delay(0), 3000u);
    for (size_t n = 0; n < 50; ++n)
    {
        sut.write(0.0f);
    }
    EXPECT_FALSE(sut.isFading(0));
    EXPECT_EQ(sut.delay(0), 3000u);
    // a request back to the delay in use during a fade cancels the held one
    sut.setDelay(0, 1000);
    sut.setDelay(0, 1200);
    sut.setDelay(0, 1000);
    for (size_t n = 0; n < 50; ++n)
    {
        sut.write(0.0f);
    }
    EXPECT_FALSE(sut.isFading(0));
    EXPECT_EQ(sut.delay(0), 1000u);
}

TEST(MultiTapDelay, AFadeOnASineMakesNoStepBeyondTheSteadyOnesWhileAJumpDoes)
{
    auto largestStep = [](const bool fade)
    {
        MultiTapDelay<1> sut(48000);
        sut.jumpDelay(0, 10000);
        float previous = 0.0f;
        float steady = 0.0f;
        float during = 0.0f;
        for (size_t n = 0; n < 40000; ++n)
        {
            if (n == 25000)
            {
                fade ? sut.setDelay(0, 15037) : sut.jumpDelay(0, 15037);
            }
            const float y = sut.read(0);
            if (n > 20001)
            {
                (n < 25000 ? steady : during) = std::max(n < 25000 ? steady : during, std::abs(y - previous));
            }
            previous = y;
            sut.write(sine(n));
        }
        return std::pair<float, float>{steady, during};
    };
    const auto [steady, faded] = largestStep(true);
    const auto [steadyJump, jumped] = largestStep(false);
    // the bound of a crossfade: the steady step plus the ramp step times the largest difference of the two (2)
    const float bound = steady + 2.0f / static_cast<float>(MultiTapDelay<1>::c_defaultFadeSamples);
    std::printf("[ fade     ] steady step %.5f, during the fade %.5f (bound %.5f), a jump %.5f\n", steady, faded, bound,
                jumped);
    EXPECT_LE(faded, bound);
    EXPECT_GT(jumped, 10.0f * steadyJump);
}

TEST(MultiTapDelay, ResetClearsTheLineAndEndsAFade)
{
    MultiTapDelay<2> sut(1000);
    sut.jumpDelay(0, 10);
    sut.jumpDelay(1, 20);
    for (size_t n = 0; n < 500; ++n)
    {
        sut.write(1.0f);
    }
    sut.setDelay(1, 30);
    sut.reset();
    EXPECT_FALSE(sut.isFading(1));
    EXPECT_EQ(sut.delay(1), 30u);
    for (size_t n = 0; n < 1000; ++n)
    {
        EXPECT_EQ(sut.read(0), 0.0f);
        EXPECT_EQ(sut.read(1), 0.0f);
        sut.write(0.0f);
    }
}

}
