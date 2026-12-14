// No unintended motor movement (CRA SW-11) and device identification before any command (CRA SW-16)
// (Python tests/test_no_unintended_motion.py)
//   - no motion command on object creation, motor init without homing, close, or any error path
//   - homing only when the calling program asks for it (init with move=true, home())
//   - the firmware request is the only data sent until a valid MCR firmware reply (7 bytes, 0x76 ... 0x0D,
//     major version 5 or later) is received; otherwise nothing else is sent and the port is released
#include "TestHarness.h"

using namespace TheiaMCR;

namespace {
    const std::vector<uint8_t> FW_REQUEST = {0x76, 0x0D};
}

// ================================================================ startup
TEST("no_unintended_motion", creation_sends_only_firmware_request) {
    Fixture f;
    CHECK(f.mcr->isInitialized());
    CHECK_EQ(f.board->written.size(), size_t(2));       // identification + FW revision for the log message
    for (auto& c : f.board->written) CHECK_EQ(c, FW_REQUEST);
}

TEST("no_unintended_motion", motor_init_without_homing_sends_no_motion) {
    Fixture f;
    f.board->clear();
    CHECK(f.mcr->focusInit(8390, 7959, false));
    CHECK(f.mcr->zoomInit(3227, 3119, false));
    CHECK(f.mcr->irisInit(75, false));
    CHECK(f.mcr->IRCInit());
    CHECK(f.board->written.empty());
    f.mcr->focus.setMotorSpeed(1500);
    f.mcr->iris.setHomingSpeed(50);
    f.mcr->readBoardSN();
    f.mcr->readFWRevision();
    f.mcr->focus.readMotorSetup();
    CHECK(f.board->motionCommands().empty());
}

TEST("no_unintended_motion", homing_only_when_requested) {
    Fixture f;
    f.board->clear();
    CHECK(f.mcr->focusInit(8390, 7959, true));
    auto moves = f.board->motionCommands();
    CHECK_EQ(moves.size(), size_t(1));
    if (!moves.empty()) CHECK_EQ(int(moves[0][0]), 0x73);   // seek the home (PI) position
    f.board->clear();
    CHECK(f.mcr->irisInit(75, true));
    CHECK_EQ(f.board->motionCommands().size(), size_t(2));   // iris: move to the stop, then to step 0
    f.board->clear();
    CHECK(f.mcr->IRCInit());                                 // the IRC does not move on init
    CHECK(f.board->written.empty());
}

TEST("no_unintended_motion", close_sends_no_motion) {
    Fixture f;
    f.initMotors();
    f.mcr->close();
    f.mcr.reset();                                           // destructor
    CHECK(f.board->written.empty());
}

TEST("no_unintended_motion", moveRel_zero_sends_nothing) {
    Fixture f;
    f.initMotors();
    CHECK(f.mcr->focus.moveRel(0));
    CHECK(f.mcr->zoom.moveRel(0));
    CHECK(f.mcr->iris.moveRel(0));
    CHECK(f.board->written.empty());
}

// ================================================================ errors
TEST("no_unintended_motion", no_board_reply_sends_no_motion) {
    Fixture f(false);
    f.board->fwReply = {};
    f.connect();
    CHECK(!f.mcr->isInitialized());
    f.mcr->focusInit(8390, 7959, true);
    f.mcr->zoomInit(3227, 3119, true);
    f.mcr->irisInit(75, true);
    f.mcr->IRCInit();
    f.mcr->focus.moveAbs(100);
    f.mcr->iris.home();
    f.mcr->IRC.state(1);
    CHECK(f.board->motionCommands().empty());
}

TEST("no_unintended_motion", invalid_motor_init_parameters_send_no_motion) {
    Fixture f;
    f.board->clear();
    f.mcr->focusInit(8390, 9000, true);
    f.mcr->focusInit(-1, 0, true);
    f.mcr->zoomInit(3227, 3119, true, -5);
    f.mcr->zoomInit(3227, 3119, true, 0, 5000);
    f.mcr->irisInit(70000, true);
    f.mcr->irisInit(75, true, 500);
    CHECK(f.board->written.empty());
}

TEST("no_unintended_motion", invalid_move_parameters_send_no_motion) {
    Fixture f;
    f.initMotors();
    for (int steps : {-1, 10001, -50000, 99999}) {
        f.mcr->focus.moveAbs(steps);
        f.mcr->zoom.moveAbs(steps);
        f.mcr->iris.moveAbs(steps);
    }
    for (int steps : {10001, -10001, 70000})
        f.mcr->focus.moveRel(steps);
    for (int speed : {-1, 1, 199, 2001})
        f.mcr->focus.moveRel(100, speed);
    f.mcr->IRC.moveAbs(10);
    f.mcr->IRC.moveRel(10);
    f.mcr->IRC.state(0);
    f.mcr->IRC.state(3);
    f.mcr->focus.state(1);
    CHECK(f.board->written.empty());
}

TEST("no_unintended_motion", failed_move_keeps_step_position) {
    Fixture f;
    f.initMotors();
    CHECK(f.mcr->focus.moveAbs(4000));
    f.board->replyOverride = [](const std::vector<uint8_t>& c) -> std::optional<std::vector<uint8_t>> {
        if (isMotionCommand(c)) return std::vector<uint8_t>{0x74, 0x01, 0x0D};
        return std::nullopt;
    };
    CHECK(!f.mcr->focus.moveAbs(6000));
    CHECK(!f.mcr->focus.moveRel(-500));
    CHECK_EQ(f.mcr->focus.currentStep, 4000);            // last confirmed position
}

TEST("no_unintended_motion", failed_move_is_not_repeated) {
    Fixture f;
    f.initMotors();
    f.board->replyOverride = [](const std::vector<uint8_t>& c) -> std::optional<std::vector<uint8_t>> {
        if (isMotionCommand(c)) return std::vector<uint8_t>{0x74, 0x01, 0x0D};
        return std::nullopt;
    };
    CHECK(!f.mcr->zoom.moveRel(-300, 0, false));
    CHECK_EQ(f.board->motionCommands().size(), size_t(1));   // a retry could move the motor twice as far
}

// ================================================================ device identification
TEST("device_identification", valid_reply_initializes) {
    Fixture f;
    CHECK(f.mcr->isInitialized());
    CHECK_EQ(f.mcr->readFWRevision(), std::string("5.1.2.3.4"));
    CHECK(f.board->isOpen);
}

TEST("device_identification", firmware_version_5_or_later) {
    for (uint8_t major : {uint8_t(0x05), uint8_t(0x06), uint8_t(0x0F)}) {
        Fixture f(false);
        f.board->fwReply = {0x76, major, 0x00, 0x00, 0x00, 0x00, 0x0D};
        f.connect();
        CHECK(f.mcr->isInitialized());
    }
    for (uint8_t major : {uint8_t(0x00), uint8_t(0x03), uint8_t(0x04)}) {
        Fixture f(false);
        f.board->fwReply = {0x76, major, 0x01, 0x02, 0x03, 0x04, 0x0D};
        f.connect();
        CHECK(!f.mcr->isInitialized());
        CHECK(!f.board->isOpen);                         // port released after a failed identification
    }
}

TEST("device_identification", other_device_reply_is_rejected) {
    for (auto reply : std::vector<std::vector<uint8_t>>{
             {0x76, 0x00, 0x0D},                              // short reply
             {0x41, 0x05, 0x01, 0x02, 0x03, 0x04, 0x0D},      // wrong first byte
             {0x76, 0x05, 0x01, 0x02, 0x03, 0x04, 0x00},      // wrong last byte
             {0x76, 0x05, 0x01, 0x02, 0x03, 0x04, 0x05, 0x0D},// 8 bytes
             {'O', 'K', '\r', '\n'},                          // text (modem, other USB serial device)
             {0x0D}}) {
        Fixture f(false);
        f.board->fwReply = reply;
        f.connect();
        CHECK(!f.mcr->isInitialized());
        CHECK(!f.board->isOpen);
    }
}

TEST("device_identification", no_reply_is_rejected) {
    Fixture f(false);
    f.board->fwReply = {};
    f.connect();
    CHECK(!f.mcr->isInitialized());
    CHECK(!f.board->isOpen);
}

TEST("device_identification", firmware_reply_with_0x0D_data_byte) {
    Fixture f(false);
    f.board->fwReply = {0x76, 0x05, 0x0D, 0x02, 0x03, 0x04, 0x0D};   // firmware 5.13.2.3.4
    f.connect();
    CHECK(f.mcr->isInitialized());
    CHECK_EQ(f.mcr->readFWRevision(), std::string("5.D.2.3.4"));
}

TEST("device_identification", only_firmware_request_before_identification) {
    for (auto reply : std::vector<std::vector<uint8_t>>{{}, {0x41, 0x0D}, {0x76, 0x04, 0, 0, 0, 0, 0x0D}}) {
        Fixture f(false);
        f.board->fwReply = reply;
        f.connect();
        CHECK_EQ(f.board->written.size(), size_t(1));
        if (!f.board->written.empty()) CHECK_EQ(f.board->written[0], FW_REQUEST);
    }
}

TEST("device_identification", no_commands_after_failed_identification) {
    Fixture f(false);
    f.board->fwReply = {0x41, 0x05, 0x01, 0x02, 0x03, 0x04, 0x0D};
    f.connect();
    f.board->clear();
    f.board->isOpen = true;                              // even if the port were still open
    CHECK(!f.mcr->focusInit(8390, 7959, true));
    CHECK_EQ(f.mcr->readBoardSN(), std::string(""));
    CHECK_EQ(f.mcr->readFWRevision(), std::string(""));
    CHECK(!f.mcr->checkBoardCommunication());
    CHECK(!std::get<0>(f.mcr->focus.readMotorSetup()));
    CHECK(f.board->written.empty());
}

TEST("device_identification", port_open_failure) {
    Fixture f(false);
    f.board->failOpen = true;
    f.connect();
    CHECK(!f.mcr->isInitialized());
    CHECK(!f.mcr->focusInit(8390, 7959, false));
    CHECK(f.board->written.empty());
}

TEST("device_identification", close_releases_port_and_motors) {
    Fixture f;
    f.initMotors();
    f.mcr->close();
    CHECK(!f.board->isOpen);
    CHECK(!f.mcr->isInitialized());
    CHECK(!f.mcr->focus.moveAbs(100));
    CHECK(!f.mcr->focus.initialized);
    CHECK(f.board->written.empty());
    f.mcr->close();                                      // second close is harmless
    CHECK_EQ(f.board->closeCount, 1);
}
