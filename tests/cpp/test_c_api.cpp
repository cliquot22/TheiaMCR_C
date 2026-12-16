// C interface (TheiaMCR_C.h) input validation and error handling (CRA SW-01, SW-02)
//   - NULL handles / buffers and invalid buffer sizes return the documented error value (0)
//   - strings are cut to the caller's buffer size and always NUL-terminated; no write past the buffer
//   - no C++ exception crosses the C interface
//   - the same range checks as the C++ API apply (nothing is written to the port for invalid values)
#include "TestHarness.h"
#include "TheiaMCR_C.h"

#include <climits>
#include <cstring>
#include <new>

using namespace TheiaMCR;

namespace {
    // a C handle for an MCRControl on the mock board (the C API uses the MCRControl object as its handle)
    struct CFixture {
        std::shared_ptr<MockBoardState> board = std::make_shared<MockBoardState>();
        MCRControl* mcr = nullptr;
        MCRControlHandle h = nullptr;
        CFixture() {
            mcr = new MCRControl(std::make_unique<MockMCRBoard>(board), "MOCK", false);
            Fixture::quietLog();
            h = static_cast<MCRControlHandle>(mcr);
        }
        void initMotors() {
            CHECK(mcr->focusInit(8390, 7959, false));
            CHECK(mcr->zoomInit(3227, 3119, false));
            CHECK(mcr->irisInit(75, false));
            CHECK(mcr->IRCInit());
            board->clear();
        }
        ~CFixture() { MCR_Destroy(h); }
    };
}

TEST("c_api", null_arguments) {
    CHECK(MCR_Create(nullptr) == nullptr);
    CHECK(MCR_CreateEx(nullptr, 0, 0, 0) == nullptr);
    char buf[16] = "x";
    CHECK_EQ(MCR_IsInitialized(nullptr), 0);
    CHECK_EQ(MCR_ReadFWRevision(nullptr, buf, sizeof(buf)), 0);
    CHECK_EQ(MCR_ReadBoardSN(nullptr, buf, 0), 0);
    CHECK_EQ(MCR_Focus_MoveAbs(nullptr, 100, 0), 0);
    CHECK_EQ(MCR_Focus_MoveRel(nullptr, 100, 0), 0);
    CHECK_EQ(MCR_Zoom_MoveAbs(nullptr, 100, 0), 0);
    CHECK_EQ(MCR_Zoom_MoveRel(nullptr, 100, 0), 0);
    CHECK_EQ(MCR_Iris_MoveAbs(nullptr, 10, 0), 0);
    CHECK_EQ(MCR_Iris_MoveRel(nullptr, 10, 0), 0);
    CHECK_EQ(MCR_Focus_GetCurrentStep(nullptr), 0);
    CHECK_EQ(MCR_Zoom_GetCurrentStep(nullptr), 0);
    CHECK_EQ(MCR_Iris_GetCurrentStep(nullptr), 0);
    CHECK_EQ(MCR_IRC_SetState(nullptr, 1), 0);
    CHECK_EQ(MCR_FocusInit(nullptr, 8390, 7959, 0, 0, -1), 0);
    CHECK_EQ(MCR_ZoomInit(nullptr, 3227, 3119, 0, 0, -1), 0);
    CHECK_EQ(MCR_IrisInit(nullptr, 75, 0, -1), 0);
    CHECK_EQ(MCR_IRCInit(nullptr), 0);
    CHECK_EQ(MCR_Focus_Home(nullptr), 0);
    CHECK_EQ(MCR_Zoom_Home(nullptr), 0);
    CHECK_EQ(MCR_Iris_Home(nullptr), 0);
    MCR_Destroy(nullptr);
    CHECK_EQ(std::string(buf), std::string("x"));       // buffer not touched
}

TEST("c_api", create_with_missing_port) {
#ifdef _WIN32
    const char* port = "COM250";
#else
    const char* port = "/dev/ttyTheiaMCR-does-not-exist";
#endif
    MCRControlHandle h = MCR_CreateEx(port, 0, 0, 0);
    Fixture::quietLog();
    CHECK(h != nullptr);
    CHECK_EQ(MCR_IsInitialized(h), 0);
    CHECK_EQ(MCR_Focus_MoveAbs(h, 100, 0), 0);
    char buf[16];
    CHECK_EQ(MCR_ReadBoardSN(h, buf, sizeof(buf)), 0);
    CHECK_EQ(std::string(buf), std::string(""));
    MCR_Destroy(h);
    h = MCR_CreateEx("", 0, 0, 0);                      // empty port name: a handle that is not initialized
    Fixture::quietLog();
    CHECK(h != nullptr);
    CHECK_EQ(MCR_IsInitialized(h), 0);
    MCR_Destroy(h);
}

TEST("c_api", read_strings) {
    CFixture c;
    CHECK_EQ(MCR_IsInitialized(c.h), 1);
    char buf[32];
    CHECK_EQ(MCR_ReadFWRevision(c.h, buf, sizeof(buf)), 1);
    CHECK_EQ(std::string(buf), std::string("5.1.2.3.4"));
    CHECK_EQ(MCR_ReadBoardSN(c.h, buf, sizeof(buf)), 1);
    CHECK_EQ(std::string(buf), std::string("055-008095"));
}

TEST("c_api", string_buffer_sizes) {
    CFixture c;
    char buf[16];
    // too small: cut to fit, always NUL-terminated, no byte written past maxLen
    std::memset(buf, '#', sizeof(buf));
    CHECK_EQ(MCR_ReadBoardSN(c.h, buf, 4), 1);
    CHECK_EQ(std::string(buf), std::string("055"));
    for (size_t i = 4; i < sizeof(buf); ++i) CHECK_EQ(buf[i], '#');
    std::memset(buf, '#', sizeof(buf));
    CHECK_EQ(MCR_ReadFWRevision(c.h, buf, 1), 1);
    CHECK_EQ(buf[0], '\0');
    CHECK_EQ(buf[1], '#');
    // invalid sizes: error, buffer not touched
    std::memset(buf, '#', sizeof(buf));
    CHECK_EQ(MCR_ReadBoardSN(c.h, buf, 0), 0);
    CHECK_EQ(MCR_ReadBoardSN(c.h, buf, -1), 0);
    CHECK_EQ(MCR_ReadFWRevision(c.h, buf, INT_MIN), 0);
    CHECK_EQ(MCR_ReadFWRevision(c.h, nullptr, 16), 0);
    CHECK_EQ(buf[0], '#');
    // read error: empty string and 0
    c.board->snReply = {0x79, 0x0D};
    std::memset(buf, '#', sizeof(buf));
    CHECK_EQ(MCR_ReadBoardSN(c.h, buf, sizeof(buf)), 0);
    CHECK_EQ(buf[0], '\0');
}

TEST("c_api", moves_validated) {
    CFixture c;
    CHECK_EQ(MCR_Focus_MoveAbs(c.h, 100, 0), 0);        // motor not initialized
    c.initMotors();
    for (int bad : {-1, 10001, INT_MIN, INT_MAX}) {
        CHECK_EQ(MCR_Focus_MoveAbs(c.h, bad, 0), 0);
        CHECK_EQ(MCR_Zoom_MoveAbs(c.h, bad, 0), 0);
        CHECK_EQ(MCR_Iris_MoveAbs(c.h, bad, 0), 0);
    }
    for (int bad : {-10001, 10001, INT_MIN, INT_MAX}) {
        CHECK_EQ(MCR_Focus_MoveRel(c.h, bad, 0), 0);
        CHECK_EQ(MCR_Zoom_MoveRel(c.h, bad, 0), 0);
        CHECK_EQ(MCR_Iris_MoveRel(c.h, bad, 0), 0);
    }
    for (int bad : {-1, 199, 2001, INT_MIN, INT_MAX}) {
        CHECK_EQ(MCR_Focus_MoveAbs(c.h, 100, bad), 0);
        CHECK_EQ(MCR_Zoom_MoveRel(c.h, -10, bad), 0);
    }
    CHECK_EQ(MCR_Iris_MoveAbs(c.h, 10, 201), 0);
    CHECK(c.board->written.empty());

    CHECK_EQ(MCR_Focus_MoveAbs(c.h, 4000, 0), 1);
    CHECK_EQ(MCR_Focus_GetCurrentStep(c.h), 4000);
    CHECK_EQ(MCR_Zoom_MoveRel(c.h, -100, 1500), 1);
    CHECK_EQ(MCR_Zoom_GetCurrentStep(c.h), -100);
    CHECK_EQ(MCR_Iris_MoveAbs(c.h, 20, 0), 1);
    CHECK_EQ(MCR_Iris_GetCurrentStep(c.h), 20);
    CHECK_EQ(MCR_Iris_MoveRel(c.h, 0, 0), 1);
}

TEST("c_api", motor_init_validated) {
    // invalid init values: rejected, nothing written to the board, the motors stay uninitialized
    CFixture c;
    c.board->clear();                                          // FW check when the board was opened
    for (int bad : {-1, 65536, INT_MIN, INT_MAX}) {
        CHECK_EQ(MCR_FocusInit(c.h, bad, 0, 0, 0, -1), 0);
        CHECK_EQ(MCR_ZoomInit(c.h, bad, 0, 0, 0, -1), 0);
        CHECK_EQ(MCR_IrisInit(c.h, bad, 0, -1), 0);
    }
    CHECK_EQ(MCR_FocusInit(c.h, 8390, 8391, 0, 0, -1), 0);     // pi > steps
    CHECK_EQ(MCR_ZoomInit(c.h, 3227, -1, 0, 0, -1), 0);
    CHECK_EQ(MCR_FocusInit(c.h, 8390, 7959, 0, -1, -1), 0);    // accel
    for (int bad : {0, 199, 2001, INT_MIN, INT_MAX})
        CHECK_EQ(MCR_FocusInit(c.h, 8390, 7959, 0, 0, bad), 0);  // homingSpeed
    CHECK_EQ(MCR_IrisInit(c.h, 75, 0, 201), 0);
    CHECK(c.board->written.empty());
    CHECK_EQ(MCR_Focus_Home(c.h), 0);                         // not initialized
    CHECK_EQ(MCR_Focus_MoveAbs(c.h, 100, 0), 0);
    CHECK(c.board->written.empty());
}

TEST("c_api", motor_init_and_home) {
    // a C caller can initialize, home and move every motor
    CFixture c;
    c.board->clear();
    CHECK_EQ(MCR_FocusInit(c.h, 8390, 7959, 0, 0, -1), 1);    // no move
    CHECK(c.board->written.empty());
    CHECK_EQ(MCR_ZoomInit(c.h, 3227, 3119, 1, 0, 800), 1);    // homes now
    CHECK(!c.board->written.empty());
    CHECK_EQ(MCR_Zoom_GetCurrentStep(c.h), 3119);
    CHECK_EQ(MCR_IrisInit(c.h, 75, 1, -1), 1);
    CHECK_EQ(MCR_Iris_GetCurrentStep(c.h), 0);
    CHECK_EQ(MCR_IRCInit(c.h), 1);

    CHECK_EQ(MCR_Focus_Home(c.h), 1);
    CHECK_EQ(MCR_Focus_GetCurrentStep(c.h), 7959);
    CHECK_EQ(MCR_Focus_MoveAbs(c.h, 4000, 0), 1);
    CHECK_EQ(MCR_Focus_GetCurrentStep(c.h), 4000);
    CHECK_EQ(MCR_Zoom_MoveRel(c.h, -100, 0), 1);
    CHECK_EQ(MCR_Zoom_Home(c.h), 1);
    CHECK_EQ(MCR_Zoom_GetCurrentStep(c.h), 3119);
    CHECK_EQ(MCR_Iris_MoveAbs(c.h, 40, 0), 1);
    CHECK_EQ(MCR_Iris_Home(c.h), 1);
    CHECK_EQ(MCR_Iris_GetCurrentStep(c.h), 0);
    CHECK_EQ(MCR_IRC_SetState(c.h, 2), 2);
}

TEST("c_api", motor_init_board_not_initialized) {
    MCRControlHandle h = MCR_CreateEx("", 0, 0, 0);
    Fixture::quietLog();
    CHECK_EQ(MCR_FocusInit(h, 8390, 7959, 0, 0, -1), 0);
    CHECK_EQ(MCR_ZoomInit(h, 3227, 3119, 0, 0, -1), 0);
    CHECK_EQ(MCR_IrisInit(h, 75, 0, -1), 0);
    CHECK_EQ(MCR_IRCInit(h), 0);
    CHECK_EQ(MCR_Focus_Home(h), 0);
    MCR_Destroy(h);
}

TEST("c_api", IRC_state) {
    CFixture c;
    c.initMotors();
    for (int bad : {0, 3, -1, INT_MIN, INT_MAX}) CHECK_EQ(MCR_IRC_SetState(c.h, bad), 0);
    CHECK(c.board->written.empty());
    CHECK_EQ(MCR_IRC_SetState(c.h, 1), 1);
    CHECK_EQ(MCR_IRC_SetState(c.h, 2), 2);
}

TEST("c_api", move_error_returns_0) {
    CFixture c;
    c.initMotors();
    c.board->replyOverride = [](const std::vector<uint8_t>& cmd) -> std::optional<std::vector<uint8_t>> {
        if (isMotionCommand(cmd)) return std::vector<uint8_t>{0x74, 0x01, 0x0D};
        return std::nullopt;
    };
    CHECK_EQ(MCR_Focus_MoveAbs(c.h, 4000, 0), 0);
    CHECK_EQ(MCR_Focus_GetCurrentStep(c.h), 0);
    CHECK_EQ(MCR_IRC_SetState(c.h, 2), 0);
}

TEST("c_api", no_exception_crosses_the_c_interface) {
    // the serial port (here the mock) throws: every C function returns its error value instead
    CFixture c;
    c.initMotors();
    c.board->replyOverride = [](const std::vector<uint8_t>&) -> std::optional<std::vector<uint8_t>> {
        throw std::bad_alloc();
    };
    char buf[16];
    CHECK_EQ(MCR_ReadFWRevision(c.h, buf, sizeof(buf)), 0);
    CHECK_EQ(MCR_ReadBoardSN(c.h, buf, sizeof(buf)), 0);
    CHECK_EQ(buf[0], '\0');
    CHECK_EQ(MCR_Focus_MoveAbs(c.h, 100, 0), 0);
    CHECK_EQ(MCR_Focus_MoveRel(c.h, -100, 0), 0);
    CHECK_EQ(MCR_Zoom_MoveAbs(c.h, 100, 0), 0);
    CHECK_EQ(MCR_Zoom_MoveRel(c.h, -100, 0), 0);
    CHECK_EQ(MCR_Iris_MoveAbs(c.h, 10, 0), 0);
    CHECK_EQ(MCR_Iris_MoveRel(c.h, 10, 0), 0);
    CHECK_EQ(MCR_IRC_SetState(c.h, 1), 0);
    CHECK_EQ(MCR_Focus_Home(c.h), 0);
    CHECK_EQ(MCR_Zoom_Home(c.h), 0);
    CHECK_EQ(MCR_Iris_Home(c.h), 0);
    CHECK_EQ(MCR_FocusInit(c.h, 8390, 7959, 1, 0, -1), 0);    // homing move throws
    CHECK_EQ(MCR_IrisInit(c.h, 75, 1, -1), 0);
    c.board->replyOverride = nullptr;
}

TEST("c_api", set_log_level_any_value) {
    for (int level : {-1, 0, 1, 2, 3, 4, 5, 6, INT_MIN, INT_MAX}) MCR_SetLogLevel(level);
    Fixture::quietLog();
    CHECK(true);
}
