#include <algorithm>
#include <cmath>
#include <fstream>
#include <gtest/gtest.h>
#include <iostream>
#include <sstream>
#include <string>
#include <utility>
#include <vector>

#include "dsp/Filters/TwinCabinet.h"
#include "tests/unit/TestHelpers.h"

namespace jp::test
{

namespace
{
struct Case
{
    TwinCabinetType type;
    const char* name;
    const char* target;
    /// the fit numbers of documentation/JaysTwin/fit_cabinet.py, rounded up
    double rmsTo8k;
    double worstTo8k;
    double rmsTo16k;
};

const Case c_cases[] = {
    {TwinCabinetType::Jensen, "Jensen", "fm3_jensen.csv", 0.95, 4.8, 1.65},
    {TwinCabinetType::Bludotone, "Bludotone", "fm3_bludotone.csv", 1.10, 4.4, 1.15},
};

std::vector<std::pair<double, double>> readTarget(const std::string& name)
{
    std::ifstream file(std::string(JP_SOURCE_DIR) + "/documentation/JaysTwin/" + name);
    std::vector<std::pair<double, double>> curve;
    std::string line;
    while (std::getline(file, line))
    {
        if (line.empty() || line[0] == '#')
        {
            continue;
        }
        std::istringstream fields(line);
        double f = 0.0;
        double db = 0.0;
        fields >> f >> db;
        curve.emplace_back(f, db);
    }
    return curve;
}

BiquadCascade<c_twinCabinetSections> cabinetAt(const TwinCabinetType type, const float sampleRate)
{
    BiquadCascade<c_twinCabinetSections> cabinet;
    setTwinCabinet(cabinet, designTwinCabinet(type, sampleRate));
    return cabinet;
}

double cabinetDb(const BiquadCascade<c_twinCabinetSections>& cabinet, const double f, const double sampleRate)
{
    return toDb(std::abs(cabinet.response(f, sampleRate)));
}
}

TEST(TwinCabinet, EachTableFitsItsTarget)
{
    // the measure of fit_cabinet.py on the target's own points: the chain plus its level offset
    // (the arithmetic mean of the target from 500 Hz to 2 kHz, where the fit's level puts the chain)
    for (const Case& c : c_cases)
    {
        const auto target = readTarget(c.target);
        ASSERT_EQ(target.size(), 57u) << c.name;
        const auto cabinet = cabinetAt(c.type, 48000.0f);
        double passband = 0.0;
        size_t passbandPoints = 0;
        for (const auto& [f, db] : target)
        {
            if (f >= 500.0 && f <= 2000.0)
            {
                passband += db;
                ++passbandPoints;
            }
        }
        passband /= static_cast<double>(passbandPoints);
        double sum8 = 0.0;
        double sum16 = 0.0;
        double worst8 = 0.0;
        size_t n8 = 0;
        size_t n16 = 0;
        for (const auto& [f, db] : target)
        {
            if (f < 34.6)
            {
                continue;
            }
            const double e = cabinetDb(cabinet, f, 48000.0) + passband - db;
            sum16 += e * e;
            ++n16;
            if (f <= 8080.0)
            {
                sum8 += e * e;
                worst8 = std::max(worst8, std::abs(e));
                ++n8;
            }
        }
        const double rms8 = std::sqrt(sum8 / static_cast<double>(n8));
        const double rms16 = std::sqrt(sum16 / static_cast<double>(n16));
        std::cout << "[ cabinet  ] " << c.name << ": 35 Hz to 8 kHz rms " << rms8 << " dB, worst " << worst8
                  << " dB; to 16 kHz rms " << rms16 << " dB; passband of the target " << passband << " dB\n";
        EXPECT_LT(rms8, c.rmsTo8k) << c.name;
        EXPECT_LT(worst8, c.worstTo8k) << c.name;
        EXPECT_LT(rms16, c.rmsTo16k) << c.name;
    }
}

TEST(TwinCabinet, NoSubsonicBoostAndFallsAboveTheData)
{
    for (const Case& c : c_cases)
    {
        const auto cabinet = cabinetAt(c.type, 48000.0f);
        // the mean over the target's points from 500 Hz to 2 kHz (1/6 octave apart)
        double passband = 0.0;
        for (int k = -6; k <= 6; ++k)
        {
            passband += cabinetDb(cabinet, 1000.0 * std::pow(2.0, k / 6.0), 48000.0) / 13.0;
        }
        std::cout << "[ cabinet  ] " << c.name << ": passband " << passband << " dB, 20 Hz "
                  << cabinetDb(cabinet, 20.0, 48000.0) << " dB, 16 kHz " << cabinetDb(cabinet, 16000.0, 48000.0)
                  << " dB\n";
        // the fit's level puts the chain at 0 dB there, up to the fit error
        EXPECT_NEAR(passband, 0.0, 0.2) << c.name;
        for (const double f : {5.0, 10.0, 15.0, 20.0})
        {
            EXPECT_LT(cabinetDb(cabinet, f, 48000.0), -10.0) << c.name << " " << f;
        }
        for (const double f : {17000.0, 19000.0, 23000.0})
        {
            EXPECT_LT(cabinetDb(cabinet, f, 48000.0), -35.0) << c.name << " " << f;
        }
    }
}

TEST(TwinCabinet, RunningCascadeMatchesItsResponse)
{
    for (const Case& c : c_cases)
    {
        auto cabinet = cabinetAt(c.type, 48000.0f);
        for (const double f : {60.0, 115.0, 350.0, 1600.0, 5000.0})
        {
            cabinet.reset();
            const double measured =
                measureSineGain([&cabinet](const float x) { return cabinet.process(x); }, f, 48000.0, 0.1, 0.5, 0.5);
            EXPECT_NEAR(toDb(measured), cabinetDb(cabinet, f, 48000.0), 0.01) << c.name << " " << f;
        }
    }
}

TEST(TwinCabinet, SwitchingExchangesTheWholeChain)
{
    auto cabinet = cabinetAt(TwinCabinetType::Jensen, 48000.0f);
    const auto bludotone = cabinetAt(TwinCabinetType::Bludotone, 48000.0f);
    setTwinCabinet(cabinet, designTwinCabinet(TwinCabinetType::Bludotone, 48000.0f));
    for (const double f : {40.0, 115.0, 800.0, 6800.0, 12000.0})
    {
        EXPECT_DOUBLE_EQ(cabinetDb(cabinet, f, 48000.0), cabinetDb(bludotone, f, 48000.0)) << f;
    }
    // the two cabinets differ where their targets do
    const auto jensen = cabinetAt(TwinCabinetType::Jensen, 48000.0f);
    EXPECT_GT(cabinetDb(jensen, 40.0, 48000.0) - cabinetDb(bludotone, 40.0, 48000.0), 10.0);
    EXPECT_GT(cabinetDb(bludotone, 10000.0, 48000.0) - cabinetDb(jensen, 10000.0, 48000.0), 5.0);
}

TEST(TwinCabinet, OtherRatesKeepTheShapeBelowSixKilohertz)
{
    for (const Case& c : c_cases)
    {
        const auto at48 = cabinetAt(c.type, 48000.0f);
        for (const float fs : {44100.0f, 96000.0f})
        {
            const auto other = cabinetAt(c.type, fs);
            double worst = 0.0;
            for (double f = 30.0; f <= 6000.0; f *= 1.05)
            {
                worst = std::max(worst, std::abs(cabinetDb(other, f, fs) - cabinetDb(at48, f, 48000.0)));
            }
            std::cout << "[ cabinet  ] " << c.name << " at " << fs << " Hz vs 48 kHz up to 6 kHz: worst " << worst
                      << " dB\n";
            EXPECT_LT(worst, 1.0) << c.name << " " << fs;
        }
    }
}

}
