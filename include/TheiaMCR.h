/**
 * @file TheiaMCR.h
 * @brief C++ interface for the Theia Technologies MCR series motor control boards.
 *
 * Create one MCRControl object for the board, initialize each motor (focusInit(), zoomInit(), irisInit(), IRCInit()),
 * then move the motors through MCRControl::focus, MCRControl::zoom, MCRControl::iris and MCRControl::IRC.
 *
 * Functions don't throw: they return false, -1, 0 or an empty string on error and log a warning.
 * The library is not thread-safe: use each MCRControl object from one thread at a time.
 *
 * Documentation: docs/README.md
 */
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

/// Theia Technologies MCR motor control board library.
namespace TheiaMCR {

/// Library version.
constexpr const char* MCR_REVISION = "v.3.5.2";

/// @name Input parameter limits (checked before a command is sent to the board)
/// @{
constexpr int MCR_FZ_MIN_SPEED       = 200;    ///< Focus/zoom minimum speed (pps)
constexpr int MCR_FZ_MAX_SPEED       = 2000;   ///< Focus/zoom maximum speed (pps)
constexpr int MCR_IRIS_MIN_SPEED     = 10;     ///< Iris minimum speed (pps)
constexpr int MCR_IRIS_MAX_SPEED     = 200;    ///< Iris maximum speed (pps)
constexpr int MCR_MAX_ABS_STEP       = 10000;  ///< Motor::moveAbs() target range is 0 ~ MCR_MAX_ABS_STEP
constexpr int MCR_MAX_REL_STEPS      = 10000;  ///< Motor::moveRel() range is +/- MCR_MAX_REL_STEPS
constexpr int MCR_MAX_COMMAND_VALUE  = 0xFFFF; ///< Steps and speeds are sent to the board as 2 bytes
constexpr int MCR_MIN_FW_MAJOR       = 5;      ///< Oldest supported board firmware major revision
/// @}

class MCRControl; // Forward declaration

/**
 * @brief One lens motor: focus, zoom, iris or IRC (IR-cut filter).
 *
 * Don't create Motor objects yourself: use the members of MCRControl after initializing them with
 * MCRControl::focusInit(), zoomInit(), irisInit() or IRCInit().  A motor that isn't initialized rejects every move.
 *
 * The public variables show the motor state.  Read them freely; change them only through the functions.
 */
class Motor {
private:
    MCRControl* parent = nullptr;
    bool checkMoveSpeed(int& speed, const char* function) const;

public:
    uint8_t motorID = 0;         ///< Board motor ID (1 focus, 2 zoom, 3 iris, 4 IRC)
    int currentStep = 0;         ///< Current step position, as tracked by the library
    int maxSteps = 0;            ///< Total steps in the range of travel
    int PIStep = 0;              ///< Step number of the photo interrupter (PI) home switch
    int currentSpeed = 0;        ///< Speed (pps) used by moves that don't give their own speed
    int homingSpeed = 0;         ///< Speed (pps) used by home()
    int PISide = 1;              ///< 1 = PI at the high-step end, -1 = PI at the low end
    bool initialized = false;    ///< true after a successful init function
    bool respectLimits = true;   ///< true: the board stops the motor at the PI switch (see setRespectLimits())

    /// @cond INTERNAL
    Motor();
    Motor(MCRControl* parent, uint8_t id);
    Motor(MCRControl* parent, uint8_t id, int steps, int pi);
    /// @endcond

    /**
     * @brief Move to an absolute step number (focus, zoom, iris).
     *
     * Focus and zoom seek the PI switch first and then move to the target, so the final position doesn't depend on
     * where the motor started.  The iris moves to its end stop first.  Blocks until the board reports the move is done.
     * @param steps Target step, 0 ~ MCR_MAX_ABS_STEP.  Keep it within 0 ~ maxSteps for the lens.
     * @param speed Speed in pps; 0 = currentSpeed.  Focus/zoom 200~2000, iris 10~200.
     * @return true if the board reported the move done (currentStep is updated).  false if the motor isn't
     *         initialized, it's the IRC, a parameter is out of range, or the move failed (position is then unknown:
     *         call home()).
     */
    bool moveAbs(int steps, int speed = 0);

    /**
     * @brief Move by a number of steps from the current position (focus, zoom, iris).
     *
     * With backlash correction, focus and zoom moves toward the PI overshoot the target by up to 60 steps and come
     * back, so every position is reached from the same direction.
     * @param steps        Steps to move, +/- MCR_MAX_REL_STEPS.  0 is no move and returns true.
     * @param speed        Speed in pps; 0 = currentSpeed.
     * @param correctForBL Backlash correction (focus and zoom).
     * @return true on success (currentStep is updated), false as moveAbs().
     */
    bool moveRel(int steps, int speed = 0, bool correctForBL = true);

    /**
     * @brief Move to the home position (focus, zoom, iris).
     *
     * Focus and zoom seek the PI switch (backing away first if the motor is past it) and set currentStep to PIStep.
     * The PI limit is switched on for the move if it was off, and restored afterwards.  The iris moves to step 0.
     * Uses homingSpeed.
     * @return true on success.  false if the motor isn't initialized, it's the IRC, or the move failed.
     */
    bool home();

    /**
     * @brief Set currentSpeed, the speed used by moves that don't give their own speed.
     *
     * Kept in the library, not written to the board.
     * @param speed Speed in pps: focus/zoom 200~2000, iris 10~200.
     * @return 0 on success, -1 if out of range or the motor is the IRC.
     */
    int  setMotorSpeed(int speed);

    /**
     * @brief Set homingSpeed, the speed used by home().
     * @param speed Speed in pps, same ranges as setMotorSpeed().
     * @return 0 on success, -1 if out of range or the motor is the IRC.
     */
    int  setHomingSpeed(int speed);

    /**
     * @brief Turn the PI limit on or off (focus and zoom only).
     *
     * Writes the limit-switch flags to the board EEPROM; the setting stays after a power cycle.
     * @param state true: the board stops the motor at the PI switch.  false: the motor can travel to the hard stop
     *              (going past it makes currentStep wrong: call home()).
     * @return true if the board confirmed the change.  false for iris and IRC, if the motor isn't initialized,
     *         or if the board didn't confirm.
     */
    bool setRespectLimits(bool state);

    /**
     * @brief Switch the IR-cut filter (IRC only).
     *
     * The IRC is a DC motor driven for 50 ms in one direction or the other.
     * @param newState 1 = visible (IR-cut) filter, 2 = clear filter.  Some lenses have other filters: see the lens
     *                 specification.
     * @return The new state (1 or 2), or 0 if the IRC isn't initialized, newState is out of range, it was called on
     *         another motor, or the move failed.
     */
    int state(int newState);

    /**
     * @brief Read the motor setup stored in the board EEPROM.
     * @return {success, motorType (0 stepper, 1 DC), useWideFarStop, useTeleNearStop, maxSteps, minSpeed, maxSpeed,
     *         error (0 on success)}.  If success is false the numbers are -1 and the flags false.
     */
    std::tuple<bool, int, bool, bool, int, int, int, int> readMotorSetup();

    /**
     * @brief Write the motor setup to the board EEPROM.
     *
     * The setup stays after a power cycle.  Wrong values can stop the lens moving correctly: read the setup with
     * readMotorSetup() first and only change what you need.
     * @param useWideFarStop  Enable the wide/far (low end) stop.
     * @param useTeleNearStop Enable the tele/near (high end) stop.
     * @param maxSteps        Maximum steps, 1 ~ 65535.
     * @param minSpeed        Minimum speed in pps, 1 ~ 65535.
     * @param maxSpeed        Maximum speed in pps, 1 ~ 65535.
     * @return true if the board confirmed the write.  false if the motor isn't initialized, a value is out of range,
     *         or the board didn't confirm.
     */
    bool writeMotorSetup(bool useWideFarStop, bool useTeleNearStop, int maxSteps, int minSpeed, int maxSpeed);
};

/**
 * @brief Connection to one MCR board, and its four motors.
 *
 * The constructor opens the serial port and checks that an MCR board (firmware 5.x or later) replies; check
 * isInitialized().  The destructor closes the port.  The object can't be copied.
 */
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
    Motor focus;   ///< Focus motor (initialize with focusInit())
    Motor zoom;    ///< Zoom motor (initialize with zoomInit())
    Motor iris;    ///< Iris motor (initialize with irisInit())
    Motor IRC;     ///< IR-cut filter (initialize with IRCInit())

    /**
     * @brief Open the board on a serial port.
     * @param portName                Serial port, e.g. "COM4" or "/dev/ttyUSB0".
     * @param logFiles                Also write the log to a file (see docs/guides/logging.md).
     * @param moduleDebugLevel        Log at debug level instead of info.
     * @param communicationDebugLevel Log every command and reply byte (trace level), for troubleshooting.
     */
    MCRControl(const std::string& portName,
               bool logFiles = true,
               bool moduleDebugLevel = false,
               bool communicationDebugLevel = false);

    /**
     * @brief Open the board through another serial port implementation (e.g. a mock board for testing).
     * @param port     Serial port object; portName is passed to port->open().
     * @param portName Port name.
     * @param logFiles, moduleDebugLevel, communicationDebugLevel As the other constructor.
     */
    MCRControl(std::unique_ptr<ISerialPort> port,
               const std::string& portName,
               bool logFiles = false,
               bool moduleDebugLevel = false,
               bool communicationDebugLevel = false);

    /// Closes the serial port (close()).
    ~MCRControl();

    MCRControl(const MCRControl&) = delete;
    MCRControl& operator=(const MCRControl&) = delete;

    /// @return true while the port is open and the board replied when the object was created.
    bool isInitialized() const { return boardInitialized; }

    /**
     * @brief Read the board firmware revision.
     * @return e.g. "5.3.1.0.0" (each part is one hex digit, so 5.10.1 is "5.A.1.0.0"), or "" if the board isn't
     *         initialized or doesn't reply.
     */
    std::string readFWRevision();

    /**
     * @brief Read the board serial number.
     * @return e.g. "055-001234", or "" if the board isn't initialized or doesn't reply.
     */
    std::string readBoardSN();

    /**
     * @brief Check the board still replies; if not, reopen the serial port once and check again.
     *
     * Called automatically after a failed move.  Call it after the USB cable was unplugged and plugged in again,
     * then home() the motors.
     * @return true if the board replies.
     */
    bool checkBoardCommunication();

    /// Close the serial port and reset all motors to not initialized.  To connect again, create a new object.
    void close();

    /// Stop writing the log file (console logging continues).  Affects all MCRControl objects.
    void closeLogFiles();

    /**
     * @brief Set the log level for the library (all MCRControl objects).
     * @param level 0 off, 1 error, 2 warn, 3 info, 4 debug, 5 trace (every command and reply byte).
     *              Other values set info.
     */
    static void setLogLevel(int level);

    /**
     * @brief Initialize the focus motor (MCRControl::focus) and, by default, move it to the home (PI) position.
     * @param steps       Total steps in the range of travel, 0 ~ 65535 (lens specification).
     * @param pi          Step number of the PI home switch, 0 ~ steps (lens specification).
     * @param move        Move to the PI position now.  With false, currentStep stays 0 until home() is called.
     * @param accel       Acceleration steps, reserved: use 0.
     * @param homingSpeed Homing speed in pps (200~2000); -1 = default (1200 pps).
     * @return true on success.  false if the board isn't initialized, a parameter is out of range, or homing failed.
     */
    bool focusInit(int steps, int pi, bool move = true, int accel = 0, int homingSpeed = -1);

    /// @brief Initialize the zoom motor (MCRControl::zoom).  Parameters and return value as focusInit().
    bool zoomInit(int steps, int pi, bool move = true, int accel = 0, int homingSpeed = -1);

    /**
     * @brief Initialize the iris motor (MCRControl::iris).  The iris has no PI switch: homing moves it to step 0.
     * @param steps       Total steps in the range of travel.
     * @param move        Move to step 0 now.
     * @param homingSpeed Homing speed in pps (10~200); -1 = default (100 pps).
     * @return true on success, false as focusInit().
     */
    bool irisInit(int steps, bool move = true, int homingSpeed = -1);

    /**
     * @brief Initialize the IR-cut filter motor (MCRControl::IRC).  Switch it with IRC.state().
     * @return false only if the board isn't initialized.
     */
    bool IRCInit();
};

} // namespace TheiaMCR

#endif // THEIAMCR_H
