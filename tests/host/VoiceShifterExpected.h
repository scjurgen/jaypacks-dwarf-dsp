#pragma once

// Expected values for the device tests of the voice pitch shifters (tools/device_tests/test_jaysbasement.py,
// test_khansvoice.py), measured on the pedal itself; command line in TwinSplitExpected.h, one level per output.

#include "tests/host/TwinSplitExpected.h"

namespace jp::expected
{
// "pitch2" with name "pitch" gives voice 1; false for another name or a voice the pedal does not have
inline bool voiceSymbol(const std::string& symbol, const char* name, const size_t voices, size_t& voice)
{
    const size_t length = std::strlen(name);
    if (symbol.size() != length + 1 || symbol.compare(0, length, name) != 0)
    {
        return false;
    }
    voice = static_cast<size_t>(symbol.back() - '1');
    return voice < voices;
}

template <typename Pedal, size_t Voices>
bool apply(Pedal& pedal, const Setting& setting)
{
    size_t v = 0;
    const auto is = [&](const char* name) { return voiceSymbol(setting.symbol, name, Voices, v); };
    if (setting.symbol == "dry")
    {
        pedal.setDry(setting.value);
    }
    else if (setting.symbol == "economy")
    {
        pedal.setEconomy(setting.value);
    }
    else if (is("pitch"))
    {
        pedal.setPitch(v, setting.value);
    }
    else if (is("on"))
    {
        pedal.setVoice(v, setting.value);
    }
    else if (is("delay"))
    {
        pedal.setDelay(v, setting.value);
    }
    else if (is("wet"))
    {
        pedal.setWet(v, setting.value);
    }
    else if (is("pan"))
    {
        pedal.setPan(v, setting.value);
    }
    else
    {
        return false;
    }
    return true;
}

/// set(pedal, setting) applies one setting; false for one the pedal does not have.
template <typename Pedal, size_t Voices, typename Apply = bool (*)(Pedal&, const Setting&)>
int run(const int argc, char** argv, const char* name, const Apply set = &apply<Pedal, Voices>)
{
    Request request;
    if (!parseRequest(argc, argv, 1, request))
    {
        return usage(name, "");
    }
    Pedal pedal;
    pedal.setSampleRate(request.sampleRate);
    for (const Setting& setting : request.settings)
    {
        if (!set(pedal, setting))
        {
            return usage(name, "");
        }
    }
    pedal.reset();
    measure<2>(request,
               [&pedal](const float x, float* y)
               {
                   const float* in[1] = {&x};
                   float wetOut = 0.f; // the third output of Jays Basement, not measured
                   float* out[3] = {&y[0], &y[1], &wetOut};
                   pedal.process(in, out, 1);
               });
    return 0;
}
}
