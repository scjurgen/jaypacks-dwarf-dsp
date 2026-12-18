// Expected values for the jaystetrachoir device test, see VoiceShifterExpected.h.

#include "plugins/jaystetrachoir/JaysTetrachoirPedal.h"
#include "tests/host/VoiceShifterExpected.h"

namespace
{
bool apply(jp::JaysTetrachoirPedal& pedal, const jp::expected::Setting& setting)
{
    size_t v = 0;
    if (setting.symbol == "key")
    {
        pedal.setKey(setting.value);
    }
    else if (setting.symbol == "scale")
    {
        pedal.setScale(setting.value);
    }
    else if (setting.symbol == "just")
    {
        pedal.setJust(setting.value);
    }
    else if (jp::expected::voiceSymbol(setting.symbol, "interval", 4, v))
    {
        constexpr std::array setters{&jp::JaysTetrachoirPedal::setInterval1, &jp::JaysTetrachoirPedal::setInterval2,
                                     &jp::JaysTetrachoirPedal::setInterval3, &jp::JaysTetrachoirPedal::setInterval4};
        (pedal.*setters[v])(setting.value);
    }
    else
    {
        return jp::expected::apply<jp::JaysTetrachoirPedal, 4>(pedal, setting);
    }
    return true;
}
}

int main(int argc, char** argv)
{
    return jp::expected::run<jp::JaysTetrachoirPedal, 4>(argc, argv, "jaystetrachoir_expected", &apply);
}
