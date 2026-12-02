#include <array>
#include <cmath>
#include <complex>
#include <fstream>
#include <gtest/gtest.h>
#include <iostream>
#include <sstream>
#include <string>
#include <vector>

#include "dsp/Filters/FenderToneStack.h"
#include "dsp/Numbers/Random.h"
#include "dsp/Parameters/ParameterSmoothing.h"
#include "tests/unit/TestHelpers.h"

namespace jp::test
{

namespace
{
using Complex = std::complex<double>;

/// Output of the TMB stack by nodal analysis, driven by 1 V through k.rSource (none if 0) and
/// loaded with k.rLoad (none if infinite). Nodes: a (treble cap to treble pot), o (treble
/// wiper, the output), b (treble pot bottom, bass cap, bass pot top), c (slope resistor, bass
/// cap, mid cap), d (bass pot bottom, mid pot top), w (mid wiper), x (behind the source
/// resistance).
Complex nodalToneStack(const ToneStackComponents& k, const double t, const double m, const double l,
                       const double frequencyHz)
{
    constexpr size_t n = 7;
    enum Node
    {
        A,
        O,
        B,
        C,
        D,
        W,
        X,
        Input,
        Ground
    };
    const Complex s{0.0, 2.0 * c_pi * frequencyHz};
    std::array<std::array<Complex, n>, n> y{};
    std::array<Complex, n> current{};
    const auto resistor = [](const double ohms) { return Complex{1.0 / std::max(ohms, 1e-3), 0.0}; };
    const auto add = [&](const int p, const int q, const Complex admittance)
    {
        for (const auto& [from, to] : {std::pair<int, int>{p, q}, std::pair<int, int>{q, p}})
        {
            if (from >= static_cast<int>(n))
            {
                continue;
            }
            y[from][from] += admittance;
            if (to < static_cast<int>(n))
            {
                y[from][to] -= admittance;
            }
            else if (to == Input)
            {
                current[from] += admittance;
            }
        }
    };
    const int x = k.rSource > 0.0 ? static_cast<int>(X) : static_cast<int>(Input);
    if (k.rSource > 0.0)
    {
        add(Input, X, resistor(k.rSource));
    }
    if (!std::isinf(k.rLoad))
    {
        add(O, Ground, resistor(k.rLoad));
    }
    add(x, A, s * k.c1);
    add(A, O, resistor((1.0 - t) * k.r1));
    add(O, B, resistor(t * k.r1));
    add(x, C, resistor(k.r4));
    add(C, B, s * k.c2);
    add(B, D, resistor(l * k.r2));
    add(C, W, s * k.c3);
    add(W, Ground, resistor(m * k.r3));
    add(W, D, resistor((1.0 - m) * k.r3));
    if (k.rSource <= 0.0)
    {
        y[X][X] = 1.0; // x is not in the circuit: keep the matrix regular
    }
    // Gaussian elimination with partial pivoting
    for (size_t col = 0; col < n; ++col)
    {
        size_t pivot = col;
        for (size_t row = col + 1; row < n; ++row)
        {
            if (std::abs(y[row][col]) > std::abs(y[pivot][col]))
            {
                pivot = row;
            }
        }
        std::swap(y[col], y[pivot]);
        std::swap(current[col], current[pivot]);
        for (size_t row = col + 1; row < n; ++row)
        {
            const Complex factor = y[row][col] / y[col][col];
            for (size_t j = col; j < n; ++j)
            {
                y[row][j] -= factor * y[col][j];
            }
            current[row] -= factor * current[col];
        }
    }
    std::array<Complex, n> v{};
    for (size_t row = n; row-- > 0;)
    {
        Complex sum = current[row];
        for (size_t j = row + 1; j < n; ++j)
        {
            sum -= y[row][j] * v[j];
        }
        v[row] = sum / y[row][row];
    }
    return v[O];
}

const std::vector<double> c_probes{30.0, 60.0, 100.0, 200.0, 400.0, 800.0, 1500.0, 3000.0, 5000.0};
}

TEST(FenderToneStack, ClosedFormEqualsNodalAnalysis)
{
    Random random{17};
    double worst = 0.0;
    for (int i = 0; i < 300; ++i)
    {
        const double t = random.uniformDouble();
        const double m = random.uniformDouble();
        const double l = random.uniformDouble();
        const ToneStackAnalog h = toneStackAnalog(c_toneStackTwinReverbAB763, t, m, l);
        for (const double f : {20.0, 100.0, 500.0, 2000.0, 8000.0, 20000.0})
        {
            const Complex expected = nodalToneStack(c_toneStackTwinReverbAB763, t, m, l, f);
            const Complex actual = toneStackAnalogResponse(h, f);
            worst = std::max(worst, std::abs(toDb(std::abs(actual)) - toDb(std::abs(expected))));
            EXPECT_LT(std::abs(actual - expected), 1e-6 * std::abs(expected) + 1e-12) << t << " " << m << " " << l;
        }
    }
    std::cout << "[ stack    ] closed form vs nodal analysis: worst " << worst << " dB\n";
    EXPECT_LT(worst, 1e-6);
}

namespace
{
ToneStackComponents unloaded(ToneStackComponents k)
{
    k.rSource = 0.0;
    k.rLoad = std::numeric_limits<double>::infinity();
    return k;
}

/// Pot proportions of the Bassman as the YATSC model takes them: bass share of 1M, mid share
/// RM2 / RM, treble share RT2 / RT map one to one to l, m, t of toneStackAnalog().
struct YatscRow
{
    std::string model;
    double bass{};
    double mid{};
    double treble{};
    std::vector<double> db;
};

std::vector<double> yatscFrequencies;

std::vector<YatscRow> readYatsc()
{
    std::ifstream file(std::string(JP_SOURCE_DIR) + "/documentation/JaysBman/yatsc_bassman_5f6a.csv");
    std::vector<YatscRow> rows;
    std::string line;
    bool header = true;
    while (std::getline(file, line))
    {
        if (line.empty() || line[0] == '#')
        {
            continue;
        }
        std::istringstream fields(line);
        std::string cell;
        std::vector<std::string> cells;
        while (std::getline(fields, cell, ','))
        {
            cells.push_back(cell);
        }
        if (header)
        {
            for (size_t i = 4; i < cells.size(); ++i)
            {
                yatscFrequencies.push_back(std::stod(cells[i]));
            }
            header = false;
            continue;
        }
        YatscRow row;
        row.model = cells[0];
        row.bass = std::stod(cells[1]);
        row.mid = std::stod(cells[2]);
        row.treble = std::stod(cells[3]);
        for (size_t i = 4; i < cells.size(); ++i)
        {
            row.db.push_back(std::stod(cells[i]));
        }
        rows.push_back(row);
    }
    return rows;
}
}

TEST(FenderToneStack, LoadedClosedFormEqualsNodalAnalysis)
{
    // the derived coefficients (source and load) against the circuit solved node by node, with
    // random pots and every pot at its end stops; the nodal solver replaces a zero resistance
    // by 1 mOhm, which accounts for the few 1e-6 dB at the end stops
    Random random{23};
    double worst = 0.0;
    const std::vector<double> ends{0.0, 1.0};
    std::vector<std::array<double, 3>> settings;
    for (int i = 0; i < 200; ++i)
    {
        settings.push_back({random.uniformDouble(), random.uniformDouble(), random.uniformDouble()});
    }
    for (const double t : ends)
    {
        for (const double m : ends)
        {
            for (const double l : ends)
            {
                settings.push_back({t, m, l});
            }
        }
    }
    for (const ToneStackComponents& k :
         {c_toneStackBassman5F6A, unloaded(c_toneStackBassman5F6A), c_toneStackTwinReverbAB763})
    {
        for (const auto& [t, m, l] : settings)
        {
            const ToneStackAnalog h = toneStackAnalogLoaded(k, t, m, l);
            for (const double f : {20.0, 100.0, 500.0, 2000.0, 8000.0, 20000.0})
            {
                const Complex expected = nodalToneStack(k, t, m, l, f);
                const Complex actual = toneStackAnalogResponse(h, f);
                worst = std::max(worst, std::abs(toDb(std::abs(actual)) - toDb(std::abs(expected))));
                EXPECT_LT(std::abs(actual - expected), 1e-5 * std::abs(expected) + 1e-12) << t << " " << m << " " << l;
            }
        }
    }
    std::cout << "[ stack    ] loaded closed form vs nodal analysis: worst " << worst << " dB\n";
    EXPECT_LT(worst, 1e-5); // measured 2e-6 dB
}

TEST(FenderToneStack, LoadedFormWithoutSourceAndLoadIsYehsFormula)
{
    Random random{29};
    double worst = 0.0;
    for (const ToneStackComponents& k : {unloaded(c_toneStackBassman5F6A), c_toneStackTwinReverbAB763})
    {
        for (int i = 0; i < 200; ++i)
        {
            const double t = random.uniformDouble();
            const double m = random.uniformDouble();
            const double l = random.uniformDouble();
            const ToneStackAnalog yeh = toneStackAnalogYeh(k, t, m, l);
            const ToneStackAnalog derived = toneStackAnalogLoaded(k, t, m, l);
            for (const double f : {20.0, 200.0, 2000.0, 20000.0})
            {
                worst = std::max(worst, std::abs(toDb(std::abs(toneStackAnalogResponse(yeh, f))) -
                                                 toDb(std::abs(toneStackAnalogResponse(derived, f)))));
            }
        }
    }
    std::cout << "[ stack    ] derived form (no source, no load) vs Yeh and Smith: worst " << worst << " dB\n";
    EXPECT_LT(worst, 1e-9);
}

TEST(FenderToneStack, BassmanEqualsTheYatscModel)
{
    // documentation/JaysBman/yatsc_bassman_5f6a.csv: the response of the YATSC model Bassman5F6A.js
    // at 15 pot settings, as the tool has it (source 1.3k, load 1M) and with an ideal source and
    // no load; the CSV has three decimals
    const auto rows = readYatsc();
    ASSERT_EQ(rows.size(), 30u);
    ASSERT_EQ(yatscFrequencies.size(), 31u);
    double worstLoaded = 0.0;
    double worstIdeal = 0.0;
    for (const YatscRow& row : rows)
    {
        const bool loaded = row.model == "yatsc";
        ASSERT_TRUE(loaded || row.model == "ideal");
        const ToneStackComponents k = loaded ? c_toneStackBassman5F6A : unloaded(c_toneStackBassman5F6A);
        const ToneStackAnalog h = toneStackAnalog(k, row.treble, row.mid, row.bass);
        for (size_t i = 0; i < yatscFrequencies.size(); ++i)
        {
            const double err = std::abs(toDb(std::abs(toneStackAnalogResponse(h, yatscFrequencies[i]))) - row.db[i]);
            (loaded ? worstLoaded : worstIdeal) = std::max(loaded ? worstLoaded : worstIdeal, err);
        }
    }
    std::cout << "[ stack    ] Bassman against the YATSC model: loaded worst " << worstLoaded << " dB, ideal worst "
              << worstIdeal << " dB\n";
    EXPECT_LT(worstLoaded, 0.002);
    EXPECT_LT(worstIdeal, 0.002);
}

TEST(FenderToneStack, BassmanSourceAndLoadCostLevelAndTilt)
{
    // what step 2 of Jays Bman decided on: the amp's source and load lower the stack by about
    // 1 to 3 dB, most at the low end
    const ToneStackAnalog loaded = toneStackAnalog(c_toneStackBassman5F6A, 0.5, 0.5, 0.5);
    const ToneStackAnalog ideal = toneStackAnalog(unloaded(c_toneStackBassman5F6A), 0.5, 0.5, 0.5);
    const auto diff = [&](const double f)
    { return toDb(std::abs(toneStackAnalogResponse(loaded, f))) - toDb(std::abs(toneStackAnalogResponse(ideal, f))); };
    std::cout << "[ stack    ] Bassman loaded minus ideal at pots 0.5: 20 Hz " << diff(20.0) << " dB, 300 Hz "
              << diff(300.0) << " dB, 5 kHz " << diff(5000.0) << " dB\n";
    EXPECT_LT(diff(20.0), diff(300.0));
    EXPECT_LT(diff(300.0), diff(5000.0));
    EXPECT_LT(diff(5000.0), -0.5);
    EXPECT_GT(diff(20.0), -4.0);
}

class FenderToneStackRates : public ::testing::TestWithParam<float>
{
};

TEST_P(FenderToneStackRates, DigitalIsTheBilinearImageOfTheAnalogStack)
{
    // exact at the warped frequency (checks the split and the transform); the warp itself is
    // reported against the unwarped analog response up to 5 kHz
    const float sampleRate = GetParam();
    FenderToneStack stack;
    stack.setSampleRate(sampleRate);
    double worst = 0.0;
    double worstImage = 0.0;
    for (const ToneStackComponents& components : {c_toneStackTwinReverbAB763, c_toneStackBassman5F6A})
    {
        stack.setComponents(components);
        for (const double bass : {0.0, 0.3, 0.5, 0.8, 1.0})
        {
            for (const double mid : {0.0, 0.5, 1.0})
            {
                for (const double treble : {0.0, 0.3, 0.5, 0.8, 1.0})
                {
                    stack.setControls(bass, mid, treble);
                    for (const double f : c_probes)
                    {
                        const double digital = toDb(std::abs(stack.response(f)));
                        const double analog = toDb(std::abs(toneStackAnalogResponse(stack.getAnalog(), f)));
                        const double warped = static_cast<double>(sampleRate) / c_pi *
                                              std::tan(c_pi * f / static_cast<double>(sampleRate));
                        const double image = toDb(std::abs(toneStackAnalogResponse(stack.getAnalog(), warped)));
                        worst = std::max(worst, std::abs(digital - analog));
                        worstImage = std::max(worstImage, std::abs(digital - image));
                    }
                }
            }
        }
    }
    std::cout << "[ stack    ] fs " << sampleRate << ": digital vs analog at the warped frequency, worst " << worstImage
              << " dB; warp up to 5 kHz, worst " << worst << " dB\n";
    EXPECT_LT(worstImage, 0.005); // float coefficients: measured 5e-4 dB (44.1, 48 kHz), 2.5e-3 dB (96 kHz)
    EXPECT_LT(worst, 0.4);        // measured 0.34 (44.1 kHz), 0.28 (48 kHz), 0.07 (96 kHz)
}

TEST_P(FenderToneStackRates, RunningFilterMatchesDesignAndStaysStable)
{
    const float sampleRate = GetParam();
    FenderToneStack stack;
    stack.setSampleRate(sampleRate);
    for (const ToneStackComponents& components : {c_toneStackTwinReverbAB763, c_toneStackBassman5F6A})
    {
        stack.setComponents(components);
        for (const double knob : {0.0, 0.5, 1.0})
        {
            stack.setControls(knob, 1.0 - knob, knob);
            for (const double f : {40.0, 400.0, 4000.0})
            {
                stack.reset();
                const double measured =
                    measureSineGain([&stack](const float x) { return stack.process(x); }, f, sampleRate, 0.1, 0.5, 0.5);
                EXPECT_NEAR(toDb(measured), toDb(std::abs(stack.response(f))), 0.01) << knob << " " << f;
            }
            // both sections' poles inside the unit circle
            const BiquadSection& first = stack.getFirstOrderSection();
            const BiquadSection& second = stack.getSecondOrderSection();
            EXPECT_LT(std::abs(first.a1), 1.0f);
            EXPECT_EQ(first.a2, 0.0f);
            EXPECT_LT(std::abs(second.a2), 1.0f);
            EXPECT_LT(std::abs(second.a1), 1.0f + second.a2);
        }
    }
}

INSTANTIATE_TEST_SUITE_P(SampleRates, FenderToneStackRates, ::testing::Values(44100.0f, 48000.0f, 96000.0f));

TEST(FenderToneStack, KnobsActWhereTheyShould)
{
    FenderToneStack stack;
    stack.setSampleRate(48000.0f);
    const auto gainDb = [&](const double bass, const double mid, const double treble, const double f)
    {
        stack.setControls(bass, mid, treble);
        return toDb(std::abs(stack.response(f)));
    };
    const double trebleLift = gainDb(0.5, 0.5, 1.0, 3000.0) - gainDb(0.5, 0.5, 0.0, 3000.0);
    const double bassLift = gainDb(1.0, 0.5, 0.5, 80.0) - gainDb(0.0, 0.5, 0.5, 80.0);
    const double midLift = gainDb(0.5, 1.0, 0.5, 500.0) - gainDb(0.5, 0.0, 0.5, 500.0);
    std::cout << "[ stack    ] treble 0 -> 10 at 3 kHz: " << trebleLift << " dB, bass 0 -> 10 at 80 Hz: " << bassLift
              << " dB, mid 0 -> 10 at 500 Hz: " << midLift << " dB\n";
    EXPECT_GT(trebleLift, 10.0);
    EXPECT_GT(bassLift, 10.0);
    EXPECT_GT(midLift, 5.0);
    // the Fender scoop: with everything at 5 the middle sits well below both ends
    const double scoop = gainDb(0.5, 0.5, 0.5, 500.0);
    std::cout << "[ stack    ] all at 5: 80 Hz " << gainDb(0.5, 0.5, 0.5, 80.0) << " dB, 500 Hz " << scoop
              << " dB, 4 kHz " << gainDb(0.5, 0.5, 0.5, 4000.0) << " dB\n";
    EXPECT_LT(scoop, gainDb(0.5, 0.5, 0.5, 4000.0) - 3.0);
}

TEST(FenderToneStack, RampedRedesignEqualsPerSampleRedesign)
{
    // treble jumps 0 -> 10 -> 0 (smoothed, 20 ms) under a 237 Hz sine: redesigned every 16
    // samples and ramped, the largest output step equals the one of a redesign on every
    // sample; applied at once every 16 samples it is many times larger
    const auto largestStep = [](const size_t interval, const size_t ramp)
    {
        FenderToneStack stack;
        stack.setSampleRate(48000.0f);
        stack.setRampSamples(ramp);
        stack.setControls(0.5, 0.5, 0.0);
        stack.reset();
        OnePoleSmoother treble;
        treble.setSampleRate(48000.0f);
        treble.setTimeMs(20.0f);
        treble.snapTo(0.0f);
        double previous = 0.0;
        double worst = 0.0;
        for (size_t i = 0; i < 48000; ++i)
        {
            treble.setTarget((i >= 12000 && i < 24000) ? 1.0f : 0.0f);
            const float value = treble.next();
            if (i % interval == 0)
            {
                stack.setControls(0.5, 0.5, static_cast<double>(value));
            }
            const auto x = static_cast<float>(0.25 * std::sin(2.0 * c_pi * 237.0 * static_cast<double>(i) / 48000.0));
            const double y = static_cast<double>(stack.process(x));
            if (i > 4800)
            {
                worst = std::max(worst, std::abs(y - previous));
            }
            previous = y;
        }
        return worst;
    };
    const double perSample = largestStep(1, 0);
    const double ramped = largestStep(16, 16);
    const double atOnce = largestStep(16, 0);
    std::cout << "[ stack    ] treble jumps, largest step: redesign per sample " << perSample << ", every 16 ramped "
              << ramped << ", every 16 at once " << atOnce << "\n";
    EXPECT_LT(ramped, 1.01 * perSample);
    EXPECT_GT(atOnce, 5.0 * perSample);
}

TEST(FenderToneStack, AudioTaperEndsAndMiddle)
{
    EXPECT_DOUBLE_EQ(audioTaper(0.0), 0.0);
    EXPECT_DOUBLE_EQ(audioTaper(1.0), 1.0);
    EXPECT_NEAR(audioTaper(0.5), 0.1, 1e-12);
    EXPECT_DOUBLE_EQ(audioTaper(-1.0), 0.0);
    EXPECT_DOUBLE_EQ(audioTaper(2.0), 1.0);
}

}
