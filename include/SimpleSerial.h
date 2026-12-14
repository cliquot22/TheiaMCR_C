#ifndef SIMPLE_SERIAL_H
#define SIMPLE_SERIAL_H

#include <string>
#include <vector>
#include <cstdint>
#include "SerialPort.h"

class SimpleSerial : public ISerialPort {
private:
#ifdef _WIN32
    void* hSerial = nullptr; // HANDLE — avoids pulling windows.h into headers
#else
    int fd = -1;
#endif
    bool connected = false;
    std::string lastErr;

public:
    SimpleSerial();
    ~SimpleSerial() override;

    // The port is opened for exclusive use: Windows com ports are never shared and on Linux/macOS the
    // device is locked (flock + TIOCEXCL) so a second open of the same port fails.
    bool open(const std::string& portName, int baudRate = 115200) override;
    void close() override;
    bool isOpen() const override { return connected; }

    int write(const std::vector<uint8_t>& data) override;
    int read(std::vector<uint8_t>& data, size_t maxLen, int timeoutMs = 500) override;
    int inWaiting() override;

    std::string lastError() const override { return lastErr; }
};

#endif // SIMPLE_SERIAL_H
