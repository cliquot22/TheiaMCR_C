// Fuzz target for the board reply parsing (CRA SW-03).
//
// The fuzz input is the whole conversation with the "board": it chooses the API calls and supplies every
// reply byte.  Used by
//   - tests/fuzz/fuzz_mcr_replies.cpp   libFuzzer (clang -fsanitize=fuzzer,address,undefined)
//   - tests/cpp/test_fuzz_target.cpp    a fixed set of random inputs in the normal unit test run
//
// Input format: the stream is read byte by byte.
//   - each API call is chosen by the next byte
//   - for each command the library writes, the next byte gives the reply length (0-31) followed by the
//     reply bytes.  Length 0 = no reply.
//   - when the input is used up the board is unplugged (port errors), so every run ends quickly
#ifndef THEIAMCR_FUZZ_TARGET_H
#define THEIAMCR_FUZZ_TARGET_H

#include "TheiaMCR.h"
#include "SerialPort.h"

#include <cstddef>
#include <cstdint>
#include <memory>
#include <string>
#include <vector>

namespace fuzzing {

struct FuzzStream {
    const uint8_t* data;
    size_t size;
    size_t pos = 0;
    FuzzStream(const uint8_t* d, size_t s) : data(d), size(s) {}
    bool empty() const { return pos >= size; }
    uint8_t next() { return empty() ? 0 : data[pos++]; }
};

class FuzzSerial : public ISerialPort {
public:
    explicit FuzzSerial(std::shared_ptr<FuzzStream> s) : stream(std::move(s)) {}
    bool open(const std::string&, int = 115200) override {
        if (stream->empty()) return false;
        opened = true;
        pending.clear();
        return true;
    }
    void close() override { opened = false; pending.clear(); }
    bool isOpen() const override { return opened; }
    int write(const std::vector<uint8_t>& cmd) override {
        if (!opened || stream->empty()) return -1;
        size_t len = stream->next() % 32;
        pending.clear();
        for (size_t i = 0; i < len && !stream->empty(); ++i) pending.push_back(stream->next());
        readSinceWrite = false;
        return static_cast<int>(cmd.size());
    }
    int read(std::vector<uint8_t>& data, size_t maxLen, int) override {
        data.clear();
        if (!opened) return -1;
        if (pending.empty()) {
            // reply finished: 0 = inter-byte timeout.  No reply at all: report a port error so the run does
            // not wait for the (real-time) reply deadline.  Reply time-outs are covered by the unit tests.
            return readSinceWrite ? 0 : -1;
        }
        while (!pending.empty() && data.size() < maxLen) {
            data.push_back(pending.front());
            pending.erase(pending.begin());
        }
        readSinceWrite = true;
        return static_cast<int>(data.size());
    }
    int inWaiting() override { return opened ? 0 : -1; }    // old bytes are dropped at each write
    std::string lastError() const override { return "fuzz"; }
private:
    std::shared_ptr<FuzzStream> stream;
    std::vector<uint8_t> pending;
    bool opened = false;
    bool readSinceWrite = false;
};

// Run one fuzz input.  A problem shows up as a crash, a sanitizer report (read past a buffer, overflow, ...)
// or a hang; the return value is not checked.
inline void runFuzzInput(const uint8_t* data, size_t size) {
    using TheiaMCR::MCRControl;
    auto stream = std::make_shared<FuzzStream>(data, size);
    MCRControl mcr(std::make_unique<FuzzSerial>(stream), "FUZZ", false);
    if (mcr.isInitialized()) {
        mcr.focusInit(8390, 7959, false);
        mcr.zoomInit(3227, 3119, false);
        mcr.irisInit(75, false);
        mcr.IRCInit();
    }
    for (int i = 0; i < 64 && !stream->empty(); ++i) {
        uint8_t op = stream->next();
        int arg = static_cast<int>(stream->next()) * 64 - 2000;     // -2000 ~ 14320: valid and invalid values
        switch (op % 14) {
            case 0: mcr.readFWRevision(); break;
            case 1: mcr.readBoardSN(); break;
            case 2: mcr.focus.readMotorSetup(); break;
            case 3: mcr.zoom.setRespectLimits(op & 0x80); break;
            case 4: mcr.focus.writeMotorSetup(op & 0x40, op & 0x80, arg, 100, 1500); break;
            case 5: mcr.focus.moveRel(arg / 16, 0, false); break;
            case 6: mcr.zoom.moveRel(-(arg / 16), 0, false); break;
            case 7: mcr.iris.moveRel(arg / 256); break;
            case 8: mcr.focus.moveAbs(arg < 0 ? arg : arg % 7959); break;       // targets below PI: no back-away
            case 9: mcr.iris.moveAbs(arg / 256); break;
            case 10: mcr.IRC.state(op % 4); break;
            case 11: mcr.checkBoardCommunication(); break;
            case 12: mcr.focus.setMotorSpeed(arg); break;
            case 13: mcr.zoomInit(3227, 3119, false); break;
        }
    }
    mcr.close();
}

} // namespace fuzzing

#endif // THEIAMCR_FUZZ_TARGET_H
