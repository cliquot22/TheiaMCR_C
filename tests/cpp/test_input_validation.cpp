// Input validation (CRA SW-01; Python tests/test_input_validation.py)
// Every public function is called with min, max, out-of-range, negative and extreme (INT_MIN / INT_MAX) values.
// Invalid values must be rejected with the documented error value before a command is built: nothing is
// written to the port.
//
// Python tests not needed in C++: wrong-type arguments (str, None, float, NaN, list) and moveAbs float
// rounding.  The C++ compiler only accepts int / bool arguments, so these calls can't be made.
#include "TestHarness.h"

#include <climits>

using namespace TheiaMCR;

namespace {
    const int EXTREMES[] = {INT_MIN, INT_MIN + 1, -70000, -65536, INT_MAX - 1, INT_MAX, 65536, 70000};
}

// ================================================================ motor init
TEST("input_validation", motor_init_rejects_invalid_parameters) {
    Fixture f;
    f.board->clear();
    CHECK(!f.mcr->focusInit(-1, 0, true));
    CHECK(!f.mcr->focusInit(70000, 100, true));     // steps does not fit in 2 bytes
    CHECK(!f.mcr->focusInit(8390, 9000, true));     // pi > steps
    CHECK(!f.mcr->focusInit(8390, -5, true));
    CHECK(!f.mcr->focusInit(8390, 7959, true, -1)); // accel
    CHECK(!f.mcr->focusInit(8390, 7959, true, 0, 0));      // homing speed 0
    CHECK(!f.mcr->focusInit(8390, 7959, true, 0, -50));
    CHECK(!f.mcr->focusInit(8390, 7959, true, 0, 199));
    CHECK(!f.mcr->focusInit(8390, 7959, true, 0, 2001));
    CHECK(!f.mcr->zoomInit(3227, 4000, true));
    CHECK(!f.mcr->irisInit(-75, true));
    CHECK(!f.mcr->irisInit(75, true, 201));
    CHECK(!f.mcr->irisInit(75, true, 0));
    CHECK(f.board->written.empty());
    CHECK(!f.mcr->focus.initialized);
    CHECK(!f.mcr->zoom.initialized);
    CHECK(!f.mcr->iris.initialized);
}

TEST("input_validation", focusInit_boundaries) {
    Fixture f;
    f.board->clear();
    // steps 0~65535, pi 0~steps, accel 0~65535, homingSpeed 200~2000 or -1 (default)
    CHECK(f.mcr->focusInit(65535, 65535, false));
    CHECK(!f.mcr->focusInit(65536, 0, false));
    CHECK(f.mcr->focusInit(0, 0, false));
    CHECK(f.mcr->focusInit(8390, 0, false));
    CHECK(f.mcr->focusInit(8390, 8390, false));
    CHECK(!f.mcr->focusInit(8390, 8391, false));
    CHECK(!f.mcr->focusInit(8390, -1, false));
    CHECK(f.mcr->focusInit(8390, 7959, false, 65535));
    CHECK(!f.mcr->focusInit(8390, 7959, false, 65536));
    CHECK(f.mcr->focusInit(8390, 7959, false, 0, 200));
    CHECK(f.mcr->focusInit(8390, 7959, false, 0, 2000));
    CHECK(f.mcr->focusInit(8390, 7959, false, 0, -1));
    CHECK_EQ(f.mcr->focus.homingSpeed, 1200);       // -1 = default speed
    CHECK(!f.mcr->focusInit(8390, 7959, false, 0, -2));
    for (int v : EXTREMES) {
        CHECK(!f.mcr->focusInit(v, 0, false));
        CHECK(!f.mcr->focusInit(8390, v, false));
        CHECK(!f.mcr->focusInit(8390, 7959, false, v));
        CHECK(!f.mcr->focusInit(8390, 7959, false, 0, v));
        CHECK(!f.mcr->zoomInit(v, 0, false));
        CHECK(!f.mcr->zoomInit(3227, v, false));
        CHECK(!f.mcr->irisInit(v, false));
        CHECK(!f.mcr->irisInit(75, false, v));
    }
    CHECK(f.board->written.empty());
}

TEST("input_validation", irisInit_homing_speed_boundaries) {
    Fixture f;
    f.board->clear();
    CHECK(!f.mcr->irisInit(75, false, 9));
    CHECK(f.mcr->irisInit(75, false, 10));
    CHECK(f.mcr->irisInit(75, false, 200));
    CHECK(!f.mcr->irisInit(75, false, 201));
    CHECK(f.mcr->irisInit(75, false, -1));
    CHECK_EQ(f.mcr->iris.homingSpeed, 100);         // default iris speed
    CHECK(f.board->written.empty());
}

TEST("input_validation", motor_init_valid) {
    Fixture f;
    CHECK(f.mcr->focusInit(8390, 7959, true, 0, 2000));
    CHECK_EQ(f.mcr->focus.homingSpeed, 2000);
    CHECK_EQ(f.mcr->focus.currentStep, 7959);
    CHECK(f.mcr->irisInit(75, false, 10));
    CHECK_EQ(f.mcr->iris.homingSpeed, 10);
}

TEST("input_validation", failed_init_keeps_existing_motor) {
    Fixture f;
    CHECK(f.mcr->focusInit(8390, 7959, false));
    f.mcr->focus.currentStep = 4000;
    CHECK(!f.mcr->focusInit(8390, 9000, false));    // rejected: the motor set-up is not changed
    CHECK(f.mcr->focus.initialized);
    CHECK_EQ(f.mcr->focus.maxSteps, 8390);
    CHECK_EQ(f.mcr->focus.PIStep, 7959);
    CHECK_EQ(f.mcr->focus.currentStep, 4000);
}

TEST("input_validation", init_before_board_initialized_fails) {
    Fixture f(false);
    f.board->fwReply = {};
    f.connect();
    f.board->clear();
    CHECK(!f.mcr->focusInit(8390, 7959, false));
    CHECK(!f.mcr->zoomInit(3227, 3119, false));
    CHECK(!f.mcr->irisInit(75, false));
    CHECK(!f.mcr->IRCInit());
    CHECK(f.board->written.empty());
}

// ================================================================ moveAbs
TEST("input_validation", moveAbs_range_0_to_10000) {
    Fixture f;
    f.initMotors();
    CHECK(!f.mcr->focus.moveAbs(-1));
    CHECK(!f.mcr->focus.moveAbs(-2000));
    CHECK(!f.mcr->focus.moveAbs(10001));
    CHECK(!f.mcr->focus.moveAbs(70000));
    CHECK(!f.mcr->zoom.moveAbs(-1));
    CHECK(!f.mcr->zoom.moveAbs(10001));
    CHECK(!f.mcr->iris.moveAbs(-1));
    CHECK(!f.mcr->iris.moveAbs(10001));
    for (int v : EXTREMES) {
        CHECK(!f.mcr->focus.moveAbs(v));
        CHECK(!f.mcr->zoom.moveAbs(v));
        CHECK(!f.mcr->iris.moveAbs(v));
    }
    CHECK(f.board->written.empty());

    CHECK(f.mcr->focus.moveAbs(0));
    CHECK(f.mcr->focus.moveAbs(10000));
    CHECK_EQ(f.mcr->focus.currentStep, 10000);
}

TEST("input_validation", moveAbs_command_bytes) {
    Fixture f;
    f.initMotors();
    CHECK(f.mcr->focus.moveAbs(10000));
    auto moves = f.board->motionCommands();
    CHECK_EQ(moves.size(), size_t(1));
    // 0x73 absolute move, focus, |PI 7959 - 10000| = 2041 = 0x07F9, speed 1200 = 0x04B0
    std::vector<uint8_t> expected = {0x73, 0x01, 0x07, 0xF9, 0x01, 0x04, 0xB0, 0x0D};
    if (!moves.empty()) CHECK_EQ(moves[0], expected);
}

TEST("input_validation", moveAbs_speed_argument_checked) {
    Fixture f;
    f.initMotors();
    for (int bad : {-1, 199, 2001, 70000, INT_MIN, INT_MAX}) {
        CHECK(!f.mcr->focus.moveAbs(100, bad));
        CHECK(!f.mcr->zoom.moveAbs(100, bad));
    }
    for (int bad : {-1, 9, 201, INT_MIN, INT_MAX})
        CHECK(!f.mcr->iris.moveAbs(10, bad));
    CHECK(f.board->written.empty());
    CHECK(f.mcr->focus.moveAbs(100, 200));
    CHECK(f.mcr->focus.moveAbs(100, 2000));
    CHECK(f.mcr->iris.moveAbs(10, 10));
    CHECK(f.mcr->iris.moveAbs(10, 200));
}

TEST("input_validation", moveAbs_not_supported_by_IRC) {
    Fixture f;
    f.initMotors();
    CHECK(!f.mcr->IRC.moveAbs(10));
    CHECK(!f.mcr->IRC.moveRel(10));
    CHECK(!f.mcr->IRC.home());
    CHECK(f.board->written.empty());
}

// ================================================================ moveRel
TEST("input_validation", moveRel_zero_is_no_move) {
    Fixture f;
    f.initMotors();
    CHECK(f.mcr->focus.moveRel(0));
    CHECK(f.mcr->iris.moveRel(0));
    CHECK(f.mcr->zoom.moveRel(0, 0, false));
    CHECK(f.board->written.empty());
    CHECK_EQ(f.mcr->focus.currentStep, 0);
}

TEST("input_validation", moveRel_range) {
    Fixture f;
    f.initMotors();
    CHECK(!f.mcr->focus.moveRel(10001));
    CHECK(!f.mcr->focus.moveRel(-10001));
    CHECK(!f.mcr->focus.moveRel(70000));
    CHECK(!f.mcr->focus.moveRel(100, -5));
    CHECK(!f.mcr->iris.moveRel(10001));
    CHECK(!f.mcr->iris.moveRel(-10001));
    for (int v : EXTREMES) {                        // INT_MIN: no std::abs overflow, rejected first
        CHECK(!f.mcr->focus.moveRel(v));
        CHECK(!f.mcr->zoom.moveRel(v, 0, false));
        CHECK(!f.mcr->iris.moveRel(v));
        CHECK(!f.mcr->focus.moveRel(10, v));
    }
    CHECK(f.board->written.empty());

    CHECK(f.mcr->focus.moveRel(10000));             // with backlash overshoot (fits in 2 bytes)
    CHECK(f.mcr->focus.moveRel(-10000));
    for (auto& c : f.board->motionCommands()) {
        int steps = (c[2] << 8) | c[3];
        CHECK(steps <= 10000 + 60);
    }
}

TEST("input_validation", moveRel_range_with_limits_off) {
    Fixture f;
    f.initMotors();
    CHECK(f.mcr->focus.setRespectLimits(false));
    f.board->clear();
    CHECK(!f.mcr->focus.moveRel(10001));
    CHECK(!f.mcr->focus.moveRel(-10001));
    CHECK(f.board->written.empty());
    CHECK(f.mcr->focus.moveRel(10000, 0, false));
}

TEST("input_validation", moves_before_init_do_nothing) {
    Fixture f;
    f.board->clear();
    CHECK(!f.mcr->focus.moveAbs(100));
    CHECK(!f.mcr->focus.moveRel(100));
    CHECK(!f.mcr->focus.home());
    CHECK(!f.mcr->iris.moveAbs(10));
    CHECK(!f.mcr->iris.home());
    CHECK_EQ(f.mcr->IRC.state(1), 0);
    CHECK(!f.mcr->zoom.setRespectLimits(false));
    CHECK(!f.mcr->focus.writeMotorSetup(true, false, 8390, 100, 1500));
    CHECK(f.board->written.empty());
}

// ================================================================ speeds
TEST("input_validation", setMotorSpeed_range) {
    Fixture f;
    f.initMotors();
    for (int bad : {0, -1, -1200, 199, 2001, 70000, INT_MIN, INT_MAX}) {
        CHECK_EQ(f.mcr->focus.setMotorSpeed(bad), -1);
        CHECK_EQ(f.mcr->zoom.setMotorSpeed(bad), -1);
    }
    CHECK_EQ(f.mcr->focus.currentSpeed, 1200);      // unchanged
    for (int bad : {0, -1, 9, 201, INT_MIN, INT_MAX})
        CHECK_EQ(f.mcr->iris.setMotorSpeed(bad), -1);
    CHECK_EQ(f.mcr->iris.currentSpeed, 100);
    CHECK_EQ(f.mcr->IRC.setMotorSpeed(1000), -1);   // IRC speed is fixed

    CHECK_EQ(f.mcr->focus.setMotorSpeed(200), 0);
    CHECK_EQ(f.mcr->focus.setMotorSpeed(2000), 0);
    CHECK_EQ(f.mcr->focus.currentSpeed, 2000);
    CHECK_EQ(f.mcr->zoom.setMotorSpeed(200), 0);
    CHECK_EQ(f.mcr->iris.setMotorSpeed(10), 0);
    CHECK_EQ(f.mcr->iris.setMotorSpeed(200), 0);
    CHECK(f.board->written.empty());                // speed is stored, nothing is sent
}

TEST("input_validation", setHomingSpeed_range) {
    Fixture f;
    f.initMotors();
    for (int bad : {0, -1, 199, 2001, INT_MIN, INT_MAX}) {
        CHECK_EQ(f.mcr->focus.setHomingSpeed(bad), -1);
        CHECK_EQ(f.mcr->zoom.setHomingSpeed(bad), -1);
    }
    CHECK_EQ(f.mcr->zoom.homingSpeed, 1200);        // unchanged
    for (int bad : {0, -1, 9, 201, INT_MIN, INT_MAX})
        CHECK_EQ(f.mcr->iris.setHomingSpeed(bad), -1);
    CHECK_EQ(f.mcr->IRC.setHomingSpeed(1000), -1);
    CHECK_EQ(f.mcr->focus.setHomingSpeed(200), 0);
    CHECK_EQ(f.mcr->focus.setHomingSpeed(2000), 0);
    CHECK_EQ(f.mcr->iris.setHomingSpeed(10), 0);
    CHECK_EQ(f.mcr->iris.setHomingSpeed(200), 0);
    CHECK(f.board->written.empty());
}

// ================================================================ IRC state, respect limits
TEST("input_validation", IRC_state_range) {
    Fixture f;
    f.initMotors();
    for (int bad : {0, -1, 3, 99, INT_MIN, INT_MAX})
        CHECK_EQ(f.mcr->IRC.state(bad), 0);
    CHECK(f.board->written.empty());
    CHECK_EQ(f.mcr->IRC.state(1), 1);
    CHECK_EQ(f.mcr->IRC.state(2), 2);
    CHECK_EQ(f.board->motionCommands().size(), size_t(2));
    CHECK_EQ(f.mcr->focus.state(1), 0);             // not the IRC motor
    CHECK_EQ(f.mcr->iris.state(1), 0);
}

TEST("input_validation", setRespectLimits_only_focus_zoom) {
    Fixture f;
    f.initMotors();
    f.mcr->iris.respectLimits = true;
    CHECK(!f.mcr->iris.setRespectLimits(false));
    CHECK(f.mcr->iris.respectLimits);               // unchanged
    CHECK(!f.mcr->IRC.setRespectLimits(false));
    CHECK(f.board->written.empty());
    CHECK(f.mcr->zoom.setRespectLimits(false));
    CHECK(f.mcr->zoom.setRespectLimits(true));
}

// ================================================================ writeMotorSetup (EEPROM write)
TEST("input_validation", writeMotorSetup_validates_before_eeprom_write) {
    Fixture f;
    f.initMotors();
    CHECK(!f.mcr->focus.writeMotorSetup(true, false, 0, 100, 1500));
    CHECK(!f.mcr->focus.writeMotorSetup(true, false, 70000, 100, 1500));
    CHECK(!f.mcr->focus.writeMotorSetup(true, false, 8390, -1, 1500));
    CHECK(!f.mcr->focus.writeMotorSetup(true, false, 8390, 0, 1500));
    CHECK(!f.mcr->focus.writeMotorSetup(true, false, 8390, 100, 0));
    CHECK(!f.mcr->focus.writeMotorSetup(true, false, 8390, 100, 65536));
    for (int v : EXTREMES) {
        CHECK(!f.mcr->focus.writeMotorSetup(true, false, v, 100, 1500));
        CHECK(!f.mcr->focus.writeMotorSetup(true, false, 8390, v, 1500));
        CHECK(!f.mcr->focus.writeMotorSetup(true, false, 8390, 100, v));
    }
    CHECK(f.board->written.empty());
}

TEST("input_validation", writeMotorSetup_accepts_valid_values) {
    Fixture f;
    f.initMotors();
    CHECK(f.mcr->focus.writeMotorSetup(true, false, 1, 1, 1));
    CHECK(f.mcr->focus.writeMotorSetup(false, true, 65535, 65535, 65535));
    CHECK_EQ(f.board->countCommand(0x63), size_t(2));
    std::vector<uint8_t> expected = {0x63, 0x01, 0x00, 0x00, 0x01, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0x0D};
    CHECK_EQ(f.board->written.back(), expected);
}

TEST("input_validation", long_port_name_is_handled) {
    // the port name is caller text: a very long name must not crash or fill the log
    Fixture f(false);
    f.connect(std::string(100000, 'x'));
    CHECK(f.mcr->isInitialized());                  // the mock board ignores the name
    f.mcr->close();
}
