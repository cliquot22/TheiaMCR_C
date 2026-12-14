#include "TheiaMCR.h"
#include <iostream>
#include <chrono>
#include <thread>
#include <cmath>
#include <algorithm>
#include <mutex>
#include <cstdlib>
#include <spdlog/spdlog.h>
#include <spdlog/sinks/rotating_file_sink.h>
#include <spdlog/sinks/stdout_color_sinks.h>
#include <spdlog/sinks/null_sink.h>

// Internal logging helpers — not exposed in the public header
#define MCR_LOG_INFO(...)  do { if(g_logger) g_logger->info(__VA_ARGS__);  } while(0)
#define MCR_LOG_WARN(...)  do { if(g_logger) g_logger->warn(__VA_ARGS__);  } while(0)
#define MCR_LOG_ERROR(...) do { if(g_logger) g_logger->error(__VA_ARGS__); } while(0)
#define MCR_LOG_DEBUG(...) do { if(g_logger) g_logger->debug(__VA_ARGS__); } while(0)
#define MCR_LOG_TRACE(...) do { if(g_logger) g_logger->trace(__VA_ARGS__); } while(0)

namespace {
    // motor IDs as specified in the motor control documentation
    constexpr uint8_t MCR_FOCUS_MOTOR_ID = 0x01;
    constexpr uint8_t MCR_ZOOM_MOTOR_ID  = 0x02;
    constexpr uint8_t MCR_IRIS_MOTOR_ID  = 0x03;
    constexpr uint8_t MCR_IRC_MOTOR_ID   = 0x04;

    constexpr int MCR_FZ_DEFAULT_SPEED   = 1200;   // (pps)
    constexpr int MCR_IRIS_DEFAULT_SPEED = 100;    // (pps)
    constexpr int MCR_IRC_DEFAULT_SPEED  = 1000;   // (pps) 1ms/pulse
    constexpr int MCR_IRC_SWITCH_TIME    = 50;     // (ms)
    constexpr int MCR_HARDSTOP_TOLERANCE = 200;
    constexpr int MCR_BACKLASH_OVERSHOOT = 60;

    // reply lengths for commands whose data bytes can include 0x0D
    constexpr size_t FW_REPLY_LENGTH          = 7;
    constexpr size_t SN_REPLY_LENGTH          = 8;
    constexpr size_t MOTOR_SETUP_REPLY_LENGTH = 12;

    std::shared_ptr<spdlog::logger> g_logger;
    std::once_flag g_loggerOnce;   // the shared logger is created once, even if instances are created on several threads
    std::shared_ptr<spdlog::sinks::rotating_file_sink_mt> g_fileSink;

    std::string getLogDir() {
#ifdef _WIN32
        // _dupenv_s: bounded, allocating copy of the environment variable (getenv is deprecated by /sdl)
        char* base = nullptr;
        size_t len = 0;
        std::string dir = ".";
        if (_dupenv_s(&base, &len, "LOCALAPPDATA") == 0 && base != nullptr) dir = base;
        free(base);
        return dir + "\\TheiaMCR\\log";
#else
        const char* home = std::getenv("HOME");
        return std::string(home ? home : ".") + "/.local/share/TheiaMCR/log";
#endif
    }

    void initLogger(bool logFiles, bool moduleDebugLevel, bool communicationDebugLevel) {
        // Determine log level
        spdlog::level::level_enum level = spdlog::level::info;
        if (communicationDebugLevel)
            level = spdlog::level::trace;
        else if (moduleDebugLevel)
            level = spdlog::level::debug;

        std::vector<spdlog::sink_ptr> sinks;

        // Console sink (always on)
        auto consoleSink = std::make_shared<spdlog::sinks::stdout_color_sink_mt>();
        consoleSink->set_level(level);
        consoleSink->set_pattern("[%H:%M:%S.%e] [%^%5l%$] TheiaMCR: %v");
        sinks.push_back(consoleSink);

        // File sink (only when logFiles=true)
        // The log file path includes the user name so it is only logged at DEBUG (also in error messages).
        std::string logDir;
        std::string fileError, fileErrorDetail;
        if (logFiles) {
            try {
                logDir = getLogDir();
                std::filesystem::create_directories(logDir);
                std::string logPath = logDir +
#ifdef _WIN32
                    "\\TheiaMCR.log";
#else
                    "/TheiaMCR.log";
#endif
                g_fileSink = std::make_shared<spdlog::sinks::rotating_file_sink_mt>(
                    logPath, 1024 * 1024 * 2, 5); // 2MB, 5 rotating files
                g_fileSink->set_level(level);
                g_fileSink->set_pattern("[%Y-%m-%d %H:%M:%S.%e] [%l] TheiaMCR: %v");
                sinks.push_back(g_fileSink);
            } catch (const std::filesystem::filesystem_error& e) {
                fileError = e.code().message();     // OS error text without the path
                fileErrorDetail = e.what();
                g_fileSink.reset();
            } catch (const std::exception& e) {
                fileError = "the log file could not be opened";
                fileErrorDetail = e.what();
                g_fileSink.reset();
            }
        }

        g_logger = std::make_shared<spdlog::logger>("TheiaMCR", sinks.begin(), sinks.end());
        g_logger->set_level(level);
        g_logger->flush_on(spdlog::level::warn);
        try {
            spdlog::register_logger(g_logger);
        } catch (const spdlog::spdlog_ex&) {
            // the calling program already registered a logger named "TheiaMCR"; keep using ours unregistered
        }

        if (!fileError.empty()) {
            g_logger->error("Failed to set up file logging ({})", fileError);
            g_logger->debug("File logging error: {}", fileErrorDetail);
        } else if (g_fileSink) {
            g_logger->debug("Log file path {}", logDir);
        }
    }

    // Check an input parameter from the calling program before it is used to build a board command.
    bool checkRange(const char* name, int value, int minValue, int maxValue) {
        if (value < minValue || value > maxValue) {
            MCR_LOG_WARN("{} ({}) is outside range {}~{}", name, value, minValue, maxValue);
            return false;
        }
        return true;
    }

    // Speed range for the motor (false if the motor speed can't be set)
    bool speedRange(uint8_t motorID, int& minSpeed, int& maxSpeed) {
        if (motorID == MCR_FOCUS_MOTOR_ID || motorID == MCR_ZOOM_MOTOR_ID) {
            minSpeed = TheiaMCR::MCR_FZ_MIN_SPEED;
            maxSpeed = TheiaMCR::MCR_FZ_MAX_SPEED;
            return true;
        }
        if (motorID == MCR_IRIS_MOTOR_ID) {
            minSpeed = TheiaMCR::MCR_IRIS_MIN_SPEED;
            maxSpeed = TheiaMCR::MCR_IRIS_MAX_SPEED;
            return true;
        }
        return false;
    }

    // focusInit / zoomInit / irisInit parameter checks
    bool checkMotorInit(const char* motorName, uint8_t motorID, int steps, int pi, int accel, int homingSpeed) {
        std::string n(motorName);
        bool ok = checkRange((n + " steps").c_str(), steps, 0, TheiaMCR::MCR_MAX_COMMAND_VALUE);
        ok = checkRange((n + " pi").c_str(), pi, 0, std::max(steps, 0)) && ok;
        ok = checkRange((n + " accel").c_str(), accel, 0, TheiaMCR::MCR_MAX_COMMAND_VALUE) && ok;
        if (homingSpeed != -1) {
            int lo = 0, hi = 0;
            speedRange(motorID, lo, hi);
            ok = checkRange((n + " homingSpeed").c_str(), homingSpeed, lo, hi) && ok;
        }
        return ok;
    }

    std::vector<uint8_t> moveCommand(uint8_t cmdByte, uint8_t motorID, int steps, int speed) {
        return {
            cmdByte, motorID,
            static_cast<uint8_t>((steps >> 8) & 0xFF), static_cast<uint8_t>(steps & 0xFF),
            1,
            static_cast<uint8_t>((speed >> 8) & 0xFF), static_cast<uint8_t>(speed & 0xFF),
            0x0D
        };
    }

    // Caller-supplied text (the serial port name) is shortened in log messages so a very long value can't fill the log.
    std::string logText(const std::string& text) {
        constexpr size_t MAX_LOG_TEXT = 64;
        if (text.size() <= MAX_LOG_TEXT) return text;
        return text.substr(0, MAX_LOG_TEXT) + "... (" + std::to_string(text.size()) + " characters)";
    }

    const char* motorName(uint8_t motorID) {
        switch (motorID) {
            case MCR_FOCUS_MOTOR_ID: return "focus";
            case MCR_ZOOM_MOTOR_ID:  return "zoom";
            case MCR_IRIS_MOTOR_ID:  return "iris";
            case MCR_IRC_MOTOR_ID:   return "IRC";
            default:                 return "unknown";
        }
    }
} // anonymous namespace

namespace TheiaMCR {

// Motor implementation
Motor::Motor() : parent(nullptr), motorID(0) {}

Motor::Motor(MCRControl* parent, uint8_t id) : parent(parent), motorID(id) {}

Motor::Motor(MCRControl* parent, uint8_t id, int steps, int pi)
    : parent(parent), motorID(id), maxSteps(steps), PIStep(pi), initialized(true) {
    PISide = ((steps - pi) < pi) ? 1 : -1;
}

// Resolve the speed for a move: 0 = current speed (or the default), otherwise it must be in the motor's range.
bool Motor::checkMoveSpeed(int& speed, const char* function) const {
    if (speed == 0) {
        speed = (currentSpeed > 0) ? currentSpeed
              : (motorID == MCR_IRIS_MOTOR_ID ? MCR_IRIS_DEFAULT_SPEED : MCR_FZ_DEFAULT_SPEED);
        return true;
    }
    int lo = 0, hi = 0;
    if (!speedRange(motorID, lo, hi)) return false;
    return checkRange((std::string(function) + " speed").c_str(), speed, lo, hi);
}

bool Motor::moveAbs(int steps, int speed) {
    if (!parent || !initialized) {
        MCR_LOG_WARN("moveAbs: {} motor is not initialized", motorName(motorID));
        return false;
    }
    if (motorID == MCR_IRC_MOTOR_ID) {
        MCR_LOG_WARN("moveAbs function not supported by motor {}", motorID);
        return false;
    }
    if (!checkRange("moveAbs step", steps, 0, MCR_MAX_ABS_STEP)) return false;
    if (!checkMoveSpeed(speed, "moveAbs")) return false;
    MCR_LOG_DEBUG("moveAbs motor={:#04x} steps={} speed={}", motorID, steps, speed);

    uint8_t cmdByte = 0x73; // Built-in absolute move command
    int stepDist = std::abs(PIStep - steps);

    if (motorID == MCR_IRIS_MOTOR_ID) {
        // Iris has no home switch, so move home (0x66 max) first, then relative back
        std::vector<uint8_t> irisCmd = moveCommand(0x66, motorID, maxSteps, speed);
        if (!parent->sendMoveCmd(irisCmd, 1000)) {
            MCR_LOG_WARN("moveAbs motor={:#04x} iris home command failed", motorID);
            return false;
        }

        cmdByte = 0x62;
        stepDist = steps;
    }

    std::vector<uint8_t> cmd = moveCommand(cmdByte, motorID, stepDist, speed);

    // For focus/zoom: if current position is past the PI switch, move back first so 0x73 can seek PI.
    // This matches Python moveAbs pre-move logic when calling moveAbs directly (not via home()).
    if (motorID != MCR_IRIS_MOTOR_ID) {
        bool pastPI = (PISide == 1 && currentStep > PIStep) ||
                      (PISide == -1 && currentStep < PIStep);
        if (pastPI && steps <= PIStep) {
            int awaySteps = std::min(std::abs(currentStep - PIStep) + MCR_HARDSTOP_TOLERANCE, MCR_MAX_COMMAND_VALUE);
            uint8_t backDir = (PISide == 1) ? 0x62 : 0x66;
            std::vector<uint8_t> backCmd = moveCommand(backDir, motorID, awaySteps, speed);
            int backWait = static_cast<int>((awaySteps / static_cast<double>(speed)) * 1000 * 1.15) + 500;
            MCR_LOG_DEBUG("moveAbs motor={:#04x} backing away {} steps before homing", motorID, awaySteps);
            if (!parent->sendMoveCmd(backCmd, backWait)) {
                MCR_LOG_ERROR("moveAbs motor={:#04x} PI right-siding error (backing away failed)", motorID);
                return false;
            }
            std::this_thread::sleep_for(std::chrono::milliseconds(200));
        }
    }

    int waitTimeMs = static_cast<int>(((stepDist + maxSteps) / static_cast<double>(speed)) * 1000 * 1.30);
    bool success = parent->sendMoveCmd(cmd, waitTimeMs);
    if (success) {
        currentStep = steps;
        MCR_LOG_DEBUG("moveAbs motor={:#04x} arrived at step={}", motorID, currentStep);
    } else {
        MCR_LOG_WARN("moveAbs motor={:#04x} failed", motorID);
    }
    return success;
}

bool Motor::moveRel(int steps, int speed, bool correctForBL) {
    if (!parent || !initialized) {
        MCR_LOG_WARN("moveRel: {} motor is not initialized", motorName(motorID));
        return false;
    }
    if (motorID == MCR_IRC_MOTOR_ID) {
        MCR_LOG_WARN("moveRel function not supported by motor {}", motorID);
        return false;
    }
    if (!checkRange("moveRel steps", steps, -MCR_MAX_REL_STEPS, MCR_MAX_REL_STEPS)) return false;
    if (!checkMoveSpeed(speed, "moveRel")) return false;
    if (steps == 0) {
        MCR_LOG_DEBUG("moveRel motor={:#04x} 0 steps, no move", motorID);
        return true;
    }
    MCR_LOG_DEBUG("moveRel motor={:#04x} steps={} speed={} BL={}", motorID, steps, speed, correctForBL);

    uint8_t cmdByte;
    int absSteps = std::abs(steps);

    if (motorID == MCR_IRIS_MOTOR_ID) {
        cmdByte = (steps >= 0) ? 0x62 : 0x66;
    } else {
        cmdByte = (steps >= 0) ? 0x66 : 0x62;
    }

    std::vector<uint8_t> cmd = moveCommand(cmdByte, motorID, absSteps, speed);
    int waitTimeMs = static_cast<int>((absSteps / static_cast<double>(speed)) * 1000 * 1.15);

    // Backlash correction: if moving towards PI, overshoot then move back
    bool movingTowardPI = (steps * PISide > 0);
    if (correctForBL && movingTowardPI && motorID != MCR_IRIS_MOTOR_ID) {
        int limitPos = respectLimits ? PIStep : (PISide == 1 ? maxSteps : 0);
        int blCorrection = std::max(0, std::min(MCR_BACKLASH_OVERSHOOT,
            std::abs(limitPos - (currentStep + steps))));

        // Overshoot move (absSteps <= 10000 so the overshoot still fits in 2 bytes)
        int overshootSteps = absSteps + blCorrection;
        cmd = moveCommand(cmdByte, motorID, overshootSteps, speed);
        int overshootWait = static_cast<int>((overshootSteps / static_cast<double>(speed)) * 1000 * 1.15);
        bool success = parent->sendMoveCmd(cmd, overshootWait);
        if (success && blCorrection > 0) {
            std::this_thread::sleep_for(std::chrono::milliseconds(50));
            // Move back by blCorrection
            uint8_t backCmd = (cmdByte == 0x66) ? 0x62 : 0x66;
            cmd = moveCommand(backCmd, motorID, blCorrection, speed);
            int backWait = static_cast<int>((blCorrection / static_cast<double>(speed)) * 1000 * 1.15);
            success = parent->sendMoveCmd(cmd, backWait);
        }
        if (success) currentStep += steps;
        return success;
    }

    bool success = parent->sendMoveCmd(cmd, waitTimeMs);
    if (success) {
        currentStep += steps;
    }
    return success;
}

bool Motor::home() {
    if (!parent || !initialized) {
        MCR_LOG_WARN("home: {} motor is not initialized", motorName(motorID));
        return false;
    }
    if (motorID == MCR_IRC_MOTOR_ID) {
        MCR_LOG_WARN("home function not supported by motor {}", motorID);
        return false;
    }
    if (motorID == MCR_IRIS_MOTOR_ID) { // Iris uses moveAbs directly
        return moveAbs(0, MCR_IRIS_DEFAULT_SPEED);
    }

    int speed = (homingSpeed > 0) ? homingSpeed : (currentSpeed > 0 ? currentSpeed : MCR_FZ_DEFAULT_SPEED);

    // Re-enable limit switch if currently disabled — 0x73 requires the PI switch to be active
    bool restoreLimits = false;
    if (!respectLimits) {
        restoreLimits = true;
        setRespectLimits(true);
        std::this_thread::sleep_for(std::chrono::milliseconds(50));
    }

    // If motor is past the PI position, back away first so 0x73 can seek PI from the correct side
    if ((PISide == 1 && currentStep > PIStep) || (PISide == -1 && currentStep < PIStep)) {
        int awaySteps = std::min(std::abs(currentStep - PIStep) + MCR_HARDSTOP_TOLERANCE, MCR_MAX_COMMAND_VALUE);
        uint8_t backDir = (PISide == 1) ? 0x62 : 0x66;
        std::vector<uint8_t> backCmd = moveCommand(backDir, motorID, awaySteps, speed);
        int backWait = static_cast<int>((awaySteps / static_cast<double>(speed)) * 1000 * 1.15) + 500;
        MCR_LOG_DEBUG("home motor={:#04x} backing {} steps before seek", motorID, awaySteps);
        if (!parent->sendMoveCmd(backCmd, backWait)) {
            MCR_LOG_ERROR("home motor={:#04x} PI right-siding error (backing away failed)", motorID);
            if (restoreLimits) setRespectLimits(false);
            return false;
        }
        std::this_thread::sleep_for(std::chrono::milliseconds(200));
    }

    // Issue 0x73 with stepDist=0 — motor seeks PI switch and stops
    std::vector<uint8_t> cmd = moveCommand(0x73, motorID, 0, speed);
    int waitTimeMs = static_cast<int>((maxSteps / static_cast<double>(speed)) * 1000 * 1.30) + 500;
    MCR_LOG_DEBUG("home motor={:#04x} seeking PI", motorID);
    bool success = parent->sendMoveCmd(cmd, waitTimeMs);

    if (success) {
        currentStep = PIStep;
        MCR_LOG_DEBUG("home motor={:#04x} arrived at PIStep={}", motorID, PIStep);
    } else {
        MCR_LOG_WARN("home motor={:#04x} failed", motorID);
    }

    // Restore disabled-limits state if it was off before homing
    if (restoreLimits) {
        setRespectLimits(false);
    }

    return success;
}

int Motor::setMotorSpeed(int speed) {
    int lo = 0, hi = 0;
    if (!speedRange(motorID, lo, hi)) {
        MCR_LOG_WARN("setMotorSpeed function not supported by motor {}", motorID);
        return -1;
    }
    if (!checkRange("setMotorSpeed speed", speed, lo, hi)) return -1;
    currentSpeed = speed;
    MCR_LOG_DEBUG("setMotorSpeed motor={:#04x} speed={}", motorID, currentSpeed);
    return 0;
}

int Motor::setHomingSpeed(int speed) {
    int lo = 0, hi = 0;
    if (!speedRange(motorID, lo, hi)) {
        MCR_LOG_WARN("setHomingSpeed function not supported by motor {}", motorID);
        return -1;
    }
    if (!checkRange("setHomingSpeed speed", speed, lo, hi)) return -1;
    homingSpeed = speed;
    MCR_LOG_DEBUG("setHomingSpeed motor={:#04x} speed={}", motorID, homingSpeed);
    return 0;
}

bool Motor::setRespectLimits(bool state) {
    if (!parent || (motorID != MCR_FOCUS_MOTOR_ID && motorID != MCR_ZOOM_MOTOR_ID)) {
        MCR_LOG_INFO("No PI for this motor");
        return false;   // focus/zoom only; respectLimits is not changed
    }
    if (!initialized) {
        MCR_LOG_WARN("setRespectLimits: {} motor is not initialized", motorName(motorID));
        return false;
    }
    respectLimits = state;
    MCR_LOG_INFO("PI limit for {} set to {}", motorName(motorID), state);

    // Read current motor config from board
    std::vector<uint8_t> getCmd = {0x67, motorID, 0x0D};
    std::vector<uint8_t> res;
    if (!parent->sendCmd(getCmd, res, 100, MOTOR_SETUP_REPLY_LENGTH)) return false;
    if (res.size() != MOTOR_SETUP_REPLY_LENGTH || res[0] != 0x67 || res[1] != motorID || res.back() != 0x0D) {
        MCR_LOG_WARN("setRespectLimits: unexpected motor setup reply ({} bytes)", res.size());
        return false;
    }

    // Build write command from the read response, modifying only the stop bits
    std::vector<uint8_t> setCmd(res);
    setCmd[0] = 0x63;
    setCmd[3] = 0;
    setCmd[4] = 0;
    if (state) {
        if (PISide == 1)
            setCmd[3] = 1; // use wide/far (left) stop
        else
            setCmd[4] = 1; // use tele/near (right) stop
    }

    std::vector<uint8_t> resp;
    if (!parent->sendCmd(setCmd, resp, 100)) return false;
    return (resp.size() >= 2 && resp[1] == 0x00);
}

int Motor::state(int newState) {
    if (!parent || motorID != MCR_IRC_MOTOR_ID) {
        MCR_LOG_WARN("state function not supported by motor {}", motorID);
        return 0;
    }
    if (!initialized) {
        MCR_LOG_WARN("state: IRC is not initialized");
        return 0;
    }
    if (!checkRange("IRC state", newState, 1, 2)) return 0;

    int steps = (newState == 1) ? -MCR_IRC_SWITCH_TIME : MCR_IRC_SWITCH_TIME;
    uint8_t cmdByte = (steps >= 0) ? 0x66 : 0x62;
    std::vector<uint8_t> cmd = moveCommand(cmdByte, motorID, std::abs(steps), MCR_IRC_DEFAULT_SPEED);
    if (!parent->sendMoveCmd(cmd, 500)) return 0;
    return newState;
}

std::tuple<bool, int, bool, bool, int, int, int, int> Motor::readMotorSetup() {
    auto err = std::make_tuple(false, -1, false, false, -1, -1, -1, -1);
    if (!parent) return err;

    std::vector<uint8_t> cmd = {0x67, motorID, 0x0D};
    std::vector<uint8_t> resp;
    if (!parent->sendCmd(cmd, resp, 100, MOTOR_SETUP_REPLY_LENGTH)) return err;
    if (resp.size() != MOTOR_SETUP_REPLY_LENGTH || resp[0] != 0x67 || resp[1] == 0xFF || resp.back() != 0x0D) {
        MCR_LOG_WARN("readMotorSetup: unexpected reply ({} bytes)", resp.size());
        return err;
    }

    int motorType       = resp[2];
    bool useWideFarStop = resp[3] != 0;
    bool useTeleNear    = resp[4] != 0;
    int maxStepsVal     = (resp[5] << 8) | resp[6];
    int minSpeedVal     = (resp[7] << 8) | resp[8];
    int maxSpeedVal     = (resp[9] << 8) | resp[10];

    return std::make_tuple(true, motorType, useWideFarStop, useTeleNear, maxStepsVal, minSpeedVal, maxSpeedVal, 0);
}

bool Motor::writeMotorSetup(bool useWideFarStop, bool useTeleNearStop, int maxStepsVal, int minSpeedVal, int maxSpeedVal) {
    if (!parent || !initialized) {
        MCR_LOG_WARN("writeMotorSetup: {} motor is not initialized", motorName(motorID));
        return false;
    }
    // check the inputs before they are written to the board EEPROM
    bool ok = checkRange("maxSteps", maxStepsVal, 1, MCR_MAX_COMMAND_VALUE);
    ok = checkRange("minSpeed", minSpeedVal, 1, MCR_MAX_COMMAND_VALUE) && ok;
    ok = checkRange("maxSpeed", maxSpeedVal, 1, MCR_MAX_COMMAND_VALUE) && ok;
    if (!ok) return false;

    uint8_t motorType = (motorID == MCR_IRC_MOTOR_ID) ? 0x01 : 0x00; // IRC is DC motor
    std::vector<uint8_t> cmd = {
        0x63,
        motorID,
        motorType,
        (uint8_t)(useWideFarStop ? 1 : 0),
        (uint8_t)(useTeleNearStop ? 1 : 0),
        (uint8_t)((maxStepsVal >> 8) & 0xFF),
        (uint8_t)(maxStepsVal & 0xFF),
        (uint8_t)((minSpeedVal >> 8) & 0xFF),
        (uint8_t)(minSpeedVal & 0xFF),
        (uint8_t)((maxSpeedVal >> 8) & 0xFF),
        (uint8_t)(maxSpeedVal & 0xFF),
        0x0D
    };
    std::vector<uint8_t> resp;
    if (!parent->sendCmd(cmd, resp, 100)) return false;
    return (resp.size() >= 2 && resp[1] == 0x00);
}


// MCRControl implementation
MCRControl::MCRControl(const std::string& portName, bool logFiles, bool moduleDebugLevel, bool communicationDebugLevel)
    : MCRControl(std::make_unique<SimpleSerial>(), portName, logFiles, moduleDebugLevel, communicationDebugLevel) {}

MCRControl::MCRControl(std::unique_ptr<ISerialPort> serialPort, const std::string& portName,
                       bool logFiles, bool moduleDebugLevel, bool communicationDebugLevel)
    : serialPortName(portName), port(std::move(serialPort)),
      focus(this, MCR_FOCUS_MOTOR_ID), zoom(this, MCR_ZOOM_MOTOR_ID),
      iris(this, MCR_IRIS_MOTOR_ID), IRC(this, MCR_IRC_MOTOR_ID) {
    connect(logFiles, moduleDebugLevel, communicationDebugLevel);
}

void MCRControl::connect(bool logFiles, bool moduleDebugLevel, bool communicationDebugLevel) {
    // Initialize the shared logger once (std::call_once: safe when instances are created on different threads)
    bool created = false;
    std::call_once(g_loggerOnce, [&] {
        initLogger(logFiles, moduleDebugLevel, communicationDebugLevel);
        created = true;
    });
    if (!created && g_logger) {
        // Re-apply level if parameters differ from default
        spdlog::level::level_enum level = spdlog::level::info;
        if (communicationDebugLevel) level = spdlog::level::trace;
        else if (moduleDebugLevel)   level = spdlog::level::debug;
        g_logger->set_level(level);
    }

    MCR_LOG_INFO("TheiaMCR module version {}", MCR_REVISION);
    if (!port) {
        MCR_LOG_ERROR("No serial port for {}", logText(serialPortName));
        return;
    }
    if (!port->open(serialPortName)) {
        MCR_LOG_ERROR("Failed to open serial port {} ({})", logText(serialPortName), port->lastError());
        return;
    }
    MCR_LOG_INFO("Serial port {} opened", logText(serialPortName));

    // Send test command to verify an MCR board is connected (mirrors Python __init__ behaviour)
    boardInitialized = true;    // needed by sendCmd
    std::vector<uint8_t> resp;
    if (!readFWReply(resp)) {
        MCR_LOG_ERROR("No MCR board reply on {} — check the connection, power, and port", logText(serialPortName));
        boardInitialized = false;
    } else if (resp[1] < MCR_MIN_FW_MAJOR) {
        MCR_LOG_ERROR("Board firmware {:X}.x is not supported (requires {}.x or later)", resp[1], MCR_MIN_FW_MAJOR);
        boardInitialized = false;
    } else {
        MCR_LOG_INFO("Board connected on {} | FW revision: {}", logText(serialPortName), readFWRevision());
    }

    if (!boardInitialized) {
        // release the port (and its lock) so it can be used again
        port->close();
        MCR_LOG_INFO("Serial port {} closed", logText(serialPortName));
    }
}

MCRControl::~MCRControl() {
    close();
}

void MCRControl::close() {
    // properly release all resources (the port is closed even if board initialization failed)
    if (port && port->isOpen()) {
        port->close();
        MCR_LOG_INFO("Serial port {} closed", logText(serialPortName));
    }

    if (boardInitialized) {
        // Reset motor objects to non-initialized state
        focus = Motor();
        zoom = Motor();
        iris = Motor();
        IRC = Motor();
        boardInitialized = false;
    }
}

void MCRControl::closeLogFiles() {
    if (g_fileSink) {
        MCR_LOG_INFO("Closing log file");
        g_fileSink->flush();
        if (g_logger) {
            // Remove the file sink from the logger, keep console
            auto& sinks = g_logger->sinks();
            sinks.erase(std::remove(sinks.begin(), sinks.end(),
                std::static_pointer_cast<spdlog::sinks::sink>(g_fileSink)), sinks.end());
        }
        g_fileSink.reset();
    }
}

void MCRControl::setLogLevel(int level) {
    spdlog::level::level_enum spdLevel;
    switch (level) {
        case 0: spdLevel = spdlog::level::off;      break;
        case 1: spdLevel = spdlog::level::err;       break;
        case 2: spdLevel = spdlog::level::warn;      break;
        case 3: spdLevel = spdlog::level::info;      break;
        case 4: spdLevel = spdlog::level::debug;     break;
        case 5: spdLevel = spdlog::level::trace;     break;
        default: spdLevel = spdlog::level::info;     break;
    }
    if (g_logger) {
        g_logger->set_level(spdLevel);
        for (auto& sink : g_logger->sinks())
            sink->set_level(spdLevel);
    }
}

bool MCRControl::focusInit(int steps, int pi, bool move, int accel, int homingSpeed) {
    if (!boardInitialized) {
        MCR_LOG_WARN("focusInit can't be called because board isn't initialized");
        return false;
    }
    if (!checkMotorInit("focus", MCR_FOCUS_MOTOR_ID, steps, pi, accel, homingSpeed)) return false;
    MCR_LOG_INFO("Focus init: maxSteps={}, PIStep={}", steps, pi);
    focus = Motor(this, MCR_FOCUS_MOTOR_ID, steps, pi);
    focus.currentSpeed = MCR_FZ_DEFAULT_SPEED;
    focus.homingSpeed  = (homingSpeed == -1) ? MCR_FZ_DEFAULT_SPEED : homingSpeed;
    if (move) {
        MCR_LOG_DEBUG("Focus homing to PI position {}", pi);
        return focus.home();
    }
    return true;
}

bool MCRControl::zoomInit(int steps, int pi, bool move, int accel, int homingSpeed) {
    if (!boardInitialized) {
        MCR_LOG_WARN("zoomInit can't be called because board isn't initialized");
        return false;
    }
    if (!checkMotorInit("zoom", MCR_ZOOM_MOTOR_ID, steps, pi, accel, homingSpeed)) return false;
    MCR_LOG_INFO("Zoom init: maxSteps={}, PIStep={}", steps, pi);
    zoom = Motor(this, MCR_ZOOM_MOTOR_ID, steps, pi);
    zoom.currentSpeed = MCR_FZ_DEFAULT_SPEED;
    zoom.homingSpeed  = (homingSpeed == -1) ? MCR_FZ_DEFAULT_SPEED : homingSpeed;
    if (move) {
        MCR_LOG_DEBUG("Zoom homing to PI position {}", pi);
        return zoom.home();
    }
    return true;
}

bool MCRControl::irisInit(int steps, bool move, int homingSpeed) {
    if (!boardInitialized) {
        MCR_LOG_WARN("irisInit can't be called because board isn't initialized");
        return false;
    }
    if (!checkMotorInit("iris", MCR_IRIS_MOTOR_ID, steps, 0, 0, homingSpeed)) return false;
    MCR_LOG_INFO("Iris init: maxSteps={}", steps);
    iris = Motor(this, MCR_IRIS_MOTOR_ID, steps, 0);
    iris.currentSpeed = MCR_IRIS_DEFAULT_SPEED;
    iris.homingSpeed  = (homingSpeed == -1) ? MCR_IRIS_DEFAULT_SPEED : homingSpeed;
    if (move) {
        MCR_LOG_DEBUG("Iris homing");
        return iris.home();
    }
    return true;
}

bool MCRControl::IRCInit() {
    if (!boardInitialized) {
        MCR_LOG_WARN("IRCInit can't be called because board isn't initialized");
        return false;
    }
    MCR_LOG_INFO("IRC init");
    IRC = Motor(this, MCR_IRC_MOTOR_ID, 1000, 0);
    IRC.currentSpeed = MCR_IRC_DEFAULT_SPEED;
    IRC.homingSpeed = MCR_IRC_DEFAULT_SPEED;
    return true;
}

bool MCRControl::sendCmd(const std::vector<uint8_t>& cmd, std::vector<uint8_t>& response, int waitTimeMs, size_t expectedLen) {
    response.clear();
    if (!boardInitialized || !port) return false;

    // check for 0-length command
    if (cmd.empty()) {
        MCR_LOG_ERROR("Command string is empty");
        response = {0x74, 0x01, 0x0D};
        return false;
    }

    // Log outgoing bytes at trace level (communicationDebugLevel)
    if (g_logger && g_logger->level() <= spdlog::level::trace) {
        std::string hex;
        for (auto b : cmd) { char buf[4]; snprintf(buf, sizeof(buf), "%02X ", b); hex += buf; }
        MCR_LOG_TRACE("TX: {}", hex);
    }

    // Clear any leftover data in serial rx buffer (bounded so a board that keeps sending can't hang here)
    std::vector<uint8_t> dummy;
    for (int i = 0; i < 64 && port->inWaiting() > 0; ++i) {
        if (port->read(dummy, 64, 5) <= 0) break;
    }

    if (port->write(cmd) != static_cast<int>(cmd.size())) {
        MCR_LOG_ERROR("Serial port {} write failed (connection lost)", logText(serialPortName));
        return false;
    }

    // Read the response byte-by-byte.
    //
    // com0com quirk: the virtual port driver only flushes its internal write
    // buffer to the other side when the sending end's overlapped ReadFile
    // completes (or is cancelled).  Using one long blocking read (e.g. 1000 ms)
    // means the data never arrives during the wait.  Polling with a short
    // interval (POLL_MS) causes the ReadFile to cancel and re-issue every
    // POLL_MS, which triggers the flush.  On real USB-CDC hardware the extra
    // cancel/re-issue overhead is negligible (<< 1 ms per cycle).
    //
    // A reply ends at the 0x0D end byte, or after expectedLen bytes when the data bytes can include 0x0D.
    static const size_t MAX_REPLY_LENGTH = 12;
    const size_t replyLength = (expectedLen > 0) ? std::min(expectedLen, MAX_REPLY_LENGTH) : MAX_REPLY_LENGTH;
    static const int POLL_MS = 50;   // flush interval for com0com compatibility
    auto deadline = std::chrono::steady_clock::now()
                    + std::chrono::milliseconds(std::max(waitTimeMs, 0) + 2000);

    while (response.size() < replyLength) {
        std::vector<uint8_t> byteBuffer;
        // After the first byte arrives use a generous inter-byte timeout so a
        // slow board doesn't split the packet across poll boundaries.
        int tmo = response.empty() ? POLL_MS : 200;
        int n = port->read(byteBuffer, 1, tmo);
        if (n < 0) {
            // port error (e.g. USB cable unplugged): stop now instead of polling a dead port until the deadline
            MCR_LOG_ERROR("Serial port {} read failed (connection lost)", logText(serialPortName));
            response.clear();
            return false;
        }
        if (n > 0 && !byteBuffer.empty()) {
            response.push_back(byteBuffer[0]);
            if (expectedLen == 0 && byteBuffer[0] == 0x0D) {
                break; // Complete response received
            }
        } else if (!response.empty()) {
            break; // Inter-byte timeout after first byte — treat as end of packet
        }
        if (std::chrono::steady_clock::now() >= deadline) {
            break; // Overall deadline exceeded
        }
    }

    // Log response bytes at trace level
    if (g_logger && g_logger->level() <= spdlog::level::trace && !response.empty()) {
        std::string hex;
        for (auto b : response) { char buf[4]; snprintf(buf, sizeof(buf), "%02X ", b); hex += buf; }
        MCR_LOG_TRACE("RX: {}", hex);
    }

    return !response.empty();
}

// Send a motor move command.  The board replies 0x74 0x00 0x0D when the move is done and 0x74 0x01 0x0D
// when it failed.  Only the exact "move done" reply is a success, so a reply from another device or a
// corrupted reply (e.g. 0x00 0x00 0x00) never updates the motor position.
bool MCRControl::sendMoveCmd(const std::vector<uint8_t>& cmd, int waitTimeMs) {
    static const std::vector<uint8_t> MOVE_DONE = {0x74, 0x00, 0x0D};
    std::vector<uint8_t> resp;
    if (sendCmd(cmd, resp, waitTimeMs) && resp == MOVE_DONE) return true;

    if (resp.empty()) {
        MCR_LOG_ERROR("Motor {:#04x} move command failed (no reply from the board)", cmd.size() > 1 ? cmd[1] : 0);
    } else {
        std::string hex;
        for (size_t i = 0; i < resp.size() && i < 12; ++i) { char buf[4]; snprintf(buf, sizeof(buf), "%02X ", resp[i]); hex += buf; }
        MCR_LOG_ERROR("Motor {:#04x} move command failed (board reply {})", cmd.size() > 1 ? cmd[1] : 0, hex);
    }
    // check the board is still connected (the move is not repeated: the motor position is unknown after a failed move)
    MCR_LOG_WARN("Rechecking MCR board communication...");
    bool ok = checkBoardCommunication();
    MCR_LOG_WARN("...Communication with MCR board {}", ok ? "OK" : "failed");
    return false;
}

// Send the FW revision request and check the reply is from an MCR board: 7 bytes, 0x76 ... 0x0D
bool MCRControl::readFWReply(std::vector<uint8_t>& resp) {
    std::vector<uint8_t> cmd = {0x76, 0x0D};
    if (!sendCmd(cmd, resp, 10, FW_REPLY_LENGTH)) return false;
    if (resp.size() != FW_REPLY_LENGTH || resp[0] != 0x76 || resp.back() != 0x0D) {
        MCR_LOG_WARN("Unexpected FW revision reply ({} bytes)", resp.size());
        return false;
    }
    return true;
}

// Each part of the revision is a hex digit (ex. revision 5.10.1 is '5.A.1.0.0')
std::string MCRControl::readFWRevision() {
    if (!boardInitialized) {
        MCR_LOG_WARN("readFWRevision can't be called because board isn't initialized");
        return "";
    }
    std::vector<uint8_t> resp;
    if (readFWReply(resp)) {
        std::string fw = "";
        for (size_t i = 1; i + 1 < resp.size(); ++i) {
            char hexStr[4];
            snprintf(hexStr, sizeof(hexStr), "%X", resp[i]);
            if (!fw.empty()) fw += ".";
            fw += hexStr;
        }
        MCR_LOG_DEBUG("FW revision: {}", fw);
        return fw;
    }
    MCR_LOG_WARN("readFWRevision: no valid response from board");
    return "";
}

std::string MCRControl::readBoardSN() {
    if (!boardInitialized) {
        MCR_LOG_WARN("readBoardSN can't be called because board isn't initialized");
        return "";
    }
    std::vector<uint8_t> cmd = {0x79, 0x0D};
    std::vector<uint8_t> resp;
    if (sendCmd(cmd, resp, 10, SN_REPLY_LENGTH) && resp.size() == SN_REPLY_LENGTH &&
        resp[0] == 0x79 && resp.back() == 0x0D) {
        // Same format as the Python module: the reply bytes are hex digits read as decimal digits,
        // bytes 1-2 give the 3 digit prefix (last digit dropped) and bytes 4-6 the 6 digit number (ex. '055-008095')
        char prefix[8];
        char number[8];
        snprintf(prefix, sizeof(prefix), "%02x%02x", resp[1], resp[2]);
        snprintf(number, sizeof(number), "%02x%02x%02x", resp[resp.size() - 4], resp[resp.size() - 3], resp[resp.size() - 2]);
        std::string sn = std::string(prefix).substr(0, 3) + "-" + number;
        MCR_LOG_INFO("Board serial number {}", sn);
        return sn;
    }
    MCR_LOG_WARN("readBoardSN: no valid response from board");
    return "";
}

bool MCRControl::checkBoardCommunication() {
    if (!boardInitialized || !port) return false;
    std::vector<uint8_t> resp;
    if (readFWReply(resp)) {
        MCR_LOG_DEBUG("MCR communication verified");
        return true;
    }

    // Attempt to reinitialize the serial port once
    MCR_LOG_WARN("No board reply on {}, reopening the serial port", logText(serialPortName));
    port->close();
    if (!port->open(serialPortName)) {
        MCR_LOG_ERROR("Failed to reopen serial port {} ({})", logText(serialPortName), port->lastError());
        return false;
    }
    if (readFWReply(resp)) {
        MCR_LOG_INFO("MCR communication restored on {}", logText(serialPortName));
        return true;
    }
    MCR_LOG_ERROR("No board reply on {} after reopening the serial port", logText(serialPortName));
    return false;
}

} // namespace TheiaMCR
