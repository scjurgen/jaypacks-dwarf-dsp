// Expected values for the jayschorus device test (tools/device_tests/test_jayschorus.py), measured on the pedal itself
// with the device test's signals and the meter's analysis (TwinSplitExpected.h: command line and JSON; two outputs,
// left and right).
//
//   jayschorus_expected level ...               the same signal on both inputs
//   jayschorus_expected --left-only level ...   the signal on the left input, the right one silent

#include <string>

#include "TwinSplitExpected.h"
#include "plugins/jayschorus/JaysChorusPedal.h"

namespace
{
bool apply(jp::JaysChorusPedal& pedal, const std::string& s, const float v)
{
    if (s == "speed")
    {
        pedal.setSpeed(v);
    }
    else if (s == "depth")
    {
        pedal.setDepth(v);
    }
    else if (s == "input")
    {
        pedal.setInput(v);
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
    const bool leftOnly = argc > 1 && std::string(argv[1]) == "--left-only";
    jp::expected::Request request;
    if (!jp::expected::parseRequest(argc, argv, leftOnly ? 2 : 1, request))
    {
        return jp::expected::usage("jayschorus_expected", "[--left-only] ");
    }
    jp::JaysChorusPedal pedal;
    pedal.setSampleRate(request.sampleRate);
    for (const auto& setting : request.settings)
    {
        if (!setting.instance.empty() || !apply(pedal, setting.symbol, setting.value))
        {
            return jp::expected::usage("jayschorus_expected", "[--left-only] ");
        }
    }
    pedal.reset();
    jp::expected::measure<2>(request,
                             [&pedal, leftOnly](const float x, float* y)
                             {
                                 const float silent = 0.0f;
                                 const float* in[2]{&x, leftOnly ? &silent : &x};
                                 float* out[2]{&y[0], &y[1]};
                                 pedal.process(in, out, 1);
                             });
    return 0;
}
