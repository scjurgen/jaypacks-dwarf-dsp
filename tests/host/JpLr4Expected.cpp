// Expected values for the jplr4 device test (tools/device_tests/test_jplr4.py), measured on the pedal itself with the
// device test's signals and the meter's analysis (TwinSplitExpected.h: command line and JSON; two outputs, low and
// high).

#include <string>

#include "TwinSplitExpected.h"
#include "plugins/jplr4/JpLr4Pedal.h"

namespace
{
bool apply(jp::JpLr4Pedal& pedal, const std::string& s, const float v)
{
    if (s == "cutoff")
    {
        pedal.setCutoff(v);
    }
    else if (s == "slope")
    {
        pedal.setSlope(v);
    }
    else if (s == "lowLevel")
    {
        pedal.setLowLevel(v);
    }
    else if (s == "highLevel")
    {
        pedal.setHighLevel(v);
    }
    else if (s == "lowDelay")
    {
        pedal.setLowDelay(v);
    }
    else if (s == "highDelay")
    {
        pedal.setHighDelay(v);
    }
    else if (s == "invertHigh")
    {
        pedal.setInvertHigh(v);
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
        return jp::expected::usage("jplr4_expected", "");
    }
    jp::JpLr4Pedal pedal;
    pedal.setSampleRate(request.sampleRate);
    for (const auto& setting : request.settings)
    {
        if (!setting.instance.empty() || !apply(pedal, setting.symbol, setting.value))
        {
            return jp::expected::usage("jplr4_expected", "");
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
