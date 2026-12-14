// Logging and error output (CRA SW-13; Python tests/test_logging.py)
//   - the library logs through its own spdlog logger "TheiaMCR": a console sink, plus a file sink only when
//     logFiles=true.  It does not change the spdlog default logger or the calling program's loggers.
//   - connect, board identification, rejected commands, failed moves, disconnect and close are logged
//   - messages above DEBUG contain no user folder / user name; command bytes are only logged at TRACE
//     (communicationDebugLevel); caller-supplied text (the port name) is shortened
#include "TestHarness.h"
#include "LogChild.h"

#include <cstdlib>
#include <filesystem>

using namespace TheiaMCR;

namespace {
    // the user's home folder and user name (must not appear in messages above DEBUG)
    std::vector<std::string> userDetails() {
        std::vector<std::string> out;
        for (const char* var : {"USERPROFILE", "LOCALAPPDATA", "HOME", "USERNAME", "USER"}) {
#ifdef _WIN32
            char* value = nullptr;
            size_t len = 0;
            if (_dupenv_s(&value, &len, var) == 0 && value) {
                if (std::strlen(value) >= 3) out.push_back(value);
                free(value);
            }
#else
            const char* value = std::getenv(var);
            if (value && std::strlen(value) >= 3 && std::string(value) != "/root") out.push_back(value);
#endif
        }
        return out;
    }

    void failMoves(MockBoardState& board) {
        board.replyOverride = [](const std::vector<uint8_t>& c) -> std::optional<std::vector<uint8_t>> {
            if (isMotionCommand(c)) return std::vector<uint8_t>{0x74, 0x01, 0x0D};
            return std::nullopt;
        };
    }
}

// ================================================================ sinks / loggers
TEST("logging", own_logger_with_console_sink_only) {
    auto logger = spdlog::get("TheiaMCR");
    CHECK(logger != nullptr);                           // registered, so the calling program can find it
    if (!logger) return;
    // created with logFiles=false (test_main.cpp): console sink only, no log file
    CHECK_EQ(logger->sinks().size(), size_t(1));
}

TEST("logging", default_logger_not_changed) {
    CHECK(spdlog::default_logger() == loggerBaseline());
    if (spdlog::default_logger()) CHECK_EQ(spdlog::default_logger()->sinks().size(), loggerBaselineSinks());
}

TEST("logging", calling_program_can_collect_messages) {
    LogCapture cap(3);
    Fixture f;
    f.mcr->focus.moveAbs(100);                          // not initialized: warning
    CHECK(!cap.sink->records.empty());
    CHECK(cap.sink->containsAtLeast("not initialized", spdlog::level::warn));
}

TEST("logging", log_level_can_be_changed) {
    LogCapture cap(1);                                  // errors only
    Fixture f;
    f.mcr->focus.moveAbs(100);                          // warning: not logged at level 1
    CHECK(cap.sink->records.empty());
}

// ================================================================ events
TEST("logging", connect_logged_at_info) {
    LogCapture cap(3);
    Fixture f;
    CHECK(cap.sink->contains("TheiaMCR module version", spdlog::level::info));
    CHECK(cap.sink->contains("Serial port MOCK opened", spdlog::level::info));
}

TEST("logging", board_identification_logged_at_info) {
    LogCapture cap(3);
    Fixture f(false);
    f.mcr = std::make_unique<MCRControl>(std::make_unique<MockMCRBoard>(f.board), "MOCK", false);
    CHECK(cap.sink->contains("Board connected on MOCK | FW revision: 5.1.2.3.4", spdlog::level::info));
}

TEST("logging", failed_identification_logged_at_error) {
    LogCapture cap(3);
    Fixture f(false);
    f.board->fwReply = {0x76, 0x04, 0x01, 0x02, 0x03, 0x04, 0x0D};
    f.mcr = std::make_unique<MCRControl>(std::make_unique<MockMCRBoard>(f.board), "MOCK", false);
    CHECK(cap.sink->contains("not supported", spdlog::level::err));
    cap.sink->clear();
    Fixture g(false);
    g.board->fwReply = {};
    g.mcr = std::make_unique<MCRControl>(std::make_unique<MockMCRBoard>(g.board), "MOCK", false);
    CHECK(cap.sink->contains("No MCR board reply", spdlog::level::err));
}

TEST("logging", port_open_failure_logged_at_error) {
    LogCapture cap(3);
    Fixture f(false);
    f.board->failOpen = true;
    f.mcr = std::make_unique<MCRControl>(std::make_unique<MockMCRBoard>(f.board), "MOCK", false);
    CHECK(cap.sink->contains("Failed to open serial port MOCK", spdlog::level::err));
}

TEST("logging", rejected_command_logged_at_warning) {
    Fixture f;
    f.initMotors();
    LogCapture cap(3);
    f.mcr->focus.moveAbs(-1);
    CHECK(cap.sink->contains("moveAbs step (-1) is outside range 0~10000", spdlog::level::warn));
    f.mcr->focus.setMotorSpeed(0);
    CHECK(cap.sink->contains("setMotorSpeed speed (0) is outside range", spdlog::level::warn));
    f.mcr->IRC.state(3);
    CHECK(cap.sink->contains("IRC state (3) is outside range 1~2", spdlog::level::warn));
    f.mcr->IRC.moveAbs(5);
    CHECK(cap.sink->contains("not supported", spdlog::level::warn));
}

TEST("logging", failed_move_logged_at_error) {
    Fixture f;
    f.initMotors();
    failMoves(*f.board);
    LogCapture cap(3);
    f.mcr->focus.moveRel(-100, 0, false);
    CHECK(cap.sink->contains("move command failed (board reply 74 01 0D", spdlog::level::err));
    CHECK(cap.sink->contains("Rechecking MCR board communication", spdlog::level::warn));
}

TEST("logging", disconnect_logged_at_error) {
    Fixture f;
    f.initMotors();
    LogCapture cap(3);
    f.board->unplugged = true;
    f.mcr->focus.moveRel(-100, 0, false);
    CHECK(cap.sink->contains("Serial port MOCK write failed (connection lost)", spdlog::level::err));
    CHECK(cap.sink->contains("Failed to reopen serial port MOCK", spdlog::level::err));
    cap.sink->clear();
    f.board->unplugged = false;
    f.board->unplugOnCommand = [](const std::vector<uint8_t>& c) { return isMotionCommand(c); };
    f.mcr->checkBoardCommunication();                   // reopen
    f.mcr->focus.moveRel(-100, 0, false);
    CHECK(cap.sink->contains("Serial port MOCK read failed (connection lost)", spdlog::level::err));
}

TEST("logging", close_logged_at_info) {
    Fixture f;
    LogCapture cap(3);
    f.mcr->close();
    CHECK(cap.sink->contains("Serial port MOCK closed", spdlog::level::info));
}

// ================================================================ no sensitive detail
TEST("logging", session_messages_have_no_user_details) {
    LogCapture cap(4);                                  // everything up to DEBUG
    Fixture f;
    f.initMotors();
    f.mcr->focus.moveAbs(5000);
    f.mcr->zoom.moveRel(-200);
    f.mcr->iris.moveAbs(30);
    f.mcr->IRC.state(2);
    f.mcr->readBoardSN();
    f.mcr->focus.moveAbs(-1);
    failMoves(*f.board);
    f.mcr->focus.moveRel(-100);
    f.board->unplugged = true;
    f.mcr->focus.moveRel(-100);
    f.mcr->close();
    CHECK(cap.sink->records.size() > 10);
    auto details = userDetails();
    for (auto& r : cap.sink->records) {
        for (auto& d : details) {
            if (r.text.find(d) != std::string::npos) {
                CHECK(r.text.find(d) == std::string::npos);
                break;
            }
        }
    }
}

TEST("logging", command_bytes_only_logged_at_trace) {
    Fixture f;
    f.initMotors();
    {
        LogCapture cap(4);                              // DEBUG (moduleDebugLevel)
        f.mcr->focus.moveRel(-100, 0, false);
        CHECK(!cap.sink->contains("TX:"));
        CHECK(!cap.sink->contains("RX:"));
    }
    {
        LogCapture cap(5);                              // TRACE (communicationDebugLevel)
        f.mcr->focus.moveRel(-100, 0, false);
        CHECK(cap.sink->contains("TX: 62 01 00 64 01 04 B0 0D", spdlog::level::trace));
        CHECK(cap.sink->contains("RX: 74 00 0D", spdlog::level::trace));
    }
}

TEST("logging", long_port_name_is_shortened) {
    LogCapture cap(3);
    Fixture f(false);
    std::string name(10000, 'x');
    f.mcr = std::make_unique<MCRControl>(std::make_unique<MockMCRBoard>(f.board), name, false);
    bool found = false;
    for (auto& r : cap.sink->records) {
        if (r.text.find("Serial port xxx") == 0) {
            found = true;
            CHECK(r.text.size() < 200);
            CHECK(r.text.find("(10000 characters)") != std::string::npos);
        }
        CHECK(r.text.size() < 300);
    }
    CHECK(found);
}

// ================================================================ log files (child process, fresh logger)
TEST("logging", log_file_created_without_user_details) {
    auto r = runLogChildProcess("file-ok");
    CHECK_EQ(r.exitCode, 0);
    auto logFile = logFileFor(r.folder);
    CHECK(std::filesystem::exists(logFile));
    std::string fileText = readFile(logFile);
    CHECK(fileText.find("Board connected on MOCK") != std::string::npos);
    CHECK(fileText.find("outside range") != std::string::npos);     // rejected command in the log file
    CHECK(fileText.find(FAKE_USER_NAME) == std::string::npos);      // no user folder in the log file
    CHECK(r.console.find("Board connected on MOCK") != std::string::npos);
    CHECK(r.console.find(FAKE_USER_NAME) == std::string::npos);     // or on the console
    if (r.console.find(FAKE_USER_NAME) != std::string::npos) std::cerr << r.console << "\n";
    removeLogChildFolder(r);
}

TEST("logging", log_folder_error_logged_without_path) {
    auto r = runLogChildProcess("file-error");
    CHECK_EQ(r.exitCode, 0);                                        // the library still works without a log file
    CHECK(r.console.find("Failed to set up file logging") != std::string::npos);
    CHECK(r.console.find("Board connected on MOCK") != std::string::npos);
    CHECK(r.console.find(FAKE_USER_NAME) == std::string::npos);
    if (r.console.find(FAKE_USER_NAME) != std::string::npos) std::cerr << r.console << "\n";
    removeLogChildFolder(r);
}

TEST("logging", log_file_path_only_at_debug) {
    auto r = runLogChildProcess("file-debug");
    CHECK_EQ(r.exitCode, 0);
    // with moduleDebugLevel=true the log file path is shown, at DEBUG only
    bool pathShown = false;
    size_t pos = 0;
    while ((pos = r.console.find(FAKE_USER_NAME, pos)) != std::string::npos) {
        size_t lineStart = r.console.rfind('\n', pos);
        lineStart = (lineStart == std::string::npos) ? 0 : lineStart + 1;
        std::string line = r.console.substr(lineStart, r.console.find('\n', pos) - lineStart);
        CHECK(line.find("debug") != std::string::npos);
        pathShown = true;
        ++pos;
    }
    CHECK(pathShown);
    removeLogChildFolder(r);
}
