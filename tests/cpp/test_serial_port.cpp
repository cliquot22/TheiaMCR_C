// The real serial port class (SimpleSerial) (CRA SW-10, SW-16)
//   - a missing port or a device that is not a serial port fails to open with an error, no crash
//   - Linux/macOS: the port is opened for exclusive use (a second open of the same port fails)
//   - Linux/macOS: end-to-end test through a pseudo terminal with a simulated board (raw byte transfer:
//     0x0D, 0x11 and 0x13 data bytes are not changed by the terminal settings), and a board that is
//     unplugged during a command
#include "TestHarness.h"
#include "SimpleSerial.h"

#include <atomic>
#include <thread>

#ifndef _WIN32
#include <fcntl.h>
#include <poll.h>
#include <stdlib.h>
#include <unistd.h>
#endif

using namespace TheiaMCR;

TEST("serial_port", missing_port_fails_cleanly) {
#ifdef _WIN32
    const std::string port = "COM250";
#else
    const std::string port = "/dev/ttyTheiaMCR-does-not-exist";
#endif
    SimpleSerial s;
    CHECK(!s.open(port));
    CHECK(!s.lastError().empty());
    CHECK(!s.isOpen());
    std::vector<uint8_t> data;
    CHECK_EQ(s.write({0x76, 0x0D}), -1);
    CHECK_EQ(s.read(data, 10, 10), -1);
    CHECK_EQ(s.inWaiting(), -1);
    s.close();                                          // harmless
    CHECK(!s.open(""));
    CHECK_EQ(s.lastError(), std::string("port name is empty"));

    MCRControl mcr(port, false);
    Fixture::quietLog();
    CHECK(!mcr.isInitialized());
    CHECK(!mcr.focusInit(8390, 7959, false));
    mcr.close();
}

TEST("serial_port", device_that_is_not_a_serial_port) {
#ifdef _WIN32
    const std::string device = "NUL";
#else
    const std::string device = "/dev/null";
#endif
    SimpleSerial s;
    CHECK(!s.open(device));
    CHECK_EQ(s.lastError(), std::string("not a serial port"));
    CHECK(!s.isOpen());
}

#ifndef _WIN32
namespace {
    // Simulated MCR board on the master side of a pseudo terminal; the library opens the slave side.
    struct PtyBoard {
        int master = -1;
        std::string slave;
        std::atomic<bool> stop{false};
        std::atomic<int> commands{0};
        std::thread thread;
        std::vector<uint8_t> fwReply = {0x76, 0x05, 0x0D, 0x11, 0x13, 0x0A, 0x0D};   // FW 5.D.11.13.A
        std::vector<uint8_t> snReply = {0x79, 0x05, 0x50, 0x00, 0x11, 0x13, 0x0D, 0x0D};

        bool start() {
            master = posix_openpt(O_RDWR | O_NOCTTY);
            if (master < 0 || grantpt(master) != 0 || unlockpt(master) != 0) return false;
            slave = ptsname(master);
            thread = std::thread([this] { run(); });
            return true;
        }
        void run() {
            uint8_t buf[256];
            while (!stop) {
                struct pollfd p{master, POLLIN, 0};
                if (poll(&p, 1, 20) <= 0 || !(p.revents & POLLIN)) continue;
                ssize_t n = ::read(master, buf, sizeof(buf));
                if (n <= 0) continue;
                ++commands;
                std::vector<uint8_t> reply;
                switch (buf[0]) {
                    case 0x76: reply = fwReply; break;
                    case 0x79: reply = snReply; break;
                    case 0x62: case 0x66: case 0x73: reply = {0x74, 0x00, 0x0D}; break;
                    default: reply = {buf[0], 0x00, 0x0D};
                }
                if (::write(master, reply.data(), reply.size()) < 0) break;
            }
        }
        void unplug() {                                 // the device disappears
            stop = true;
            if (thread.joinable()) thread.join();
            if (master >= 0) ::close(master);
            master = -1;
        }
        ~PtyBoard() { unplug(); }
    };
}

TEST("serial_port", same_port_cannot_be_opened_twice) {
    int master = posix_openpt(O_RDWR | O_NOCTTY);
    CHECK(master >= 0);
    if (master < 0) return;
    grantpt(master);
    unlockpt(master);
    std::string slave = ptsname(master);

    SimpleSerial first, second;
    CHECK(first.open(slave));
    CHECK(!second.open(slave));                         // same process
    CHECK_EQ(second.lastError(), std::string("port is already in use"));

    // a second MCRControl on the same port fails to open it
    MCRControl mcr(slave, false);
    Fixture::quietLog();
    CHECK(!mcr.isInitialized());

    first.close();
    CHECK(second.open(slave));                          // free again after close
    second.close();
    ::close(master);
}

TEST("serial_port", pty_board_end_to_end) {
    PtyBoard board;
    CHECK(board.start());
    MCRControl mcr(board.slave, false);
    Fixture::quietLog();
    CHECK(mcr.isInitialized());                         // FW reply with 0x0D / 0x11 / 0x13 / 0x0A data bytes
    CHECK_EQ(mcr.readFWRevision(), std::string("5.D.11.13.A"));
    CHECK_EQ(mcr.readBoardSN(), std::string("055-11130d"));
    CHECK(mcr.focusInit(8390, 7959, true));             // homing move
    CHECK(mcr.focus.moveAbs(5000));
    CHECK(mcr.focus.moveRel(-13, 0, false));            // 13 = 0x0D steps
    CHECK_EQ(mcr.focus.currentStep, 4987);
    mcr.close();
}

TEST("serial_port", pty_board_unplugged_during_use) {
    PtyBoard board;
    CHECK(board.start());
    MCRControl mcr(board.slave, false);
    Fixture::quietLog();
    CHECK(mcr.isInitialized());
    CHECK(mcr.focusInit(8390, 7959, false));
    board.unplug();
    Stopwatch sw;
    CHECK(!mcr.focus.moveAbs(5000));                    // port error, not a ~12 s wait for the move reply
    CHECK_EQ(mcr.readBoardSN(), std::string(""));
    CHECK(!mcr.checkBoardCommunication());
    CHECK(sw.seconds() < 3.0);
    CHECK_EQ(mcr.focus.currentStep, 0);
    mcr.close();
}
#endif
