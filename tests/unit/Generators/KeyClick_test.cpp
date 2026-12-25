#include <algorithm>
#include <array>
#include <cmath>
#include <complex>
#include <vector>

#include <gtest/gtest.h>

#include "dsp/Generators/KeyClick.h"

namespace jp
{

namespace
{
constexpr double c_pi{3.14159265358979323846};
constexpr float c_sampleRate{48000.0f};
constexpr size_t c_strikes{2000};

std::vector<float> strikeOnce(KeyClick& click, const float gain = 1.0f)
{
    click.strike(gain);
    std::vector<float> out;
    while (click.isActive())
    {
        out.push_back(click.step());
    }
    return out;
}

double energy(const std::vector<float>& x)
{
    double sum = 0.0;
    for (const float v : x)
    {
        sum += static_cast<double>(v) * static_cast<double>(v);
    }
    return sum;
}

double meanEnergy(KeyClick& click, const float gain = 1.0f)
{
    double sum = 0.0;
    for (size_t i = 0; i < c_strikes; ++i)
    {
        sum += energy(strikeOnce(click, gain));
    }
    return sum / static_cast<double>(c_strikes);
}

/// Milliseconds until a share of the energy has passed.
double timeOfShare(const std::vector<float>& x, const double share)
{
    const double total = energy(x);
    double sum = 0.0;
    for (size_t n = 0; n < x.size(); ++n)
    {
        sum += static_cast<double>(x[n]) * static_cast<double>(x[n]);
        if (sum >= share * total)
        {
            return static_cast<double>(n) * 1000.0 / static_cast<double>(c_sampleRate);
        }
    }
    return 0.0;
}

double median(std::vector<double> x)
{
    std::sort(x.begin(), x.end());
    return x[x.size() / 2];
}

double decibel(const double power)
{
    return 10.0 * std::log10(power);
}

/// Power at one frequency, mean over many strikes of equal energy.
double powerAt(KeyClick& click, const double hz)
{
    const double w = 2.0 * c_pi * hz / static_cast<double>(c_sampleRate);
    double sum = 0.0;
    for (size_t i = 0; i < 3 * c_strikes; ++i)
    {
        std::complex<double> line{};
        const auto x = strikeOnce(click);
        for (size_t n = 0; n < x.size(); ++n)
        {
            line += static_cast<double>(x[n]) * std::polar(1.0, -w * static_cast<double>(n));
        }
        sum += std::norm(line) / energy(x);
    }
    return sum;
}

double onePolePower(const double hz, const double corner)
{
    const double pole = std::exp(-2.0 * c_pi * corner / static_cast<double>(c_sampleRate));
    const double w = 2.0 * c_pi * hz / static_cast<double>(c_sampleRate);
    return (1.0 - pole) * (1.0 - pole) / (1.0 - 2.0 * pole * std::cos(w) + pole * pole);
}
}

TEST(KeyClickTest, SilentWithoutAStrikeAndAfterIt)
{
    KeyClick click{c_sampleRate};
    std::array<float, 64> block{};
    click.processAdding(block.data(), block.size());
    EXPECT_FALSE(click.isActive());
    EXPECT_TRUE(std::all_of(block.begin(), block.end(), [](const float x) { return x == 0.0f; }));

    const auto x = strikeOnce(click);
    EXPECT_GT(energy(x), 0.0);
    EXPECT_LT(x.size(), static_cast<size_t>(0.05f * c_sampleRate));
    EXPECT_LT(std::abs(x.back()), 1e-3f);
    EXPECT_EQ(click.step(), 0.0f);
}

TEST(KeyClickTest, TimingOfTheRecordings)
{
    // Recorded medians: 5, 50 and 95 % of the energy after 1.1, 4.2 and 8.1 ms.
    KeyClick click{c_sampleRate};
    std::vector<double> early;
    std::vector<double> half;
    std::vector<double> late;
    for (size_t i = 0; i < c_strikes; ++i)
    {
        const auto x = strikeOnce(click);
        early.push_back(timeOfShare(x, 0.05));
        half.push_back(timeOfShare(x, 0.5));
        late.push_back(timeOfShare(x, 0.95));
    }
    EXPECT_NEAR(median(early), 1.1, 0.4);
    EXPECT_NEAR(median(half), 4.2, 0.4);
    EXPECT_NEAR(median(late), 8.1, 0.4);
}

TEST(KeyClickTest, LengthScalesTheBurst)
{
    for (const float seconds : {0.002f, 0.004f, 0.02f})
    {
        KeyClick click{c_sampleRate};
        click.setLength(seconds);
        std::vector<double> late;
        for (size_t i = 0; i < c_strikes; ++i)
        {
            late.push_back(timeOfShare(strikeOnce(click), 0.95));
        }
        const double expected = 1000.0 * static_cast<double>(seconds);
        EXPECT_NEAR(median(late), expected, 0.08 * expected) << seconds;
    }
}

TEST(KeyClickTest, StrikesDifferAsMuchAsRecordedOnes)
{
    // Recorded: 3.8 to 4.7 dB standard deviation.
    KeyClick click{c_sampleRate};
    std::vector<double> levels;
    double mean = 0.0;
    for (size_t i = 0; i < c_strikes; ++i)
    {
        levels.push_back(decibel(energy(strikeOnce(click))));
        mean += levels.back() / static_cast<double>(c_strikes);
    }
    double variance = 0.0;
    for (const double level : levels)
    {
        variance += (level - mean) * (level - mean) / static_cast<double>(c_strikes);
    }
    EXPECT_NEAR(std::sqrt(variance), 4.2, 0.6);
}

TEST(KeyClickTest, BrightnessIsTheCornerAndKeepsThePower)
{
    KeyClick dark{c_sampleRate};
    dark.setBrightness(1000.0f);
    KeyClick bright{c_sampleRate};
    bright.setBrightness(8000.0f);
    EXPECT_NEAR(decibel(meanEnergy(bright) / meanEnergy(dark)), 0.0, 0.5);

    KeyClick click{c_sampleRate};
    const double flat = powerAt(click, 400.0);
    for (const double hz : {3200.0, 6400.0, 12800.0})
    {
        const double expected = decibel(onePolePower(hz, 3200.0) / onePolePower(400.0, 3200.0));
        EXPECT_NEAR(decibel(powerAt(click, hz) / flat), expected, 0.4) << hz;
    }
}

TEST(KeyClickTest, StrikesTogetherAddInPower)
{
    KeyClick one{c_sampleRate};
    KeyClick ten{c_sampleRate};
    double sum = 0.0;
    for (size_t i = 0; i < c_strikes; ++i)
    {
        for (size_t key = 0; key < 9; ++key)
        {
            ten.strike(1.0f);
        }
        sum += energy(strikeOnce(ten));
    }
    EXPECT_NEAR(decibel(sum / static_cast<double>(c_strikes) / meanEnergy(one)), 10.0, 0.4);
}

TEST(KeyClickTest, GainScalesTheLevel)
{
    KeyClick full{c_sampleRate};
    KeyClick half{c_sampleRate};
    const auto a = strikeOnce(full, 1.0f);
    const auto b = strikeOnce(half, 0.5f);
    ASSERT_EQ(a.size(), b.size());
    for (size_t n = 0; n < a.size(); ++n)
    {
        ASSERT_NEAR(b[n], 0.5f * a[n], 1e-6f);
    }
    KeyClick none{c_sampleRate};
    EXPECT_EQ(energy(strikeOnce(none, 0.0f)), 0.0);
}

TEST(KeyClickTest, SeedAndResetRepeatTheOutput)
{
    KeyClick click{c_sampleRate};
    const auto first = strikeOnce(click);
    EXPECT_NE(strikeOnce(click), first);
    click.strike(1.0f);
    static_cast<void>(click.step());
    click.reset();
    EXPECT_FALSE(click.isActive());
    EXPECT_EQ(strikeOnce(click), first);
    KeyClick other{c_sampleRate, 7};
    EXPECT_NE(strikeOnce(other), first);
}

TEST(KeyClickTest, BlocksEqualSingleSteps)
{
    KeyClick stepped{c_sampleRate};
    KeyClick blocked{c_sampleRate};
    stepped.strike(1.0f);
    blocked.strike(1.0f);
    for (size_t i = 0; i < 100; ++i)
    {
        std::array<float, 16> block{};
        block.fill(0.25f);
        blocked.processAdding(block.data(), block.size());
        for (const float x : block)
        {
            ASSERT_EQ(x, 0.25f + stepped.step());
        }
    }
}

TEST(KeyClickTest, ExtremeSettingsStayFinite)
{
    for (const float rate : {44100.0f, 192000.0f})
    {
        for (const float seconds : {-1.0f, 0.0f, 10.0f})
        {
            for (const float hz : {0.1f, 1e6f})
            {
                KeyClick click{rate};
                click.setLength(seconds);
                click.setBrightness(hz);
                click.strike(1.0f);
                for (size_t n = 0; n < 20000; ++n)
                {
                    ASSERT_LT(std::abs(click.step()), 100.0f) << rate << " " << seconds << " " << hz;
                }
            }
        }
    }
}

}
