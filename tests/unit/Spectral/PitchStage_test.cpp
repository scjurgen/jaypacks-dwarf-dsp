#include <gtest/gtest.h>

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <vector>

#include "dsp/Delays/HoldLoop.h"
#include "dsp/Numbers/Random.h"
#include "dsp/Spectral/PitchStage.h"
#include "tests/unit/TestHelpers.h"

namespace jp::test
{

namespace
{
constexpr double c_rate{48000.0};
constexpr size_t c_loop{24000};
constexpr size_t c_burst{4800};
constexpr size_t c_frames{10};

/// A sine burst with raised-cosine edges of 5 ms.
float burst(const size_t n, const double hz, const float amplitude = 0.3f)
{
    if (n >= c_burst)
    {
        return 0.0f;
    }
    constexpr size_t c_edge{240};
    double window = 1.0;
    if (n < c_edge)
    {
        window = 0.5 - 0.5 * std::cos(c_pi * static_cast<double>(n) / c_edge);
    }
    else if (n >= c_burst - c_edge)
    {
        window = 0.5 - 0.5 * std::cos(c_pi * static_cast<double>(c_burst - n) / c_edge);
    }
    return amplitude * static_cast<float>(window * std::sin(2.0 * c_pi * hz * static_cast<double>(n) / c_rate));
}

struct Capture
{
    std::vector<float> line;     ///< the loop's read of the line, before the stage
    std::vector<float> returned; ///< what the stage returns into the loop
};

/// A burst through HoldLoop and PitchStage with a loop of c_loop samples, feedback 1, no hold.
Capture runLoop(const float semitones, const double hz, const size_t passes, const size_t frames = c_frames)
{
    PitchStage stage(frames);
    stage.setSampleRate(static_cast<float>(c_rate));
    stage.setSemitones(semitones);
    stage.reset();
    HoldLoop loop(48000);
    loop.setSampleRate(static_cast<float>(c_rate));
    loop.setFeedback(1.0f);
    loop.jumpDelaySamples(stage.lineSamplesFor(c_loop));
    loop.reset();
    Capture capture;
    const size_t total = passes * c_loop + c_loop / 2;
    for (size_t n = 0; n < total; ++n)
    {
        const float out = loop.output();
        const float returned = stage.process(out);
        loop.step(burst(n, hz), returned);
        capture.line.push_back(out);
        capture.returned.push_back(returned);
    }
    return capture;
}

double energy(const std::vector<float>& signal, const size_t from, const size_t to)
{
    double sum = 0.0;
    for (size_t n = from; n < std::min(to, signal.size()); ++n)
    {
        sum += static_cast<double>(signal[n]) * signal[n];
    }
    return sum;
}

/// First sample at which the signal reaches a quarter of its largest value in the range.
size_t onset(const std::vector<float>& signal, const size_t from, const size_t to)
{
    float largest = 0.0f;
    for (size_t n = from; n < std::min(to, signal.size()); ++n)
    {
        largest = std::max(largest, std::abs(signal[n]));
    }
    for (size_t n = from; n < std::min(to, signal.size()); ++n)
    {
        if (std::abs(signal[n]) >= 0.25f * largest)
        {
            return n;
        }
    }
    return to;
}

/// Frequency within +-4 % of a guess that gives the largest tone amplitude over the range.
double frequencyNear(const std::vector<float>& signal, const size_t from, const size_t to, const double guessHz)
{
    const std::vector<float> part(signal.begin() + static_cast<std::ptrdiff_t>(from),
                                  signal.begin() + static_cast<std::ptrdiff_t>(std::min(to, signal.size())));
    double best = guessHz;
    double bestAmplitude = -1.0;
    for (double ratio = 0.96; ratio <= 1.04; ratio += 0.0005)
    {
        const double amplitude = std::abs(toneAmplitude(part, guessHz * ratio, c_rate));
        if (amplitude > bestAmplitude)
        {
            bestAmplitude = amplitude;
            best = guessHz * ratio;
        }
    }
    return best;
}
}

TEST(PitchStage, IsAPureDelayOfItsLatencyAtZeroSemitones)
{
    for (const size_t frames : {8u, 10u})
    {
        PitchStage stage(frames);
        stage.setSemitones(0.0f);
        stage.reset();
        Random random(5);
        std::vector<float> in(48000);
        std::vector<float> out(in.size());
        for (size_t n = 0; n < in.size(); ++n)
        {
            in[n] = random.uniform() - 0.5f;
            out[n] = stage.process(in[n]);
        }
        size_t best = 0;
        double bestSum = 0.0;
        for (size_t lag = 0; lag < 2000; ++lag)
        {
            double sum = 0.0;
            for (size_t n = 4000; n < 40000; ++n)
            {
                sum += static_cast<double>(out[n + lag]) * in[n];
            }
            if (sum > bestSum)
            {
                bestSum = sum;
                best = lag;
            }
        }
        EXPECT_EQ(best, stage.latency()) << frames << " frames";
        EXPECT_EQ(stage.latency(), 128 * frames);
    }
}

TEST(PitchStage, LineLengthMakesTheLoopTheWantedLength)
{
    PitchStage stage(10);
    EXPECT_EQ(stage.latency(), 1280u);
    stage.setSemitones(0.0f);
    EXPECT_EQ(stage.minLoopSamples(), 1281u);
    EXPECT_EQ(stage.lineSamplesFor(24000), 24000u - 1280u);
    EXPECT_EQ(stage.lineSamplesFor(1281), 1u);
    EXPECT_EQ(stage.lineSamplesFor(100), 1u);
    EXPECT_EQ(stage.lineSamplesFor(0), 1u);
}

TEST(PitchStage, InactiveReturnsSilenceAndRestartsFromSilence)
{
    PitchStage stage(8);
    stage.setSemitones(0.0f);
    stage.reset();
    for (size_t n = 0; n < 20000; ++n)
    {
        (void) stage.process(burst(n % 3000, 440.0));
    }
    stage.setActive(false);
    EXPECT_FALSE(stage.isActive());
    for (size_t n = 0; n < 5000; ++n)
    {
        EXPECT_EQ(stage.process(0.3f), 0.0f);
    }
    stage.setActive(true);
    for (size_t n = 0; n < stage.latency(); ++n)
    {
        ASSERT_EQ(stage.process(0.0f), 0.0f) << "sample " << n;
    }
}

TEST(PitchStage, ShiftIsClampedToTheVocodersRange)
{
    PitchStage stage(8);
    stage.setSemitones(-40.0f);
    EXPECT_FLOAT_EQ(stage.semitones(), PhaseVocoderPitchShifter<1>::c_minSemitones);
    stage.setSemitones(40.0f);
    EXPECT_FLOAT_EQ(stage.semitones(), PhaseVocoderPitchShifter<1>::c_maxSemitones);
}

TEST(PitchStage, TheRepeatsOfALoopWithTheStageComeAtTheLoopTime)
{
    for (const float semitones : {0.0f, -12.0f, 7.0f})
    {
        const Capture capture = runLoop(semitones, 800.0, 3);
        const size_t first = onset(capture.returned, c_loop - 2000, c_loop + 2000);
        const size_t second = onset(capture.returned, 2 * c_loop - 2000, 2 * c_loop + 2000);
        std::printf("[ pitchstg ] %+5.1f st: first repeat onset at %zu (loop %zu), second at %zu, spacing %zu\n",
                    static_cast<double>(semitones), first, c_loop, second, second - first);
        // the first onset is the burst's quarter-level point: 98 samples into its 240 sample edge, plus the vocoder's
        // smoothing
        EXPECT_NEAR(static_cast<double>(first), static_cast<double>(c_loop), 150.0);
        EXPECT_NEAR(static_cast<double>(second - first), static_cast<double>(c_loop), 100.0);
    }
}

TEST(PitchStage, EveryPassShiftsAgain)
{
    const Capture capture = runLoop(-12.0f, 1600.0, 4);
    double expected = 1600.0;
    double firstEnergy = 0.0;
    for (size_t pass = 1; pass <= 4; ++pass)
    {
        expected /= 2.0;
        const size_t from = pass * c_loop - 1500;
        const size_t to = pass * c_loop + c_burst + 3000;
        const double measured = frequencyNear(capture.returned, from, to, expected);
        const double e = energy(capture.returned, from, to);
        firstEnergy = pass == 1 ? e : firstEnergy;
        std::printf("[ pitchstg ] pass %zu: %.1f Hz (expected %.1f), %.2f cents, energy %.2f dB re pass 1\n", pass,
                    measured, expected, 1200.0 * std::log2(measured / expected), toDb(std::sqrt(e / firstEnergy)));
        // measured: at most 1.73 cents at 100 Hz, the grid of the search is 0.87 cents
        EXPECT_NEAR(1200.0 * std::log2(measured / expected), 0.0, 5.0) << "pass " << pass;
        EXPECT_GT(toDb(std::sqrt(e / firstEnergy)), -0.5) << "pass " << pass;
    }
}

TEST(PitchStage, GainPerPass)
{
    for (const float semitones : {0.0f, -12.0f, 7.0f})
    {
        for (const double hz : {220.0, 440.0, 1000.0})
        {
            const Capture capture = runLoop(semitones, hz, 2);
            const double before = energy(capture.line, c_loop - 3000, c_loop + c_burst);
            const double after = energy(capture.returned, c_loop - 1500, c_loop + c_burst + 3000);
            const double gainDb = toDb(std::sqrt(after / before));
            std::printf("[ pitchstg ] %+5.1f st %6.0f Hz: one pass %.2f dB\n", static_cast<double>(semitones), hz,
                        gainDb);
            // measured: -0.01 dB at 0 st, -0.17 dB at -12 st, -0.05 dB at +7 st
            EXPECT_GT(gainDb, -0.25);
            EXPECT_LT(gainDb, 0.05);
        }
    }
}

TEST(PitchStage, TheLoopHasTheWantedLengthAtAnyShift)
{
    double largest = 0.0;
    for (const size_t frames : {8u, 10u})
    {
        for (const double st : {-12.0, -9.0, -7.0, -5.0, -3.0, -1.0, -0.5, 0.5, 1.0, 3.0, 5.0, 7.0, 9.0, 12.0})
        {
            const Capture capture = runLoop(static_cast<float>(st), 1000.0, 3, frames);
            const size_t a = onset(capture.returned, c_loop - 2500, c_loop + 2500);
            const size_t b = onset(capture.returned, 2 * c_loop - 3500, 2 * c_loop + 3500);
            const size_t c = onset(capture.returned, 3 * c_loop - 4500, 3 * c_loop + 4500);
            const double first = static_cast<double>(b) - static_cast<double>(a) - static_cast<double>(c_loop);
            const double second = static_cast<double>(c) - static_cast<double>(b) - static_cast<double>(c_loop);
            largest = std::max({largest, std::abs(first), std::abs(second)});
            EXPECT_LT(std::abs(first), 100.0) << frames << " frames " << st << " st";
            EXPECT_LT(std::abs(second), 100.0) << frames << " frames " << st << " st";
        }
    }
    std::printf("[ pitchstg ] loop of %zu samples with the compensation: spacing error at most %.0f samples\n", c_loop,
                largest);
}

TEST(PitchStage, TheDelayOfTheStageFollowsTheShift)
{
    PitchStage stage(10);
    EXPECT_FLOAT_EQ(stage.delayAt(0.0f), 1280.0f);
    EXPECT_FLOAT_EQ(stage.delayAt(-12.0f), 1920.0f);
    EXPECT_FLOAT_EQ(stage.delayAt(12.0f), 960.0f);
    stage.setSemitones(-12.0f);
    EXPECT_EQ(stage.lineSamplesFor(24000), 24000u - 1920u);
    EXPECT_EQ(stage.minLoopSamples(), 1921u);
    stage.setSemitones(12.0f);
    EXPECT_EQ(stage.lineSamplesFor(24000), 24000u - 960u);
}

}
