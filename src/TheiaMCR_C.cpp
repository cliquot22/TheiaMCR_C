#include "TheiaMCR_C.h"
#include "TheiaMCR.h"
#include <algorithm>
#include <cstring>

// C++ exceptions must not cross the extern "C" boundary (undefined behaviour for C callers),
// so every function that can allocate or throw catches them and returns the error value.
#define MCR_C_TRY try {
#define MCR_C_CATCH(errValue) } catch (...) { return errValue; }

namespace {
    // copy a string to the caller's buffer; returns 1 if the string is not empty
    // (maxLen > 0 is checked by the caller; the copy is cut to fit and always NUL-terminated)
    int copyString(const std::string& value, char* buffer, int maxLen) {
        size_t n = std::min(value.size(), static_cast<size_t>(maxLen) - 1);
        std::memcpy(buffer, value.data(), n);
        buffer[n] = '\0';
        return value.empty() ? 0 : 1;
    }
}

extern "C" {

MCRControlHandle MCR_Create(const char* portName) {
    if (!portName) return nullptr;
    MCR_C_TRY
    return static_cast<MCRControlHandle>(new TheiaMCR::MCRControl(portName));
    MCR_C_CATCH(nullptr)
}

MCRControlHandle MCR_CreateEx(const char* portName, int logFiles, int moduleDebugLevel, int communicationDebugLevel) {
    if (!portName) return nullptr;
    MCR_C_TRY
    return static_cast<MCRControlHandle>(new TheiaMCR::MCRControl(
        portName, logFiles != 0, moduleDebugLevel != 0, communicationDebugLevel != 0));
    MCR_C_CATCH(nullptr)
}

void MCR_Destroy(MCRControlHandle handle) {
    if (handle) {
        try {
            delete static_cast<TheiaMCR::MCRControl*>(handle);
        } catch (...) {
        }
    }
}

void MCR_SetLogLevel(int level) {
    TheiaMCR::MCRControl::setLogLevel(level);
}

int MCR_IsInitialized(MCRControlHandle handle) {
    if (!handle) return 0;
    return static_cast<TheiaMCR::MCRControl*>(handle)->isInitialized() ? 1 : 0;
}

int MCR_ReadFWRevision(MCRControlHandle handle, char* buffer, int maxLen) {
    if (!handle || !buffer || maxLen <= 0) return 0;
    buffer[0] = '\0';
    MCR_C_TRY
    return copyString(static_cast<TheiaMCR::MCRControl*>(handle)->readFWRevision(), buffer, maxLen);
    MCR_C_CATCH(0)
}

int MCR_ReadBoardSN(MCRControlHandle handle, char* buffer, int maxLen) {
    if (!handle || !buffer || maxLen <= 0) return 0;
    buffer[0] = '\0';
    MCR_C_TRY
    return copyString(static_cast<TheiaMCR::MCRControl*>(handle)->readBoardSN(), buffer, maxLen);
    MCR_C_CATCH(0)
}

int MCR_FocusInit(MCRControlHandle handle, int steps, int pi, int move, int accel, int homingSpeed) {
    if (!handle) return 0;
    MCR_C_TRY
    return static_cast<TheiaMCR::MCRControl*>(handle)->focusInit(steps, pi, move != 0, accel, homingSpeed) ? 1 : 0;
    MCR_C_CATCH(0)
}

int MCR_ZoomInit(MCRControlHandle handle, int steps, int pi, int move, int accel, int homingSpeed) {
    if (!handle) return 0;
    MCR_C_TRY
    return static_cast<TheiaMCR::MCRControl*>(handle)->zoomInit(steps, pi, move != 0, accel, homingSpeed) ? 1 : 0;
    MCR_C_CATCH(0)
}

int MCR_IrisInit(MCRControlHandle handle, int steps, int move, int homingSpeed) {
    if (!handle) return 0;
    MCR_C_TRY
    return static_cast<TheiaMCR::MCRControl*>(handle)->irisInit(steps, move != 0, homingSpeed) ? 1 : 0;
    MCR_C_CATCH(0)
}

int MCR_IRCInit(MCRControlHandle handle) {
    if (!handle) return 0;
    MCR_C_TRY
    return static_cast<TheiaMCR::MCRControl*>(handle)->IRCInit() ? 1 : 0;
    MCR_C_CATCH(0)
}

int MCR_Focus_Home(MCRControlHandle handle) {
    if (!handle) return 0;
    MCR_C_TRY
    return static_cast<TheiaMCR::MCRControl*>(handle)->focus.home() ? 1 : 0;
    MCR_C_CATCH(0)
}

int MCR_Zoom_Home(MCRControlHandle handle) {
    if (!handle) return 0;
    MCR_C_TRY
    return static_cast<TheiaMCR::MCRControl*>(handle)->zoom.home() ? 1 : 0;
    MCR_C_CATCH(0)
}

int MCR_Iris_Home(MCRControlHandle handle) {
    if (!handle) return 0;
    MCR_C_TRY
    return static_cast<TheiaMCR::MCRControl*>(handle)->iris.home() ? 1 : 0;
    MCR_C_CATCH(0)
}

int MCR_Focus_MoveAbs(MCRControlHandle handle, int steps, int speed) {
    if (!handle) return 0;
    MCR_C_TRY
    return static_cast<TheiaMCR::MCRControl*>(handle)->focus.moveAbs(steps, speed) ? 1 : 0;
    MCR_C_CATCH(0)
}

int MCR_Focus_MoveRel(MCRControlHandle handle, int steps, int speed) {
    if (!handle) return 0;
    MCR_C_TRY
    return static_cast<TheiaMCR::MCRControl*>(handle)->focus.moveRel(steps, speed) ? 1 : 0;
    MCR_C_CATCH(0)
}

int MCR_Focus_GetCurrentStep(MCRControlHandle handle) {
    if (!handle) return 0;
    return static_cast<TheiaMCR::MCRControl*>(handle)->focus.currentStep;
}

int MCR_Zoom_MoveAbs(MCRControlHandle handle, int steps, int speed) {
    if (!handle) return 0;
    MCR_C_TRY
    return static_cast<TheiaMCR::MCRControl*>(handle)->zoom.moveAbs(steps, speed) ? 1 : 0;
    MCR_C_CATCH(0)
}

int MCR_Zoom_MoveRel(MCRControlHandle handle, int steps, int speed) {
    if (!handle) return 0;
    MCR_C_TRY
    return static_cast<TheiaMCR::MCRControl*>(handle)->zoom.moveRel(steps, speed) ? 1 : 0;
    MCR_C_CATCH(0)
}

int MCR_Zoom_GetCurrentStep(MCRControlHandle handle) {
    if (!handle) return 0;
    return static_cast<TheiaMCR::MCRControl*>(handle)->zoom.currentStep;
}

int MCR_Iris_MoveAbs(MCRControlHandle handle, int steps, int speed) {
    if (!handle) return 0;
    MCR_C_TRY
    return static_cast<TheiaMCR::MCRControl*>(handle)->iris.moveAbs(steps, speed) ? 1 : 0;
    MCR_C_CATCH(0)
}

int MCR_Iris_MoveRel(MCRControlHandle handle, int steps, int speed) {
    if (!handle) return 0;
    MCR_C_TRY
    return static_cast<TheiaMCR::MCRControl*>(handle)->iris.moveRel(steps, speed) ? 1 : 0;
    MCR_C_CATCH(0)
}

int MCR_Iris_GetCurrentStep(MCRControlHandle handle) {
    if (!handle) return 0;
    return static_cast<TheiaMCR::MCRControl*>(handle)->iris.currentStep;
}

int MCR_IRC_SetState(MCRControlHandle handle, int state) {
    if (!handle) return 0;
    MCR_C_TRY
    return static_cast<TheiaMCR::MCRControl*>(handle)->IRC.state(state);
    MCR_C_CATCH(0)
}

}
