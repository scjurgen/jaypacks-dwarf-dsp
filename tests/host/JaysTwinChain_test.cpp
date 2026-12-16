// Jays TwinPreamp, Jays SpringTank and Jays TwinCab chained through their built LV2 binaries against the Jays Twin
// binary: at Level 0 dB, Tone 5, Length 0 and Spread 0 both outputs of the chain are Jays Twin's output, sample for
// sample (the pedal classes are pinned the same way in the unit test JaysTwinChainTest).

#include <gtest/gtest.h>
#include <iostream>
#include <memory>
#include <string>
#include <vector>

#include "TwinHostHelpers.h"
#include "tests/unit/Plugins/TwinTestSignals.h"

namespace jp::host
{

TEST(JaysTwinChain, TheThreeBundlesAreJaysTwin)
{
    const twin::LoadedBundle twinAmp{"jaystwin"};
    const twin::LoadedBundle preamp{"jaystwinpreamp"};
    const twin::LoadedBundle tank{"jaysspringtank"};
    const twin::LoadedBundle cab{"jaystwincab"};
    const auto input = test::twin::chord(48000 * 2, 0.25);
    struct Case
    {
        twin::Settings preamp;
        twin::Settings tank;
        twin::Settings cab;
    };
    const std::vector<Case> cases{
        {{}, {}, {}},
        {{{"gain", 9.0f}, {"bright", 1.0f}, {"treble", 7.0f}},
         {{"reverb", 10.0f}, {"dwell", 6.0f}, {"spring", 1.0f}, {"decay", 1.2f}},
         {{"cabinet", 1.0f}, {"level", -6.0f}}},
        {{{"gain", 11.0f}, {"bass", 10.0f}}, {{"reverb", 6.0f}, {"quality", 1.0f}, {"spring", 2.0f}}, {}}};
    for (size_t k = 0; k < cases.size(); ++k)
    {
        twin::Settings amp;
        for (const auto* part : {&cases[k].preamp, &cases[k].tank, &cases[k].cab})
        {
            amp.insert(part->begin(), part->end());
        }
        twin::Settings cabSettings = cases[k].cab;
        cabSettings["spread"] = 0.0f;
        const auto expected = twinAmp.instance(amp)->process(input, 128);
        const auto line =
            tank.instance(cases[k].tank)->process(preamp.instance(cases[k].preamp)->process(input, 128), 128);
        const auto outs = cab.instance(cabSettings)->processAll({line, line}, line.size(), 128);
        EXPECT_EQ(outs[0], expected) << k;
        EXPECT_EQ(outs[1], expected) << k;
    }
}

}
