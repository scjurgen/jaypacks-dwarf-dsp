#include <gtest/gtest.h>

#include <algorithm>
#include <array>
#include <cmath>
#include <limits>
#include <vector>

#include "dsp/Delays/ParticleDelay.h"
#include "dsp/Numbers/Approximation.h"
#include "dsp/Numbers/Interpolation.h"
#include "dsp/Numbers/Random.h"
#include "tests/unit/TestHelpers.h"

namespace jp::test
{

namespace
{
constexpr size_t c_maxDelay{20000};
constexpr double c_slope{1.0e-5};
/// The gains of the engine at the centre: cos and sin of 45 degrees by its polynomials (0.70710678 exactly; the pan
/// tests check the polynomials against the circle, the other tests take the engine's own value).
const float c_centre = Approximation::remezCosP4<Approximation::DomainMinusOneToOne>(0.5f);
const float c_centreRight = Approximation::remezSinP3<Approximation::DomainMinusOneToOne>(0.5f);

/// Runs a line with the ramp x[m] = c_slope * m as input; `time` is the number of samples processed so far.
struct RampRig
{
    explicit RampRig(const size_t maxDelay = c_maxDelay)
        : sut(maxDelay)
    {
    }

    ParticleDelay::Stereo step()
    {
        const auto out = sut.process(static_cast<float>(c_slope * static_cast<double>(time)));
        ++time;
        return out;
    }

    void warmUp(const size_t samples)
    {
        for (size_t n = 0; n < samples; ++n)
        {
            step();
        }
    }

    ParticleDelay sut;
    size_t time{0};
};

ParticleRequest request(const double distance, const double rate, const double life)
{
    ParticleRequest r;
    r.distance = distance;
    r.rate = rate;
    r.life = life;
    return r;
}
}

TEST(ParticleDelay, ReadsTheLineAtItsDistanceWithEveryRate)
{
    for (const double rate : {-4.0, -1.0, -0.5, 0.25, 0.5, 1.0, 1.7, 3.0})
    {
        RampRig rig;
        rig.warmUp(16000);
        ParticleRequest r = request(5000.0, rate, 2000.0);
        r.pan = 0.0f;
        r.panEnd = 0.0f;
        const auto plan = rig.sut.assign(0, r);
        ASSERT_EQ(plan.life, 2000u) << "rate " << rate;
        ASSERT_DOUBLE_EQ(plan.rate, rate);
        const double slope = 1.0 - rate;
        double worst = 0.0;
        for (uint32_t k = 0; k < plan.life; ++k)
        {
            const double t = static_cast<double>(rig.time);
            const auto out = rig.step();
            if (k >= plan.fadeIn && k + plan.fadeOut < plan.life)
            {
                const double expected = c_slope * (t - (5000.0 + slope * k)) * static_cast<double>(c_centre);
                worst = std::max(worst, std::abs(static_cast<double>(out.left) - expected));
            }
        }
        EXPECT_LT(worst, 2.0e-5) << "rate " << rate;
        EXPECT_EQ(rig.sut.state(0), ParticleDelay::State::Inactive) << "tap 0 is not below taps() = 0";
    }
}

TEST(ParticleDelay, AReadThatStraddlesTheEndOfTheRingReturnsTheSamplesOfTheModel)
{
    constexpr size_t c_short = 100;
    constexpr size_t c_ring = c_short + 4;
    Random random(99);
    std::vector<float> input(c_ring * 4);
    for (auto& x : input)
    {
        x = random.uniform() - 0.5f;
    }
    const float hardLeft = Approximation::remezCosP4<Approximation::DomainMinusOneToOne>(0.0f); // pan -1
    size_t compared = 0;
    for (double distance = 10.0; distance < static_cast<double>(c_short) - 0.5; distance += 0.37)
    {
        ParticleDelay sut(c_short);
        ParticleRequest r = request(distance, 1.0, 100000.0);
        r.fadeIn = 32.0;
        r.fadeOut = 32.0;
        r.pan = -1.0f;
        r.panEnd = -1.0f;
        size_t tap = 0;
        sut.setTaps(1);
        ASSERT_TRUE(sut.popFinished(tap));
        sut.assign(0, r);
        const auto whole = static_cast<size_t>(distance);
        const auto fraction = static_cast<float>(distance - static_cast<double>(whole));
        for (size_t n = 0; n < input.size(); ++n)
        {
            const float out = sut.process(input[n]).left;
            if (n < 40 || n < whole + 2)
            {
                continue; // still in the fade in, or before the model has history
            }
            const std::array<float, 4> y{input[n - whole - 2], input[n - whole - 1], input[n - whole],
                                         input[n - whole + 1]};
            EXPECT_NEAR(out, hermite43x(y.data(), 1.0f - fraction) * hardLeft, 2.0e-5f)
                << "distance " << distance << " call " << n << " write index " << n % c_ring;
            ++compared;
        }
    }
    EXPECT_GT(compared, 10000u);
}

TEST(ParticleDelay, TheSlotsAboveTheHighestTapThatWaitsOrPlaysAreNotVisited)
{
    ParticleDelay sut(c_maxDelay);
    sut.setReleaseSamples(100);
    sut.setTaps(4);
    EXPECT_EQ(sut.visitedSlots(), 0u) << "four taps asked for, nothing answered";
    size_t tap = 0;
    while (sut.popFinished(tap))
    {
    }
    ParticleRequest r = request(1000.0, 1.0, 1000.0);
    sut.assign(0, r);
    r.wait = 500.0;
    sut.assign(2, r);
    EXPECT_EQ(sut.visitedSlots(), 3u) << "a waiting particle is visited too";
    for (size_t n = 0; n < 1100; ++n)
    {
        (void) sut.process(1.0f);
    }
    EXPECT_EQ(sut.visitedSlots(), 3u) << "the first one has ended, the third ends at 1500";
    for (size_t n = 0; n < 500; ++n)
    {
        (void) sut.process(1.0f);
    }
    EXPECT_EQ(sut.visitedSlots(), 0u);
    sut.assign(1, request(1000.0, 1.0, 5000.0));
    sut.assign(3, request(1000.0, 1.0, 5000.0));
    EXPECT_EQ(sut.visitedSlots(), 4u);
    sut.setTaps(2);
    for (size_t n = 0; n < 200; ++n)
    {
        (void) sut.process(1.0f);
    }
    EXPECT_EQ(sut.visitedSlots(), 2u) << "tap 3 was released and is gone";
    sut.restartAll();
    for (size_t n = 0; n < 200; ++n)
    {
        (void) sut.process(1.0f);
    }
    EXPECT_EQ(sut.visitedSlots(), 0u) << "the restart faded tap 1 out";
    EXPECT_EQ(sut.playingCount(), 0u);
}

TEST(ParticleDelay, AnImpulseArrivesAfterTheDistanceAtTheLongestDelayToo)
{
    for (const size_t distance : {size_t{4}, size_t{1000}, c_maxDelay})
    {
        ParticleDelay sut(c_maxDelay);
        ParticleRequest r = request(static_cast<double>(distance), 1.0, 6000.0);
        r.wait = static_cast<double>(distance) + 1000.0;
        sut.assign(0, r);
        size_t arrival = 0;
        float peak = 0.0f;
        for (size_t n = 0; n < 8000 + 2 * distance; ++n)
        {
            const auto out = sut.process(n == 3000 ? 1.0f : 0.0f);
            if (out.left > peak)
            {
                peak = out.left;
                arrival = n;
            }
        }
        EXPECT_EQ(arrival, 3000 + distance) << "distance " << distance;
    }
}

TEST(ParticleDelay, FirstAndLastSampleOfALifeAreExactlyZeroAndThenItIsSilent)
{
    ParticleDelay sut(c_maxDelay);
    for (size_t n = 0; n < 3000; ++n)
    {
        (void) sut.process(1.0f);
    }
    ParticleRequest r = request(1000.0, 1.0, 800.0);
    r.fadeIn = 100.0;
    r.fadeOut = 300.0;
    const auto plan = sut.assign(0, r);
    ASSERT_EQ(plan.life, 800u);
    std::vector<float> out;
    for (size_t n = 0; n < 900; ++n)
    {
        out.push_back(sut.process(1.0f).left);
    }
    EXPECT_EQ(out[0], 0.0f);
    EXPECT_EQ(out[799], 0.0f);
    EXPECT_EQ(out[800], 0.0f);
    EXPECT_GT(out[1], 0.0f);
    EXPECT_GT(out[798], 0.0f);
    for (size_t n = 100; n < 500; ++n)
    {
        EXPECT_NEAR(out[n], c_centre, 1.0e-5f) << n;
    }
    for (size_t n = 1; n < 100; ++n)
    {
        EXPECT_GE(out[n], out[n - 1]) << n;
    }
    for (size_t n = 501; n < 800; ++n)
    {
        EXPECT_LE(out[n], out[n - 1]) << n;
    }
}

TEST(ParticleDelay, FadesAreRaisedCosinesWithinTheLinearRuns)
{
    // The fade is a chain of linear runs (at most 32 samples, at least 8 per fade) between points of remezCosP4 shaped
    // as 1 - cos^2: the largest chord error of the raised cosine is (1 / runs)^2 * pi^2 / 16 = 9.6e-3 for 8 runs,
    // the polynomial adds 1.2e-3.
    for (const double fade : {32.0, 40.0, 100.0, 255.0, 400.0, 4800.0})
    {
        const double life = 3.0 * fade + 100.0;
        ParticleDelay sut(c_maxDelay);
        for (size_t n = 0; n < 3000; ++n)
        {
            (void) sut.process(1.0f);
        }
        ParticleRequest r = request(1000.0, 1.0, life);
        r.fadeIn = fade;
        r.fadeOut = fade;
        sut.assign(0, r);
        double worst = 0.0;
        for (size_t n = 0; n < static_cast<size_t>(life); ++n)
        {
            const float value = sut.process(1.0f).left / c_centre;
            double expected = 1.0;
            if (static_cast<double>(n) < fade)
            {
                expected = 0.5 * (1.0 - std::cos(c_pi * static_cast<double>(n) / fade));
            }
            else if (static_cast<double>(n) >= life - fade)
            {
                expected = 0.5 * (1.0 - std::cos(c_pi * (life - 1.0 - static_cast<double>(n)) / fade));
            }
            worst = std::max(worst, std::abs(static_cast<double>(value) - expected));
        }
        EXPECT_LT(worst, 1.1e-2) << "fade of " << fade << " samples";
    }
}

TEST(ParticleDelay, TheFadeMeetsTheHoldAndTheEndsExactly)
{
    ParticleDelay sut(c_maxDelay);
    for (size_t n = 0; n < 3000; ++n)
    {
        (void) sut.process(1.0f);
    }
    ParticleRequest r = request(1000.0, 1.0, 2000.0);
    r.fadeIn = 333.0;
    r.fadeOut = 777.0;
    sut.assign(0, r);
    std::vector<float> out(2000);
    for (auto& value : out)
    {
        value = sut.process(1.0f).left / c_centre;
    }
    EXPECT_EQ(out.front(), 0.0f);
    EXPECT_EQ(out.back(), 0.0f);
    EXPECT_NEAR(out[333], 1.0f, 1.0e-6f) << "the first sample after the fade in is the hold";
    EXPECT_NEAR(out[332], 1.0f, 2.0e-3f);
    EXPECT_NEAR(out[2000 - 778], 1.0f, 1.0e-6f) << "the last sample before the fade out";
    for (size_t n = 1; n < 333; ++n)
    {
        EXPECT_GE(out[n], out[n - 1]) << "monotonic in " << n;
    }
    for (size_t n = 1222; n < 2000; ++n)
    {
        EXPECT_LE(out[n], out[n - 1]) << "monotonic out " << n;
    }
}

TEST(ParticleDelay, PanIsConstantPowerAndMovesOverTheLife)
{
    struct Case
    {
        float from;
        float to;
    };
    for (const Case c : {Case{-1.0f, -1.0f}, Case{0.0f, 0.0f}, Case{1.0f, 1.0f}, Case{-1.0f, 1.0f}, Case{0.7f, -0.3f}})
    {
        ParticleDelay sut(c_maxDelay);
        for (size_t n = 0; n < 3000; ++n)
        {
            (void) sut.process(1.0f);
        }
        ParticleRequest r = request(1000.0, 1.0, 4000.0);
        r.level = 0.5f;
        r.pan = c.from;
        r.panEnd = c.to;
        r.fadeIn = 32.0;
        r.fadeOut = 32.0;
        sut.assign(0, r);
        double worstPower = 0.0;
        float firstLeft = 0.0f;
        float firstRight = 0.0f;
        float lastLeft = 0.0f;
        float lastRight = 0.0f;
        for (size_t n = 0; n < 4000; ++n)
        {
            const auto out = sut.process(1.0f);
            if (n >= 32 && n < 3968)
            {
                const double power = static_cast<double>(out.left * out.left + out.right * out.right);
                worstPower = std::max(worstPower, std::abs(power - 0.25));
            }
            if (n == 40)
            {
                firstLeft = out.left;
                firstRight = out.right;
            }
            if (n == 3960)
            {
                lastLeft = out.left;
                lastRight = out.right;
            }
        }
        EXPECT_LT(worstPower, 3.0e-3) << c.from << " to " << c.to;
        if (c.from == -1.0f)
        {
            EXPECT_GT(firstLeft, 10.0f * firstRight);
        }
        if (c.to == 1.0f)
        {
            EXPECT_GT(lastRight, 10.0f * lastLeft);
        }
        if (c.from == 1.0f)
        {
            EXPECT_GT(firstRight, 10.0f * firstLeft);
        }
    }
}

TEST(ParticleDelay, PanGainsFollowTheQuarterCircleWithinTheApproximationError)
{
    // A life of 200000 samples makes the step of the pan between two gain updates so small that the linear ramp between
    // them is exact to 1e-9. What is left is the error of remezCosP4 (6e-4) and remezSinP3 (4.5e-3) against the circle,
    // so the sum of the squares is off by up to 1 %; against the polynomials themselves at the exact position the
    // gains must hold to the float sum of the steps (3.5e-5 measured after 4700 blocks, an error of the position of
    // 0.002 degrees).
    constexpr double c_life = 200000.0;
    ParticleDelay sut(c_maxDelay);
    for (size_t n = 0; n < 3000; ++n)
    {
        (void) sut.process(1.0f);
    }
    ParticleRequest r = request(1000.0, 1.0, c_life);
    r.fadeIn = 32.0;
    r.fadeOut = 32.0;
    r.pan = -1.0f;
    r.panEnd = 1.0f;
    sut.assign(0, r);
    double worstCircle = 0.0;
    double worstPower = 0.0;
    double worstModel = 0.0;
    for (size_t n = 0; n < 150000; ++n)
    {
        const auto out = sut.process(1.0f);
        if (n < 64)
        {
            continue;
        }
        const double angle = static_cast<double>(n) / c_life * c_pi / 2.0;
        worstCircle = std::max(worstCircle, std::abs(static_cast<double>(out.left) - std::cos(angle)));
        worstCircle = std::max(worstCircle, std::abs(static_cast<double>(out.right) - std::sin(angle)));
        const auto u = static_cast<float>(static_cast<double>(n) / c_life);
        worstModel = std::max(worstModel, std::abs(static_cast<double>(out.left) -
                                                   Approximation::remezCosP4<Approximation::DomainMinusOneToOne>(u)));
        worstModel = std::max(worstModel, std::abs(static_cast<double>(out.right) -
                                                   Approximation::remezSinP3<Approximation::DomainMinusOneToOne>(u)));
        const double power = static_cast<double>(out.left) * out.left + static_cast<double>(out.right) * out.right;
        worstPower = std::max(worstPower, std::abs(power - 1.0));
    }
    EXPECT_LT(worstCircle, 5.0e-3);
    EXPECT_LT(worstPower, 1.5e-2);
    EXPECT_LT(worstModel, 1.0e-4) << "the position advances by a step per block: its float sum may not drift";
}

TEST(ParticleDelay, GuardGivesTheDocumentedPlanForTheBoundaryCases)
{
    const ParticleDelay sut(c_maxDelay);
    {
        // faster than the write head: arrives at the minimum distance after 498 samples
        const auto plan = sut.resolve(request(1000.0, 3.0, 5000.0));
        EXPECT_TRUE(plan.lifeShortened);
        EXPECT_FALSE(plan.rateClamped);
        EXPECT_EQ(plan.life, 498u);
        EXPECT_LE(plan.distance - 2.0 * plan.life, 1000.0 - 2.0 * 498.0 + 1.0e-9);
        EXPECT_GE(plan.distance - 2.0 * plan.life, ParticleDelay::c_minDistance);
    }
    {
        // too close to arrive within the shortest life: the rate gives way, the life stays
        const auto plan = sut.resolve(request(10.0, 4.0, 5000.0));
        EXPECT_TRUE(plan.rateClamped);
        EXPECT_FALSE(plan.lifeShortened);
        EXPECT_EQ(plan.life, ParticleDelay::c_minLife);
        EXPECT_NEAR(plan.rate, 1.09375, 1.0e-12);
        EXPECT_NEAR(plan.distance + (1.0 - plan.rate) * plan.life, ParticleDelay::c_minDistance, 1.0e-9);
    }
    {
        // at the minimum distance only rate 1 fits
        const auto plan = sut.resolve(request(ParticleDelay::c_minDistance, 2.0, 5000.0));
        EXPECT_DOUBLE_EQ(plan.rate, 1.0);
        EXPECT_EQ(plan.life, ParticleDelay::c_minLife) << "no room: the shortest life";
    }
    {
        // reverse runs away from the write head: limited by the length of the line
        const auto plan = sut.resolve(request(19000.0, -1.0, 5000.0));
        EXPECT_TRUE(plan.lifeShortened);
        EXPECT_EQ(plan.life, 500u);
    }
    {
        // a rate that fits does not change anything
        const auto plan = sut.resolve(request(10000.0, 0.5, 5000.0));
        EXPECT_FALSE(plan.lifeShortened);
        EXPECT_FALSE(plan.rateClamped);
        EXPECT_FALSE(plan.distanceClamped);
        EXPECT_EQ(plan.life, 5000u);
        EXPECT_EQ(plan.fadeIn, 1250u);
        EXPECT_EQ(plan.fadeOut, 1250u);
    }
    {
        const auto plan = sut.resolve(request(-5.0, 9.0, 1.0));
        EXPECT_TRUE(plan.distanceClamped);
        EXPECT_DOUBLE_EQ(plan.distance, ParticleDelay::c_minDistance);
        EXPECT_GE(plan.life, ParticleDelay::c_minLife);
        EXPECT_DOUBLE_EQ(plan.rate, 1.0);
        const auto far = sut.resolve(request(1.0e9, 0.0, 5000.0));
        EXPECT_DOUBLE_EQ(far.distance, static_cast<double>(c_maxDelay));
    }
}

TEST(ParticleDelay, EveryPlanKeepsTheWholePathInsideTheLine)
{
    const ParticleDelay sut(c_maxDelay);
    Random random(7);
    const double lo = ParticleDelay::c_minDistance;
    const double hi = c_maxDelay;
    for (int i = 0; i < 20000; ++i)
    {
        ParticleRequest r;
        r.distance = (random.uniformDouble() * 1.4 - 0.2) * hi;
        r.rate = random.uniformDouble() * 12.0 - 6.0;
        r.life = std::pow(10.0, random.uniformDouble() * 5.5);
        r.fadeIn = random.uniform() < 0.3f ? -1.0 : random.uniformDouble() * 30000.0;
        r.fadeOut = random.uniform() < 0.3f ? -1.0 : random.uniformDouble() * 30000.0;
        const auto plan = sut.resolve(r);
        const double slope = 1.0 - plan.rate;
        const double last = plan.distance + slope * static_cast<double>(plan.life);
        ASSERT_GE(plan.distance, lo);
        ASSERT_LE(plan.distance, hi);
        ASSERT_GE(last, lo - 1.0e-6) << "distance " << r.distance << " rate " << r.rate << " life " << r.life;
        ASSERT_LE(last, hi + 1.0e-6) << "distance " << r.distance << " rate " << r.rate << " life " << r.life;
        ASSERT_GE(plan.life, ParticleDelay::c_minLife);
        ASSERT_GE(plan.fadeIn, ParticleDelay::c_minFade);
        ASSERT_GE(plan.fadeOut, ParticleDelay::c_minFade);
        ASSERT_LE(plan.fadeIn + plan.fadeOut, plan.life);
        ASSERT_LE(std::abs(plan.rate), ParticleDelay::c_maxRate);
    }
}

TEST(ParticleDelay, TheReadHeadStaysInsideTheLineSampleBySample)
{
    ParticleDelay sut(c_maxDelay);
    sut.setTaps(ParticleDelay::c_maxTaps);
    Random random(11);
    for (int round = 0; round < 4; ++round)
    {
        for (size_t tap = 0; tap < ParticleDelay::c_maxTaps; ++tap)
        {
            size_t finished = 0;
            while (sut.popFinished(finished))
            {
            }
            ParticleRequest r;
            r.distance = (random.uniformDouble() * 1.2 - 0.1) * c_maxDelay;
            r.rate = random.uniformDouble() * 10.0 - 5.0;
            r.life = 100.0 + random.uniformDouble() * 30000.0;
            sut.assign(tap, r);
        }
        for (size_t n = 0; n < 32000; ++n)
        {
            (void) sut.process(random.uniform() - 0.5f);
            for (size_t tap = 0; tap < ParticleDelay::c_maxTaps; ++tap)
            {
                if (sut.state(tap) != ParticleDelay::State::Playing)
                {
                    continue;
                }
                const double d = sut.distance(tap);
                ASSERT_GE(d, ParticleDelay::c_minDistance) << "tap " << tap << " sample " << n;
                ASSERT_LE(d, static_cast<double>(c_maxDelay)) << "tap " << tap << " sample " << n;
            }
        }
    }
}

TEST(ParticleDelay, SetTapsRequestsInOrderAndAFinishedParticleAsksAgain)
{
    ParticleDelay sut(c_maxDelay);
    sut.setTaps(3);
    EXPECT_EQ(sut.finishedCount(), 3u);
    size_t tap = 99;
    for (size_t expected = 0; expected < 3; ++expected)
    {
        ASSERT_TRUE(sut.popFinished(tap));
        EXPECT_EQ(tap, expected);
        EXPECT_EQ(sut.state(tap), ParticleDelay::State::Pending);
        sut.assign(tap, request(1000.0, 1.0, 200.0 + 100.0 * static_cast<double>(tap)));
        EXPECT_EQ(sut.state(tap), ParticleDelay::State::Playing);
    }
    EXPECT_FALSE(sut.popFinished(tap));
    EXPECT_EQ(sut.playingCount(), 3u);
    std::vector<size_t> order;
    for (size_t n = 0; n < 400; ++n)
    {
        (void) sut.process(0.5f);
        while (sut.popFinished(tap))
        {
            order.push_back(tap);
        }
    }
    ASSERT_EQ(order.size(), 3u);
    EXPECT_EQ(order[0], 0u);
    EXPECT_EQ(order[1], 1u);
    EXPECT_EQ(order[2], 2u);
    EXPECT_EQ(sut.playingCount(), 0u);
    EXPECT_EQ(sut.state(1), ParticleDelay::State::Pending);
}

TEST(ParticleDelay, WaitDelaysTheStartByExactlyThatManySamples)
{
    ParticleDelay sut(c_maxDelay);
    for (size_t n = 0; n < 3000; ++n)
    {
        (void) sut.process(1.0f);
    }
    ParticleRequest r = request(1000.0, 1.0, 500.0);
    r.wait = 250.0;
    r.fadeIn = 32.0;
    sut.assign(0, r);
    EXPECT_EQ(sut.state(0), ParticleDelay::State::Waiting);
    size_t first = 0;
    bool seen = false;
    for (size_t n = 0; n < 1000; ++n)
    {
        const auto out = sut.process(1.0f);
        if (!seen && out.left != 0.0f)
        {
            seen = true;
            first = n;
        }
    }
    EXPECT_EQ(first, 251u) << "call 250 is the first of the life and has the window 0";
}

TEST(ParticleDelay, LoweringTapsReleasesTheParticlesAboveWithoutRequestingThem)
{
    ParticleDelay sut(c_maxDelay);
    sut.setReleaseSamples(100);
    sut.setTaps(4);
    size_t tap = 0;
    while (sut.popFinished(tap))
    {
        sut.assign(tap, request(1000.0, 1.0, 10000.0));
    }
    for (size_t n = 0; n < 6000; ++n)
    {
        (void) sut.process(1.0f);
    }
    sut.setTaps(2);
    EXPECT_EQ(sut.state(2), ParticleDelay::State::Playing);
    float lastTwo = 0.0f;
    for (size_t n = 0; n < 150; ++n)
    {
        lastTwo = sut.process(1.0f).left;
    }
    EXPECT_EQ(sut.state(2), ParticleDelay::State::Inactive);
    EXPECT_EQ(sut.state(3), ParticleDelay::State::Inactive);
    EXPECT_EQ(sut.state(1), ParticleDelay::State::Playing);
    EXPECT_FALSE(sut.popFinished(tap));
    EXPECT_NEAR(lastTwo, 2.0f * c_centre, 1.0e-4f) << "only two particles remain";
    // a particle above taps() that ends by itself is not requested either
    sut.assign(3, request(1000.0, 1.0, 200.0));
    for (size_t n = 0; n < 300; ++n)
    {
        (void) sut.process(1.0f);
    }
    EXPECT_FALSE(sut.popFinished(tap));
}

TEST(ParticleDelay, TheReleaseIsAnLinearFadeWithoutAStep)
{
    ParticleDelay sut(c_maxDelay);
    sut.setReleaseSamples(200);
    sut.setTaps(1);
    size_t tap = 0;
    ASSERT_TRUE(sut.popFinished(tap));
    sut.assign(0, request(1000.0, 1.0, 20000.0));
    for (size_t n = 0; n < 8000; ++n)
    {
        (void) sut.process(1.0f);
    }
    sut.setTaps(0);
    float previous = sut.process(1.0f).left;
    EXPECT_NEAR(previous, c_centre, 1.0e-4f);
    float biggestStep = 0.0f;
    for (size_t n = 0; n < 199; ++n)
    {
        const float value = sut.process(1.0f).left;
        biggestStep = std::max(biggestStep, std::abs(value - previous));
        EXPECT_LT(value, previous + 1.0e-6f);
        previous = value;
    }
    EXPECT_LT(biggestStep, c_centre / 150.0f);
    EXPECT_LT(previous, 0.01f);
}

TEST(ParticleDelay, AReleaseInTheMiddleOfAFadeRunOnlyScalesTheRestOfTheLife)
{
    // Two identical engines, one gets its tap lowered at a sample that is neither a pan block nor the end of a fade run
    // (17: the run of 12 to 23 of a fade in of 100 samples is under way, where the raised cosine is far from a line):
    // from then on its output is the other one's times the release ramp.
    constexpr uint32_t c_release = 100;
    ParticleDelay plain(c_maxDelay);
    ParticleDelay released(c_maxDelay);
    Random random(5);
    for (size_t n = 0; n < 3000; ++n) // history for the particles to read
    {
        const float x = random.uniform() - 0.5f;
        (void) plain.process(x);
        (void) released.process(x);
    }
    for (ParticleDelay* sut : {&plain, &released})
    {
        sut->setReleaseSamples(c_release);
        sut->setTaps(1);
        size_t tap = 0;
        ASSERT_TRUE(sut->popFinished(tap));
        ParticleRequest r = request(1000.0, 1.0, 3000.0);
        r.fadeIn = 100.0;
        r.fadeOut = 500.0;
        r.pan = -0.5f;
        r.panEnd = 0.6f;
        sut->assign(0, r);
    }
    constexpr size_t c_at = 17;
    double largest = 0.0;
    for (size_t n = 0; n < 400; ++n)
    {
        if (n == c_at)
        {
            released.setTaps(0);
        }
        const float x = random.uniform() - 0.5f;
        const auto a = plain.process(x);
        const auto b = released.process(x);
        if (n < c_at)
        {
            EXPECT_EQ(a.left, b.left) << n;
            continue;
        }
        largest = std::max(largest, static_cast<double>(std::abs(a.left)));
        const size_t k = n - c_at;
        const float ramp = k < c_release ? 1.0f - static_cast<float>(k) / static_cast<float>(c_release) : 0.0f;
        EXPECT_NEAR(b.left, a.left * ramp, 2.0e-6f) << "sample " << n;
        EXPECT_NEAR(b.right, a.right * ramp, 2.0e-6f) << "sample " << n;
    }
    EXPECT_GT(largest, 0.05) << "the particle plays something while it is released";
    EXPECT_EQ(released.playingCount(), 0u);
    EXPECT_EQ(plain.playingCount(), 1u);
}

TEST(ParticleDelay, RaisingTapsAgainDuringTheReleaseFadesBackIn)
{
    ParticleDelay sut(c_maxDelay);
    sut.setReleaseSamples(400);
    sut.setTaps(1);
    size_t tap = 0;
    ASSERT_TRUE(sut.popFinished(tap));
    ParticleRequest r = request(1000.0, 1.0, 40000.0);
    r.fadeIn = 100.0;
    sut.assign(0, r);
    for (size_t n = 0; n < 8000; ++n)
    {
        (void) sut.process(1.0f);
    }
    sut.setTaps(0);
    float previous = 0.0f;
    for (size_t n = 0; n < 200; ++n)
    {
        previous = sut.process(1.0f).left;
    }
    sut.setTaps(1);
    float biggestStep = 0.0f;
    for (size_t n = 0; n < 600; ++n)
    {
        const float value = sut.process(1.0f).left;
        biggestStep = std::max(biggestStep, std::abs(value - previous));
        previous = value;
    }
    EXPECT_LT(biggestStep, c_centre / 300.0f);
    EXPECT_NEAR(previous, c_centre, 1.0e-4f);
    EXPECT_EQ(sut.state(0), ParticleDelay::State::Playing);
}

TEST(ParticleDelay, ResetEmptiesTheLineAndRequestsTheTapsAgain)
{
    ParticleDelay sut(c_maxDelay);
    sut.setTaps(2);
    size_t tap = 0;
    while (sut.popFinished(tap))
    {
        sut.assign(tap, request(1000.0, 1.0, 5000.0));
    }
    for (size_t n = 0; n < 4000; ++n)
    {
        (void) sut.process(1.0f);
    }
    sut.reset();
    EXPECT_EQ(sut.finishedCount(), 2u);
    EXPECT_EQ(sut.playingCount(), 0u);
    sut.assign(0, request(1000.0, 1.0, 3000.0));
    float peak = 0.0f;
    for (size_t n = 0; n < 900; ++n)
    {
        peak = std::max(peak, std::abs(sut.process(0.0f).left));
    }
    EXPECT_EQ(peak, 0.0f) << "nothing of the old line remains";
}

TEST(ParticleDelay, NonFiniteRequestsAreMadeHarmless)
{
    ParticleDelay sut(c_maxDelay);
    constexpr double nan = std::numeric_limits<double>::quiet_NaN();
    constexpr double inf = std::numeric_limits<double>::infinity();
    ParticleRequest r;
    r.distance = nan;
    r.rate = inf;
    r.life = -inf;
    r.fadeIn = nan;
    r.fadeOut = inf;
    r.wait = nan;
    r.level = std::numeric_limits<float>::quiet_NaN();
    r.pan = std::numeric_limits<float>::infinity();
    r.panEnd = -std::numeric_limits<float>::infinity();
    const auto plan = sut.assign(0, r);
    EXPECT_GE(plan.distance, ParticleDelay::c_minDistance);
    EXPECT_GE(plan.life, ParticleDelay::c_minLife);
    EXPECT_EQ(plan.wait, 0u);
    EXPECT_FLOAT_EQ(plan.level, 0.0f);
    for (size_t n = 0; n < 2000; ++n)
    {
        const auto out = sut.process(0.3f);
        ASSERT_TRUE(std::isfinite(out.left) && std::isfinite(out.right));
    }
    EXPECT_EQ(sut.assign(ParticleDelay::c_maxTaps, r).life, 0u);
}

TEST(ParticleDelay, SixtyFourParticlesAddUp)
{
    ParticleDelay sut(c_maxDelay);
    sut.setTaps(ParticleDelay::c_maxTaps);
    size_t tap = 0;
    while (sut.popFinished(tap))
    {
        ParticleRequest r = request(1000.0 + 10.0 * static_cast<double>(tap), 1.0, 20000.0);
        r.level = 1.0f / 64.0f;
        sut.assign(tap, r);
    }
    for (size_t n = 0; n < 6000; ++n)
    {
        (void) sut.process(1.0f);
    }
    const auto out = sut.process(1.0f);
    EXPECT_NEAR(out.left, c_centre, 1.0e-4f);
    EXPECT_NEAR(out.right, c_centreRight, 1.0e-4f);
    EXPECT_EQ(sut.playingCount(), 64u);
}


TEST(ParticleDelay, RestartAllFadesTheParticlesOutAndRequestsTheTapsAgain)
{
    ParticleDelay sut(c_maxDelay);
    sut.setReleaseSamples(200);
    sut.setTaps(3);
    size_t tap = 0;
    while (sut.popFinished(tap))
    {
        sut.assign(tap, request(1000.0, 1.0, 40000.0));
    }
    ParticleRequest later = request(1000.0, 1.0, 40000.0);
    later.wait = 30000.0;
    sut.assign(2, later);
    for (size_t n = 0; n < 8000; ++n)
    {
        (void) sut.process(1.0f);
    }
    sut.restartAll();
    EXPECT_TRUE(sut.restarting(0));
    EXPECT_TRUE(sut.restarting(1));
    EXPECT_EQ(sut.state(2), ParticleDelay::State::Pending) << "a particle that has not started is requested at once";
    ASSERT_TRUE(sut.popFinished(tap));
    EXPECT_EQ(tap, 2u);
    EXPECT_FALSE(sut.popFinished(tap)) << "the two that play are requested when their fade is over";
    float previous = sut.process(1.0f).left;
    float biggestStep = 0.0f;
    for (size_t n = 0; n < 199; ++n)
    {
        const float value = sut.process(1.0f).left;
        biggestStep = std::max(biggestStep, std::abs(value - previous));
        previous = value;
    }
    EXPECT_LT(biggestStep, 2.0f * c_centre / 150.0f) << "a linear fade, no step";
    (void) sut.process(1.0f);
    EXPECT_FALSE(sut.restarting(0));
    EXPECT_EQ(sut.state(0), ParticleDelay::State::Pending);
    EXPECT_EQ(sut.state(1), ParticleDelay::State::Pending);
    ASSERT_TRUE(sut.popFinished(tap));
    EXPECT_EQ(tap, 0u);
    ASSERT_TRUE(sut.popFinished(tap));
    EXPECT_EQ(tap, 1u);
    EXPECT_FALSE(sut.popFinished(tap));
    sut.assign(0, request(1000.0, 1.0, 40000.0));
    EXPECT_EQ(sut.state(0), ParticleDelay::State::Playing);
    EXPECT_FALSE(sut.restarting(0));
}

TEST(ParticleDelay, ATapLoweredOrRaisedDuringARestartStaysWhatTheKnobSays)
{
    ParticleDelay sut(c_maxDelay);
    sut.setReleaseSamples(100);
    sut.setTaps(2);
    size_t tap = 0;
    while (sut.popFinished(tap))
    {
        sut.assign(tap, request(1000.0, 1.0, 40000.0));
    }
    for (size_t n = 0; n < 4000; ++n)
    {
        (void) sut.process(1.0f);
    }
    sut.restartAll();
    sut.setTaps(1);
    sut.setTaps(2);
    for (size_t n = 0; n < 150; ++n)
    {
        (void) sut.process(1.0f);
    }
    EXPECT_EQ(sut.state(0), ParticleDelay::State::Pending) << "raising the knob does not cancel the restart";
    EXPECT_EQ(sut.state(1), ParticleDelay::State::Pending);
    sut.assign(0, request(1000.0, 1.0, 40000.0));
    sut.assign(1, request(1000.0, 1.0, 40000.0));
    for (size_t n = 0; n < 4000; ++n)
    {
        (void) sut.process(1.0f);
    }
    sut.restartAll();
    sut.setTaps(1);
    for (size_t n = 0; n < 150; ++n)
    {
        (void) sut.process(1.0f);
    }
    EXPECT_EQ(sut.state(1), ParticleDelay::State::Inactive) << "a tap above the knob is not requested again";
}


TEST(ParticleDelay, AParticleThatEndsByItselfDuringARestartIsRequestedOnceAndIsNotRestartingAnyMore)
{
    ParticleDelay sut(c_maxDelay);
    sut.setReleaseSamples(400);
    sut.setTaps(1);
    size_t tap = 0;
    ASSERT_TRUE(sut.popFinished(tap));
    sut.assign(0, request(1000.0, 1.0, 5000.0));
    for (size_t n = 0; n < 4800; ++n)
    {
        (void) sut.process(1.0f);
    }
    sut.restartAll();
    EXPECT_TRUE(sut.restarting(0));
    for (size_t n = 0; n < 300; ++n)
    {
        (void) sut.process(1.0f);
    }
    EXPECT_EQ(sut.state(0), ParticleDelay::State::Pending) << "its life was over before the fade";
    EXPECT_FALSE(sut.restarting(0));
    ASSERT_TRUE(sut.popFinished(tap));
    EXPECT_FALSE(sut.popFinished(tap));
}

}
