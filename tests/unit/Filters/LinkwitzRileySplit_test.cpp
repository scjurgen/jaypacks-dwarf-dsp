#include <cmath>
#include <complex>
#include <cstddef>
#include <gtest/gtest.h>
#include <vector>

#include "dsp/Filters/LinkwitzRileySplit.h"

namespace jp
{
namespace
{
using Order = LinkwitzRileySplit::Order;
constexpr double c_pi{3.14159265358979323846};
constexpr double c_rate{48000.0};

struct Response
{
    double low{0.0};
    double high{0.0};
    double sum{0.0};
};

// magnitudes in dB at one frequency, from the impulse response
Response responseDb(const Order order, const float cutoff, const double hz)
{
    LinkwitzRileySplit split{order};
    split.setSampleRate(static_cast<float>(c_rate));
    split.setFrequency(cutoff);
    std::complex<double> low;
    std::complex<double> high;
    for (size_t i = 0; i < 48000; ++i)
    {
        const auto bands = split.step(i == 0 ? 1.f : 0.f);
        const auto phasor = std::polar(1.0, -2.0 * c_pi * hz * static_cast<double>(i) / c_rate);
        low += static_cast<double>(bands.low) * phasor;
        high += static_cast<double>(bands.high) * phasor;
    }
    const auto db = [](const std::complex<double>& h) { return 20.0 * std::log10(std::abs(h) + 1e-30); };
    return {db(low), db(high), db(low + high)};
}
}

TEST(LinkwitzRileySplit, BothBandsAreMinusSixDbAtTheCutoff)
{
    for (const auto order : {Order::Second, Order::Fourth})
    {
        for (const float cutoff : {40.f, 500.f, 8000.f})
        {
            const auto at = responseDb(order, cutoff, cutoff);
            EXPECT_NEAR(at.low, -6.02, 0.05) << cutoff;
            EXPECT_NEAR(at.high, -6.02, 0.05) << cutoff;
        }
    }
}

TEST(LinkwitzRileySplit, TheSumIsFlatInBothOrders)
{
    for (const auto order : {Order::Second, Order::Fourth})
    {
        for (const float cutoff : {40.f, 500.f, 8000.f})
        {
            for (const double hz : {20.0, 40.0, 250.0, 500.0, 1000.0, 8000.0, 18000.0})
            {
                EXPECT_NEAR(responseDb(order, cutoff, hz).sum, 0.0, 0.05) << cutoff << " " << hz;
            }
        }
    }
}

// the analog |H| = 1 / (1 + w^n) with w the bilinear-warped frequency ratio: n = 2 is 12 dB per octave, 4 is 24
TEST(LinkwitzRileySplit, BandsFollowTheWarpedAnalogResponse)
{
    const double k = std::tan(c_pi * 500.0 / c_rate);
    for (const auto order : {Order::Second, Order::Fourth})
    {
        const double n = order == Order::Second ? 2.0 : 4.0;
        for (const double hz : {62.5, 125.0, 500.0, 2000.0, 4000.0, 8000.0})
        {
            const double w = std::tan(c_pi * hz / c_rate) / k;
            const auto at = responseDb(order, 500.f, hz);
            EXPECT_NEAR(at.low, -20.0 * std::log10(1.0 + std::pow(w, n)), 0.2) << hz;
            EXPECT_NEAR(at.high, -20.0 * std::log10(1.0 + std::pow(w, -n)), 0.2) << hz;
        }
    }
}

}
