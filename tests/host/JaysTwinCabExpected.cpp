// Expected values for the jaystwincab device test (tools/device_tests/test_jaystwincab.py),
// measured on the pedals themselves with the device test's signals and the meter's analysis
// (TwinSplitExpected.h: command line and JSON; two outputs, left and right).
//
//   jaystwincab_expected transfer|level ...
//     jp::JaysTwinCabPedal with the same signal on both inputs; settings are its symbols.
//   jaystwincab_expected --chain transfer|level ...
//     The stereo graph of the device test: jp::JaysTwinPreampPedal into two
//     jp::JaysSpringTankPedal (tankL, tankR) into the left and right input of
//     jp::JaysTwinCabPedal; settings are instance.symbol with the instances preamp, tankL, tankR
//     and cab.

#include <string>

#include "TwinSplitExpected.h"
#include "plugins/jaysspringtank/JaysSpringTankPedal.h"
#include "plugins/jaystwincab/JaysTwinCabPedal.h"
#include "plugins/jaystwinpreamp/JaysTwinPreampPedal.h"

namespace
{
bool applyCab(jp::JaysTwinCabPedal& pedal, const std::string& s, const float v)
{
    if (s == "level")
    {
        pedal.setLevel(v);
    }
    else if (s == "cabinet")
    {
        pedal.setCabinet(v);
    }
    else if (s == "spread")
    {
        pedal.setSpread(v);
    }
    else
    {
        return false;
    }
    return true;
}

bool applyPreamp(jp::JaysTwinPreampPedal& pedal, const std::string& s, const float v)
{
    if (s == "bass")
    {
        pedal.setBass(v);
    }
    else if (s == "mid")
    {
        pedal.setMid(v);
    }
    else if (s == "treble")
    {
        pedal.setTreble(v);
    }
    else if (s == "gain")
    {
        pedal.setGain(v);
    }
    else if (s == "level")
    {
        pedal.setLevel(v);
    }
    else if (s == "bright")
    {
        pedal.setBright(v);
    }
    else
    {
        return false;
    }
    return true;
}

bool applyTank(jp::JaysSpringTankPedal& pedal, const std::string& s, const float v)
{
    if (s == "dwell")
    {
        pedal.setDwell(v);
    }
    else if (s == "tone")
    {
        pedal.setTone(v);
    }
    else if (s == "reverb")
    {
        pedal.setReverb(v);
    }
    else if (s == "spring")
    {
        pedal.setSpring(v);
    }
    else if (s == "decay")
    {
        pedal.setDecay(v);
    }
    else if (s == "length")
    {
        pedal.setLength(v);
    }
    else if (s == "quality")
    {
        pedal.setQuality(v);
    }
    else
    {
        return false;
    }
    return true;
}

struct Chain
{
    jp::JaysTwinPreampPedal preamp;
    jp::JaysSpringTankPedal tankL;
    jp::JaysSpringTankPedal tankR;
    jp::JaysTwinCabPedal cab;

    void setSampleRate(const float rate)
    {
        preamp.setSampleRate(rate);
        tankL.setSampleRate(rate);
        tankR.setSampleRate(rate);
        cab.setSampleRate(rate);
    }

    bool apply(const jp::expected::Setting& setting)
    {
        const std::string& i = setting.instance;
        if (i == "preamp")
        {
            return applyPreamp(preamp, setting.symbol, setting.value);
        }
        if (i == "tankL")
        {
            return applyTank(tankL, setting.symbol, setting.value);
        }
        if (i == "tankR")
        {
            return applyTank(tankR, setting.symbol, setting.value);
        }
        if (i == "cab")
        {
            return applyCab(cab, setting.symbol, setting.value);
        }
        return false;
    }

    void reset()
    {
        preamp.reset();
        tankL.reset();
        tankR.reset();
        cab.reset();
    }

    void process(const float x, float* y)
    {
        float line = 0.0f;
        preamp.process(&x, &line, 1);
        const float* tankIn[1]{&line};
        float sum[2]{};
        float wetOnly[2]{};
        float* outL[2]{&sum[0], &wetOnly[0]};
        float* outR[2]{&sum[1], &wetOnly[1]};
        tankL.process(tankIn, outL, 1);
        tankR.process(tankIn, outR, 1);
        const float* in[2]{&sum[0], &sum[1]};
        float* out[2]{&y[0], &y[1]};
        cab.process(in, out, 1);
    }
};
}

int main(int argc, char** argv)
{
    const bool chain = argc > 1 && std::string(argv[1]) == "--chain";
    jp::expected::Request request;
    if (!jp::expected::parseRequest(argc, argv, chain ? 2 : 1, request))
    {
        return jp::expected::usage("jaystwincab_expected", "[--chain] ");
    }
    if (chain)
    {
        Chain graph;
        graph.setSampleRate(request.sampleRate);
        for (const auto& setting : request.settings)
        {
            if (!graph.apply(setting))
            {
                return jp::expected::usage("jaystwincab_expected", "[--chain] ");
            }
        }
        graph.reset();
        jp::expected::measure<2>(request, [&graph](const float x, float* y) { graph.process(x, y); });
        return 0;
    }
    jp::JaysTwinCabPedal pedal;
    pedal.setSampleRate(request.sampleRate);
    for (const auto& setting : request.settings)
    {
        if (!setting.instance.empty() || !applyCab(pedal, setting.symbol, setting.value))
        {
            return jp::expected::usage("jaystwincab_expected", "[--chain] ");
        }
    }
    pedal.reset();
    jp::expected::measure<2>(request,
                             [&pedal](const float x, float* y)
                             {
                                 const float* in[2]{&x, &x};
                                 float* out[2]{&y[0], &y[1]};
                                 pedal.process(in, out, 1);
                             });
    return 0;
}
