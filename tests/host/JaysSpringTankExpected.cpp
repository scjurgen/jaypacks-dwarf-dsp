// Expected values for the jaysspringtank device test (tools/device_tests/test_jaysspringtank.py),
// measured on jp::JaysSpringTankPedal itself with the device test's signals and the meter's
// analysis (TwinSplitExpected.h: command line and JSON), for both outputs (Out, Wet). Settings
// are the plugin's symbols.

#include <string>

#include "TwinSplitExpected.h"
#include "plugins/jaysspringtank/JaysSpringTankPedal.h"

namespace
{
bool apply(jp::JaysSpringTankPedal& pedal, const jp::expected::Setting& setting)
{
    const std::string& s = setting.symbol;
    const float v = setting.value;
    if (!setting.instance.empty())
    {
        return false;
    }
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
    else if (s == "wetLevel")
    {
        pedal.setWetLevel(v);
    }
    else
    {
        return false;
    }
    return true;
}
}

int main(int argc, char** argv)
{
    jp::expected::Request request;
    if (!jp::expected::parseRequest(argc, argv, 1, request))
    {
        return jp::expected::usage("jaysspringtank_expected", "");
    }
    jp::JaysSpringTankPedal pedal;
    pedal.setSampleRate(request.sampleRate);
    for (const auto& setting : request.settings)
    {
        if (!apply(pedal, setting))
        {
            return jp::expected::usage("jaysspringtank_expected", "");
        }
    }
    pedal.reset();
    jp::expected::measure<2>(request,
                             [&pedal](const float x, float* y)
                             {
                                 const float* in[1]{&x};
                                 float* out[2]{&y[0], &y[1]};
                                 pedal.process(in, out, 1);
                             });
    return 0;
}
