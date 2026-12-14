// Error handling (CRA SW-02, SW-03; Python tests/test_error_handling.py)
// Every function that talks to the board returns its documented error value when the board replies with an
// error, a short / empty reply, no reply, or when the serial port fails.  The motor position is not changed
// by a failed move and the move is not repeated.
#include "TestHarness.h"

using namespace TheiaMCR;

namespace {
    // the board replies with `reply` to every motion command (default: 0x74 0x01 0x0D, move failed)
    void failMoves(MockBoardState& board, std::vector<uint8_t> reply = {0x74, 0x01, 0x0D}) {
        board.replyOverride = [reply](const std::vector<uint8_t>& c) -> std::optional<std::vector<uint8_t>> {
            if (isMotionCommand(c)) return reply;
            return std::nullopt;
        };
    }
    // the board replies with `reply` to command `code`
    void replyTo(MockBoardState& board, uint8_t code, std::vector<uint8_t> reply) {
        board.replyOverride = [code, reply](const std::vector<uint8_t>& c) -> std::optional<std::vector<uint8_t>> {
            if (!c.empty() && c[0] == code) return reply;
            return std::nullopt;
        };
    }
}

// ================================================================ board queries
TEST("error_handling", readFWRevision_valid_response) {
    Fixture f;
    CHECK_EQ(f.mcr->readFWRevision(), std::string("5.1.2.3.4"));
}

TEST("error_handling", readBoardSN_valid_response) {
    Fixture f;
    CHECK_EQ(f.mcr->readBoardSN(), std::string("055-008095"));     // same format as the Python module
    f.board->snReply = {0x79, 0x0A, 0xBC, 0x00, 0x12, 0x34, 0x56, 0x0D};
    CHECK_EQ(f.mcr->readBoardSN(), std::string("0ab-123456"));
}

TEST("error_handling", readFWRevision_error_response) {
    Fixture f;
    replyTo(*f.board, 0x76, {0x74, 0x01, 0x0D});
    CHECK_EQ(f.mcr->readFWRevision(), std::string(""));
}

TEST("error_handling", readBoardSN_error_response) {
    Fixture f;
    for (auto reply : std::vector<std::vector<uint8_t>>{
             {0x74, 0x01, 0x0D}, {0x79, 0x00, 0x0D}, {0x79},
             {0x41, 0x05, 0x50, 0x00, 0x00, 0x80, 0x95, 0x0D},      // wrong first byte
             {0x79, 0x05, 0x50, 0x00, 0x00, 0x80, 0x95, 0x00}}) {   // wrong last byte
        replyTo(*f.board, 0x79, reply);
        CHECK_EQ(f.mcr->readBoardSN(), std::string(""));
    }
}

TEST("error_handling", readFWRevision_no_response) {
    Fixture f;
    f.board->fwReply = {};
    Stopwatch sw;
    CHECK_EQ(f.mcr->readFWRevision(), std::string(""));
    CHECK(sw.seconds() < 4.0);                          // bounded wait (10 ms + 2 s margin)
}

TEST("error_handling", readBoardSN_no_response) {
    Fixture f;
    replyTo(*f.board, 0x79, {});
    Stopwatch sw;
    CHECK_EQ(f.mcr->readBoardSN(), std::string(""));
    CHECK(sw.seconds() < 4.0);
}

TEST("error_handling", readMotorSetup_error_response) {
    Fixture f;
    f.initMotors();
    for (auto reply : std::vector<std::vector<uint8_t>>{
             {0x74, 0x01, 0x0D}, {0x67, 0xFF, 0x0D}, {},
             {0x67, 0xFF, 0x00, 0x01, 0x00, 0x20, 0xC6, 0x00, 0x64, 0x05, 0xDC, 0x0D},   // 0xFF = error
             {0x63, 0x01, 0x00, 0x01, 0x00, 0x20, 0xC6, 0x00, 0x64, 0x05, 0xDC, 0x0D}}) { // wrong command byte
        replyTo(*f.board, 0x67, reply);
        auto result = f.mcr->focus.readMotorSetup();
        CHECK(!std::get<0>(result));
        CHECK_EQ(std::get<4>(result), -1);
    }
}

TEST("error_handling", readMotorSetup_with_0x0D_data_bytes) {
    Fixture f;
    f.initMotors();
    f.board->motorSetupData = {0x00, 0x01, 0x00, 0x0D, 0x0D, 0x00, 0x0D, 0x05, 0xDC};   // 3341 steps, min speed 13
    auto [ok, type, wide, tele, maxSteps, minSpeed, maxSpeed, unused] = f.mcr->focus.readMotorSetup();
    (void)type; (void)wide; (void)tele; (void)unused;
    CHECK(ok);
    CHECK_EQ(maxSteps, 3341);
    CHECK_EQ(minSpeed, 13);
    CHECK_EQ(maxSpeed, 1500);
}

TEST("error_handling", writeMotorSetup_error_response) {
    Fixture f;
    f.initMotors();
    for (auto reply : std::vector<std::vector<uint8_t>>{{0x63, 0x01, 0x0D}, {0x63}, {}}) {
        replyTo(*f.board, 0x63, reply);
        CHECK(!f.mcr->focus.writeMotorSetup(true, false, 8390, 100, 1500));
    }
    f.board->replyOverride = nullptr;
    CHECK(f.mcr->focus.writeMotorSetup(true, false, 8390, 100, 1500));
}

TEST("error_handling", setRespectLimits_short_reply_is_safe) {
    Fixture f;
    f.initMotors();
    // 11 byte reply (previously read past the end of the buffer)
    replyTo(*f.board, 0x67, {0x67, 0x01, 0x00, 0x01, 0x00, 0x20, 0xC6, 0x00, 0x64, 0x05, 0x0D});
    CHECK(!f.mcr->focus.setRespectLimits(false));
    CHECK_EQ(f.board->countCommand(0x63), size_t(0));   // nothing is written to the EEPROM
}

TEST("error_handling", setRespectLimits_writes_stop_bits) {
    Fixture f;
    f.initMotors();
    CHECK(f.mcr->focus.setRespectLimits(false));
    CHECK(!f.mcr->focus.respectLimits);
    CHECK_EQ(f.board->countCommand(0x63), size_t(1));
    auto& w = f.board->written.back();
    CHECK_EQ(w.size(), size_t(12));
    CHECK_EQ(int(w[3]), 0);
    CHECK_EQ(int(w[4]), 0);
    CHECK(f.mcr->focus.setRespectLimits(true));
    CHECK_EQ(int(f.board->written.back()[3]), 1);       // PI at the high end: wide/far stop
}

TEST("error_handling", setRespectLimits_error_response) {
    Fixture f;
    f.initMotors();
    replyTo(*f.board, 0x63, {0x63, 0x01, 0x0D});
    CHECK(!f.mcr->focus.setRespectLimits(false));
}

// ================================================================ moves (0x74 0x01 0x0D = move failed)
TEST("error_handling", move_done_reply_is_success) {
    Fixture f;
    f.initMotors();
    CHECK(f.mcr->focus.moveAbs(4000));                  // mock replies 0x74 0x00 0x0D like the real board
    CHECK_EQ(f.mcr->focus.currentStep, 4000);
}

TEST("error_handling", moveAbs_error_response) {
    Fixture f;
    f.initMotors();
    failMoves(*f.board);
    CHECK(!f.mcr->focus.moveAbs(4000));
    CHECK_EQ(f.mcr->focus.currentStep, 0);              // position not updated
    CHECK_EQ(f.board->motionCommands().size(), size_t(1));   // the move is not repeated
    CHECK(f.board->countCommand(0x76) >= 1);            // board communication rechecked
    CHECK(!f.mcr->iris.moveAbs(40));                    // iris: first (home) move fails, second not sent
    CHECK_EQ(f.board->motionCommands().size(), size_t(2));
}

TEST("error_handling", moveRel_error_response) {
    Fixture f;
    f.initMotors();
    failMoves(*f.board);
    CHECK(!f.mcr->focus.moveRel(-200, 0, false));
    CHECK(!f.mcr->focus.moveRel(300));                  // backlash: overshoot fails, move back not sent
    CHECK_EQ(f.board->motionCommands().size(), size_t(2));
    CHECK_EQ(f.mcr->focus.currentStep, 0);
    CHECK(!f.mcr->iris.moveRel(20));
    CHECK_EQ(f.mcr->iris.currentStep, 0);
}

TEST("error_handling", backlash_return_move_error) {
    Fixture f;
    f.initMotors();
    int moves = 0;
    f.board->replyOverride = [&moves](const std::vector<uint8_t>& c) -> std::optional<std::vector<uint8_t>> {
        if (!isMotionCommand(c)) return std::nullopt;
        return (++moves == 2) ? std::vector<uint8_t>{0x74, 0x01, 0x0D} : std::vector<uint8_t>{0x74, 0x00, 0x0D};
    };
    CHECK(!f.mcr->focus.moveRel(300));                  // overshoot OK, return move fails
    CHECK_EQ(f.mcr->focus.currentStep, 0);
}

TEST("error_handling", home_and_IRC_error_response) {
    Fixture f;
    f.initMotors();
    failMoves(*f.board);
    CHECK(!f.mcr->focus.home());
    CHECK(!f.mcr->iris.home());
    CHECK_EQ(f.mcr->IRC.state(2), 0);
}

TEST("error_handling", home_stops_if_back_away_move_fails) {
    Fixture f;
    f.initMotors();
    f.mcr->focus.currentStep = 8200;                    // past the PI position (7959): home backs away first
    failMoves(*f.board);
    CHECK(!f.mcr->focus.home());
    auto moves = f.board->motionCommands();
    CHECK_EQ(moves.size(), size_t(1));                  // 0x73 seek is not sent after the failed back away
    if (!moves.empty()) CHECK(moves[0][0] != 0x73);
}

TEST("error_handling", moveAbs_stops_if_back_away_move_fails) {
    Fixture f;
    f.initMotors();
    f.mcr->focus.currentStep = 8200;
    failMoves(*f.board);
    CHECK(!f.mcr->focus.moveAbs(1000));
    CHECK_EQ(f.board->motionCommands().size(), size_t(1));
    CHECK_EQ(f.mcr->focus.currentStep, 8200);
}

TEST("error_handling", motorInit_with_homing_error_response) {
    Fixture f;
    failMoves(*f.board);
    CHECK(!f.mcr->focusInit(8390, 7959, true));
    CHECK(!f.mcr->zoomInit(3227, 3119, true));
    CHECK(!f.mcr->irisInit(75, true));
}

TEST("error_handling", other_move_replies_fail) {
    for (auto reply : std::vector<std::vector<uint8_t>>{
             {0x74, 0x02, 0x0D}, {0x74, 0xFF, 0x0D}, {0x74}, {0x0D}, {0x00, 0x00, 0x00},
             {0x62, 0x00, 0x0D}, {0x74, 0x00, 0x00, 0x0D}, {0x76, 0x00, 0x0D}}) {   // only 74 00 0D = move done
        Fixture f;
        f.initMotors();
        failMoves(*f.board, reply);
        CHECK(!f.mcr->zoom.moveRel(-100));
        CHECK_EQ(f.mcr->zoom.currentStep, 0);
    }
}

TEST("error_handling", move_no_response_times_out) {
    Fixture f;
    f.initMotors();
    failMoves(*f.board, {});
    Stopwatch sw;
    CHECK(!f.mcr->focus.moveRel(-10, 0, false));
    CHECK_EQ(f.mcr->focus.currentStep, 0);
    CHECK(sw.seconds() < 6.0);                          // move wait + 2 s margin, then one board check
}

TEST("error_handling", multiple_motor_failures) {
    Fixture f;
    f.initMotors();
    failMoves(*f.board);
    for (int i = 0; i < 5; ++i) {
        CHECK(!f.mcr->focus.moveRel(-50, 0, false));
        CHECK(!f.mcr->zoom.moveRel(-50, 0, false));
        CHECK(!f.mcr->iris.moveRel(5));
        CHECK_EQ(f.mcr->IRC.state(1 + i % 2), 0);
    }
    CHECK_EQ(f.mcr->focus.currentStep, 0);
    CHECK_EQ(f.mcr->zoom.currentStep, 0);
    CHECK_EQ(f.mcr->iris.currentStep, 0);
    // the board still works after the errors
    f.board->replyOverride = nullptr;
    CHECK(f.mcr->focus.moveRel(-50, 0, false));
    CHECK_EQ(f.mcr->focus.currentStep, -50);
}

// ================================================================ serial port failures
TEST("error_handling", write_failure_during_operation) {
    Fixture f;
    f.initMotors();
    f.board->failWrite = true;
    Stopwatch sw;
    CHECK(!f.mcr->focus.moveRel(-100, 0, false));
    CHECK_EQ(f.mcr->readFWRevision(), std::string(""));
    CHECK_EQ(f.mcr->readBoardSN(), std::string(""));
    CHECK_EQ(f.mcr->focus.currentStep, 0);
    CHECK(sw.seconds() < 1.0);                          // a port error ends the command at once
}

TEST("error_handling", short_write_is_an_error) {
    Fixture f;
    f.initMotors();
    f.board->shortWrite = true;
    CHECK(!f.mcr->focus.moveRel(-100, 0, false));
    CHECK_EQ(f.mcr->focus.currentStep, 0);
}

TEST("error_handling", read_failure_while_waiting_for_reply) {
    Fixture f;
    f.initMotors();
    f.board->failRead = true;
    Stopwatch sw;
    CHECK(!f.mcr->focus.moveAbs(5000));
    CHECK_EQ(f.mcr->readBoardSN(), std::string(""));
    CHECK_EQ(f.mcr->focus.currentStep, 0);
    CHECK(sw.seconds() < 1.0);                          // no polling of a failed port until the deadline
}

TEST("error_handling", communication_recovery_attempt) {
    Fixture f;
    f.initMotors();
    CHECK(f.mcr->checkBoardCommunication());
    // board stops replying: one reopen is attempted, then it fails
    f.board->fwReply = {};
    int opens = f.board->openCount;
    CHECK(!f.mcr->checkBoardCommunication());
    CHECK_EQ(f.board->openCount, opens + 1);
    // board replies again: communication OK
    f.board->fwReply = {0x76, 0x05, 0x01, 0x02, 0x03, 0x04, 0x0D};
    CHECK(f.mcr->checkBoardCommunication());
    CHECK(f.mcr->focus.moveRel(-100, 0, false));
}
