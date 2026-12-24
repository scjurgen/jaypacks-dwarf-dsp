#include <gtest/gtest.h>

#include <cmath>
#include <cstddef>
#include <cstdio>
#include <string>
#include <vector>

#include "dsp/Numbers/Random.h"
#include "dsp/Sequencing/BarClock.h"

namespace jp::test
{

namespace
{
constexpr double c_rate{48000.0};
constexpr size_t c_block{128};

size_t meter(const std::string& label)
{
    for (size_t i = 0; i < c_meterCount; ++i)
    {
        if (label == c_meters[i].label)
        {
            return i;
        }
    }
    ADD_FAILURE() << "no meter " << label;
    return 0;
}

struct Hit
{
    size_t frame;
    Accent accent;
    size_t inBar;
};

/// Runs the clock from frame on and appends what it clicks.
void run(BarClock& clock, size_t& frame, const size_t count, std::vector<Hit>& hits)
{
    BarClick click{};
    for (size_t i = 0; i < count; ++i, ++frame)
    {
        if (clock.advance(click))
        {
            hits.push_back({frame, click.accent, click.clickInBar});
        }
    }
}

std::string places(const std::vector<Hit>& hits)
{
    std::string text;
    for (const Hit& hit : hits)
    {
        text += std::to_string(hit.inBar + 1);
        text += hit.accent == Accent::Strong ? "S " : hit.accent == Accent::Medium ? "M " : " ";
    }
    return text;
}

std::vector<size_t> frames(const std::vector<Hit>& hits)
{
    std::vector<size_t> result;
    for (const Hit& hit : hits)
    {
        result.push_back(hit.frame);
    }
    return result;
}

BarClock freeClock(const std::string& label, const double bpm)
{
    BarClock clock;
    clock.setSampleRate(static_cast<float>(c_rate));
    clock.setTempo(bpm);
    clock.setMeter(meter(label));
    clock.start();
    return clock;
}

/// The beat position mod-host sends at a frame since the transport started: bar and barBeat, the latter as a float.
double hostBeats(const size_t frame, const double bpm)
{
    const double beats = static_cast<double>(frame) * bpm / (60.0 * c_rate);
    const double bar = std::floor(beats / 4.0);
    return bar * 4.0 + static_cast<double>(static_cast<float>(beats - bar * 4.0));
}
}

TEST(BarClock, ClicksFallWithinOneSampleOfTheTempo)
{
    for (const auto& [label, bpm] : {std::pair{"4/4", 40.0}, std::pair{"4/4", 137.3}, std::pair{"4/4", 300.0},
                                     std::pair{"6/8", 97.0}, std::pair{"4+4+3/8", 300.0}})
    {
        BarClock clock = freeClock(label, bpm);
        std::vector<Hit> hits;
        size_t frame = 0;
        run(clock, frame, 120 * 48000, hits);
        const double spacing = 60.0 * c_rate / (bpm * c_meters[meter(label)].clicksPerBeat);
        ASSERT_EQ(hits.size(), static_cast<size_t>(std::ceil(static_cast<double>(frame) / spacing - 1e-9)));
        double worst = 0.0;
        for (size_t k = 0; k < hits.size(); ++k)
        {
            const double late = static_cast<double>(hits[k].frame) - static_cast<double>(k) * spacing;
            ASSERT_GT(late, -0.01) << label << " " << bpm << " click " << k;
            worst = std::max(worst, late);
        }
        std::printf("[ clock    ] %s at %.1f bpm: %zu clicks in 120 s, at most %.3f samples late\n", label, bpm,
                    hits.size(), worst);
        EXPECT_LT(worst, 1.0);
    }
}

TEST(BarClock, FreeRunningStartsOnOne)
{
    BarClock clock = freeClock("3+2/4", 120.0);
    std::vector<Hit> hits;
    size_t frame = 0;
    run(clock, frame, 7 * 24000, hits);
    EXPECT_EQ(places(hits), "1S 2 3 4M 5 1S 2 ");
    EXPECT_EQ(hits.front().frame, 0u);
}

TEST(BarClock, ATempoChangeKeepsThePlaceInTheBeat)
{
    BarClock clock = freeClock("4/4", 120.0);
    std::vector<Hit> hits;
    size_t frame = 0;
    run(clock, frame, 36000, hits); // one and a half clicks
    clock.setTempo(60.0);
    run(clock, frame, 100000, hits);
    EXPECT_EQ(frames(hits), (std::vector<size_t>{0, 24000, 60000, 108000}));
}

TEST(BarClock, AMeterChangedBeforeTheFirstClickIsTheFirstBar)
{
    BarClock clock = freeClock("4/4", 120.0);
    clock.setMeter(meter("3/4"));
    std::vector<Hit> hits;
    size_t frame = 0;
    run(clock, frame, 4 * 24000, hits);
    EXPECT_EQ(places(hits), "1S 2 3 1S ");
}

TEST(BarClock, AMeterChangeWaitsForTheBarLine)
{
    BarClock clock = freeClock("4/4", 120.0);
    std::vector<Hit> hits;
    size_t frame = 0;
    run(clock, frame, 30000, hits);
    clock.setMeter(meter("3/4"));
    run(clock, frame, 9 * 24000 - 30000, hits);
    EXPECT_EQ(places(hits), "1S 2 3M 4 1S 2 3 1S 2 ");
}

TEST(BarClock, FromQuartersToEighthsOnTheBarLine)
{
    BarClock clock = freeClock("2/4", 120.0);
    std::vector<Hit> hits;
    size_t frame = 0;
    run(clock, frame, 1000, hits);
    clock.setMeter(meter("6/8"));
    run(clock, frame, 2 * 24000 + 6 * 8000 - 1000, hits);
    EXPECT_EQ(places(hits), "1S 2 1S 2 3 4M 5 6 ");
    // the beat of 120 bpm is a dotted quarter in 6/8: an eighth is 8000 samples
    EXPECT_EQ(frames(hits), (std::vector<size_t>{0, 24000, 48000, 56000, 64000, 72000, 80000, 88000}));
}

TEST(BarClock, FollowingFromBeatZeroEqualsRunningFree)
{
    for (const auto& [label, bpm] : {std::pair{"4/4", 120.0}, std::pair{"5/4", 137.3}, std::pair{"12/8", 97.0}})
    {
        BarClock free = freeClock(label, bpm);
        BarClock host = freeClock(label, bpm);
        std::vector<Hit> expected;
        std::vector<Hit> hits;
        size_t freeFrame = 0;
        size_t frame = 0;
        run(free, freeFrame, 2000 * c_block, expected);
        while (frame < 2000 * c_block)
        {
            host.sync(hostBeats(frame, bpm));
            run(host, frame, c_block, hits);
        }
        ASSERT_EQ(places(hits), places(expected)) << label;
        for (size_t i = 0; i < hits.size(); ++i)
        {
            EXPECT_NEAR(static_cast<double>(hits[i].frame), static_cast<double>(expected[i].frame), 1.0)
                << label << " click " << i;
        }
    }
}

TEST(BarClock, AHostThatJittersNeitherDoublesNorLosesAClick)
{
    BarClock clock = freeClock("4/4", 300.0);
    Random random(7);
    std::vector<Hit> hits;
    size_t frame = 0;
    while (frame < 20000 * c_block)
    {
        const double jitter = frame == 0 ? 0.0 : 0.01 * (random.uniformDouble() - 0.5);
        clock.sync(hostBeats(frame, 300.0) + jitter);
        run(clock, frame, c_block, hits);
    }
    ASSERT_EQ(hits.size(), static_cast<size_t>((frame - 1) / 9600 + 1));
    for (size_t i = 0; i < hits.size(); ++i)
    {
        EXPECT_EQ(hits[i].inBar, i % 4);
        EXPECT_NEAR(static_cast<double>(hits[i].frame), static_cast<double>(i * 9600), 60.0) << i;
    }
}

TEST(BarClock, JoiningWaitsForTheNextClickAndKeepsTheHostsBar)
{
    BarClock clock = freeClock("4/4", 120.0);
    clock.sync(2.5);
    std::vector<Hit> hits;
    size_t frame = 0;
    run(clock, frame, 3 * 24000, hits);
    EXPECT_EQ(places(hits), "4 1S 2 ");
    EXPECT_EQ(frames(hits), (std::vector<size_t>{12000, 36000, 60000}));
}

TEST(BarClock, ARelocationJoinsAgain)
{
    BarClock clock = freeClock("4/4", 120.0);
    std::vector<Hit> hits;
    size_t frame = 0;
    clock.sync(10.3);
    run(clock, frame, 1000, hits);
    EXPECT_TRUE(hits.empty());
    clock.sync(0.0);
    run(clock, frame, 1, hits);
    EXPECT_EQ(places(hits), "1S ");
}

TEST(BarClock, AJumpOfTheHostDoesNotRepeatAClickJustHeard)
{
    // {where the host says it is after clicks 0 to 3, beats run since click 3, the clicks that follow}
    struct Jump
    {
        double to;
        double since;
        const char* places;
        std::vector<size_t> after;
    };
    // a host that moves back to the start of the current beat, or forward to the next one
    for (const Jump& jump : {Jump{3.0, 0.2, "1S ", {24000}},      // click 4 was just heard: on to the next bar
                             Jump{3.0, 0.8, "4 1S ", {0, 24000}}, // long enough ago: the beat grid moved
                             Jump{5.0, 0.2, "3M ", {24000}},      // forward, too close to the last click
                             Jump{5.0, 0.8, "2 3M ", {0, 24000}}})
    {
        BarClock clock = freeClock("4/4", 120.0);
        std::vector<Hit> hits;
        size_t frame = 0;
        clock.sync(0.0);
        run(clock, frame, static_cast<size_t>((3.0 + jump.since) * 24000), hits);
        ASSERT_EQ(places(hits), "1S 2 3M 4 ");
        hits.clear();
        const size_t jumped = frame;
        clock.sync(jump.to);
        run(clock, frame, 36000, hits);
        EXPECT_EQ(places(hits), jump.places) << jump.to << " after " << jump.since;
        ASSERT_EQ(hits.size(), jump.after.size());
        for (size_t i = 0; i < hits.size(); ++i)
        {
            EXPECT_EQ(hits[i].frame - jumped, jump.after[i]) << jump.to << " after " << jump.since;
        }
    }
}

TEST(BarClock, AfterStartTheFirstClickAlwaysSounds)
{
    BarClock clock = freeClock("4/4", 120.0);
    std::vector<Hit> hits;
    size_t frame = 0;
    clock.sync(0.0);
    run(clock, frame, 100, hits);
    clock.start();
    clock.sync(0.0);
    run(clock, frame, 100, hits);
    EXPECT_EQ(places(hits), "1S 1S ");
}

TEST(BarClock, EighthMetersLieOverTheHostsBeatsAsTriplets)
{
    BarClock clock = freeClock("12/8", 120.0);
    std::vector<Hit> hits;
    size_t frame = 0;
    clock.sync(4.0); // the host's second 4/4 bar
    run(clock, frame, 4 * 24000, hits);
    EXPECT_EQ(places(hits), "1S 2 3 4M 5 6 7M 8 9 10M 11 12 ");
}

TEST(BarClock, AMeterChangeWhileFollowingCountsFromTheStartOfTheTransport)
{
    BarClock clock = freeClock("4/4", 120.0);
    std::vector<Hit> hits;
    size_t frame = 0;
    clock.sync(0.0);
    run(clock, frame, 30000, hits); // clicks 1 and 2, then 1.25 beats in
    clock.setMeter(meter("3/4"));
    run(clock, frame, 4 * 24000 - 30000, hits);
    // beats 2 and 3 since the start are places 3 and 1 of a bar of three
    EXPECT_EQ(places(hits), "1S 2 3 1S ");
}

TEST(BarClock, ReleasedItGoesOnWithItsBarLines)
{
    BarClock clock = freeClock("4/4", 120.0);
    std::vector<Hit> hits;
    size_t frame = 0;
    clock.sync(1.0);
    run(clock, frame, 24000, hits);
    clock.release();
    EXPECT_FALSE(clock.following());
    run(clock, frame, 3 * 24000, hits);
    EXPECT_EQ(places(hits), "2 3M 4 1S ");
}

}
