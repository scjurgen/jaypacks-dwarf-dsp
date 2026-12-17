// Expected values for the jaystwinpreamp device test (tools/device_tests/test_jaystwinpreamp.py),
// measured on jp::JaysTwinPreampPedal itself with the device test's signals and the meter's
// analysis (TwinSplitExpected.h: command line and JSON). Settings are the plugin's symbols.

#include <string>

#include "TwinSplitExpected.h"
#include "plugins/jaystwinpreamp/JaysTwinPreampPedal.h"

namespace
{
bool apply(jp::JaysTwinPreampPedal& pedal, const jp::expected::Setting& setting)
{
    const std::string& s = setting.symbol;
    const float v = setting.value;
    if (!setting.instance.empty())
    {
        return false;
    }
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
}

int main(int argc, char** argv)
{
    jp::expected::Request request;
    if (!jp::expected::parseRequest(argc, argv, 1, request))
    {
        return jp::expected::usage("jaystwinpreamp_expected", "");
    }
    jp::JaysTwinPreampPedal pedal;
    pedal.setSampleRate(request.sampleRate);
    for (const auto& setting : request.settings)
    {
        if (!apply(pedal, setting))
        {
            return jp::expected::usage("jaystwinpreamp_expected", "");
        }
    }
    pedal.reset();
    jp::expected::measure<1>(request, [&pedal](const float x, float* y) { pedal.process(&x, y, 1); });
    return 0;
}
