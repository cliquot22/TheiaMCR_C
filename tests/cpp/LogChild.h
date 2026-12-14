// Logging tests that need a fresh process: the library creates its logger (and log file) once per process,
// so log file set-up is tested by starting the test program again as a child process:
//
//   TheiaMCR_tests --log-child <mode> <folder>
//
// The child points the user folder (LOCALAPPDATA on Windows, HOME on Linux/macOS) at <folder>, runs a
// session with logFiles=true and writes its console output to stdout.  <folder> contains a made-up user
// name so the parent test can check that no message above DEBUG shows the user folder.
//   mode file-ok     log file can be created
//   mode file-error  the log folder can't be created (a file is in the way)
//   mode file-debug  like file-ok with moduleDebugLevel=true (the log file path is only shown at DEBUG)
#ifndef THEIAMCR_LOG_CHILD_H
#define THEIAMCR_LOG_CHILD_H

#include "TestHarness.h"

#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <random>

#ifdef _WIN32
#include <windows.h>
#else
#include <limits.h>
#include <sys/wait.h>
#include <unistd.h>
#endif

constexpr const char* LOG_CHILD_ARG = "--log-child";
constexpr const char* FAKE_USER_NAME = "TheiaUserX9";   // stands in for the user name in the user folder path

// default spdlog logger before the library was used (the library must not change it)
inline std::shared_ptr<spdlog::logger>& loggerBaseline() { static std::shared_ptr<spdlog::logger> l; return l; }
inline size_t& loggerBaselineSinks() { static size_t n = 0; return n; }
inline void recordLoggerBaseline() {
    loggerBaseline() = spdlog::default_logger();
    loggerBaselineSinks() = spdlog::default_logger() ? spdlog::default_logger()->sinks().size() : 0;
}

inline void setUserFolder(const std::string& folder) {
#ifdef _WIN32
    _putenv_s("LOCALAPPDATA", folder.c_str());
#else
    setenv("HOME", folder.c_str(), 1);
#endif
}

// log file location for a user folder (same rule as the library)
inline std::filesystem::path logFileFor(const std::filesystem::path& userFolder) {
#ifdef _WIN32
    return userFolder / "TheiaMCR" / "log" / "TheiaMCR.log";
#else
    return userFolder / ".local" / "share" / "TheiaMCR" / "log" / "TheiaMCR.log";
#endif
}

inline int runLogChild(const std::string& mode, const std::string& folder) {
    std::string userFolder = folder;
    if (mode == "file-error") {
        // a file with the name of the log folder's parent: the log folder can't be created
        userFolder = folder + "/blocker";
        std::ofstream(userFolder) << "x";
    }
    setUserFolder(userFolder);
    auto board = std::make_shared<MockBoardState>();
    TheiaMCR::MCRControl mcr(std::make_unique<MockMCRBoard>(board), "MOCK", true, mode == "file-debug", false);
    // a short session: connect, init, move, a rejected command, a failed move, close
    mcr.focusInit(8390, 7959, false);
    mcr.focus.moveRel(100);
    mcr.focus.moveAbs(-1);
    board->replyOverride = [](const std::vector<uint8_t>& c) -> std::optional<std::vector<uint8_t>> {
        if (isMotionCommand(c)) return std::vector<uint8_t>{0x74, 0x01, 0x0D};
        return std::nullopt;
    };
    mcr.focus.moveRel(-100, 0, false);
    mcr.readBoardSN();
    mcr.close();
    mcr.closeLogFiles();
    return mcr.isInitialized() ? 1 : 0;
}

inline std::string thisProgram() {
#ifdef _WIN32
    char buf[MAX_PATH * 4];
    DWORD n = GetModuleFileNameA(nullptr, buf, sizeof(buf));
    if (n > 0 && n < sizeof(buf)) return std::string(buf, n);
#else
    char buf[PATH_MAX];
    ssize_t n = readlink("/proc/self/exe", buf, sizeof(buf) - 1);
    if (n > 0) return std::string(buf, static_cast<size_t>(n));
#endif
    return testing::state().argv0;
}

struct LogChildResult {
    int exitCode = -1;
    std::string console;            // stdout + stderr of the child
    std::filesystem::path folder;   // user folder given to the child
};

// Run the child in a new temporary folder (removed by the caller with removeLogChildFolder)
inline LogChildResult runLogChildProcess(const std::string& mode) {
    namespace fs = std::filesystem;
    LogChildResult r;
    std::random_device rd;
    r.folder = fs::temp_directory_path() / ("TheiaMCR_tests_" + std::string(FAKE_USER_NAME) + "_" + std::to_string(rd()));
    fs::create_directories(r.folder);
    fs::path out = r.folder / "console.txt";
    std::string cmd = "\"" + thisProgram() + "\" " + LOG_CHILD_ARG + " " + mode + " \"" + r.folder.string() +
                      "\" > \"" + out.string() + "\" 2>&1";
#ifdef _WIN32
    cmd = "\"" + cmd + "\"";    // cmd.exe /c removes the outer quotes
#endif
    int rc = std::system(cmd.c_str());
#ifndef _WIN32
    if (rc != -1 && WIFEXITED(rc)) rc = WEXITSTATUS(rc);
#endif
    r.exitCode = rc;
    std::ifstream f(out, std::ios::binary);
    r.console.assign(std::istreambuf_iterator<char>(f), std::istreambuf_iterator<char>());
    return r;
}

inline std::string readFile(const std::filesystem::path& p) {
    std::ifstream f(p, std::ios::binary);
    return std::string(std::istreambuf_iterator<char>(f), std::istreambuf_iterator<char>());
}

inline void removeLogChildFolder(const LogChildResult& r) {
    std::error_code ec;
    std::filesystem::remove_all(r.folder, ec);
}

#endif // THEIAMCR_LOG_CHILD_H
