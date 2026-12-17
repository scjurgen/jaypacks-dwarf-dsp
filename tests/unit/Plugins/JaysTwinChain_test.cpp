#include <gtest/gtest.h>

#include <algorithm>
#include <cstddef>
#include <iostream>
#include <vector>

#include "plugins/jaysspringtank/JaysSpringTankPedal.h"
#include "plugins/jaystwin/JaysTwinPedal.h"
#include "plugins/jaystwincab/JaysTwinCabPedal.h"
#include "plugins/jaystwinpreamp/JaysTwinPreampPedal.h"
#include "tests/unit/Plugins/TwinTestSignals.h"

namespace jp::test
{

namespace
{
/// Port values shared by Jays Twin and the three pedals.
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

struct Rig
{
    JaysTwinPedal twin;
    JaysTwinPreampPedal preamp;
    JaysSpringTankPedal tank;
    JaysTwinCabPedal cab;

    explicit Rig(const float sampleRate)
    {
        twin.setSampleRate(sampleRate);
        preamp.setSampleRate(sampleRate);
        tank.setSampleRate(sampleRate);
        cab.setSampleRate(sampleRate);
        cab.setSpread(0.0f);
    }

    void apply(const Settings& s)
    {
        twin.setBass(s.bass);
        twin.setMid(s.mid);
        twin.setTreble(s.treble);
        twin.setGain(s.gain);
        twin.setLevel(s.level);
        twin.setBright(s.bright);
        twin.setReverb(s.reverb);
        twin.setSpring(s.spring);
        twin.setDecay(s.decay);
        twin.setDwell(s.dwell);
        twin.setCabinet(s.cabinet);
        twin.setQuality(s.quality);
        preamp.setBass(s.bass);
        preamp.setMid(s.mid);
        preamp.setTreble(s.treble);
        preamp.setGain(s.gain);
        preamp.setBright(s.bright);
        tank.setReverb(s.reverb);
        tank.setSpring(s.spring);
        tank.setDecay(s.decay);
        tank.setDwell(s.dwell);
        tank.setQuality(s.quality);
        cab.setLevel(s.level);
        cab.setCabinet(s.cabinet);
    }

    void reset()
    {
        twin.reset();
        preamp.reset();
        tank.reset();
        cab.reset();
    }
};

/// Index of the first sample where a cab output differs from Jays Twin, or the length. Blocks of varying size, the
/// chain in place as a host may run it; halfway the knobs move to moved.
size_t firstDifference(const Settings& start, const Settings& moved, const float sampleRate, const size_t length)
{
    Rig rig{sampleRate};
    rig.apply(start);
    rig.reset();
    const auto in = twin::chord(length, 0.25, static_cast<double>(sampleRate));
    std::vector<float> expected(length);
    std::vector<float> left(in);
    std::vector<float> right(length);
    const size_t blocks[] = {128, 1, 37, 256, 64};
    size_t pos = 0;
    size_t b = 0;
    bool movedYet = false;
    while (pos < length)
    {
        const size_t n = std::min(blocks[b++ % 5], length - pos);
        if (!movedYet && pos >= length / 2)
        {
            rig.apply(moved);
            movedYet = true;
        }
        rig.twin.process(in.data() + pos, expected.data() + pos, n);
        float* l = left.data() + pos;
        float* r = right.data() + pos;
        rig.preamp.process(l, l, n);
        const float* tankIns[] = {l};
        float* tankOuts[] = {l, r}; // Wet into the right buffer, overwritten by the copy of Out below
        rig.tank.process(tankIns, tankOuts, n);
        std::copy(l, l + n, r);
        const float* ins[] = {l, r};
        float* outs[] = {l, r};
        rig.cab.process(ins, outs, n);
        pos += n;
    }
    for (size_t i = 0; i < length; ++i)
    {
        if (left[i] != expected[i] || right[i] != expected[i])
        {
            std::cout << "[ chain    ] first difference at " << i << "\n";
            return i;
        }
    }
    return length;
}
}

TEST(JaysTwinChainTest, PreampSpringTankAndCabAreJaysTwin)
{
    Settings edge{};
    edge.mid = 6.0f;
    edge.gain = 7.0f;
    edge.level = -11.5f;
    Settings wet{};
    wet.gain = 9.0f;
    wet.reverb = 10.0f;
    wet.dwell = 6.0f;
    wet.decay = 2.0f;
    wet.bright = 1.0f;
    Settings econ = wet;
    econ.quality = 1.0f;
    econ.spring = 2.0f;
    econ.cabinet = 1.0f;
    EXPECT_EQ(firstDifference(Settings{}, edge, 48000.0f, 72000), 72000U);
    EXPECT_EQ(firstDifference(wet, econ, 48000.0f, 72000), 72000U);
    EXPECT_EQ(firstDifference(econ, Settings{}, 44100.0f, 66150), 66150U);
}

}
