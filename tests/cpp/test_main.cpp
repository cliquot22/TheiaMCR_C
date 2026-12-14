// TheiaMCR_C unit test runner.
//
//   TheiaMCR_tests [filter] [-v] [--list] [--junit FILE]
//     filter        run only tests whose category or name contains this text
//     -v            show the library log output (trace level)
//     --list        list the tests (category and name) without running them
//     --junit FILE  write the results as a JUnit XML file (used by tests/run_all_tests.py for the CRA test report)
//
// No MCR board is needed: the tests replace the serial port with a byte-level mock board (MockMCRBoard.h).
#include "TestHarness.h"
#include "LogChild.h"

#include <cstring>
#include <fstream>
#include <map>

namespace {
    struct Result {
        const testing::TestCase* test;
        enum Status { Passed, Failed, Skipped } status;
        double seconds;
        std::string message;
    };

    std::string xmlEscape(const std::string& s) {
        std::string out;
        for (char c : s) {
            switch (c) {
                case '&': out += "&amp;"; break;
                case '<': out += "&lt;"; break;
                case '>': out += "&gt;"; break;
                case '"': out += "&quot;"; break;
                default:
                    if (static_cast<unsigned char>(c) < 0x20 && c != '\n' && c != '\t') out += '?';
                    else out += c;
            }
        }
        return out;
    }

    std::string buildInfo() {
        std::ostringstream s;
#if defined(_MSC_VER) && !defined(__clang__)
        s << "MSVC " << _MSC_VER;
#elif defined(__clang__)
        s << "Clang " << __clang_major__ << "." << __clang_minor__;
#elif defined(__GNUC__)
        s << "GCC " << __GNUC__ << "." << __GNUC_MINOR__;
#endif
#ifdef NDEBUG
        s << ", Release";
#else
        s << ", Debug";
#endif
#if defined(__SANITIZE_ADDRESS__)
        s << ", AddressSanitizer";
#elif defined(__has_feature)
#if __has_feature(address_sanitizer)
        s << ", AddressSanitizer";
#endif
#endif
#if defined(__has_feature)
#if __has_feature(undefined_behavior_sanitizer)
        s << ", UBSan";
#endif
#endif
        return s.str();
    }

    void writeJUnit(const std::string& path, const std::vector<Result>& results, double totalSeconds) {
        std::map<std::string, std::vector<const Result*>> byCategory;
        for (auto& r : results) byCategory[r.test->category].push_back(&r);
        int failures = 0, skipped = 0;
        for (auto& r : results) {
            if (r.status == Result::Failed) ++failures;
            if (r.status == Result::Skipped) ++skipped;
        }
        std::ofstream f(path, std::ios::binary);
        f << "<?xml version=\"1.0\" encoding=\"UTF-8\"?>\n";
        f << "<testsuites name=\"TheiaMCR_C\" tests=\"" << results.size() << "\" failures=\"" << failures
          << "\" skipped=\"" << skipped << "\" time=\"" << totalSeconds << "\">\n";
        f << "  <properties>\n"
          << "    <property name=\"version\" value=\"" << xmlEscape(TheiaMCR::MCR_REVISION) << "\"/>\n"
          << "    <property name=\"build\" value=\"" << xmlEscape(buildInfo()) << "\"/>\n"
#ifdef _WIN32
          << "    <property name=\"platform\" value=\"Windows\"/>\n"
#elif defined(__APPLE__)
          << "    <property name=\"platform\" value=\"macOS\"/>\n"
#else
          << "    <property name=\"platform\" value=\"Linux\"/>\n"
#endif
          << "  </properties>\n";
        for (auto& [category, list] : byCategory) {
            int cf = 0, cs = 0;
            double ct = 0;
            for (auto* r : list) {
                if (r->status == Result::Failed) ++cf;
                if (r->status == Result::Skipped) ++cs;
                ct += r->seconds;
            }
            f << "  <testsuite name=\"" << xmlEscape(category) << "\" tests=\"" << list.size() << "\" failures=\""
              << cf << "\" skipped=\"" << cs << "\" time=\"" << ct << "\">\n";
            for (auto* r : list) {
                f << "    <testcase classname=\"" << xmlEscape(category) << "\" name=\"" << xmlEscape(r->test->name)
                  << "\" time=\"" << r->seconds << "\"";
                if (r->status == Result::Passed) { f << "/>\n"; continue; }
                f << ">\n";
                if (r->status == Result::Failed)
                    f << "      <failure message=\"failed\">" << xmlEscape(r->message) << "</failure>\n";
                else
                    f << "      <skipped message=\"" << xmlEscape(r->message) << "\"/>\n";
                f << "    </testcase>\n";
            }
            f << "  </testsuite>\n";
        }
        f << "</testsuites>\n";
    }
}

int main(int argc, char** argv) {
    // child process used by the logging tests (log file set-up in a fresh process)
    if (argc >= 4 && std::strcmp(argv[1], LOG_CHILD_ARG) == 0)
        return runLogChild(argv[2], argv[3]);

    auto& st = testing::state();
    st.argv0 = argv[0];
    std::string filter, junitPath;
    bool list = false;
    for (int i = 1; i < argc; ++i) {
        std::string a = argv[i];
        if (a == "-v") st.verbose = true;
        else if (a == "--list") list = true;
        else if (a == "--junit" && i + 1 < argc) junitPath = argv[++i];
        else filter = a;
    }

    if (list) {
        for (auto& t : testing::registry()) std::cout << t.category << "  " << t.name << "\n";
        return 0;
    }

    // The library logger is created once per process by the first MCRControl.  Create it here, before any test,
    // the way the documentation tells a calling program to (logFiles=false): the logging tests check this logger.
    recordLoggerBaseline();
    {
        TheiaMCR::MCRControl first(std::make_unique<MockMCRBoard>(std::make_shared<MockBoardState>()), "MOCK", false);
    }
    Fixture::quietLog();

    std::vector<Result> results;
    Stopwatch total;
    int failed = 0, skipped = 0;
    for (auto& t : testing::registry()) {
        std::string full = std::string(t.category) + "." + t.name;
        if (!filter.empty() && full.find(filter) == std::string::npos) continue;
        st.failures = 0;
        st.messages.str("");
        std::cout << "[ RUN  ] " << full << std::endl;
        Stopwatch sw;
        Result r{&t, Result::Passed, 0, ""};
        try {
            t.fn();
        } catch (const testing::SkipTest& s) {
            r.status = Result::Skipped;
            r.message = s.reason;
        } catch (const std::exception& e) {
            testing::fail(std::string("unexpected exception: ") + e.what());
        } catch (...) {
            testing::fail("unexpected exception");
        }
        Fixture::quietLog();
        r.seconds = sw.seconds();
        if (st.failures > 0) {
            r.status = Result::Failed;
            r.message = st.messages.str();
            ++failed;
        }
        if (r.status == Result::Skipped) {
            ++skipped;
            std::cout << "[ SKIP ] " << full << "  (" << r.message << ")" << std::endl;
        } else {
            std::cout << (r.status == Result::Passed ? "[  OK  ] " : "[ FAIL ] ") << full
                      << "  (" << static_cast<int>(r.seconds * 1000) << " ms)" << std::endl;
        }
        results.push_back(r);
    }
    size_t run = results.size();
    std::cout << "\n" << run - failed - skipped << "/" << run << " tests passed";
    if (skipped) std::cout << ", " << skipped << " skipped";
    std::cout << "  (" << buildInfo() << ", " << total.seconds() << " s)\n";
    if (!junitPath.empty()) writeJUnit(junitPath, results, total.seconds());
    return failed == 0 ? 0 : 1;
}
