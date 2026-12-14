#include "SimpleSerial.h"

#ifdef _WIN32
#include <windows.h>
#include <chrono>
#include <thread>
#else
#include <unistd.h>
#include <fcntl.h>
#include <termios.h>
#include <sys/ioctl.h>
#include <poll.h>
#include <sys/file.h>
#include <cerrno>
#include <cstring>
#endif

SimpleSerial::SimpleSerial() {
#ifdef _WIN32
    hSerial = INVALID_HANDLE_VALUE;
#else
    fd = -1;
#endif
}

SimpleSerial::~SimpleSerial() {
    close();
}

bool SimpleSerial::open(const std::string& portName, int baudRate) {
    close();
    lastErr.clear();
    if (portName.empty()) {
        lastErr = "port name is empty";
        return false;
    }

#ifdef _WIN32
    std::string fullPortName = "\\\\.\\" + portName;
    HANDLE hComm = CreateFileA(fullPortName.c_str(),
        GENERIC_READ | GENERIC_WRITE, 0, NULL,
        OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, NULL);
    if (hComm == INVALID_HANDLE_VALUE) {
        // share mode 0: Windows refuses a second open of a port that is already open
        DWORD e = GetLastError();
        if (e == ERROR_ACCESS_DENIED || e == ERROR_SHARING_VIOLATION)
            lastErr = "port is already in use";
        else if (e == ERROR_FILE_NOT_FOUND || e == ERROR_PATH_NOT_FOUND)
            lastErr = "port not found";
        else
            lastErr = "open failed (Windows error " + std::to_string(e) + ")";
        return false;
    }
    hSerial = hComm;

    DCB dcb = {0};
    dcb.DCBlength = sizeof(dcb);
    if (!GetCommState(static_cast<HANDLE>(hSerial), &dcb)) {
        lastErr = "not a serial port";
        CloseHandle(hComm);
        hSerial = INVALID_HANDLE_VALUE;
        return false;
    }
    dcb.BaudRate          = CBR_115200;
    dcb.ByteSize          = 8;
    dcb.StopBits          = ONESTOPBIT;
    dcb.Parity            = NOPARITY;
    dcb.fOutxCtsFlow      = FALSE;
    dcb.fOutxDsrFlow      = FALSE;
    dcb.fDtrControl       = DTR_CONTROL_ENABLE;
    dcb.fDsrSensitivity   = FALSE;
    dcb.fTXContinueOnXoff = TRUE;
    dcb.fOutX             = FALSE;
    dcb.fInX              = FALSE;
    dcb.fRtsControl       = RTS_CONTROL_ENABLE;
    if (!SetCommState(static_cast<HANDLE>(hSerial), &dcb)) {
        lastErr = "serial port settings could not be applied";
        CloseHandle(hComm);
        hSerial = INVALID_HANDLE_VALUE;
        return false;
    }

    // ReadTotalTimeoutConstant is overridden per-call in read().
    COMMTIMEOUTS timeouts = {0};
    timeouts.ReadTotalTimeoutConstant = 500;
    SetCommTimeouts(static_cast<HANDLE>(hSerial), &timeouts);

#else
    fd = ::open(portName.c_str(), O_RDWR | O_NOCTTY | O_NDELAY);
    if (fd == -1) {
        if (errno == EBUSY) lastErr = "port is already in use";
        else lastErr = std::strerror(errno);
        return false;
    }

    // Exclusive use of the port (Linux/macOS allow several opens of the same device by default).
    // flock() locks the device for every other open, in this process or another one, and also works
    // through symlinks (e.g. /dev/serial/by-id/...).  TIOCEXCL also blocks other non-root opens of the tty.
    if (flock(fd, LOCK_EX | LOCK_NB) != 0) {
        lastErr = (errno == EWOULDBLOCK) ? "port is already in use" : std::strerror(errno);
        ::close(fd);
        fd = -1;
        return false;
    }
#ifdef TIOCEXCL
    ioctl(fd, TIOCEXCL);
#endif
    fcntl(fd, F_SETFL, 0); // Clear non-blocking

    struct termios tty;
    if (tcgetattr(fd, &tty) != 0) {
        lastErr = "not a serial port";
        ::close(fd);
        fd = -1;
        return false;
    }

    cfsetospeed(&tty, B115200);
    cfsetispeed(&tty, B115200);

    tty.c_cflag = (tty.c_cflag & ~CSIZE) | CS8;
    // Raw byte transfer (like cfmakeraw): without this the terminal driver changes reply bytes
    // (ICRNL turns the 0x0D end byte into 0x0A, IXON/IXOFF remove 0x11/0x13 data bytes, ISTRIP clears bit 7)
    tty.c_iflag &= ~(IGNBRK | BRKINT | PARMRK | ISTRIP | INLCR | IGNCR | ICRNL | IXON | IXOFF | IXANY);
    tty.c_lflag = 0; // Raw input
    tty.c_oflag = 0; // Raw output
    tty.c_cc[VMIN] = 0;
    tty.c_cc[VTIME] = 1; // 100ms timeout
    tty.c_cflag |= (CLOCAL | CREAD);
    tty.c_cflag &= ~(PARENB | PARODD);
    tty.c_cflag &= ~CSTOPB;
    tty.c_cflag &= ~CRTSCTS;

    if (tcsetattr(fd, TCSANOW, &tty) != 0) {
        lastErr = "serial port settings could not be applied";
        ::close(fd);
        fd = -1;
        return false;
    }
#endif

    connected = true;
    return true;
}

void SimpleSerial::close() {
    if (!connected) return;

#ifdef _WIN32
    if (hSerial != INVALID_HANDLE_VALUE) {
        // v.3.5.1 bug fix: flush buffers before closing
        PurgeComm(static_cast<HANDLE>(hSerial), 
                  PURGE_RXABORT | PURGE_RXCLEAR | PURGE_TXABORT | PURGE_TXCLEAR);
        CloseHandle(static_cast<HANDLE>(hSerial));
        hSerial = INVALID_HANDLE_VALUE;
        // Give Windows time to fully release the COM port handle before it can be opened again
        std::this_thread::sleep_for(std::chrono::milliseconds(100));
    }
#else
    if (fd != -1) {
        // v.3.5.1 bug fix: flush buffers before closing
        tcdrain(fd);  // Wait for output to drain
        tcflush(fd, TCIOFLUSH);  // Flush input and output
#ifdef TIOCNXCL
        ioctl(fd, TIOCNXCL);
#endif
        ::close(fd);             // also releases the flock()
        fd = -1;
    }
#endif

    connected = false;
}

int SimpleSerial::write(const std::vector<uint8_t>& data) {
    if (!connected) return -1;

#ifdef _WIN32
    DWORD bytesWritten = 0;
    if (!WriteFile(static_cast<HANDLE>(hSerial),
                   data.data(), static_cast<DWORD>(data.size()),
                   &bytesWritten, NULL)) {
        return -1;
    }
    return static_cast<int>(bytesWritten);
#else
    return static_cast<int>(::write(fd, data.data(), data.size()));
#endif
}

int SimpleSerial::read(std::vector<uint8_t>& data, size_t maxLen, int timeoutMs) {
    if (!connected) return -1;

    data.clear();
#ifdef _WIN32
    // Set the total read timeout, then do a plain synchronous ReadFile.
    // This works reliably on real USB-CDC hardware (the original approach).
    COMMTIMEOUTS ct = {0};
    ct.ReadTotalTimeoutConstant = static_cast<DWORD>(timeoutMs > 0 ? timeoutMs : 1);
    SetCommTimeouts(static_cast<HANDLE>(hSerial), &ct);

    DWORD bytesRead = 0;
    std::vector<uint8_t> buffer(maxLen);
    if (!ReadFile(static_cast<HANDLE>(hSerial),
                  buffer.data(), static_cast<DWORD>(maxLen),
                  &bytesRead, NULL)) {
        return -1;
    }
    buffer.resize(bytesRead);
    data = buffer;
    return static_cast<int>(bytesRead);
#else
    // poll() instead of select(): select() can't handle file descriptors >= FD_SETSIZE (1024)
    struct pollfd pfd;
    pfd.fd = fd;
    pfd.events = POLLIN;
    pfd.revents = 0;
    int r = poll(&pfd, 1, timeoutMs > 0 ? timeoutMs : 0);
    if (r < 0) return (errno == EINTR) ? 0 : -1;
    if (r == 0) return 0;                                   // timeout, no data
    if (!(pfd.revents & POLLIN)) return -1;                 // POLLERR / POLLHUP / POLLNVAL: device gone

    std::vector<uint8_t> buffer(maxLen);
    ssize_t n = ::read(fd, buffer.data(), maxLen);
    if (n < 0) return (errno == EAGAIN || errno == EINTR) ? 0 : -1;
    if (n == 0) return -1;      // readable but no data: the device was disconnected (hang-up)
    buffer.resize(static_cast<size_t>(n));
    data = buffer;
    return static_cast<int>(n);
#endif
}

int SimpleSerial::inWaiting() {
    if (!connected) return -1;

#ifdef _WIN32
    DWORD errors;
    COMSTAT status;
    if (ClearCommError(static_cast<HANDLE>(hSerial), &errors, &status)) {
        return static_cast<int>(status.cbInQue);
    }
    return -1;
#else
    int bytes = 0;
    if (ioctl(fd, FIONREAD, &bytes) == 0) {
        return bytes;
    }
    return -1;
#endif
}
