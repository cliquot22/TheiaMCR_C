// Example for using the TheiaMCR C++ library (native C++ API, TheiaMCR.h).
// A MCR600 series control board must be connected to the computer via USB.
//
// BUILD:
//   cmake -B build -DBUILD_EXAMPLES=ON
//   cmake --build build --config Release --target Example_3.5
//
// RUN (interactive): follow the console prompts to select the com port, lens type, and the examples to run
//   build/Release/Example_3.5.exe            (Windows)
//   build/Example_3.5                        (Linux)
// RUN (no prompts): give the com port, lens type and test numbers on the command line
//   Example_3.5 COM10 TL1250 1 3             (Windows)
//   Example_3.5 /dev/ttyACM0 TL410 3         (Linux; the user needs access to the port: sudo usermod -a -G dialout $USER)
//
// The same examples are in Examples/python/Example_3.5.py (Python bindings) and in the TheiaMCR Python module.
//
// Updated for MCR version 3.5

#include "TheiaMCR.h"

#include <chrono>
#include <iostream>
#include <map>
#include <memory>
#include <sstream>
#include <string>
#include <thread>
#include <tuple>
#include <vector>

#ifdef _WIN32
#include <windows.h>
#else
#include <filesystem>
#endif

using TheiaMCR::MCRControl;
using MCRPtr = std::unique_ptr<MCRControl>;

static const std::vector<std::string> lensTypes = {"TL410", "TL1250"};

// example tests (number: description)
static const std::map<int, std::string> tests = {
    {1, "initialize the board and motors"},
    {2, "read and write a motor configuration (steps, speed, etc.)"},
    {3, "move motors"},
    {4, "turn off PI limit to show moving past PI position"},
    {5, "close the background logging file"},
    {6, "close and release resources before exiting a program"},
    {7, "(low level) show the byte string communications back and forth to the board"},
    {8, "reconnect after the USB cable is unplugged"},
};

static void sleep_ms(int ms) { std::this_thread::sleep_for(std::chrono::milliseconds(ms)); }

static std::string prompt(const std::string& text) {
    std::cout << text << std::flush;
    std::string line;
    if (!std::getline(std::cin, line)) throw std::runtime_error("input closed");
    // trim
    size_t a = line.find_first_not_of(" \t\r\n"), b = line.find_last_not_of(" \t\r\n");
    return (a == std::string::npos) ? "" : line.substr(a, b - a + 1);
}

// ============================================================================================ examples
// Initialize the board and the motors (homes focus, zoom and iris).
// Returns the MCRControl object, or nullptr if the board did not initialize.
MCRPtr init(const std::string& comport, const std::string& lensType = "TL1250",
            bool moduleDebugLevel = false, bool communicationDebugLevel = false, bool logFiles = true) {
    std::cout << "Initializing MCR board\n";
    auto MCR = std::make_unique<MCRControl>(comport, logFiles, moduleDebugLevel, communicationDebugLevel);
    if (!MCR->isInitialized()) {
        std::cerr << "Board did not initialize on " << comport
                  << ".  Select the correct com port (option 'c' in the menu)\n";
        return nullptr;
    }

    // initialize the motors (lens-specific step counts and PI home positions from the lens specification)
    // not giving homingSpeed in focusInit(), etc. sets the default homing speed
    if (lensType == "TL1250") {
        // TL1250 (TW60 or TW90)
        MCR->focusInit(8390, 7959);     // steps, PI home position
        MCR->zoomInit(3227, 3119);
    } else {
        // TL410 (TW50 or TW80)
        MCR->focusInit(9353, 8652);
        MCR->zoomInit(4073, 154);
    }
    MCR->irisInit(75);
    MCR->IRCInit();
    std::cout << "Board initialized: " << MCR->isInitialized() << ",  FW: " << MCR->readFWRevision()
              << ",  SN: " << MCR->readBoardSN() << "\n";
    sleep_ms(1000);
    return MCR;
}

// Read the motor configuration of the zoom motor (stops, max steps, speed range) and write a new one.
// The configuration is stored in the board EEPROM, so the original configuration is written back at the end.
MCRPtr motorConfiguration(const std::string& comport, const std::string& lensType) {
    auto MCR = init(comport, lensType);
    if (!MCR) return nullptr;

    auto [ok, motorType, leftStop, rightStop, maxSteps, minSpeed, maxSpeed, errorVal] = MCR->zoom.readMotorSetup();
    (void)errorVal;
    if (!ok) {
        std::cerr << "Error reading the configuration\n";
        return MCR;
    }
    std::cout << "Motor type: " << motorType << ", use stops: (" << leftStop << "," << rightStop
              << "), max steps: " << maxSteps << ", speed range (" << minSpeed << "," << maxSpeed << ")\n";

    // write a new speed range
    const int setMinSpeed = 200, setMaxSpeed = 1200;
    std::cout << "Write motor configuration: speed range (" << setMinSpeed << "," << setMaxSpeed << ")\n";
    bool written = MCR->zoom.writeMotorSetup(leftStop, rightStop, maxSteps, setMinSpeed, setMaxSpeed);
    std::cout << "Configuration written result: " << written << "\n";
    sleep_ms(500);
    auto readBack = MCR->zoom.readMotorSetup();
    std::cout << "Read back: max steps: " << std::get<4>(readBack) << ", speed range (" << std::get<5>(readBack)
              << "," << std::get<6>(readBack) << ")\n";

    // restore the original configuration
    std::cout << "Restore the original configuration\n";
    MCR->zoom.writeMotorSetup(leftStop, rightStop, maxSteps, minSpeed, maxSpeed);
    return MCR;
}

// Move focus, zoom, iris and IRC
MCRPtr moveMotorsExample(const std::string& comport, const std::string& lensType) {
    auto MCR = init(comport, lensType);
    if (!MCR) return nullptr;

    std::cout << "Move focus absolute (home and move) to step 6000\n";
    MCR->focus.moveAbs(6000);
    std::cout << "Final focus step " << MCR->focus.currentStep << "\n";
    sleep_ms(1000);
    std::cout << "Move focus relative by -1000\n";
    MCR->focus.moveRel(-1000);
    std::cout << "Final focus step " << MCR->focus.currentStep << "\n";
    sleep_ms(2000);

    // move the zoom motor at a slower speed
    std::cout << "Initial zoom step (PI) " << MCR->zoom.currentStep << "\n";
    int direction = (lensType == "TL1250") ? -1 : 1;
    std::cout << "Move zoom at 600pps by " << direction * 600 << " steps\n";
    MCR->zoom.setMotorSpeed(600);
    MCR->zoom.moveRel(direction * 600);
    std::cout << "Final zoom step " << MCR->zoom.currentStep << "\n";
    sleep_ms(2000);

    std::cout << "Setting iris to 1/2 open\n";
    MCR->iris.moveRel(40);
    std::cout << "Final iris step " << MCR->iris.currentStep << "\n";
    sleep_ms(2000);

    // switch the IRC (1: IR-cut (visible) filter, 2: clear filter)
    std::cout << "Setting IRC state 1 (IR-cut filter)\n";
    MCR->IRC.state(1);
    sleep_ms(1000);

    // reset
    std::cout << "Reset lens: zoom speed 1200, open iris, IRC state 2 (clear filter)\n";
    MCR->zoom.setMotorSpeed(1200);
    MCR->iris.home();
    MCR->IRC.state(2);
    std::cout << "Focus and zoom remain at their set positions\n";
    return MCR;
}

// Turn off the PI limit check to move past the PI (home) position.  This may be required to achieve focus
// (especially at some focal lengths of the TL410 lens).
MCRPtr limits(const std::string& comport, const std::string& lensType) {
    auto MCR = init(comport, lensType);
    if (!MCR) return nullptr;

    std::cout << "Homing focus motor to PI position " << MCR->focus.PIStep << "\n";
    MCR->focus.home();
    std::cout << "Focus motor at " << MCR->focus.currentStep << " (home)\n";
    sleep_ms(1000);

    std::cout << "Moving past PI position by 200 steps (correct for backlash should be off for this move)\n";
    MCR->focus.setRespectLimits(false);
    MCR->focus.moveRel(200, 0, false);
    std::cout << "Focus motor at " << MCR->focus.currentStep << "\n";
    sleep_ms(2000);

    std::cout << "Moving motor back to home position\n";
    MCR->focus.home();
    std::cout << "Focus motor at " << MCR->focus.currentStep << " (home)\n";

    // turn the PI limit back on
    MCR->focus.setRespectLimits(true);
    return MCR;
}

// Stop logging to the log file (AppData/Local/TheiaMCR/log or ~/.local/share/TheiaMCR/log); console logging continues.
// NOTE: the library logger (and its log file) is created once per program, by the first MCRControl.
MCRPtr closeLogFile(const std::string& comport, const std::string& lensType) {
    auto MCR = init(comport, lensType);
    if (!MCR) return nullptr;
    MCR->closeLogFiles();
    MCR->focus.home();
    std::cout << "Focus homed (logged to the console only)\n";
    return MCR;
}

// Close everything to clean up resources, as at the end of a program
MCRPtr closeExample(const std::string& comport) {
    auto MCR = init(comport);
    if (!MCR) return nullptr;
    std::cout << "Closing down\n";
    MCR->close();
    std::cout << "Resources released, this should give a warning and an empty serial number:\n";
    std::cout << "SN: \"" << MCR->readBoardSN() << "\"\n";
    MCR.reset();        // destroying the object also closes the port (close() is optional before that)
    return nullptr;
}

// Show the bytes sent to (TX) and received from (RX) the board.  A move command gets the reply 74 00 0D when
// the move is done (74 01 0D if the move failed).  Normally this level of detail is not needed.
MCRPtr viewCommunications(const std::string& comport) {
    auto MCR = init(comport);
    if (!MCR) return nullptr;

    MCRControl::setLogLevel(5);     // 5 = trace (communication debug)
    std::cout << "Move the lens using 0x62 or 0x66 depending on direction\n";
    bool response = MCR->focus.moveRel(-500);
    std::cout << "moveRel response is true (move done) or false (error): " << response << "\n";
    std::cout << "readBoardSN response is SN: " << MCR->readBoardSN() << "\n";
    std::cout << "Move the lens again\n";
    response = MCR->focus.moveRel(500);
    std::cout << "moveRel response: " << response << "\n";
    MCRControl::setLogLevel(3);     // back to info level
    return MCR;
}

// If the USB connection is lost (cable unplugged), commands return an error at once and the motor positions are not
// updated.  After the cable is plugged in again, checkBoardCommunication() reopens the com port.  Home the motors
// afterwards: a move that was interrupted leaves the lens at an unknown position.
MCRPtr reconnectExample(const std::string& comport, const std::string& lensType) {
    auto MCR = init(comport, lensType);
    if (!MCR) return nullptr;

    prompt("Unplug the USB cable from the MCR board, then press Enter: ");
    bool response = MCR->focus.moveAbs(4000);
    std::cout << "Move response (expect 0): " << response << ",  focus step " << MCR->focus.currentStep << "\n";

    prompt("Plug the USB cable in again, wait a few seconds, then press Enter: ");
    if (MCR->checkBoardCommunication()) {
        std::cout << "Board communication restored.  Home the motors to get known positions.\n";
        MCR->focus.home();
        MCR->zoom.home();
        MCR->iris.home();
        std::cout << "Focus at " << MCR->focus.currentStep << ", zoom at " << MCR->zoom.currentStep << "\n";
    } else {
        std::cerr << "Board communication was not restored (the com port name may have changed: use 'c' in the menu)\n";
    }
    return MCR;
}

// Run one example.  Each example opens the board; the board is closed afterwards so the next one can open the port.
void runTest(int test, const std::string& comport, const std::string& lensType) {
    std::cout << "\n---Run test " << test << ": " << tests.at(test) << "\n";
    MCRPtr MCR;
    switch (test) {
        case 1: MCR = init(comport, lensType); break;
        case 2: MCR = motorConfiguration(comport, lensType); break;
        case 3: MCR = moveMotorsExample(comport, lensType); break;
        case 4: MCR = limits(comport, lensType); break;
        case 5: MCR = closeLogFile(comport, lensType); break;
        case 6: MCR = closeExample(comport); break;
        // special demonstration functions
        case 7: MCR = viewCommunications(comport); break;
        case 8: MCR = reconnectExample(comport, lensType); break;
    }
    if (MCR) MCR->close();      // release the com port (the destructor also does this)
}

// ============================================================================================ console menu
struct PortInfo { std::string device, description; };

// List the serial ports.  Windows: the USB virtual com ports (all COM ports if none is recognized as USB).  Linux: the USB serial devices
// in /dev/serial/by-id (the MCR board connects as a USB virtual com port, usually /dev/ttyACM#).
std::vector<PortInfo> searchComPorts() {
    std::vector<PortInfo> ports;
#ifdef _WIN32
    std::vector<char> buf(65536);
    for (int n = 1; n <= 256; ++n) {
        std::string name = "COM" + std::to_string(n);
        DWORD len = QueryDosDeviceA(name.c_str(), buf.data(), static_cast<DWORD>(buf.size()));
        if (len == 0) continue;
        std::string target(buf.data());             // ex. \Device\USBSER000 (USB virtual com port)
        bool usb = target.find("USB") != std::string::npos || target.find("VCP") != std::string::npos;
        ports.push_back({name, target + (usb ? "  (USB)" : "")});
    }
    // show only the USB ports (like the Python example); all ports if no USB port is recognized
    std::vector<PortInfo> usbPorts;
    for (auto& p : ports) if (p.description.find("(USB)") != std::string::npos) usbPorts.push_back(p);
    if (!usbPorts.empty()) ports = usbPorts;
#else
    namespace fs = std::filesystem;
    std::error_code ec;
    for (auto& entry : fs::directory_iterator("/dev/serial/by-id", ec)) {
        auto device = fs::canonical(entry.path(), ec);
        if (!ec) ports.push_back({device.string(), entry.path().filename().string()});
    }
#endif
    return ports;
}

// Number the ports by the number at the end of the name (COM10 -> 10, /dev/ttyACM0 -> 0), or in list order if
// two names end with the same number (Linux /dev/ttyUSB0 and /dev/ttyACM0).
std::map<int, PortInfo> portNumbers(const std::vector<PortInfo>& ports) {
    std::map<int, PortInfo> menu;
    bool byName = true;
    for (auto& p : ports) {
        size_t i = p.device.find_last_not_of("0123456789");
        if (i == p.device.size() - 1) { byName = false; break; }
        int num = std::stoi(p.device.substr(i + 1));
        if (menu.count(num)) { byName = false; break; }
        menu[num] = p;
    }
    if (!byName) {
        menu.clear();
        for (size_t i = 0; i < ports.size(); ++i) menu[static_cast<int>(i) + 1] = ports[i];
    }
    return menu;
}

std::string selectComPort() {
    while (true) {
        auto menu = portNumbers(searchComPorts());
        std::cout << "\nAvailable serial ports:\n";
        if (menu.empty()) std::cout << "  (none found - check the USB cable)\n";
        for (auto& [num, p] : menu) std::cout << "  " << num << ": " << p.device << "  " << p.description << "\n";
        std::string choice = prompt("Select a com port (or r: rescan,  q: quit): ");
        if (choice == "q" || choice == "Q") std::exit(0);
        if (choice == "r" || choice == "R" || choice.empty()) continue;
        bool digits = choice.find_first_not_of("0123456789") == std::string::npos;
        if (digits && choice.size() < 6 && menu.count(std::stoi(choice))) return menu[std::stoi(choice)].device;
        if (!digits) return choice;     // a port name typed in (ex. COM10 or /dev/ttyUSB0)
        std::cout << "Invalid selection \"" << choice << "\"\n";
    }
}

std::string selectLensType() {
    while (true) {
        std::cout << "\nLens types:\n";
        for (size_t i = 0; i < lensTypes.size(); ++i) std::cout << "  " << i << ": " << lensTypes[i] << "\n";
        std::string choice = prompt("Select lens: ");
        if (choice.size() == 1 && choice[0] >= '0' && static_cast<size_t>(choice[0] - '0') < lensTypes.size())
            return lensTypes[choice[0] - '0'];
        std::cout << "Invalid selection \"" << choice << "\"\n";
    }
}

// Returns the selected test numbers, or {} with `command` set to 'c' (change com port), 'l' (lens), 'q' (quit)
std::vector<int> selectTests(const std::string& comport, const std::string& lensType, char& command) {
    while (true) {
        std::cout << "\nSelect test  (port " << comport << ", lens " << lensType << ")\n";
        for (auto& [num, desc] : tests) std::cout << "  " << (num < 10 ? " " : "") << num << ": " << desc << "\n";
        std::string choice = prompt("Select test(s) (or c: change com port,  l: change lens,  q: quit): ");
        if (choice == "c" || choice == "l" || choice == "q") { command = choice[0]; return {}; }
        for (auto& ch : choice) if (ch == ',') ch = ' ';
        std::istringstream in(choice);
        std::vector<int> selected;
        std::string item;
        bool valid = true;
        while (in >> item) {
            if (item.find_first_not_of("0123456789") != std::string::npos || item.size() > 3 ||
                !tests.count(std::stoi(item))) { valid = false; break; }
            selected.push_back(std::stoi(item));
        }
        if (valid && !selected.empty()) { command = 0; return selected; }
        std::cout << "Invalid selection \"" << choice << "\"\n";
    }
}

int main(int argc, char** argv) {
    try {
        // command line:  Example_3.5 <com port> [<lens type> [<test> ...]]
        if (argc >= 2) {
            std::string comport = argv[1];
            std::string lensType = (argc >= 3) ? argv[2] : "TL1250";
            if (lensType != "TL1250" && lensType != "TL410") {
                std::cerr << "Lens type must be TL1250 or TL410\n";
                return 1;
            }
            std::vector<int> selected;
            for (int i = 3; i < argc; ++i) {
                std::string a = argv[i];
                if (a.find_first_not_of("0123456789") != std::string::npos || a.size() > 3 || !tests.count(std::stoi(a))) {
                    std::cerr << "Unknown test \"" << a << "\"\n";
                    return 1;
                }
                selected.push_back(std::stoi(a));
            }
            if (!selected.empty()) {
                for (int t : selected) runTest(t, comport, lensType);
                return 0;
            }
            // only a com port (and lens) given: continue with the test menu
            char command = 0;
            while (true) {
                auto list = selectTests(comport, lensType, command);
                if (command == 'q') return 0;
                if (command == 'c') comport = selectComPort();
                else if (command == 'l') lensType = selectLensType();
                else for (int t : list) runTest(t, comport, lensType);
            }
        }

        // interactive console
        std::string comport = selectComPort();
        std::string lensType = selectLensType();
        while (true) {
            char command = 0;
            auto list = selectTests(comport, lensType, command);
            if (command == 'q') break;
            if (command == 'c') comport = selectComPort();
            else if (command == 'l') lensType = selectLensType();
            else for (int t : list) runTest(t, comport, lensType);
        }
    } catch (const std::exception&) {
        std::cout << "\n";      // input closed (Ctrl+Z / Ctrl+D)
    }
    std::cout << "Done\n";
    return 0;
}
