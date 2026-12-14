#ifndef THEIAMCR_SERIAL_PORT_H
#define THEIAMCR_SERIAL_PORT_H

#include <string>
#include <vector>
#include <cstdint>
#include <cstddef>

// Serial port interface used by MCRControl.  SimpleSerial is the real OS serial port; the unit tests
// use a mock MCR board that implements this interface so no hardware or virtual com port is needed.
class ISerialPort {
public:
    virtual ~ISerialPort() = default;

    // open the port; returns false on failure (lastError() describes why)
    virtual bool open(const std::string& portName, int baudRate = 115200) = 0;
    virtual void close() = 0;
    virtual bool isOpen() const = 0;

    // returns the number of bytes written or -1 on error
    virtual int write(const std::vector<uint8_t>& data) = 0;
    // returns the number of bytes read, 0 on timeout, or -1 on error
    virtual int read(std::vector<uint8_t>& data, size_t maxLen, int timeoutMs = 500) = 0;
    // returns the number of bytes waiting in the receive buffer or -1 on error
    virtual int inWaiting() = 0;

    // reason for the last open() failure (no file system paths)
    virtual std::string lastError() const { return ""; }
};

#endif // THEIAMCR_SERIAL_PORT_H
