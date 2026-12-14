#ifndef THEIAMCR_H
#define THEIAMCR_H

#include <string>
#include <vector>
#include <memory>
#include <tuple>
#include <cstdint>
#include <filesystem>
#include "SerialPort.h"
#include "SimpleSerial.h"

namespace TheiaMCR {

constexpr const char* MCR_REVISION = "v.3.5.2";

// Input parameter limits (checked before a command is sent to the board)
constexpr int MCR_FZ_MIN_SPEED       = 200;    // (pps) focus/zoom speed range for setMotorSpeed and setHomingSpeed
constexpr int MCR_FZ_MAX_SPEED       = 2000;
constexpr int MCR_IRIS_MIN_SPEED     = 10;     // (pps) iris speed range
constexpr int MCR_IRIS_MAX_SPEED     = 200;
constexpr int MCR_MAX_ABS_STEP       = 10000;  // moveAbs target range is 0 ~ MCR_MAX_ABS_STEP
constexpr int MCR_MAX_REL_STEPS      = 10000;  // moveRel range is +/- MCR_MAX_REL_STEPS
constexpr int MCR_MAX_COMMAND_VALUE  = 0xFFFF; // steps and speeds are sent to the board as 2 bytes
constexpr int MCR_MIN_FW_MAJOR       = 5;      // minimum supported board firmware major revision

class MCRControl; // Forward declaration

class Motor {
private:
    MCRControl* parent = nullptr;
    bool checkMoveSpeed(int& speed, const char* function) const;

public:
    uint8_t motorID = 0;
    int currentStep = 0;
    int maxSteps = 0;
    int PIStep = 0;
    int currentSpeed = 0;
    int homingSpeed = 0;   // speed used when seeking the PI home position
    int PISide = 1;        // 1 = PI at high end, -1 = PI at low end
    bool initialized = false;
    bool respectLimits = true;

    Motor();
    Motor(MCRControl* parent, uint8_t id);
    Motor(MCRControl* parent, uint8_t id, int steps, int pi);

    // steps: 0 ~ MCR_MAX_ABS_STEP.  speed: 0 = use the current speed, otherwise within the motor's speed range
    bool moveAbs(int steps, int speed = 0);
    // steps: +/- MCR_MAX_REL_STEPS (0 is no move and returns true).  speed as moveAbs
    bool moveRel(int steps, int speed = 0, bool correctForBL = true);
    bool home();
    int  setMotorSpeed(int speed);   // returns 0 on success, -1 if out of range or not supported by this motor
    int  setHomingSpeed(int speed);  // returns 0 on success, -1 if out of range or not supported by this motor
    bool setRespectLimits(bool state);  // focus/zoom only
    int state(int newState);  // IRC only: 1=visible, 2=clear filter.  Returns the new state or 0 on error
    std::tuple<bool, int, bool, bool, int, int, int, int> readMotorSetup();
    bool writeMotorSetup(bool useWideFarStop, bool useTeleNearStop, int maxSteps, int minSpeed, int maxSpeed);
};

class MCRControl {
    friend class Motor;
    friend struct MCRControlTestAccess;   // unit tests only (tests/cpp): calls sendCmd directly for fuzz testing

private:
    std::string serialPortName;
    bool boardInitialized = false;
    std::unique_ptr<ISerialPort> port;
    // expectedLen: reply length to read (0 = read until the 0x0D end byte).  Use it for replies whose data bytes can be 0x0D.
    bool sendCmd(const std::vector<uint8_t>& cmd, std::vector<uint8_t>& response, int waitTimeMs = 10, size_t expectedLen = 0);
    // send a motor move command; true only if the board replies that the move is done (0x74 0x00 0x0D).
    // A failed move (0x74 0x01 0x0D, no reply, or another reply) is logged and the board communication is checked.
    bool sendMoveCmd(const std::vector<uint8_t>& cmd, int waitTimeMs);
    void connect(bool logFiles, bool moduleDebugLevel, bool communicationDebugLevel);
    bool readFWReply(std::vector<uint8_t>& resp);

public:
    Motor focus;
    Motor zoom;
    Motor iris;
    Motor IRC;

    MCRControl(const std::string& portName,
               bool logFiles = true,
               bool moduleDebugLevel = false,
               bool communicationDebugLevel = false);
    // Use a different serial port implementation (e.g. a mock board for testing).  portName is passed to port->open().
    MCRControl(std::unique_ptr<ISerialPort> port,
               const std::string& portName,
               bool logFiles = false,
               bool moduleDebugLevel = false,
               bool communicationDebugLevel = false);
    ~MCRControl();

    MCRControl(const MCRControl&) = delete;
    MCRControl& operator=(const MCRControl&) = delete;

    bool isInitialized() const { return boardInitialized; }
    std::string readFWRevision();
    std::string readBoardSN();
    // check the board still replies; reopens the serial port once if it doesn't.  Returns true if the board replies.
    bool checkBoardCommunication();
    void close();
    void closeLogFiles();

    // Library-wide logging control (affects all instances)
    static void setLogLevel(int level); // 0=off 1=error 2=warn 3=info 4=debug 5=trace(comm)

    // Motor initialization methods.  homingSpeed -1 = default speed, otherwise within the motor's speed range.
    bool focusInit(int steps, int pi, bool move = true, int accel = 0, int homingSpeed = -1);
    bool zoomInit(int steps, int pi, bool move = true, int accel = 0, int homingSpeed = -1);
    bool irisInit(int steps, bool move = true, int homingSpeed = -1);
    bool IRCInit();
};

} // namespace TheiaMCR

#endif // THEIAMCR_H
