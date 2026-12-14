// Board reply fuzz target run with fixed random inputs (CRA SW-03).
// The same target is run by libFuzzer with coverage guidance in the Linux sanitizer build
// (tests/fuzz/fuzz_mcr_replies.cpp, see tests/README.md).  Here it runs in every unit test build, so the
// MSVC Debug (checked iterators) and AddressSanitizer builds also check it.
#include "TestHarness.h"
#include "FuzzTarget.h"

#include <random>

TEST("fuzz_target", random_inputs) {
    std::mt19937 rng(0x7E1A);
    for (int i = 0; i < 3000; ++i) {
        std::vector<uint8_t> input(rng() % 600);
        // mostly short, plausible replies so the runs get past the board identification
        for (size_t k = 0; k < input.size(); ++k) input[k] = static_cast<uint8_t>(rng());
        if (input.size() > 8 && rng() % 2) {
            const uint8_t fw[] = {7, 0x76, 0x05, 0x01, 0x02, 0x03, 0x04, 0x0D};
            std::copy(std::begin(fw), std::end(fw), input.begin());
        }
        fuzzing::runFuzzInput(input.data(), input.size());
    }
    Fixture::quietLog();
    CHECK(true);    // reaching here without a crash / sanitizer or checked-iterator report is the test
}

TEST("fuzz_target", corpus_seeds) {
    // hand-made inputs: valid session, truncated replies, 0x0D-only replies, maximum lengths
    std::vector<std::vector<uint8_t>> seeds = {
        {},
        {0},
        {7, 0x76, 0x05, 0x01, 0x02, 0x03, 0x04, 0x0D, 7, 0x76, 0x05, 0x01, 0x02, 0x03, 0x04, 0x0D, 1, 0, 8, 0x79, 1, 2, 3, 4, 5, 6, 0x0D},
        {7, 0x76, 0x05, 0x0D, 0x0D, 0x0D, 0x0D, 0x0D, 7, 0x76, 0x05, 0, 0, 0, 0, 0x0D, 2, 0, 31},
        {31, 0x76, 0x05, 0x0D},
    };
    std::vector<uint8_t> all0D(500, 0x0D), allFF(500, 0xFF);
    seeds.push_back(all0D);
    seeds.push_back(allFF);
    for (auto& s : seeds) fuzzing::runFuzzInput(s.data(), s.size());
    Fixture::quietLog();
    CHECK(true);
}
