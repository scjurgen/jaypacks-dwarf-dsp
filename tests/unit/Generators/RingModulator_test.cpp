#include <gtest/gtest.h>

#include <algorithm>
#include <cmath>
#include <complex>
#include <cstdio>
#include <memory>
#include <vector>

#include "dsp/Generators/RingModulator.h"
#include "dsp/Numbers/Random.h"
#include "lv2/FlushDenormals.h"
#include "tests/unit/TestHelpers.h"

namespace jp::test
{

namespace
{
constexpr float c_sampleRate{48000.0f};

const WaveTableBank& bank()
{
    static const WaveTableBank shared(
        {BasicWave::Sine, BasicWave::Triangle, BasicWave::Square, BasicWave::RoundedSaw, BasicWave::Saw});
    return shared;
}

std::unique_ptr<RingModulator> makeRing()
{
    auto ring = std::make_unique<RingModulator>(bank());
    ring->setSampleRate(c_sampleRate);
    ring->reset();
    return ring;
}

/// Amplitude of a sine of the given frequency in x (exact projection: whole periods only).
std::complex<double> projection(const std::vector<float>& x, const double frequency)
{
    std::complex<double> sum{};
    for (size_t n = 0; n < x.size(); ++n)
    {
        sum += static_cast<double>(x[n]) * std::polar(1.0, -2.0 * c_pi * frequency * static_cast<double>(n) / 48000.0);
    }
    return 2.0 * sum / static_cast<double>(x.size());
}
}

TEST(RingModulator, TwoSinesGiveTheSumAndTheDifferenceAndNothingElse)
{
    auto ring = makeRing();
    ring->carrier().setFrequency(300.0f, 0);
    const size_t length = 9600; // 0.2 s: a whole number of periods of 300, 700, 1000 and 1300 Hz
    std::vector<float> wet(length);
    for (size_t n = 0; n < length; ++n)
    {
        static_cast<void>(
            ring->process(static_cast<float>(0.5 * std::sin(2.0 * c_pi * 1000.0 * static_cast<double>(n) / 48000.0))));
        wet[n] = ring->lastWet();
    }
    // 0.5 sin(a) * c sqrt(2) sin(b) = 0.5 c sqrt(2) / 2 * (cos(a - b) - cos(a + b)), c the RMS of the carrier
    const double line = 0.5 * static_cast<double>(c_carrierRms) * std::sqrt(2.0) / 2.0;
    const auto low = projection(wet, 700.0);
    const auto high = projection(wet, 1300.0);
    EXPECT_NEAR(std::abs(low), line, 1e-3 * line);
    EXPECT_NEAR(std::abs(high), line, 1e-3 * line);
    // everything else: the signal minus its two lines
    double residual = 0.0;
    for (size_t n = 0; n < length; ++n)
    {
        const double t = static_cast<double>(n) / 48000.0;
        const double fit = std::real(low * std::polar(1.0, 2.0 * c_pi * 700.0 * t)) +
                           std::real(high * std::polar(1.0, 2.0 * c_pi * 1300.0 * t));
        residual += (static_cast<double>(wet[n]) - fit) * (static_cast<double>(wet[n]) - fit);
    }
    residual = std::sqrt(residual / static_cast<double>(length));
    const double db = 20.0 * std::log10(residual / (line / std::sqrt(2.0)));
    std::printf(
        "[ ring     ] 1 kHz x 300 Hz: lines %.5f and %.5f (expected %.5f), everything else %.1f dB below a line\n",
        std::abs(low), std::abs(high), line, -db);
    EXPECT_LT(db, -80.0);
}

TEST(RingModulator, ASilentInputStaysSilentWhateverTheCarrier)
{
    auto ring = makeRing();
    for (const CarrierFamily family :
         {CarrierFamily::Odd, CarrierFamily::Full, CarrierFamily::Pulse, CarrierFamily::Noise})
    {
        ring->carrier().setFamily(family);
        ring->carrier().setShape(0.8f, 0);
        ring->carrier().setDcOffset(0.5f, 0);
        ring->setMix(70.0f);
        ring->setPreLowpass(500.0f, 2.0f, 0);
        ring->setPostLowpass(2000.0f, 3.0f, 0);
        float largest = 0.0f;
        for (int n = 0; n < 48000; ++n)
        {
            largest = std::max(largest, std::abs(ring->process(0.0f)));
        }
        EXPECT_EQ(largest, 0.0f) << static_cast<size_t>(family);
    }
}

TEST(RingModulator, AtMixZeroTheOutputIsTheInputBitForBit)
{
    auto ring = makeRing();
    ring->setMix(0.0f);
    Random random(7);
    for (int n = 0; n < 20000; ++n)
    {
        static_cast<void>(ring->process(random.uniform() - 0.5f));
    }
    for (int n = 0; n < 5000; ++n)
    {
        const float in = random.uniform() - 0.5f;
        EXPECT_EQ(ring->process(in), in) << n;
    }
}

TEST(RingModulator, OpenLowpassesLeaveTheProductBitIdentical)
{
    auto ring = makeRing();
    ring->carrier().setFrequency(777.0f, 0);
    ring->carrier().setShape(0.6f, 0);
    ASSERT_TRUE(ring->preIsOpen());
    ASSERT_TRUE(ring->postIsOpen());
    DissanovaCarrier reference(bank());
    reference.setSampleRate(c_sampleRate);
    reference.reset();
    reference.setFrequency(777.0f, 0);
    reference.setShape(0.6f, 0);
    Random random(11);
    for (int n = 0; n < 5000; ++n)
    {
        const float in = random.uniform() - 0.5f;
        static_cast<void>(ring->process(in));
        EXPECT_EQ(ring->lastWet(), in * reference.next()) << n;
    }
}

TEST(RingModulator, TheMixIsConstantPowerAroundTheUntouchedDryInput)
{
    auto ring = makeRing();
    ring->carrier().setFrequency(1234.0f, 0);
    ring->setMix(50.0f);
    Random random(3);
    for (int n = 0; n < 48000; ++n) // the mix smoother has a time constant of 20 ms
    {
        static_cast<void>(ring->process(random.uniform() - 0.5f));
    }
    double powerDry = 0.0;
    double powerWet = 0.0;
    double powerOut = 0.0;
    const int length = 400000;
    for (int n = 0; n < length; ++n)
    {
        const float in = random.uniform() - 0.5f;
        const float out = ring->process(in);
        EXPECT_NEAR(static_cast<double>(out),
                    0.70710678 * (static_cast<double>(in) + static_cast<double>(ring->lastWet())), 1e-5);
        powerDry += static_cast<double>(in) * static_cast<double>(in);
        powerWet += static_cast<double>(ring->lastWet()) * static_cast<double>(ring->lastWet());
        powerOut += static_cast<double>(out) * static_cast<double>(out);
    }
    // the dry and the wet signal are uncorrelated (noise times a sine): their powers add with the weights 1/2 each
    const double expected = 0.5 * (powerDry + powerWet);
    std::printf("[ ring     ] mix 50 %%: output power %.6f, half the sum of dry and wet %.6f\n", powerOut / length,
                expected / length);
    EXPECT_NEAR(powerOut, expected, 0.02 * expected);
}

TEST(RingModulator, TheLowpassFiltersTheInputBeforeAndTheProductAfter)
{
    // a 6 kHz input with a 300 Hz sine carrier gives lines at 5700 and 6300 Hz; a pre lowpass at 1 kHz removes the
    // input before the product, a post lowpass at 1 kHz removes the lines after it: both leave almost nothing, and a
    // filter around the carrier frequency (the product has 300 Hz and 6300 Hz sidebands only) shows which side is which
    const auto level = [](const bool pre, const bool post)
    {
        auto ring = makeRing();
        ring->carrier().setFrequency(300.0f, 0);
        if (pre)
        {
            ring->setPreLowpass(1000.0f, 1.0f, 0);
        }
        if (post)
        {
            ring->setPostLowpass(1000.0f, 1.0f, 0);
        }
        std::vector<float> wet;
        for (int n = 0; n < 24000; ++n)
        {
            static_cast<void>(ring->process(static_cast<float>(0.5 * std::sin(2.0 * c_pi * 6000.0 * n / 48000.0))));
            if (n >= 4000)
            {
                wet.push_back(ring->lastWet());
            }
        }
        return 20.0 * std::log10(std::abs(projection(wet, 5700.0)) + 1e-12);
    };
    const double open = level(false, false);
    const double pre = level(true, false);
    const double post = level(false, true);
    std::printf("[ ring     ] line at 5700 Hz: open %.1f dB, pre lowpass %.1f dB, post lowpass %.1f dB\n", open, pre,
                post);
    EXPECT_LT(pre, open - 40.0);
    EXPECT_LT(post, open - 40.0);
}

namespace
{
/// An A minor chord of four notes with ten partials of 1 / n each: what a guitar gives.
float guitarChord(const size_t n)
{
    const double t = static_cast<double>(n) / 48000.0;
    double sum = 0.0;
    for (const double f0 : {110.0, 164.81, 220.0, 277.18})
    {
        for (int partial = 1; partial <= 10; ++partial)
        {
            sum += std::sin(2.0 * c_pi * f0 * partial * t) / partial;
        }
    }
    return static_cast<float>(0.08 * sum);
}

/// Three bare sines: no fast edges, so the steady steps are tiny and a click shows against them.
float darkChord(const size_t n)
{
    const double t = static_cast<double>(n) / 48000.0;
    return static_cast<float>(
        0.2 * (std::sin(2.0 * c_pi * 110.0 * t) + std::sin(2.0 * c_pi * 165.0 * t) + std::sin(2.0 * c_pi * 220.0 * t)));
}

/// The largest step of the wet chain over 0.2 s after the pre lowpass was set to cutoff in glide samples (a negative
/// cutoff changes nothing); 4900 samples of warm-up, so that the change does not fall on a zero of the chord.
template <typename Chord>
float largestStepAfter(Chord chord, const float cutoff, const int64_t glide)
{
    auto ring = makeRing();
    ring->carrier().setFrequency(91.3f, 0); // not a whole number of cycles in 0.1 s: no zero crossing at the change
    ring->setMix(100.0f);
    float previous = 0.0f;
    for (size_t i = 0; i < 4900; ++i)
    {
        previous = ring->process(chord(i)); // the last sample before the change starts the first step
    }
    if (cutoff > 0.0f)
    {
        ring->setPreLowpass(cutoff, 1.0f, glide);
    }
    float largest = 0.0f;
    for (size_t n = 4900; n < 14500; ++n)
    {
        const float y = ring->process(chord(n));
        largest = std::max(largest, std::abs(y - previous));
        previous = y;
    }
    return largest;
}
}

TEST(RingModulator, AFilterSweepOnAGuitarChordStaysWithinOneAndAHalfSteadySteps)
{
    // the reference: the same chord at a fixed cutoff, the largest step over the cutoffs the sweep passes through
    float steady = largestStepAfter(guitarChord, -1.0f, 0);
    for (double cutoff = 200.0; cutoff < 21000.0; cutoff *= 1.15)
    {
        steady = std::max(steady, largestStepAfter(guitarChord, static_cast<float>(cutoff), 0));
    }
    const float sweep = largestStepAfter(guitarChord, 200.0f, 4800);
    std::printf("[ ring     ] guitar chord, pre lowpass from open to 200 Hz in 100 ms: largest step %.4f, %.3f x the "
                "steady %.4f over fixed cutoffs\n",
                static_cast<double>(sweep), static_cast<double>(sweep / steady), static_cast<double>(steady));
    EXPECT_LT(sweep, 1.5f * steady);
}

TEST(RingModulator, TheGlideAndTheCoefficientRampsKeepASweepFreeOfClicks)
{
    // against bare sines the steady steps are tiny, and a filter that changes at once clicks several times over
    const float open = largestStepAfter(darkChord, -1.0f, 0);
    const float sweep = largestStepAfter(darkChord, 200.0f, 4800);
    const float jump = largestStepAfter(darkChord, 200.0f, 0);
    std::printf(
        "[ ring     ] bare sines, pre lowpass to 200 Hz: open %.4f, in 100 ms %.4f, at once %.4f (%.1f x the glide)\n",
        static_cast<double>(open), static_cast<double>(sweep), static_cast<double>(jump),
        static_cast<double>(jump / sweep));
    EXPECT_GT(jump, 3.0f * sweep);
}

TEST(RingModulator, EveryParameterAtItsLimitsGivesFiniteOutputWithoutSubnormals)
{
    ScopedFlushDenormals flush;
    auto ring = makeRing();
    Random random(5);
    float sum = 0.0f;
    for (const CarrierFamily family :
         {CarrierFamily::Odd, CarrierFamily::Full, CarrierFamily::Pulse, CarrierFamily::Noise})
    {
        for (const float hz : {0.1f, 60.0f, 12000.0f})
        {
            for (const float cutoff : {1.0f, 60.0f, 21600.0f, 1e9f})
            {
                for (const float ripple : {0.0f, 0.1f, 3.0f, 10.0f})
                {
                    ring->carrier().setFamily(family);
                    ring->carrier().setFrequency(hz, 50);
                    ring->carrier().setShape(hz > 100.0f ? 1.0f : 0.0f, 20);
                    ring->carrier().setDcOffset(cutoff > 100.0f ? 1.0f : 0.0f, 20);
                    ring->setPreLowpass(cutoff, ripple, 100);
                    ring->setPostLowpass(cutoff, ripple, 0);
                    ring->setMix(static_cast<float>(random.uniform() * 100.0));
                    for (int n = 0; n < 1200; ++n)
                    {
                        const float v = ring->process(n < 600 ? 2.0f * random.uniform() - 1.0f : 0.0f);
                        ASSERT_TRUE(std::isfinite(v));
                        ASSERT_NE(std::fpclassify(v), FP_SUBNORMAL);
                        sum += v;
                    }
                }
            }
        }
    }
    EXPECT_TRUE(std::isfinite(sum));
}

TEST(RingModulator, LowpassSettersClampAndANanOpensTheFilter)
{
    auto ring = makeRing();
    ring->setPreLowpass(1000.0f, 1.0f, 0);
    EXPECT_FALSE(ring->preIsOpen());
    ring->setPreLowpass(std::nanf(""), 1.0f, 0);
    EXPECT_TRUE(ring->preIsOpen());
    ring->setPreLowpass(0.5f, 1.0f, 0);
    EXPECT_FALSE(ring->preIsOpen()) << "below the floor is the floor, not open";
    ring->setPreLowpass(0.45f * c_sampleRate, 1.0f, 0);
    EXPECT_TRUE(ring->preIsOpen());
    ring->setPostLowpass(1e9f, -4.0f, 0);
    EXPECT_TRUE(ring->postIsOpen());
}

}
