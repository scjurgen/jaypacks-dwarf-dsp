// Expected values for the khansvoice device test, see VoiceShifterExpected.h.

#include "plugins/khansvoice/KhansVoicePedal.h"
#include "tests/host/VoiceShifterExpected.h"

int main(int argc, char** argv)
{
    return jp::expected::run<jp::KhansVoicePedal, 4>(argc, argv, "khansvoice_expected");
}
