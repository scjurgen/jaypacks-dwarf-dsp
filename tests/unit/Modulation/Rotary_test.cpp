// jp::RotaryHorn and jp::RotaryDrum: delays and gains against the geometry, the Doppler shift of a turning rotor, and
// the flat sum of the two paths behind a crossover.

#include <algorithm>
#include <cmath>
#include <cstddef>
#include <gtest/gtest.h>
#include <vector>

#include "dsp/Filters/LinkwitzRileySplit.h"
#include "dsp/Modulation/RotaryDrum.h"
#include "dsp/Modulation/RotaryHorn.h"

namespace jp::test
{

namespace
{
constexpr float c_fs{48000.f};
constexpr double c_pi{3.14159265358979323846};

RotaryHorn horn(const float radius, const float depth, const float micDegrees, const float crosstalk = 0.f)
{
    RotaryHorn h;
    h.setRadius(radius);
    h.setDepth(depth);
    h.setMicAngle(micDegrees);
    h.setCrosstalk(crosstalk);
    h.setSampleRate(c_fs);
    return h;
}

/// The impulse response of the left mic at a resting rotor.
std::vector<float> impulse(RotaryHorn& h, const float theta)
{
    std::vector<float> out;
    for (size_t i = 0; i < 128; ++i)
    {
        out.push_back(h.step(i == 0 ? 1.f : 0.f, theta).left);
    }
    return out;
}

/// Where the response has its weight, in samples.
double delayOf(const std::vector<float>& response)
{
    double sum = 0.0;
    double moment = 0.0;
    for (size_t i = 0; i < response.size(); ++i)
    {
        sum += static_cast<double>(response[i]);
        moment += static_cast<double>(response[i]) * static_cast<double>(i);
    }
    return moment / sum;
}

double sineAt(const double hz, const size_t i)
{
    return std::sin(2.0 * c_pi * hz * static_cast<double>(i) / static_cast<double>(c_fs));
}

double rms(const std::vector<float>& x, const size_t from)
{
    double sum = 0.0;
    for (size_t i = from; i < x.size(); ++i)
    {
        sum += static_cast<double>(x[i]) * static_cast<double>(x[i]);
    }
    return std::sqrt(sum / static_cast<double>(x.size() - from));
}
}

TEST(RotaryHorn, TheDelayIsShortestWhenTheHornFacesTheMic)
{
    const double base = static_cast<double>(RotaryMics::baseDelaySamples(c_fs));
    const double swing = 0.15 / 343.0 * 48000.0;
    // mic angle 0: both mics at the front, theta 0
    auto facing = horn(0.15f, 0.f, 0.f);
    EXPECT_NEAR(delayOf(impulse(facing, 0.f)), base - swing, 0.02);
    auto away = horn(0.15f, 0.f, 0.f);
    EXPECT_NEAR(delayOf(impulse(away, 0.5f)), base + swing, 0.02);
}

TEST(RotaryHorn, TheGainRunsFromOneToOneMinusDepth)
{
    auto facing = horn(0.05f, 0.6f, 0.f);
    auto away = horn(0.05f, 0.6f, 0.f);
    double front = 0.0;
    double back = 0.0;
    for (const float x : impulse(facing, 0.f))
    {
        front += static_cast<double>(x);
    }
    for (const float x : impulse(away, 0.5f))
    {
        back += static_cast<double>(x);
    }
    EXPECT_NEAR(front, 1.0, 1e-4);
    EXPECT_NEAR(back, 0.4, 1e-4);
}

TEST(RotaryHorn, TheMicsSitSymmetricAboutTheFront)
{
    auto h = horn(0.15f, 0.5f, 90.f);
    // the horn towards the right mic: the right output comes first and louder
    std::vector<float> left;
    std::vector<float> right;
    for (size_t i = 0; i < 128; ++i)
    {
        const auto frame = h.step(i == 0 ? 1.f : 0.f, 0.125f);
        left.push_back(frame.left);
        right.push_back(frame.right);
    }
    EXPECT_LT(delayOf(right), delayOf(left));
    EXPECT_GT(*std::max_element(right.begin(), right.end()), *std::max_element(left.begin(), left.end()));
}

TEST(RotaryHorn, FullCrosstalkIsMono)
{
    auto h = horn(0.15f, 0.5f, 90.f, 1.f);
    for (size_t i = 0; i < 1000; ++i)
    {
        const auto frame = h.step(static_cast<float>(sineAt(440.0, i)), 0.2f);
        ASSERT_FLOAT_EQ(frame.left, frame.right);
    }
}

TEST(RotaryHorn, ThePitchDeviationIsRadiusTimesAngularSpeedOverC)
{
    const double rotorHz = 6.7;
    const double toneHz = 2000.0;
    auto h = horn(0.15f, 0.f, 0.f);
    std::vector<double> out;
    for (size_t i = 0; i < 96000; ++i)
    {
        const double turns = rotorHz * static_cast<double>(i) / 48000.0;
        out.push_back(
            h.step(static_cast<float>(sineAt(toneHz, i)), static_cast<float>(turns - std::floor(turns))).left);
    }
    // the frequency from each period between two rising zero crossings
    double previous = -1.0;
    double lowest = 1e9;
    double highest = 0.0;
    for (size_t i = 4800; i < out.size(); ++i)
    {
        if (out[i - 1] < 0.0 && out[i] >= 0.0)
        {
            const double crossing = static_cast<double>(i - 1) + out[i - 1] / (out[i - 1] - out[i]);
            if (previous >= 0.0)
            {
                const double hz = 48000.0 / (crossing - previous);
                lowest = std::min(lowest, hz);
                highest = std::max(highest, hz);
            }
            previous = crossing;
        }
    }
    const double expected = toneHz * 0.15 * 2.0 * c_pi * rotorHz / 343.0;
    EXPECT_NEAR(0.5 * (highest - lowest), expected, 0.05 * expected);
}

TEST(RotaryDrum, ItIsAGainBehindTheBaseDelay)
{
    RotaryDrum d;
    d.setDepth(0.4f);
    d.setMicAngle(0.f);
    d.setCrosstalk(0.f);
    d.setSampleRate(c_fs);
    const size_t base = RotaryMics::baseDelaySamples(c_fs);
    for (size_t i = 0; i < 200; ++i)
    {
        const auto frame = d.step(i == 0 ? 1.f : 0.f, 0.5f);
        ASSERT_NEAR(frame.left, i == base ? 0.6f : 0.f, 1e-6f) << i;
    }
}

TEST(Rotary, TheBandsSumFlatAroundTheCrossover)
{
    for (const double hz : {200.0, 500.0, 800.0, 1200.0, 2000.0})
    {
        LinkwitzRileySplit split;
        split.setSampleRate(c_fs);
        split.setFrequency(800.f);
        auto h = horn(RotaryHorn::c_minRadius, 0.f, 90.f);
        RotaryDrum d;
        d.setDepth(0.f);
        d.setCrosstalk(0.f);
        d.setSampleRate(c_fs);
        std::vector<float> in;
        std::vector<float> out;
        for (size_t i = 0; i < 48000; ++i)
        {
            const auto x = static_cast<float>(sineAt(hz, i));
            const auto bands = split.step(x);
            out.push_back(h.step(bands.high, 0.f).left + d.step(bands.low, 0.f).left);
            in.push_back(x);
        }
        EXPECT_NEAR(20.0 * std::log10(rms(out, 24000) / rms(in, 24000)), 0.0, 0.5) << hz << " Hz";
    }
}

TEST(Rotary, ACvOfTenVoltsIsOneTurnAndBadValuesAreTheFront)
{
    EXPECT_FLOAT_EQ(RotaryMics::turnsFromCv(2.5f), 0.25f);
    EXPECT_FLOAT_EQ(RotaryMics::turnsFromCv(-2.5f), 0.75f);
    EXPECT_FLOAT_EQ(RotaryMics::turnsFromCv(10.f), 0.f);
    EXPECT_FLOAT_EQ(RotaryMics::turnsFromCv(1e30f), 0.f);
    EXPECT_FLOAT_EQ(RotaryMics::turnsFromCv(std::nanf("")), 0.f);
    EXPECT_FLOAT_EQ(RotaryMics::turnsFromCv(HUGE_VALF), 0.f);
    EXPECT_LT(RotaryMics::turnsFromCv(-1e-9f), 1.f);
}

}
