#include <gtest/gtest.h>

#include <cmath>
#include <complex>
#include <cstddef>
#include <iostream>
#include <vector>

#include "plugins/jaystwin/JaysTwinPedal.h"
#include "plugins/twinparts/TwinPowerCabBlock.h"
#include "plugins/twinparts/TwinPreampBlock.h"
#include "plugins/twinparts/TwinSpringTankBlock.h"
#include "tests/unit/TestHelpers.h"

namespace jp::test
{

namespace
{
/// The test chord of the Jays Twin tests (six open strings, eight harmonics each) at this peak and rate.
std::vector<float> chord(const size_t length, const double peak, const double sampleRate)
{
    const double notes[] = {82.41, 110.0, 146.83, 196.0, 246.94, 329.63};
    std::vector<double> s(length);
    double top = 0.0;
    for (size_t i = 0; i < length; ++i)
    {
        for (const double f : notes)
        {
            for (int k = 1; k <= 8; ++k)
            {
                s[i] += std::sin(2.0 * c_pi * f * k * static_cast<double>(i) / sampleRate + k) / (0.5 * k * k + 0.5);
            }
        }
        top = std::max(top, std::abs(s[i]));
    }
    std::vector<float> out(length);
    for (size_t i = 0; i < length; ++i)
    {
        out[i] = static_cast<float>(s[i] * peak / top);
    }
    return out;
}

struct Settings
{
    float bass{5.0f};
    float mid{5.0f};
    float treble{5.0f};
    float gain{3.0f};
    float level{0.0f};
    float bright{0.0f};
    float reverb{2.0f};
    float spring{0.0f};
    float decay{3.4f};
    float dwell{0.0f};
    float cabinet{0.0f};
    float quality{2.0f};
};

/// The three blocks as the three plugins chain them: the signal leaves and enters each through c_lineVolts.
struct Chain
{
    TwinPreampBlock preamp;
    TwinSpringTankBlock tank;
    TwinPowerCabBlock cab{TwinCabinetSide::Left};

    void apply(const Settings& s)
    {
        preamp.setBass(s.bass);
        preamp.setMid(s.mid);
        preamp.setTreble(s.treble);
        preamp.setGain(s.gain);
        preamp.setBright(s.bright);
        tank.setDwell(s.dwell);
        tank.setReverb(s.reverb);
        tank.setSpring(s.spring);
        tank.setDecay(s.decay);
        tank.setQuality(s.quality);
        cab.setLevel(s.level);
        cab.setCabinet(s.cabinet);
    }

    float process(const float in)
    {
        const float preampOut = preamp.process(in * TwinCircuit::c_inputVolts) / TwinCircuit::c_lineVolts;
        const float tankOut = tank.process(preampOut * TwinCircuit::c_lineVolts) / TwinCircuit::c_lineVolts;
        return cab.process(tankOut * TwinCircuit::c_lineVolts);
    }
};

void apply(JaysTwinPedal& pedal, const Settings& s)
{
    pedal.setBass(s.bass);
    pedal.setMid(s.mid);
    pedal.setTreble(s.treble);
    pedal.setGain(s.gain);
    pedal.setLevel(s.level);
    pedal.setBright(s.bright);
    pedal.setReverb(s.reverb);
    pedal.setSpring(s.spring);
    pedal.setDecay(s.decay);
    pedal.setDwell(s.dwell);
    pedal.setCabinet(s.cabinet);
    pedal.setQuality(s.quality);
}

/// Index of the first sample where the chain differs from the pedal, or the length when none does. Halfway the
/// knobs move to moved.
size_t firstDifference(const Settings& start, const Settings& moved, const float sampleRate, const size_t length)
{
    JaysTwinPedal pedal;
    pedal.setSampleRate(sampleRate);
    apply(pedal, start);
    pedal.reset();
    Chain chain;
    chain.preamp.setSampleRate(sampleRate);
    chain.tank.setSampleRate(sampleRate);
    chain.cab.setSampleRate(sampleRate);
    chain.apply(start);
    chain.preamp.reset();
    chain.tank.reset();
    chain.cab.reset();
    const auto in = chord(length, 0.25, static_cast<double>(sampleRate));
    for (size_t i = 0; i < length; ++i)
    {
        if (i == length / 2)
        {
            apply(pedal, moved);
            chain.apply(moved);
        }
        float x = in[i];
        float expected = 0.0f;
        pedal.process(&x, &expected, 1);
        const float got = chain.process(in[i]);
        if (got != expected)
        {
            std::cout << "[ parts    ] first difference at " << i << ": " << got << " against " << expected << "\n";
            return i;
        }
    }
    return length;
}
}

TEST(TwinPartsTest, TheChainIsJaysTwinSampleForSample)
{
    struct Case
    {
        const char* name;
        Settings start;
        Settings moved;
        float sampleRate;
    };
    Settings edge{};
    edge.mid = 6.0f;
    edge.gain = 7.0f;
    edge.level = -11.5f;
    Settings scooped{};
    scooped.bass = 7.0f;
    scooped.mid = 2.0f;
    scooped.treble = 7.0f;
    scooped.level = -1.5f;
    Settings brightClean{};
    brightClean.bass = 4.0f;
    brightClean.treble = 6.0f;
    brightClean.gain = 2.0f;
    brightClean.level = 6.5f;
    brightClean.bright = 1.0f;
    Settings loudWet{};
    loudWet.gain = 9.0f;
    loudWet.reverb = 10.0f;
    loudWet.dwell = 6.0f;
    loudWet.decay = 2.0f;
    Settings econ = loudWet;
    econ.quality = 1.0f;
    econ.spring = 1.0f;
    Settings off = edge;
    off.quality = 0.0f;
    Settings bludotone = scooped;
    bludotone.cabinet = 1.0f;
    bludotone.spring = 2.0f;
    const Case cases[] = {
        {"defaults to edge", Settings{}, edge, 48000.0f},
        {"scooped to bright clean", scooped, brightClean, 48000.0f},
        {"loud wet to econ", loudWet, econ, 48000.0f},
        {"edge to off", edge, off, 48000.0f},
        {"bludotone to defaults at 44.1 kHz", bludotone, Settings{}, 44100.0f},
        {"econ to loud wet at 96 kHz", econ, loudWet, 96000.0f},
    };
    for (const Case& c : cases)
    {
        const size_t length = static_cast<size_t>(1.5f * c.sampleRate);
        EXPECT_EQ(firstDifference(c.start, c.moved, c.sampleRate, length), length) << c.name;
    }
}

TEST(TwinPartsTest, ToneIsNeutralAtTheCentreAndCutsTowardsTheEnds)
{
    using Block = TwinSpringTankBlock;
    const auto at = [](const float tone) { return Block::toneShelvesDb(tone); };
    EXPECT_EQ(at(5.0f)[0], 0.0f);
    EXPECT_EQ(at(5.0f)[1], 0.0f);
    EXPECT_FLOAT_EQ(at(0.0f)[0], -12.0f);
    EXPECT_FLOAT_EQ(at(2.5f)[0], -6.0f);
    EXPECT_EQ(at(2.5f)[1], 0.0f);
    EXPECT_FLOAT_EQ(at(10.0f)[1], -12.0f);
    EXPECT_FLOAT_EQ(at(7.5f)[1], -6.0f);
    EXPECT_EQ(at(7.5f)[0], 0.0f);

    // the designed shelves: at the centre both pass everything; at the ends the far side of the corner is down
    // 12 dB and the near side untouched
    const auto shelfDb = [](const RampedBiquad& shelf, const double f)
    {
        const BiquadSection& c = shelf.getTarget();
        const std::complex<double> z = std::polar(1.0, -2.0 * c_pi * f / 48000.0);
        const std::complex<double> h =
            (static_cast<double>(c.b0) + static_cast<double>(c.b1) * z + static_cast<double>(c.b2) * z * z) /
            (1.0 + static_cast<double>(c.a1) * z + static_cast<double>(c.a2) * z * z);
        return 20.0 * std::log10(std::abs(h));
    };
    Block block;
    block.setTone(5.0f);
    block.reset();
    EXPECT_EQ(block.getHighShelf().getTarget().b0, 1.0f);
    EXPECT_EQ(block.getHighShelf().getTarget().b1, block.getHighShelf().getTarget().a1);
    EXPECT_EQ(block.getHighShelf().getTarget().b2, block.getHighShelf().getTarget().a2);
    EXPECT_EQ(block.getLowShelf().getTarget().b0, 1.0f);
    EXPECT_EQ(block.getLowShelf().getTarget().b1, block.getLowShelf().getTarget().a1);
    EXPECT_EQ(block.getLowShelf().getTarget().b2, block.getLowShelf().getTarget().a2);
    block.setTone(0.0f);
    block.reset();
    EXPECT_NEAR(shelfDb(block.getHighShelf(), 12000.0), -12.0, 0.3);
    EXPECT_NEAR(shelfDb(block.getHighShelf(), Block::c_toneHighHz), -6.0, 0.1);
    EXPECT_NEAR(shelfDb(block.getHighShelf(), 200.0), 0.0, 0.2);
    block.setTone(10.0f);
    block.reset();
    EXPECT_NEAR(shelfDb(block.getLowShelf(), 30.0), -12.0, 0.2);
    EXPECT_NEAR(shelfDb(block.getLowShelf(), Block::c_toneLowHz), -6.0, 0.1);
    EXPECT_NEAR(shelfDb(block.getLowShelf(), 8000.0), 0.0, 0.2);
}

TEST(TwinPartsTest, LengthScalesEveryRoundTrip)
{
    TwinSpringTankBlock block;
    block.setSpring(1.0f);
    const auto base = block.getSpring().tank();
    for (const float percent : {-50.0f, -3.0f, 3.0f, 100.0f})
    {
        block.setLength(percent);
        const auto& tank = block.getSpring().tank();
        const auto& econ = block.getEconSpring().tank();
        for (size_t i = 0; i < 3; ++i)
        {
            const float expected = base.springs[i].roundTripSeconds * (1.0f + percent / 100.0f);
            EXPECT_NEAR(tank.springs[i].roundTripSeconds, expected, 1e-6f) << percent << " " << i;
            EXPECT_NEAR(econ.springs[i].roundTripSeconds, expected, 1e-6f) << percent << " " << i;
        }
    }
    // beyond the range it is held at the ends
    block.setLength(500.0f);
    EXPECT_NEAR(block.getSpring().tank().springs[1].roundTripSeconds, base.springs[1].roundTripSeconds * 2.0f, 1e-6f);
}


TEST(TwinPartsTest, ToneBackAtTheCentreIsExactlyNeutralAgain)
{
    // the shelves sit behind the tank: once Tone is back at 5 and the shelves are skipped, the output is that of a
    // block whose Tone never moved
    TwinSpringTankBlock still;
    TwinSpringTankBlock moved;
    for (TwinSpringTankBlock* block : {&still, &moved})
    {
        block->setReverb(10.0f);
        block->reset();
    }
    const auto in = chord(96000, 0.25, 48000.0);
    size_t lastDifference = 0;
    for (size_t i = 0; i < in.size(); ++i)
    {
        if (i == 9600)
        {
            moved.setTone(0.0f);
        }
        if (i == 24000)
        {
            moved.setTone(5.0f);
        }
        const float plate = in[i] * 16.0f;
        if (still.process(plate) != moved.process(plate))
        {
            lastDifference = i;
        }
    }
    std::cout << "[ parts    ] Tone 5 -> 0 at 0.2 s, back at 0.5 s: last difference at " << lastDifference / 48.0
              << " ms\n";
    EXPECT_GT(lastDifference, 9600U);
    EXPECT_LT(lastDifference, 48000U);
}

}
