#include <gtest/gtest.h>

#include <algorithm>
#include <cmath>
#include <complex>
#include <cstdio>
#include <vector>

#include "dsp/Filters/PinkFilter.h"
#include "dsp/Numbers/Random.h"
#include "tests/unit/TestHelpers.h"

namespace jp::test
{

TEST(PinkFilter, WhiteNoiseFallsByThreeDecibelsPerOctave)
{
    Random random(1234);
    PinkFilter filter;
    for (size_t i = 0; i < 4096; ++i)
    {
        static_cast<void>(filter.process(2.0f * random.uniform() - 1.0f));
    }
    const auto deviation = pinkSlopeDeviation([&] { return filter.process(2.0f * random.uniform() - 1.0f); }, 400);
    std::printf("[ pink     ] largest deviation from -3 dB per octave over 50 Hz to 10 kHz: %.3f dB at %.0f Hz\n",
                deviation.worstDb, deviation.atHz);
    // the filter itself is within 0.5 dB (next test); the noise adds a scatter of about 0.05 dB to a band mean
    EXPECT_LT(deviation.worstDb, 0.6);
}

TEST(PinkFilter, TheExactResponseIsWithinHalfADecibelOfThreeDecibelsPerOctave)
{
    // |H(e^jw)|^2 of the filter from its coefficients, mean over third-octave bands, offset removed
    const auto powerAt = [](const double f)
    {
        const std::complex<double> zInverse = std::polar(1.0, -2.0 * c_pi * f / 48000.0);
        std::complex<double> h{static_cast<double>(PinkFilter::c_direct), 0.0};
        for (size_t i = 0; i < PinkFilter::c_pole.size(); ++i)
        {
            h += static_cast<double>(PinkFilter::c_gain[i]) /
                 (1.0 - static_cast<double>(PinkFilter::c_pole[i]) * zInverse);
        }
        return std::norm(h) * static_cast<double>(PinkFilter::c_scale) * static_cast<double>(PinkFilter::c_scale);
    };
    std::vector<std::pair<double, double>> bands;
    for (double centre = 50.0; centre < 10100.0; centre *= std::pow(2.0, 1.0 / 3.0))
    {
        double sum = 0.0;
        constexpr int points = 2000;
        for (int i = 0; i < points; ++i)
        {
            const double f = centre * std::pow(2.0, (static_cast<double>(i) + 0.5) / points / 3.0 - 1.0 / 6.0);
            sum += powerAt(f);
        }
        bands.emplace_back(centre, 10.0 * std::log10(sum / points) + 10.0 * std::log10(centre));
    }
    double offset = 0.0;
    for (const auto& band : bands)
    {
        offset += band.second;
    }
    offset /= static_cast<double>(bands.size());
    double worst = 0.0;
    for (const auto& band : bands)
    {
        worst = std::max(worst, std::abs(band.second - offset));
    }
    std::printf("[ pink     ] exact response: largest deviation from -3 dB per octave %.3f dB\n", worst);
    EXPECT_LT(worst, 0.5);
}

TEST(PinkFilter, ScaleGivesUniformWhiteNoiseAnRmsOfAboutNineHundredths)
{
    Random random(99);
    PinkFilter filter;
    double sum = 0.0;
    const size_t length = 2000000;
    for (size_t i = 0; i < length; ++i)
    {
        const float y = filter.process(2.0f * random.uniform() - 1.0f);
        ASSERT_TRUE(std::isfinite(y));
        sum += static_cast<double>(y) * static_cast<double>(y);
    }
    const double rms = std::sqrt(sum / static_cast<double>(length));
    std::printf("[ pink     ] rms of pink from uniform white in [-1, 1]: %.4f\n", rms);
    EXPECT_NEAR(rms, 0.086, 0.005);
}

TEST(PinkFilter, PowerGainIsTheMeasuredOne)
{
    // uniform white noise in [-1, 1] has variance 1/3
    const double predicted = std::sqrt(PinkFilter::powerGain() / 3.0);
    EXPECT_NEAR(predicted, 0.0858, 0.0005);
    Random random(31);
    PinkFilter filter;
    double sum = 0.0;
    const size_t length = 8000000;
    for (size_t i = 0; i < length; ++i)
    {
        const double y = static_cast<double>(filter.process(2.0f * random.uniform() - 1.0f));
        sum += y * y;
    }
    EXPECT_NEAR(std::sqrt(sum / static_cast<double>(length)), predicted, 0.002 * predicted);
}

TEST(PinkFilter, ResetClearsTheState)
{
    PinkFilter used;
    Random random(5);
    for (int i = 0; i < 1000; ++i)
    {
        static_cast<void>(used.process(random.uniform() - 0.5f));
    }
    used.reset();
    PinkFilter fresh;
    for (int i = 0; i < 100; ++i)
    {
        const float x = i == 0 ? 1.0f : 0.0f;
        EXPECT_EQ(used.process(x), fresh.process(x));
    }
}

TEST(PinkFilter, ImpulseResponseDecaysAndSilenceStaysSilent)
{
    PinkFilter filter;
    float tail = 0.0f;
    for (size_t i = 0; i < 20000; ++i)
    {
        const float y = filter.process(i == 0 ? 1.0f : 0.0f);
        ASSERT_TRUE(std::isfinite(y));
        if (i >= 19000)
        {
            tail = std::max(tail, std::abs(y));
        }
    }
    EXPECT_LT(tail, 1e-6f);
    PinkFilter silent;
    for (int i = 0; i < 100; ++i)
    {
        EXPECT_EQ(silent.process(0.0f), 0.0f);
    }
}

}
