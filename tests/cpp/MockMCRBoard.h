// Byte-level stand-in for the MCR board serial port used by the unit tests (C++ version of the Python
// TheiaMCR tests/mock_mcr_board.py).  The library code (sendCmd, reply parsing, command building) runs
// unchanged; only the serial port is replaced.  Every command written is recorded so the tests can check
// exactly what would be sent to the board.
//
// Failure simulation (all in MockBoardState):
//   unplugged       the USB cable is out: open/write/read/inWaiting fail like a real port
//   unplugOnCommand the cable is pulled right after this command is written (before the reply)
//   failWrite       write() fails / writes fewer bytes than requested (shortWrite)
//   failRead        read() reports a port error
//   replyDelayMs    the reply is only available after this delay (a slow board)
//   chatty          the board keeps sending data that was never requested
#ifndef MOCK_MCR_BOARD_H
#define MOCK_MCR_BOARD_H

#include "SerialPort.h"
#include <algorithm>
#include <chrono>
#include <deque>
#include <functional>
#include <memory>
#include <optional>
#include <string>
#include <thread>
#include <vector>

// firmware commands that move a motor (see the motor control documentation)
inline bool isMotionCommand(const std::vector<uint8_t>& cmd) {
    return !cmd.empty() && (cmd[0] == 0x62 || cmd[0] == 0x66 || cmd[0] == 0x73);
}

// Board state shared between the test and the mock (MCRControl owns the mock port object)
struct MockBoardState {
    std::vector<uint8_t> fwReply = {0x76, 0x05, 0x01, 0x02, 0x03, 0x04, 0x0D};   // firmware 5.1.2.3.4; empty = no reply
    std::vector<uint8_t> snReply = {0x79, 0x05, 0x50, 0x00, 0x00, 0x80, 0x95, 0x0D};  // SN 055-008095
    std::vector<uint8_t> motorSetupData = {0x00, 0x01, 0x00, 0x20, 0xC6, 0x00, 0x64, 0x05, 0xDC}; // stepper, wide/far stop, 8390 steps, 100-1500 pps
    // optional: return a reply for a command (overrides the normal reply)
    std::function<std::optional<std::vector<uint8_t>>(const std::vector<uint8_t>&)> replyOverride;

    // failure simulation
    bool failOpen = false;
    bool unplugged = false;
    std::function<bool(const std::vector<uint8_t>&)> unplugOnCommand;
    bool failWrite = false;
    bool shortWrite = false;
    bool failRead = false;
    int replyDelayMs = 0;
    bool chatty = false;

    bool isOpen = false;
    int openCount = 0;
    int closeCount = 0;
    std::vector<std::vector<uint8_t>> written;
    std::deque<uint8_t> pending;
    std::chrono::steady_clock::time_point replyTime{};

    std::vector<std::vector<uint8_t>> motionCommands() const {
        std::vector<std::vector<uint8_t>> out;
        for (auto& c : written) if (isMotionCommand(c)) out.push_back(c);
        return out;
    }
    size_t countCommand(uint8_t code) const {
        size_t n = 0;
        for (auto& c : written) if (!c.empty() && c[0] == code) ++n;
        return n;
    }
    void clear() { written.clear(); }
};

class MockMCRBoard : public ISerialPort {
public:
    explicit MockMCRBoard(std::shared_ptr<MockBoardState> s) : state(std::move(s)) {}

    bool open(const std::string&, int = 115200) override {
        if (state->failOpen || state->unplugged) return false;
        state->isOpen = true;
        state->openCount++;
        state->pending.clear();
        return true;
    }
    void close() override {
        if (state->isOpen) state->closeCount++;
        state->isOpen = false;
        state->pending.clear();
    }
    bool isOpen() const override { return state->isOpen; }

    int write(const std::vector<uint8_t>& data) override {
        if (!state->isOpen || state->unplugged || state->failWrite) return -1;
        state->written.push_back(data);
        if (state->shortWrite) return static_cast<int>(data.size() / 2);
        auto reply = makeReply(data);
        state->pending.assign(reply.begin(), reply.end());
        state->replyTime = std::chrono::steady_clock::now() + std::chrono::milliseconds(state->replyDelayMs);
        if (state->unplugOnCommand && state->unplugOnCommand(data)) state->unplugged = true;
        return static_cast<int>(data.size());
    }

    int read(std::vector<uint8_t>& data, size_t maxLen, int timeoutMs = 500) override {
        data.clear();
        if (!state->isOpen || state->unplugged || state->failRead) return -1;
        if (state->chatty) {
            for (size_t i = 0; i < maxLen; ++i) data.push_back(static_cast<uint8_t>(0x30 + (i % 10)));
            return static_cast<int>(data.size());
        }
        auto now = std::chrono::steady_clock::now();
        if (state->pending.empty() || now < state->replyTime) {
            // nothing to read yet: wait like a real port (up to the timeout or until the reply is ready)
            auto wait = std::chrono::milliseconds(std::max(timeoutMs, 1));
            if (!state->pending.empty())
                wait = std::min(wait, std::chrono::duration_cast<std::chrono::milliseconds>(state->replyTime - now)
                                          + std::chrono::milliseconds(1));
            std::this_thread::sleep_for(wait);
            if (state->pending.empty() || std::chrono::steady_clock::now() < state->replyTime) return 0;
        }
        while (!state->pending.empty() && data.size() < maxLen) {
            data.push_back(state->pending.front());
            state->pending.pop_front();
        }
        return static_cast<int>(data.size());
    }

    int inWaiting() override {
        if (!state->isOpen || state->unplugged) return -1;
        if (state->chatty) return 64;
        if (std::chrono::steady_clock::now() < state->replyTime) return 0;
        return static_cast<int>(state->pending.size());
    }
    std::string lastError() const override {
        if (state->unplugged) return "port not found";
        return state->failOpen ? "mock open failure" : "";
    }

private:
    std::shared_ptr<MockBoardState> state;

    std::vector<uint8_t> makeReply(const std::vector<uint8_t>& cmd) {
        if (state->replyOverride) {
            auto r = state->replyOverride(cmd);
            if (r) return *r;
        }
        if (cmd.empty()) return {};
        uint8_t code = cmd[0];
        if (code == 0x76) return state->fwReply;
        if (code == 0x67) {
            std::vector<uint8_t> r = {0x67, cmd.size() > 1 ? cmd[1] : uint8_t(0)};
            r.insert(r.end(), state->motorSetupData.begin(), state->motorSetupData.end());
            r.push_back(0x0D);
            return r;
        }
        if (code == 0x79) return state->snReply;
        if (code == 0x6B) return {};    // set communication path has no reply
        if (code == 0x62 || code == 0x66 || code == 0x73)
            return {0x74, 0x00, 0x0D};  // the real board (FW 5.3.1) replies 0x74 0x00 0x0D when a move is done
        return {code, 0x00, 0x0D};
    }
};

#endif // MOCK_MCR_BOARD_H
