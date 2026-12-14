// Robustness / resource exhaustion (CRA SW-10; Python tests/test_robustness.py)
//   - rapid repeated calls work and do not grow memory
//   - a board that does not reply: the call ends within a bounded time with an error
//   - USB cable unplugged between or during commands: handled error, no hang; works again after reconnect
//   - the library is not thread-safe per instance (README "Thread safety"); separate instances on separate
//     threads are supported and tested here
#include "TestHarness.h"

#include <atomic>
#include <thread>

#ifdef _WIN32
#include <windows.h>
#include <psapi.h>
#else
#include <fstream>
#include <unistd.h>
#endif

using namespace TheiaMCR;

namespace {
    bool sanitizerBuild() {
#if defined(__SANITIZE_ADDRESS__)
        return true;
#elif defined(__has_feature)
#if __has_feature(address_sanitizer)
        return true;
#endif
#endif
        return false;
    }

    // memory in use by the process (bytes)
    size_t processMemory() {
#ifdef _WIN32
        PROCESS_MEMORY_COUNTERS_EX pmc{};
        if (K32GetProcessMemoryInfo(GetCurrentProcess(), reinterpret_cast<PROCESS_MEMORY_COUNTERS*>(&pmc), sizeof(pmc)))
            return pmc.PrivateUsage;
        return 0;
#else
        std::ifstream f("/proc/self/statm");
        size_t size = 0, resident = 0;
        f >> size >> resident;
        return resident * static_cast<size_t>(sysconf(_SC_PAGESIZE));
#endif
    }

    // memory growth (bytes) of `iterations` calls of fn, after a warm-up
    template <typename Fn> long long memoryGrowth(Fn fn, int warmup, int iterations) {
        for (int i = 0; i < warmup; ++i) fn(i);
        size_t before = processMemory();
        for (int i = 0; i < iterations; ++i) fn(i);
        size_t after = processMemory();
        return static_cast<long long>(after) - static_cast<long long>(before);
    }

    void failMoves(MockBoardState& board) {
        board.replyOverride = [](const std::vector<uint8_t>& c) -> std::optional<std::vector<uint8_t>> {
            if (isMotionCommand(c)) return std::vector<uint8_t>{0x74, 0x01, 0x0D};
            return std::nullopt;
        };
    }
}

// ================================================================ repeated calls
TEST("robustness", rapid_repeated_moves) {
    Fixture f;
    f.initMotors();
    for (int i = 0; i < 500; ++i) {
        CHECK(f.mcr->focus.moveRel(i % 2 ? 100 : -100, 0, false));
        CHECK(f.mcr->zoom.moveAbs(1000 + i));
    }
    CHECK_EQ(f.mcr->focus.currentStep, 0);
    CHECK_EQ(f.mcr->zoom.currentStep, 1499);
    CHECK_EQ(f.board->motionCommands().size(), size_t(1000));
}

TEST("robustness", rapid_repeated_board_queries) {
    Fixture f;
    for (int i = 0; i < 500; ++i) {
        CHECK_EQ(f.mcr->readFWRevision(), std::string("5.1.2.3.4"));
        CHECK_EQ(f.mcr->readBoardSN(), std::string("055-008095"));
    }
}

TEST("robustness", no_memory_growth_on_repeated_moves) {
    if (sanitizerBuild()) SKIP("memory use is not measurable under AddressSanitizer; checked in the other builds");
    Fixture f;
    f.initMotors();
    auto growth = memoryGrowth([&](int i) {
        f.mcr->focus.moveRel(i % 2 ? 50 : -50, 0, false);
        f.mcr->readBoardSN();
        f.board->written.clear();       // the mock's own command record is not library memory
    }, 200, 3000);
    if (growth >= 512 * 1024) std::cerr << "    memory growth " << growth << " bytes\n";
    CHECK(growth < 512 * 1024);
}

TEST("robustness", no_memory_growth_on_repeated_errors) {
    if (sanitizerBuild()) SKIP("memory use is not measurable under AddressSanitizer; checked in the other builds");
    Fixture f;
    f.initMotors();
    failMoves(*f.board);
    auto growth = memoryGrowth([&](int i) {
        f.mcr->focus.moveRel(i % 2 ? 50 : -50, 0, false);     // error, board check
        f.mcr->focus.moveAbs(-1);                             // rejected
        f.board->written.clear();
    }, 100, 1000);
    if (growth >= 512 * 1024) std::cerr << "    memory growth " << growth << " bytes\n";
    CHECK(growth < 512 * 1024);
}

TEST("robustness", repeated_create_and_close) {
    if (sanitizerBuild()) SKIP("memory use is not measurable under AddressSanitizer; checked in the other builds");
    auto board = std::make_shared<MockBoardState>();
    auto growth = memoryGrowth([&](int) {
        MCRControl mcr(std::make_unique<MockMCRBoard>(board), "MOCK", false);
        mcr.focusInit(8390, 7959, false);
        mcr.close();
        board->written.clear();
    }, 50, 1000);
    Fixture::quietLog();
    CHECK(!board->isOpen);
    if (growth >= 512 * 1024) std::cerr << "    memory growth " << growth << " bytes\n";
    CHECK(growth < 512 * 1024);
}

// ================================================================ board not responding
TEST("robustness", no_reply_times_out_with_error) {
    Fixture f;
    f.initMotors();
    f.board->replyOverride = [](const std::vector<uint8_t>&) -> std::optional<std::vector<uint8_t>> {
        return std::vector<uint8_t>{};
    };
    Stopwatch sw;
    CHECK(!f.mcr->zoom.moveRel(-20, 0, false));
    double t = sw.seconds();
    CHECK(t < 8.0);         // move (2 s) + board check with one reopen (2 x 2 s): bounded, no hang
    CHECK_EQ(f.mcr->zoom.currentStep, 0);
}

TEST("robustness", error_reply_returns_error) {
    Fixture f;
    f.initMotors();
    failMoves(*f.board);
    Stopwatch sw;
    CHECK(!f.mcr->focus.moveAbs(3000));
    CHECK(sw.seconds() < 1.0);
}

// ================================================================ disconnect
TEST("robustness", unplug_between_commands) {
    Fixture f;
    f.initMotors();
    f.board->unplugged = true;
    Stopwatch sw;
    CHECK(!f.mcr->focus.moveRel(-100, 0, false));
    CHECK(!f.mcr->zoom.moveAbs(2000));
    CHECK_EQ(f.mcr->readBoardSN(), std::string(""));
    CHECK(!f.mcr->checkBoardCommunication());
    CHECK(sw.seconds() < 1.0);                              // port errors end the calls at once
    CHECK_EQ(f.mcr->focus.currentStep, 0);
    CHECK_EQ(f.mcr->zoom.currentStep, 0);
}

TEST("robustness", unplug_during_command) {
    Fixture f;
    f.initMotors();
    // the cable is pulled after the move command is written, before the board replies
    f.board->unplugOnCommand = [](const std::vector<uint8_t>& c) { return isMotionCommand(c); };
    Stopwatch sw;
    CHECK(!f.mcr->focus.moveAbs(5000));
    CHECK(sw.seconds() < 1.0);                              // not polled until the move deadline (~ 12 s)
    CHECK_EQ(f.mcr->focus.currentStep, 0);
}

TEST("robustness", reconnect_recovers) {
    Fixture f;
    f.initMotors();
    f.board->unplugged = true;
    CHECK(!f.mcr->focus.moveRel(-100, 0, false));
    f.board->unplugged = false;                             // cable plugged in again
    CHECK(f.mcr->checkBoardCommunication());                // reopens the port
    CHECK(f.mcr->focus.moveRel(-100, 0, false));
    CHECK_EQ(f.mcr->readBoardSN(), std::string("055-008095"));
}

TEST("robustness", home_after_reconnect) {
    Fixture f;
    f.initMotors();
    CHECK(f.mcr->focus.moveAbs(3000));
    f.board->unplugOnCommand = [](const std::vector<uint8_t>& c) { return isMotionCommand(c); };
    CHECK(!f.mcr->focus.moveAbs(6000));                     // lost during the move: position unknown
    f.board->unplugOnCommand = nullptr;
    f.board->unplugged = false;
    CHECK(f.mcr->checkBoardCommunication());
    CHECK(f.mcr->focus.home());                             // the documented way to get a known position
    CHECK_EQ(f.mcr->focus.currentStep, 7959);
}

// ================================================================ threads (separate instances)
TEST("robustness", separate_instances_on_separate_threads) {
    constexpr int THREADS = 4;
    std::atomic<int> failures{0};
    std::vector<std::thread> threads;
    for (int t = 0; t < THREADS; ++t) {
        threads.emplace_back([&failures]() {
            auto board = std::make_shared<MockBoardState>();
            MCRControl mcr(std::make_unique<MockMCRBoard>(board), "MOCK", false);
            if (!mcr.isInitialized() || !mcr.focusInit(8390, 7959, false)) { ++failures; return; }
            for (int i = 0; i < 200; ++i) {
                if (!mcr.focus.moveRel(i % 2 ? 100 : -100, 0, false)) ++failures;
                if (mcr.readBoardSN() != "055-008095") ++failures;
                mcr.focus.moveAbs(-1);                      // rejected (logged) from several threads
            }
            if (mcr.focus.currentStep != 0) ++failures;
        });
    }
    for (auto& th : threads) th.join();
    Fixture::quietLog();
    CHECK_EQ(failures.load(), 0);
}
