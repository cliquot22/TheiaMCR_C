// Command path and reply parser fuzzing (CRA SW-02, SW-03; Python tests/test_fuzz_sendCmd.py)
// sendCmd (the internal send function) is called directly with malformed and random-length (0-500 byte)
// commands, and the mock board answers with malformed, truncated, oversized, delayed and random replies.
// The library must return a handled error: no crash, no read past a buffer (checked by the AddressSanitizer
// builds), no unbounded read loop and no lens state update from an invalid reply.
#include "TestHarness.h"

#include <random>

using namespace TheiaMCR;
using Access = MCRControlTestAccess;

namespace {
    const std::vector<uint8_t> FW_CMD = {0x76, 0x0D};

    // the board replies with `reply` to every command
    void replyAlways(MockBoardState& board, std::vector<uint8_t> reply) {
        board.replyOverride = [reply](const std::vector<uint8_t>&) -> std::optional<std::vector<uint8_t>> {
            return reply;
        };
    }
}

// ================================================================ command lengths
TEST("fuzz_sendCmd", command_extremely_long) {
    Fixture f;
    f.board->clear();
    std::vector<uint8_t> cmd(1000, 0xFF);
    cmd.front() = 0x76;
    cmd.back() = 0x0D;
    std::vector<uint8_t> resp;
    CHECK(Access::sendCmd(*f.mcr, cmd, resp));
    CHECK_EQ(f.board->written.size(), size_t(1));
    if (!f.board->written.empty()) CHECK(f.board->written[0] == cmd);   // written unchanged, in one piece
    CHECK(resp.size() <= 12);
}

TEST("fuzz_sendCmd", command_slightly_oversized) {
    Fixture f;
    std::vector<uint8_t> cmd = {0x62, 0x01};
    cmd.resize(15, 0x00);
    cmd.back() = 0x0D;
    std::vector<uint8_t> resp;
    CHECK(Access::sendCmd(*f.mcr, cmd, resp));
    CHECK_EQ(resp, (std::vector<uint8_t>{0x74, 0x00, 0x0D}));
}

TEST("fuzz_sendCmd", command_zero_length) {
    Fixture f;
    f.board->clear();
    std::vector<uint8_t> resp;
    CHECK(!Access::sendCmd(*f.mcr, {}, resp));
    CHECK_EQ(resp, (std::vector<uint8_t>{0x74, 0x01, 0x0D}));   // documented error reply
    CHECK(f.board->written.empty());
}

TEST("fuzz_sendCmd", command_one_byte) {
    Fixture f;
    std::vector<uint8_t> resp;
    CHECK(Access::sendCmd(*f.mcr, {0x76}, resp, 10, 7));
    CHECK_EQ(resp.size(), size_t(7));
}

TEST("fuzz_sendCmd", command_no_terminator) {
    Fixture f;
    f.board->clear();
    std::vector<uint8_t> resp;
    CHECK(Access::sendCmd(*f.mcr, {0x79, 0x00}, resp, 10, 8));
    CHECK_EQ(f.board->written.size(), size_t(1));
    CHECK_EQ(resp.size(), size_t(8));
}

TEST("fuzz_sendCmd", command_when_board_not_initialized) {
    Fixture f(false);
    f.board->fwReply = {};
    f.connect();
    f.board->clear();
    std::vector<uint8_t> resp;
    CHECK(!Access::sendCmd(*f.mcr, FW_CMD, resp));
    CHECK(resp.empty());
    CHECK(f.board->written.empty());                // nothing is sent to an unidentified device
}

// ================================================================ reply lengths and content
TEST("fuzz_sendCmd", response_extremely_long) {
    Fixture f;
    replyAlways(*f.board, std::vector<uint8_t>(1000, 0x41));
    std::vector<uint8_t> resp;
    Stopwatch sw;
    CHECK(Access::sendCmd(*f.mcr, FW_CMD, resp));
    CHECK_EQ(resp.size(), size_t(12));              // read stops at the longest board reply
    CHECK_EQ(f.mcr->readFWRevision(), std::string(""));   // not a FW reply
    // the left-over bytes are cleared before the next command: the board works again
    f.board->replyOverride = nullptr;
    CHECK_EQ(f.mcr->readFWRevision(), std::string("5.1.2.3.4"));
    CHECK(sw.seconds() < 3.0);
}

TEST("fuzz_sendCmd", response_oversized_no_terminator) {
    Fixture f;
    replyAlways(*f.board, std::vector<uint8_t>(20, 0x76));
    std::vector<uint8_t> resp;
    CHECK(Access::sendCmd(*f.mcr, FW_CMD, resp));
    CHECK_EQ(resp.size(), size_t(12));
    CHECK_EQ(f.mcr->readFWRevision(), std::string(""));
    CHECK_EQ(f.mcr->readBoardSN(), std::string(""));
}

TEST("fuzz_sendCmd", response_zero_length) {
    Fixture f;
    replyAlways(*f.board, {});
    std::vector<uint8_t> resp;
    Stopwatch sw;
    CHECK(!Access::sendCmd(*f.mcr, FW_CMD, resp));
    CHECK(resp.empty());
    CHECK(sw.seconds() < 3.0);                      // 10 ms wait + 2 s margin
}

TEST("fuzz_sendCmd", response_one_byte) {
    Fixture f;
    f.initMotors();
    replyAlways(*f.board, {0x0D});
    std::vector<uint8_t> resp;
    CHECK(Access::sendCmd(*f.mcr, FW_CMD, resp));
    CHECK_EQ(resp.size(), size_t(1));
    CHECK_EQ(f.mcr->readFWRevision(), std::string(""));
    CHECK(!f.mcr->focus.moveRel(-100, 0, false));
    CHECK_EQ(f.mcr->focus.currentStep, 0);
}

TEST("fuzz_sendCmd", response_invalid_start_byte) {
    Fixture f;
    replyAlways(*f.board, {0x42, 0x05, 0x01, 0x02, 0x03, 0x04, 0x0D});
    CHECK_EQ(f.mcr->readFWRevision(), std::string(""));
    CHECK(!f.mcr->checkBoardCommunication());
}

TEST("fuzz_sendCmd", response_all_zeros_and_all_0xFF) {
    for (uint8_t value : {uint8_t(0x00), uint8_t(0xFF)}) {
        Fixture f;
        f.initMotors();
        replyAlways(*f.board, std::vector<uint8_t>(12, value));
        CHECK_EQ(f.mcr->readFWRevision(), std::string(""));
        CHECK_EQ(f.mcr->readBoardSN(), std::string(""));
        CHECK(!std::get<0>(f.mcr->focus.readMotorSetup()));
        CHECK(!f.mcr->focus.setRespectLimits(false));
        CHECK(!f.mcr->focus.moveAbs(5000));
        CHECK_EQ(f.mcr->focus.currentStep, 0);
        CHECK_EQ(f.board->countCommand(0x63), size_t(0));
    }
}

TEST("fuzz_sendCmd", response_with_embedded_terminators) {
    Fixture f;
    f.initMotors();
    // 0x0D as data in the FW, SN and motor setup replies (these are read by length, not up to 0x0D)
    f.board->fwReply = {0x76, 0x05, 0x0D, 0x0D, 0x0D, 0x0D, 0x0D};
    CHECK_EQ(f.mcr->readFWRevision(), std::string("5.D.D.D.D"));
    f.board->snReply = {0x79, 0x0D, 0x0D, 0x0D, 0x0D, 0x0D, 0x0D, 0x0D};
    CHECK_EQ(f.mcr->readBoardSN(), std::string("0d0-0d0d0d"));
    // a move reply with 0x0D early: 0x0D 0x00 is not a "move done" reply
    replyAlways(*f.board, {0x0D, 0x00, 0x0D});
    CHECK(!f.mcr->focus.moveRel(-100, 0, false));
}

TEST("fuzz_sendCmd", response_delayed) {
    Fixture f;
    f.board->replyDelayMs = 400;                    // slow board: the reply still arrives inside the wait time
    Stopwatch sw;
    CHECK_EQ(f.mcr->readFWRevision(), std::string("5.1.2.3.4"));
    CHECK(sw.seconds() >= 0.35);
    f.board->replyDelayMs = 3000;                   // later than the wait time + margin: handled as no reply
    CHECK_EQ(f.mcr->readFWRevision(), std::string(""));
}

TEST("fuzz_sendCmd", response_never_ends) {
    // the board (or another device) keeps sending data: the clean-up of old bytes and the read are bounded
    Fixture f;
    f.initMotors();
    f.board->chatty = true;
    Stopwatch sw;
    std::vector<uint8_t> resp;
    Access::sendCmd(*f.mcr, FW_CMD, resp);
    CHECK(resp.size() <= 12);
    CHECK_EQ(f.mcr->readFWRevision(), std::string(""));
    CHECK(!f.mcr->focus.moveAbs(5000));
    CHECK_EQ(f.mcr->focus.currentStep, 0);
    CHECK(sw.seconds() < 3.0);
}

// ================================================================ serial port errors
TEST("fuzz_sendCmd", serial_error_on_write) {
    Fixture f;
    f.board->failWrite = true;
    std::vector<uint8_t> resp;
    CHECK(!Access::sendCmd(*f.mcr, FW_CMD, resp));
    CHECK(resp.empty());
}

TEST("fuzz_sendCmd", serial_error_on_read) {
    Fixture f;
    f.board->failRead = true;
    std::vector<uint8_t> resp;
    Stopwatch sw;
    CHECK(!Access::sendCmd(*f.mcr, FW_CMD, resp, 5000));
    CHECK(resp.empty());
    CHECK(sw.seconds() < 0.5);                      // not polled until the 5 s deadline
}

TEST("fuzz_sendCmd", serial_port_closed) {
    Fixture f;
    f.board->isOpen = false;                        // port closed underneath the library
    std::vector<uint8_t> resp;
    CHECK(!Access::sendCmd(*f.mcr, FW_CMD, resp));
    CHECK_EQ(f.mcr->readBoardSN(), std::string(""));
}

TEST("fuzz_sendCmd", multiple_rapid_commands) {
    Fixture f;
    std::vector<uint8_t> resp;
    for (int i = 0; i < 200; ++i) {
        CHECK(Access::sendCmd(*f.mcr, FW_CMD, resp, 10, 7));
        CHECK_EQ(resp, f.board->fwReply);
    }
}

// ================================================================ random fuzzing
TEST("fuzz_sendCmd", random_command_lengths) {
    // random commands of 0-500 bytes: written unchanged (or rejected when empty), reply read is bounded
    Fixture f;
    std::mt19937 rng(20261214);
    std::vector<uint8_t> resp;
    for (int i = 0; i < 300; ++i) {
        std::vector<uint8_t> cmd(rng() % 501);
        for (auto& b : cmd) b = static_cast<uint8_t>(rng());
        if (!cmd.empty() && isMotionCommand(cmd)) cmd[0] = 0x55;   // keep the mock reply short and fast
        f.board->clear();
        bool ok = Access::sendCmd(*f.mcr, cmd, resp);
        if (cmd.empty()) {
            CHECK(!ok);
            CHECK(f.board->written.empty());
        } else {
            CHECK_EQ(f.board->written.size(), size_t(1));
            if (!f.board->written.empty()) CHECK(f.board->written[0] == cmd);
        }
        CHECK(resp.size() <= 12);
    }
}

TEST("fuzz_sendCmd", random_response_lengths) {
    // random replies of 1-500 bytes to every command: no crash, reply length bounded, no state change
    Fixture f;
    f.initMotors();
    std::mt19937 rng(42);
    std::vector<uint8_t> reply;
    f.board->replyOverride = [&reply](const std::vector<uint8_t>&) -> std::optional<std::vector<uint8_t>> {
        return reply;
    };
    std::vector<uint8_t> resp;
    for (int i = 0; i < 200; ++i) {
        reply.assign(1 + rng() % 500, 0);
        for (auto& b : reply) b = static_cast<uint8_t>(rng() % 3 == 0 ? 0x0D : rng());
        reply.back() = 0x0D;                        // ends with 0x0D so most reads end quickly
        Access::sendCmd(*f.mcr, FW_CMD, resp);
        CHECK(resp.size() <= 12);
        f.mcr->readBoardSN();
        (void)f.mcr->zoom.readMotorSetup();
    }
    CHECK(f.board->motionCommands().empty());
    CHECK_EQ(f.mcr->focus.currentStep, 0);
}

TEST("fuzz_sendCmd", random_board_replies_to_api_calls) {
    // random replies while calling the public API in random order
    Fixture f;
    f.initMotors();
    std::mt19937 rng(12345);
    f.board->replyOverride = [&rng](const std::vector<uint8_t>& c) -> std::optional<std::vector<uint8_t>> {
        if (c[0] == 0x76 && rng() % 2) return std::nullopt;     // keep the board mostly identifiable
        std::vector<uint8_t> r(1 + rng() % 16);
        for (auto& b : r) b = static_cast<uint8_t>(rng() % 4 == 0 ? 0x0D : rng());
        return r;
    };
    for (int i = 0; i < 200; ++i) {
        switch (rng() % 9) {
            case 0: f.mcr->focus.moveRel(static_cast<int>(rng() % 200) - 100, 0, false); break;
            case 1: f.mcr->zoom.moveAbs(static_cast<int>(rng() % 3000) + 3200); break;
            case 2: f.mcr->focus.setRespectLimits(rng() % 2 == 0); break;
            case 3: f.mcr->zoom.readMotorSetup(); break;
            case 4: f.mcr->readFWRevision(); break;
            case 5: f.mcr->readBoardSN(); break;
            case 6: f.mcr->IRC.state(1 + rng() % 2); break;
            case 7: f.mcr->iris.moveRel(static_cast<int>(rng() % 20) - 10); break;
            case 8: f.mcr->checkBoardCommunication(); break;
        }
    }
    // every motion command written is a well-formed 8 byte command
    for (auto& c : f.board->motionCommands()) {
        CHECK_EQ(c.size(), size_t(8));
        CHECK_EQ(int(c.back()), 0x0D);
    }
}
