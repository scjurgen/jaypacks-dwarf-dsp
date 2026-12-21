// Expected values for the jayscopycat device test (tools/device_tests/test_jayscopycat.py), measured on the pedal
// itself with the device test's signals and the meter's analysis (TwinSplitExpected.h: command line and JSON; two
// outputs, left and right). The Return is silent, as on the device with nothing patched.

#include <string>

#include "TwinSplitExpected.h"
#include "plugins/jayscopycat/JaysCopycatPedal.h"

namespace
{
bool apply(jp::JaysCopycatPedal& pedal, const std::string& s, const float v)
{
    if (s == "time")
    {
        pedal.setTime(v);
    }
    else if (s == "feedback")
    {
        pedal.setFeedback(v);
    }
    else if (s == "feed")
    {
        pedal.setFeed(v);
    }
    else if (s == "diffusion")
    {
        pedal.setDiffusion(v);
    }
    else if (s == "age")
    {
        pedal.setAge(v);
    }
    else if (s == "mix")
    {
        pedal.setMix(v);
    }
    else if (s == "hold")
    {
        pedal.setHold(v);
    }
    else if (s == "repeats")
    {
        pedal.setRepeats(v);
    }
    else if (s == "loopFx")
    {
        pedal.setLoopFx(v);
    }
    else if (s == "sync")
    {
        pedal.setSync(v);
    }
    else if (s == "note")
    {
        pedal.setNote(v);
    }
    else if (s == "tempo")
    {
        pedal.setTempo(v);
    }
    else if (s == "beatsPerBar")
    {
        pedal.setBeatsPerBar(v);
    }
    else if (s == "bars")
    {
        pedal.setBars(v);
    }
    else if (s == "width")
    {
        pedal.setWidth(v);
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
        return jp::expected::usage("jayscopycat_expected", "");
    }
    jp::JaysCopycatPedal pedal;
    pedal.setSampleRate(request.sampleRate);
    for (const auto& setting : request.settings)
    {
        if (!setting.instance.empty() || !apply(pedal, setting.symbol, setting.value))
        {
            return jp::expected::usage("jayscopycat_expected", "");
        }
    }
    pedal.reset();
    jp::expected::measure<2>(request,
                             [&pedal](const float x, float* y)
                             {
                                 const float silence = 0.0f;
                                 const float* in[2]{&x, &silence};
                                 float send = 0.0f;
                                 float* out[3]{&y[0], &y[1], &send};
                                 pedal.process(in, out, 1);
                             });
    return 0;
}
