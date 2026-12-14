// libFuzzer entry point for the board reply fuzz target (tests/cpp/FuzzTarget.h).
// Build: cmake -DBUILD_FUZZERS=ON with clang (see tests/README.md).  Run, for example:
//   ./fuzz_mcr_replies -max_total_time=300 -max_len=600 corpus/
#include "FuzzTarget.h"

extern "C" int LLVMFuzzerInitialize(int*, char***) {
    // create the library logger first (no log files) and turn logging off for speed
    {
        TheiaMCR::MCRControl first(std::make_unique<fuzzing::FuzzSerial>(
            std::make_shared<fuzzing::FuzzStream>(nullptr, 0)), "FUZZ", false);
    }
    TheiaMCR::MCRControl::setLogLevel(0);
    return 0;
}

extern "C" int LLVMFuzzerTestOneInput(const uint8_t* data, size_t size) {
    fuzzing::runFuzzInput(data, size);
    TheiaMCR::MCRControl::setLogLevel(0);   // each MCRControl sets the level again
    return 0;
}
