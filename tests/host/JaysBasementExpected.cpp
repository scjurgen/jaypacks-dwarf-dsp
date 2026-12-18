// Expected values for the jaysbasement device test, see VoiceShifterExpected.h.

#include "plugins/jaysbasement/JaysBasementPedal.h"
#include "tests/host/VoiceShifterExpected.h"

int main(int argc, char** argv)
{
    return jp::expected::run<jp::JaysBasementPedal, 1>(argc, argv, "jaysbasement_expected");
}
