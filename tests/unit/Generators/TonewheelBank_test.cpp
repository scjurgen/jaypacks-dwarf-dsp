#include <algorithm>
#include <array>
#include <cmath>
#include <complex>
#include <memory>
#include <vector>

#include <gtest/gtest.h>

#include "dsp/Generators/TonewheelBank.h"

namespace jp
{

namespace
{
constexpr double c_pi{3.14159265358979323846};
constexpr float c_sampleRate{48000.0f};
constexpr size_t c_block{16};
constexpr size_t c_window{24000};
/// Separates neighbours of the lowest wheels, 2 Hz apart.
constexpr size_t c_longWindow{192000};
using Bank = TonewheelBank<c_block, 2>;

/// Appends samples of bus 0 (or another) to a vector.
std::vector<float> render(Bank& bank, const size_t length, const size_t bus = 0)
{
    std::vector<float> out;
    out.reserve(length + c_block);
    Bank::Block block{};
    while (out.size() < length)
    {
        bank.process(block);
        out.insert(out.end(), block[bus].begin(), block[bus].end());
    }
    return out;
}

void skip(Bank& bank, const size_t blocks)
{
    Bank::Block block{};
    for (size_t i = 0; i < blocks; ++i)
    {
        bank.process(block);
    }
}

/// Complex amplitude of one frequency; the phase counts from sample 0 of x. The Blackman window hides the other wheels.
std::complex<double> line(const std::vector<float>& x, const double hz)
{
    std::complex<double> sum{};
    double weight = 0.0;
    for (size_t n = 0; n < x.size(); ++n)
    {
        const double t = 2.0 * c_pi * static_cast<double>(n) / static_cast<double>(x.size());
        const double w = 0.42 - 0.5 * std::cos(t) + 0.08 * std::cos(2.0 * t);
        const double phase = 2.0 * c_pi * hz * static_cast<double>(n) / static_cast<double>(c_sampleRate);
        sum += w * static_cast<double>(x[n]) * std::polar(1.0, -phase);
        weight += w;
    }
    return 2.0 * sum / weight;
}

double decibel(const double gain)
{
    return 20.0 * std::log10(gain);
}

double largestStep(const std::vector<float>& x)
{
    double largest = 0.0;
    for (size_t n = 1; n < x.size(); ++n)
    {
        largest = std::max(largest, static_cast<double>(std::abs(x[n] - x[n - 1])));
    }
    return largest;
}

void play(Bank& bank, const int wheel, const float gain = 1.0f, const size_t bus = 0)
{
    bank.clearContacts(bus);
    bank.addContact(bus, wheel, gain);
}
}

TEST(TonewheelTest, FrequenciesFollowTheGears)
{
    // Published table, goodeveca.net.
    EXPECT_NEAR(Tonewheel::frequency(1), 32.692, 0.001);
    EXPECT_DOUBLE_EQ(Tonewheel::frequency(46), 440.0);
    EXPECT_NEAR(Tonewheel::frequency(85), 4189.091, 0.001);
    EXPECT_NEAR(Tonewheel::frequency(91), 5924.571, 0.001);
    for (int wheel = 1; wheel <= Tonewheel::c_wheels; ++wheel)
    {
        const double equal = 440.0 * std::exp2((wheel - 46) / 12.0);
        EXPECT_LT(std::abs(1200.0 * std::log2(Tonewheel::frequency(wheel) / equal)), 2.0) << wheel;
    }
}

TEST(TonewheelTest, FoldbackGivesTheWiringOfAConsole)
{
    // Rows of the taper chart of a 1966 C-3: keys 1, 13, 37, 46 and 61, drawbars 1 to 9.
    struct Row
    {
        int key;
        std::array<int, 9> wheels;
    };
    constexpr std::array<Row, 5> c_rows{{{1, {13, 20, 13, 25, 32, 37, 41, 44, 49}},
                                         {13, {13, 32, 25, 37, 44, 49, 53, 56, 61}},
                                         {37, {37, 56, 49, 61, 68, 73, 77, 80, 85}},
                                         {46, {46, 65, 58, 70, 77, 82, 86, 89, 82}},
                                         {61, {61, 80, 73, 85, 80, 85, 89, 80, 85}}}};
    for (const auto& [key, wheels] : c_rows)
    {
        for (size_t d = 0; d < wheels.size(); ++d)
        {
            EXPECT_EQ(Tonewheel::wheelOf(key, Tonewheel::c_drawbarOffsets[d]), wheels[d])
                << key << " drawbar " << d + 1;
        }
    }
    for (int key = -24; key <= 100; ++key)
    {
        const int wheel = Tonewheel::wheelOf(key, 0);
        EXPECT_GE(wheel, Tonewheel::c_lowestManualWheel);
        EXPECT_LE(wheel, Tonewheel::c_wheels);
    }
}

TEST(TonewheelTest, LevelsComeFromTaperAndWheel)
{
    EXPECT_FLOAT_EQ(Tonewheel::taperOhms(0, 1), 100.0f);
    EXPECT_FLOAT_EQ(Tonewheel::taperOhms(0, 12), 80.0f);
    EXPECT_FLOAT_EQ(Tonewheel::taperOhms(0, 61), 10.0f);
    EXPECT_FLOAT_EQ(Tonewheel::taperOhms(4, 20), 15.0f);
    EXPECT_FLOAT_EQ(Tonewheel::taperOhms(8, 44), 50.0f);
    EXPECT_FLOAT_EQ(Tonewheel::contactGain(2, 25), 1.0f);
    // Keys 1 and 13 of the 16' drawbar share wheel 13 through 100 and 50 ohms.
    EXPECT_NEAR(Tonewheel::contactGain(0, 13) / Tonewheel::contactGain(0, 1), 2.0f, 1e-5f);
    EXPECT_NEAR(decibel(static_cast<double>(Tonewheel::wheelGain(91))), -16.6, 0.01);
    EXPECT_NEAR(decibel(static_cast<double>(Tonewheel::wheelGain(40))), -0.5, 0.01);
}

TEST(TonewheelTest, DrawbarStepsAreThreeDecibel)
{
    EXPECT_FLOAT_EQ(Tonewheel::drawbarGain(8.0f), 1.0f);
    EXPECT_FLOAT_EQ(Tonewheel::drawbarGain(0.0f), 0.0f);
    EXPECT_NEAR(decibel(static_cast<double>(Tonewheel::drawbarGain(7.0f))), -3.0, 1e-4);
    EXPECT_NEAR(decibel(static_cast<double>(Tonewheel::drawbarGain(1.0f))), -21.0, 1e-4);
}

TEST(TonewheelBankTest, SilentWithoutContacts)
{
    Bank bank{c_sampleRate};
    const auto out = render(bank, 4800);
    EXPECT_TRUE(std::all_of(out.begin(), out.end(), [](const float x) { return x == 0.0f; }));
}

TEST(TonewheelBankTest, PitchAndLevelHoldForAMinute)
{
    // The phase after a minute against theory gives the pitch far better than any spectrum could.
    constexpr size_t c_blocks{180000};
    for (const int wheel : {1, 13, 46, 91})
    {
        Bank bank{c_sampleRate};
        play(bank, wheel);
        skip(bank, 1);
        const double hz = Tonewheel::frequency(wheel);
        const auto before = line(render(bank, c_longWindow), hz);
        skip(bank, c_blocks);
        const auto after = line(render(bank, c_longWindow), hz);
        const double seconds =
            static_cast<double>(c_blocks * c_block + c_longWindow) / static_cast<double>(c_sampleRate);
        const double error = std::arg(after / before * std::polar(1.0, -2.0 * c_pi * hz * seconds));
        const double cents = 1200.0 / std::log(2.0) * error / (2.0 * c_pi * hz * seconds);
        EXPECT_LT(std::abs(cents), 0.001) << wheel;
        EXPECT_NEAR(decibel(std::abs(after) / std::abs(before)), 0.0, 0.0001) << wheel;
        EXPECT_NEAR(std::abs(before), 1.0, 0.0001) << wheel;
    }
}

TEST(TonewheelBankTest, OvertonesAndLeakageFollowTheMeasurements)
{
    struct Expected
    {
        int wheel;
        int other;
        double db;
    };
    // Measured on recordings of an organ. Wheel 5: odd harmonics only, 1/3 and 1/5.
    constexpr std::array<Expected, 12> c_expected{{{13, 25, -12.0},
                                                   {25, 37, -26.0},
                                                   {37, 49, -33.0},
                                                   {49, 61, -40.0},
                                                   {13, 32, -27.0},
                                                   {25, 44, -53.0},
                                                   {5, 24, -9.54},
                                                   {5, 33, -13.98},
                                                   {40, 39, -35.0},
                                                   {40, 41, -35.0},
                                                   {54, 55, -51.0},
                                                   {48, 49, -43.0}}};
    for (const auto& [wheel, other, db] : c_expected)
    {
        Bank bank{c_sampleRate};
        play(bank, wheel);
        skip(bank, 1);
        const auto out = render(bank, c_window);
        EXPECT_NEAR(decibel(std::abs(line(out, Tonewheel::frequency(other)))), db, 0.1) << wheel << " to " << other;
    }
}

TEST(TonewheelBankTest, TopWheelsHaveNoPartnersOutsideTheBank)
{
    for (const int wheel : {80, 90, 91})
    {
        Bank bank{c_sampleRate};
        play(bank, wheel);
        skip(bank, 1);
        const auto out = render(bank, c_window);
        const double peak = static_cast<double>(*std::max_element(out.begin(), out.end()));
        EXPECT_LT(peak, 1.01) << wheel;
    }
}

TEST(TonewheelBankTest, ContactsOnOneWheelAddInPhase)
{
    Bank twice{c_sampleRate};
    twice.addContact(0, 40, 0.5f);
    twice.addContact(0, 40, 0.25f);
    Bank once{c_sampleRate};
    once.addContact(0, 40, 0.75f);
    EXPECT_EQ(render(twice, 4800), render(once, 4800));
}

TEST(TonewheelBankTest, BussesAreIndependent)
{
    Bank bank{c_sampleRate};
    play(bank, 40, 1.0f, 1);
    Bank other{c_sampleRate};
    play(other, 40, 1.0f, 0);
    play(other, 60, 1.0f, 1);
    Bank::Block a{};
    Bank::Block b{};
    for (size_t i = 0; i < 100; ++i)
    {
        bank.process(a);
        other.process(b);
        EXPECT_EQ(a[1], b[0]);
        EXPECT_TRUE(std::all_of(a[0].begin(), a[0].end(), [](const float x) { return x == 0.0f; }));
    }
}

TEST(TonewheelBankTest, GainsRampOverOneBlock)
{
    // Wheel 13 moves by at most 0.0086 per sample, a jump of the gain would be a step of up to 1.
    Bank bank{c_sampleRate};
    std::vector<float> out;
    for (size_t i = 0; i < 50; ++i)
    {
        bank.clearContacts(0);
        if (i % 2 == 0)
        {
            bank.addContact(0, 13, 1.0f);
        }
        const auto part = render(bank, 7 * c_block);
        out.insert(out.end(), part.begin(), part.end());
    }
    EXPECT_LT(largestStep(out), 1.4 / static_cast<double>(c_block) + 0.02);
    skip(bank, 1);
    const auto rest = render(bank, 480);
    EXPECT_TRUE(std::all_of(rest.begin(), rest.end(), [](const float x) { return x == 0.0f; }));
}

TEST(TonewheelBankTest, WheelsTurnOnWhileSilent)
{
    // Ten seconds of silence against ten seconds of sound: the same phase afterwards.
    constexpr size_t c_blocks{30000};
    for (const int wheel : {13, 46, 91})
    {
        Bank silent{c_sampleRate};
        skip(silent, c_blocks);
        play(silent, wheel);
        Bank sounding{c_sampleRate};
        play(sounding, wheel);
        skip(sounding, c_blocks);
        skip(silent, 1);
        skip(sounding, 1);
        const auto a = render(silent, 480);
        const auto b = render(sounding, 480);
        for (size_t n = 0; n < a.size(); ++n)
        {
            ASSERT_NEAR(a[n], b[n], 0.01f) << wheel << " sample " << n;
        }
    }
}

TEST(TonewheelBankTest, TuningScalesEveryWheelWithoutAStep)
{
    for (const float ratio : {0.5f, 0.891f, 1.0021f, 2.0f})
    {
        for (const int wheel : {13, 91})
        {
            Bank bank{c_sampleRate};
            play(bank, wheel);
            auto out = render(bank, 1600);
            bank.setTuning(ratio);
            const auto tuned = render(bank, c_longWindow);
            const double hz = Tonewheel::frequency(wheel) * static_cast<double>(ratio);
            EXPECT_NEAR(std::abs(line(tuned, hz)), 1.0, 0.001) << wheel << " x " << ratio;
            out.erase(out.begin(), out.begin() + c_block);
            out.insert(out.end(), tuned.begin(), tuned.end());
            const double highest = std::max(hz, Tonewheel::frequency(wheel));
            const double steepest = 2.0 * std::sin(c_pi * highest / static_cast<double>(c_sampleRate));
            // Wheel 13 with its overtones: 1 + 2 x 0.25 + 3 x 0.045, and the neighbours.
            EXPECT_LT(largestStep(out), 1.7 * steepest) << wheel << " x " << ratio;
        }
    }
}

TEST(TonewheelBankTest, ResetRepeatsTheOutput)
{
    Bank bank{c_sampleRate};
    play(bank, 30);
    const auto first = render(bank, 4800);
    bank.reset();
    const auto silence = render(bank, 48);
    EXPECT_TRUE(std::all_of(silence.begin(), silence.end(), [](const float x) { return x == 0.0f; }));
    bank.reset();
    play(bank, 30);
    EXPECT_EQ(render(bank, 4800), first);
}

TEST(TonewheelBankTest, BlockSizeChangesOnlyTheRamp)
{
    TonewheelBank<8, 1> small{c_sampleRate};
    TonewheelBank<64, 1> large{c_sampleRate};
    small.addContact(0, 50, 1.0f);
    large.addContact(0, 50, 1.0f);
    std::vector<float> a;
    std::vector<float> b;
    while (b.size() < 9600)
    {
        TonewheelBank<64, 1>::Block block{};
        large.process(block);
        b.insert(b.end(), block[0].begin(), block[0].end());
    }
    while (a.size() < b.size())
    {
        TonewheelBank<8, 1>::Block block{};
        small.process(block);
        a.insert(a.end(), block[0].begin(), block[0].end());
    }
    for (size_t n = 64; n < a.size(); ++n)
    {
        ASSERT_NEAR(a[n], b[n], 1e-3f) << n;
    }
}

}
