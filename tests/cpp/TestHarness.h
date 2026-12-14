// Minimal test harness for the TheiaMCR_C unit tests (no external test framework needed).
//
//   TEST(category, name) { ... }      register a test in a category (the category is used in the CRA test report)
//   CHECK(cond) / CHECK_EQ(a, b)      record a failure and continue the test
//   SKIP("reason")                    end the test as skipped (e.g. not supported in this build)
//
// Categories match the Python TheiaMCR test files and the CRA-RA-002 security requirements (see test_main.cpp).
#ifndef THEIAMCR_TEST_HARNESS_H
#define THEIAMCR_TEST_HARNESS_H

#include "TheiaMCR.h"
#include "MockMCRBoard.h"

#include <spdlog/spdlog.h>
#include <spdlog/sinks/base_sink.h>

#include <chrono>
#include <functional>
#include <iostream>
#include <memory>
#include <mutex>
#include <sstream>
#include <string>
#include <vector>

namespace testing {
    struct TestCase {
        const char* category;
        const char* name;
        std::function<void()> fn;
    };
    inline std::vector<TestCase>& registry() { static std::vector<TestCase> r; return r; }

    struct State {
        int failures = 0;              // failed CHECKs in the current test
        bool verbose = false;
        std::ostringstream messages;   // failure messages of the current test (for the JUnit file)
        std::string skipReason;
        std::string argv0;             // path of the test program (used by tests that start a child process)
        int captureLevel = -1;         // log level while a LogCapture is active (-1 = none)
    };
    inline State& state() { static State s; return s; }

    struct Register {
        Register(const char* category, const char* name, std::function<void()> fn) {
            registry().push_back({category, name, std::move(fn)});
        }
    };
    struct SkipTest { std::string reason; };

    inline void fail(const std::string& msg) {
        ++state().failures;
        state().messages << msg << "\n";
        std::cerr << "    FAILED: " << msg << "\n";
    }

    // byte vector as hex text for failure messages
    inline std::string hex(const std::vector<uint8_t>& v) {
        std::string s;
        char buf[4];
        for (auto b : v) { snprintf(buf, sizeof(buf), "%02X ", b); s += buf; }
        return s;
    }
}

template <typename T> std::ostream& operator<<(std::ostream& os, const std::vector<T>& v) {
    os << "{";
    for (size_t i = 0; i < v.size(); ++i) os << (i ? "," : "") << +v[i];
    return os << "}";
}

#define TEST_CONCAT2(a, b) a##b
#define TEST_CONCAT(a, b) TEST_CONCAT2(a, b)
#define TEST(category, name) \
    static void name(); \
    static ::testing::Register TEST_CONCAT(reg_, name)(category, #name, name); \
    static void name()

#define CHECK(cond) do { if (!(cond)) { std::ostringstream _m; \
    _m << #cond << "  (" << __FILE__ << ":" << __LINE__ << ")"; ::testing::fail(_m.str()); } } while (0)
#define CHECK_EQ(a, b) do { auto _a = (a); auto _b = (b); if (!(_a == _b)) { std::ostringstream _m; \
    _m << #a << " == " << #b << "  (" << _a << " != " << _b << ")  (" << __FILE__ << ":" << __LINE__ << ")"; \
    ::testing::fail(_m.str()); } } while (0)
#define SKIP(reason) throw ::testing::SkipTest{reason}

// ---------------------------------------------------------------- access to private library functions
namespace TheiaMCR {
    struct MCRControlTestAccess {
        static bool sendCmd(MCRControl& mcr, const std::vector<uint8_t>& cmd, std::vector<uint8_t>& resp,
                            int waitTimeMs = 10, size_t expectedLen = 0) {
            return mcr.sendCmd(cmd, resp, waitTimeMs, expectedLen);
        }
    };
}

// ---------------------------------------------------------------- log capture
// spdlog sink added to the library's "TheiaMCR" logger (the way a calling program collects messages)
struct LogRecord { spdlog::level::level_enum level; std::string text; };

class CaptureSink : public spdlog::sinks::base_sink<std::mutex> {
public:
    std::vector<LogRecord> records;
    bool contains(const std::string& part, spdlog::level::level_enum level = spdlog::level::trace) {
        std::lock_guard<std::mutex> lock(mutex_);
        for (auto& r : records) if (r.level == level || level == spdlog::level::trace)
            if (r.text.find(part) != std::string::npos) return true;
        return false;
    }
    bool containsAtLeast(const std::string& part, spdlog::level::level_enum minLevel) {
        std::lock_guard<std::mutex> lock(mutex_);
        for (auto& r : records)
            if (r.level >= minLevel && r.text.find(part) != std::string::npos) return true;
        return false;
    }
    void clear() { std::lock_guard<std::mutex> lock(mutex_); records.clear(); }
protected:
    void sink_it_(const spdlog::details::log_msg& msg) override {
        records.push_back({msg.level, std::string(msg.payload.data(), msg.payload.size())});
    }
    void flush_() override {}
};

// Set the library log level for the tests: off (or trace with -v), or the LogCapture level while a capture
// is active.  While capturing, the console sink is kept quiet (unless -v).
inline void applyTestLogLevel() {
    auto& st = ::testing::state();
    int level = st.captureLevel >= 0 ? st.captureLevel : (st.verbose ? 5 : 0);
    TheiaMCR::MCRControl::setLogLevel(level);
    auto logger = spdlog::get("TheiaMCR");
    if (logger && st.captureLevel >= 0 && !st.verbose)
        for (auto& s : logger->sinks())
            if (!std::dynamic_pointer_cast<CaptureSink>(s)) s->set_level(spdlog::level::off);
}

// Adds a capture sink to the library logger for the life of the object.  levelNumber uses the
// MCRControl::setLogLevel numbers (1 = error, 3 = info, 4 = debug, 5 = trace).
struct LogCapture {
    std::shared_ptr<CaptureSink> sink = std::make_shared<CaptureSink>();
    std::shared_ptr<spdlog::logger> logger;
    explicit LogCapture(int levelNumber = 3) {
        logger = spdlog::get("TheiaMCR");
        if (logger) logger->sinks().push_back(sink);
        ::testing::state().captureLevel = levelNumber;
        applyTestLogLevel();
    }
    ~LogCapture() {
        if (logger) {
            auto& s = logger->sinks();
            s.erase(std::remove(s.begin(), s.end(), std::static_pointer_cast<spdlog::sinks::sink>(sink)), s.end());
        }
        ::testing::state().captureLevel = -1;
        applyTestLogLevel();
    }
};

// ---------------------------------------------------------------- fixture
struct Fixture {
    std::shared_ptr<MockBoardState> board = std::make_shared<MockBoardState>();
    std::unique_ptr<TheiaMCR::MCRControl> mcr;

    explicit Fixture(bool create = true) { if (create) connect(); }
    void connect(const std::string& portName = "MOCK") {
        mcr = std::make_unique<TheiaMCR::MCRControl>(std::make_unique<MockMCRBoard>(board), portName, false);
        quietLog();
    }
    static void quietLog() { applyTestLogLevel(); }
    // initialize all motors without moving them, then clear the command record
    void initMotors() {
        CHECK(mcr->focusInit(8390, 7959, false));
        CHECK(mcr->zoomInit(3227, 3119, false));
        CHECK(mcr->irisInit(75, false));
        CHECK(mcr->IRCInit());
        board->clear();
    }
};

// elapsed time helper
struct Stopwatch {
    std::chrono::steady_clock::time_point start = std::chrono::steady_clock::now();
    double seconds() const {
        return std::chrono::duration<double>(std::chrono::steady_clock::now() - start).count();
    }
};

#endif // THEIAMCR_TEST_HARNESS_H
