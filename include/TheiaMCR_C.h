/**
 * @file TheiaMCR_C.h
 * @brief C interface for the Theia Technologies MCR series motor control boards.
 *
 * For C and for any language that loads a shared library (LabVIEW, MATLAB, C#, Python ctypes).
 * Library: TheiaMCR_C.dll (link TheiaMCR_C.lib) on Windows, libTheiaMCR_C.so on Linux.
 *
 * Conventions:
 * - MCR_Create() returns a handle; pass it to the other functions and free it with MCR_Destroy().
 * - Functions return 1 on success and 0 on error.  A NULL handle returns 0.
 * - C++ exceptions never cross this interface.
 * - Not thread-safe: use each handle from one thread at a time.
 *
 * Documentation: docs/reference/c-api.md
 */
#ifndef THEIAMCR_C_H
#define THEIAMCR_C_H

#ifdef _WIN32
    #ifdef THEIAMCR_C_EXPORTS
        #define THEIAMCR_API __declspec(dllexport)
    #else
        #define THEIAMCR_API __declspec(dllimport)
    #endif
#else
    #define THEIAMCR_API __attribute__((visibility("default")))
#endif

#ifdef __cplusplus
extern "C" {
#endif

/// Opaque handle to a board connection.
typedef void* MCRControlHandle;

/// @name Connection
/// @{

/**
 * @brief Open the board on a serial port, with the log file on and the info log level.
 * @param portName Serial port, e.g. "COM4" or "/dev/ttyUSB0".
 * @return A handle (check it with MCR_IsInitialized()), or NULL if portName is NULL or memory allocation failed.
 */
THEIAMCR_API MCRControlHandle MCR_Create(const char* portName);

/**
 * @brief Open the board, with logging options.
 * @param portName                Serial port.
 * @param logFiles                Non-zero: also write the log to a file.
 * @param moduleDebugLevel        Non-zero: log at debug level.
 * @param communicationDebugLevel Non-zero: log every command and reply byte (trace).
 * @return As MCR_Create().
 */
THEIAMCR_API MCRControlHandle MCR_CreateEx(const char* portName, int logFiles, int moduleDebugLevel, int communicationDebugLevel);

/// Close the serial port and free the handle.  NULL is ignored.
THEIAMCR_API void MCR_Destroy(MCRControlHandle handle);

/// @return 1 if the board is connected and replied when the handle was created, otherwise 0.
THEIAMCR_API int MCR_IsInitialized(MCRControlHandle handle);
/// @}

/**
 * @brief Set the log level for the library (all handles).
 * @param level 0 off, 1 error, 2 warn, 3 info, 4 debug, 5 trace.  Other values set info.
 */
THEIAMCR_API void MCR_SetLogLevel(int level);

/// @name Board information
/// The string is copied to buffer, cut to maxLen - 1 characters and always NUL-terminated.
/// @{

/**
 * @brief Read the board firmware revision, e.g. "5.3.1.0.0".
 * @return 1 on success; 0 on error (buffer is set to "" if it is valid).
 */
THEIAMCR_API int MCR_ReadFWRevision(MCRControlHandle handle, char* buffer, int maxLen);

/**
 * @brief Read the board serial number, e.g. "055-001234".
 * @return 1 on success; 0 on error (buffer is set to "" if it is valid).
 */
THEIAMCR_API int MCR_ReadBoardSN(MCRControlHandle handle, char* buffer, int maxLen);
/// @}

/// @name Motor initialization
/// Initialize a motor before moving it; moves on a motor that isn't initialized return 0.
/// @{

/**
 * @brief Initialize the focus motor.
 * @param steps       Total steps in the range of travel (lens specification).
 * @param pi          Step number of the PI home switch (lens specification).
 * @param move        Non-zero: move to the home (PI) position now.
 * @param accel       Reserved: use 0.
 * @param homingSpeed Homing speed in pps (200~2000); -1 = default.
 * @return 1 on success, 0 on error.
 */
THEIAMCR_API int MCR_FocusInit(MCRControlHandle handle, int steps, int pi, int move, int accel, int homingSpeed);

/// @brief Initialize the zoom motor.  Parameters as MCR_FocusInit().  @return 1 on success, 0 on error.
THEIAMCR_API int MCR_ZoomInit(MCRControlHandle handle, int steps, int pi, int move, int accel, int homingSpeed);

/**
 * @brief Initialize the iris motor.
 * @param steps       Total steps in the range of travel.
 * @param move        Non-zero: move to step 0 now.
 * @param homingSpeed Homing speed in pps (10~200); -1 = default.
 * @return 1 on success, 0 on error.
 */
THEIAMCR_API int MCR_IrisInit(MCRControlHandle handle, int steps, int move, int homingSpeed);

/// @brief Initialize the IR-cut filter.  @return 1 on success, 0 if the board isn't initialized.
THEIAMCR_API int MCR_IRCInit(MCRControlHandle handle);
/// @}

/// @name Motor movement
/// Moves block until the board reports the move is done.  speed is in pps; 0 = the motor's current speed.
/// Return 1 on success, 0 on error (after a failed move the position is unknown: home the motor).
/// @{

/// Move focus to its home (PI) position.
THEIAMCR_API int MCR_Focus_Home(MCRControlHandle handle);
/// Move zoom to its home (PI) position.
THEIAMCR_API int MCR_Zoom_Home(MCRControlHandle handle);
/// Move the iris to step 0.
THEIAMCR_API int MCR_Iris_Home(MCRControlHandle handle);

/// Move focus to step 0 ~ 10000.
THEIAMCR_API int MCR_Focus_MoveAbs(MCRControlHandle handle, int steps, int speed);
/// Move focus by +/- 10000 steps, with backlash correction.
THEIAMCR_API int MCR_Focus_MoveRel(MCRControlHandle handle, int steps, int speed);
/// @return Current focus step (0 for a NULL handle).
THEIAMCR_API int MCR_Focus_GetCurrentStep(MCRControlHandle handle);

/// Move zoom to step 0 ~ 10000.
THEIAMCR_API int MCR_Zoom_MoveAbs(MCRControlHandle handle, int steps, int speed);
/// Move zoom by +/- 10000 steps, with backlash correction.
THEIAMCR_API int MCR_Zoom_MoveRel(MCRControlHandle handle, int steps, int speed);
/// @return Current zoom step (0 for a NULL handle).
THEIAMCR_API int MCR_Zoom_GetCurrentStep(MCRControlHandle handle);

/// Move the iris to step 0 ~ 10000.
THEIAMCR_API int MCR_Iris_MoveAbs(MCRControlHandle handle, int steps, int speed);
/// Move the iris by +/- 10000 steps.
THEIAMCR_API int MCR_Iris_MoveRel(MCRControlHandle handle, int steps, int speed);
/// @return Current iris step (0 for a NULL handle).
THEIAMCR_API int MCR_Iris_GetCurrentStep(MCRControlHandle handle);

/**
 * @brief Switch the IR-cut filter.
 * @param state 1 = visible (IR-cut) filter, 2 = clear filter.
 * @return The new state, or 0 on error.
 */
THEIAMCR_API int MCR_IRC_SetState(MCRControlHandle handle, int state);
/// @}

#ifdef __cplusplus
}
#endif

#endif // THEIAMCR_C_H
