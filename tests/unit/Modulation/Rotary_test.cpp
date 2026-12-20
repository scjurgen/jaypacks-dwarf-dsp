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

namespace
{
/// RMS of the left mic of a horn at rest at `theta` for a sine, after the smoothers and the filter have settled.
double filteredLevel(const float amount, const float theta, const double hz)
{
    auto h = horn(0.15f, 0.f, 90.f);
    h.setAngleFilter(amount);
    h.reset();
    std::vector<float> out;
    for (size_t i = 0; i < 9600; ++i)
    {
        out.push_back(h.step(static_cast<float>(sineAt(hz, i)), theta).left);
    }
    return rms(out, 4800);
}

/// The magnitude of the one-pole lowpass with coefficient a at hz.
double onePoleMagnitude(const double a, const double hz)
{
    const double w = 2.0 * c_pi * hz / static_cast<double>(c_fs);
    return a / std::sqrt(1.0 - 2.0 * (1.0 - a) * std::cos(w) + (1.0 - a) * (1.0 - a));
}
}

TEST(RotaryHorn, TheAngleFilterIsTransparentFacingTheMicAndClosesTurnedAway)
{
    const float facing = 0.875f; // the left mic is at -0.125 turns
    const float away = 0.375f;
    for (const double hz : {200.0, 2000.0, 8000.0})
    {
        EXPECT_NEAR(filteredLevel(1.f, facing, hz), filteredLevel(0.f, facing, hz), 1e-5) << hz;
        const double w = 2.0 * c_pi * 2000.0 / static_cast<double>(c_fs);
        const double awayCoefficient = w / (1.0 + w);
        const double expected = filteredLevel(0.f, away, hz) * onePoleMagnitude(awayCoefficient, hz);
        EXPECT_NEAR(filteredLevel(1.f, away, hz), expected, 0.02 * expected) << hz;
    }
    // below the corner a turned-away mic loses under 0.5 dB
    EXPECT_GT(filteredLevel(1.f, away, 200.0), 0.94 * filteredLevel(0.f, away, 200.0));
    EXPECT_LT(filteredLevel(1.f, away, 8000.0), 0.4 * filteredLevel(0.f, away, 8000.0));
}

TEST(RotaryHorn, TheAngleFilterClosesMoreTheFurtherTheHornTurnsAway)
{
    double previous = 1e9;
    for (const float theta : {0.875f, 0.925f, 0.975f, 0.025f, 0.075f, 0.125f, 0.2f, 0.3f, 0.375f})
    {
        const double level = filteredLevel(1.f, theta, 4000.0);
        EXPECT_LT(level, previous) << theta;
        previous = level;
    }
}

TEST(RotaryHorn, AnAngleFilterOfZeroIsTheUnfilteredOutputAndExtremesStayFinite)
{
    auto plain = horn(0.15f, 0.5f, 90.f, 0.3f);
    auto zero = horn(0.15f, 0.5f, 90.f, 0.3f);
    zero.setAngleFilter(0.f);
    auto full = horn(0.3f, 1.f, 180.f, 1.f);
    full.setAngleFilter(1.f);
    for (size_t i = 0; i < 48000; ++i)
    {
        const float x = static_cast<float>(sineAt(1234.0, i));
        const float theta = 0.0001f * static_cast<float>(i);
        const auto a = plain.step(x, theta - std::floor(theta));
        const auto b = zero.step(x, theta - std::floor(theta));
        ASSERT_EQ(a.left, b.left);
        ASSERT_EQ(a.right, b.right);
        const auto c = full.step(x, theta - std::floor(theta));
        ASSERT_TRUE(std::isfinite(c.left) && std::isfinite(c.right)) << i;
    }
}

namespace
{
/// The impulse response of the left mic with reflections on or off, the rotor at rest at theta, mic angle 0 (both
/// mics at the front), radius 0.05 m.
std::vector<float> reflectionResponse(const float reflections, const float depth, const float theta)
{
    auto h = horn(0.05f, depth, 0.f);
    h.setReflections(reflections);
    h.reset();
    std::vector<float> out;
    for (size_t i = 0; i < 400; ++i)
    {
        out.push_back(h.step(i == 0 ? 1.f : 0.f, theta).left);
    }
    return out;
}

double lateEnergy(const std::vector<float>& x)
{
    double sum = 0.0;
    for (size_t i = 70; i < x.size(); ++i)
    {
        sum += static_cast<double>(x[i]) * static_cast<double>(x[i]);
    }
    return sum;
}
}

TEST(RotaryHorn, ReflectionsOffAreTheOutputWithoutThemAndAddOnlyLaterSound)
{
    const auto off = reflectionResponse(0.f, 0.f, 0.25f);
    const auto on = reflectionResponse(1.f, 0.f, 0.25f);
    ASSERT_EQ(off.size(), on.size());
    const size_t base = RotaryMics::baseDelaySamples(c_fs);
    for (size_t i = 0; i < base + 20; ++i)
    {
        ASSERT_EQ(off[i], on[i]) << "nothing before the first bounce, sample " << i;
    }
    EXPECT_EQ(lateEnergy(off), 0.0);
    EXPECT_GT(lateEnergy(on), 1e-3);
}

TEST(RotaryHorn, TheFirstBounceComesAtTheRearWallsPathLength)
{
    // theta 0.25 with both mics at the front: the rear bounce leaves at cos(2 pi (0.25 - 0.5)) = 0, no swing
    const auto on = reflectionResponse(1.f, 0.f, 0.25f);
    const double expected = static_cast<double>(RotaryMics::baseDelaySamples(c_fs)) + 0.5 / 343.0 * 48000.0;
    size_t first = 0;
    for (size_t i = RotaryMics::baseDelaySamples(c_fs) + 20; i < on.size(); ++i)
    {
        if (std::abs(on[i]) > 0.01f)
        {
            first = i;
            break;
        }
    }
    EXPECT_NEAR(static_cast<double>(first), expected, 2.0);
}

TEST(RotaryHorn, ARearBounceIsLoudestWhenTheHornFacesAwayFromTheMic)
{
    // depth 1: the direct sound is 0 facing away, the rear bounce is 1 then and 0 facing the mic
    const double away = lateEnergy(reflectionResponse(1.f, 1.f, 0.5f));
    const double facing = lateEnergy(reflectionResponse(1.f, 1.f, 0.f));
    EXPECT_GT(away, 1.2 * facing);
}

TEST(RotaryHorn, SwitchingTheReflectionsGlidesWithoutAClick)
{
    const auto run = [](const bool toggle)
    {
        auto h = horn(0.15f, 0.5f, 90.f, 0.3f);
        h.setReflections(toggle ? 0.f : 1.f);
        h.reset();
        float step = 0.f;
        float previous = 0.f;
        for (size_t i = 0; i < 24000; ++i)
        {
            if (toggle && i == 12000)
            {
                h.setReflections(1.f);
            }
            const float theta = 6.7f * static_cast<float>(i) / 48000.f;
            const float y = h.step(static_cast<float>(sineAt(300.0, i)), theta - std::floor(theta)).left;
            if (i > 12000)
            {
                step = std::max(step, std::abs(y - previous));
            }
            previous = y;
        }
        return step;
    };
    EXPECT_LT(run(true), 1.5f * run(false));
}

TEST(RotaryHorn, EveryExtremeTogetherStaysFinite)
{
    auto h = horn(0.3f, 1.f, 180.f, 1.f);
    h.setAngleFilter(1.f);
    h.setReflections(1.f);
    h.reset();
    float largest = 0.f;
    for (size_t i = 0; i < 96000; ++i)
    {
        const float theta = 0.00013f * static_cast<float>(i);
        const auto frame = h.step(static_cast<float>(sineAt(2500.0, i)), theta - std::floor(theta));
        ASSERT_TRUE(std::isfinite(frame.left) && std::isfinite(frame.right)) << i;
        largest = std::max(largest, std::abs(frame.left));
    }
    EXPECT_LT(largest, 2.f);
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

namespace
{
RotaryDrum drum(const float dopplerMs, const float micDegrees = 0.f)
{
    RotaryDrum d;
    d.setDepth(0.f);
    d.setMicAngle(micDegrees);
    d.setCrosstalk(0.f);
    d.setDoppler(dopplerMs);
    d.setSampleRate(c_fs);
    return d;
}
}

TEST(RotaryDrum, ADopplerOfZeroIsTheWholeSampleDelayAtAnyAngle)
{
    auto d = drum(0.f, 90.f);
    const size_t base = RotaryMics::baseDelaySamples(c_fs);
    for (size_t i = 0; i < 200; ++i)
    {
        const float theta = 0.013f * static_cast<float>(i);
        ASSERT_NEAR(d.step(i == 0 ? 1.f : 0.f, theta - std::floor(theta)).left, i == base ? 1.f : 0.f, 1e-6f) << i;
    }
}

TEST(RotaryDrum, TheDelayIsShortestWhenTheOpeningFacesTheMic)
{
    // a unit impulse: the arrival time of the peak is the delay; the mics are at -45 and +45 degrees
    const auto arrival = [](const float theta)
    {
        auto d = drum(0.5f, 90.f);
        // the swing glides in from zero, so let it settle first
        for (size_t i = 0; i < 4800; ++i)
        {
            std::ignore = d.step(0.f, theta);
        }
        size_t at = 0;
        float peak = 0.f;
        for (size_t i = 0; i < 200; ++i)
        {
            const float v = std::abs(d.step(i == 0 ? 1.f : 0.f, theta).left);
            if (v > peak)
            {
                peak = v;
                at = i;
            }
        }
        return at;
    };
    const double swing = 0.5e-3 * static_cast<double>(c_fs);
    const auto base = static_cast<double>(RotaryMics::baseDelaySamples(c_fs));
    EXPECT_NEAR(static_cast<double>(arrival(-0.125f + 1.f)), base - swing, 1.0) << "facing the left mic";
    EXPECT_NEAR(static_cast<double>(arrival(0.375f)), base + swing, 1.0) << "facing away from it";
}

TEST(RotaryDrum, ThePitchDeviationIsTheToneTimesAngularSpeedTimesTheSwing)
{
    const double rotorHz = 5.7;
    const double toneHz = 1000.0;
    const double swingMs = 0.5;
    auto d = drum(static_cast<float>(swingMs));
    std::vector<double> out;
    for (size_t i = 0; i < 96000; ++i)
    {
        const double turns = rotorHz * static_cast<double>(i) / 48000.0;
        out.push_back(
            d.step(static_cast<float>(sineAt(toneHz, i)), static_cast<float>(turns - std::floor(turns))).left);
    }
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
    const double expected = toneHz * swingMs * 1e-3 * 2.0 * c_pi * rotorHz;
    EXPECT_NEAR(0.5 * (highest - lowest), expected, 0.05 * expected);
}

TEST(RotaryDrum, TheDopplerGlidesAndStaysFiniteAtTheExtremes)
{
    auto d = drum(0.f, 180.f);
    d.setCrosstalk(1.f);
    d.setDepth(1.f);
    float largest = 0.f;
    for (size_t i = 0; i < 48000; ++i)
    {
        d.setDoppler(i < 24000 ? 0.75f : 0.f);
        const auto frame = d.step(static_cast<float>(sineAt(3000.0, i)), 0.00011f * static_cast<float>(i));
        ASSERT_TRUE(std::isfinite(frame.left) && std::isfinite(frame.right)) << i;
        largest = std::max(largest, std::abs(frame.left));
    }
    EXPECT_LT(largest, 1.5f);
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
