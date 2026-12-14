// Hardware check: runs the library against a real MCR board (Windows or Linux) and reports PASS / FAIL for each step.
// Nothing is written to the board EEPROM.  The lens motors are homed and moved.
//
//   TheiaMCR_hardware_check <port> [TL1250|TL410] [--unplug]
//     port      COM10 (Windows) or /dev/ttyUSB0, /dev/ttyACM0 (Linux)
//     --unplug  also test a lost USB connection: unplug the board cable when asked, then plug it in again
//
// Built with BUILD_TESTS=ON (not run by ctest because it needs a board).
#include "TheiaMCR.h"

#include <chrono>
#include <cstring>
#include <iostream>
#include <regex>
#include <string>
#include <thread>

using TheiaMCR::MCRControl;

namespace {
    int passed = 0, failed = 0;

    void check(bool ok, const std::string& what, const std::string& detail = "") {
        (ok ? passed : failed)++;
        std::cout << (ok ? "  PASS  " : "  FAIL  ") << what;
        if (!detail.empty()) std::cout << "  (" << detail << ")";
        std::cout << std::endl;
    }

    double secondsSince(std::chrono::steady_clock::time_point t) {
        return std::chrono::duration<double>(std::chrono::steady_clock::now() - t).count();
    }

    void sleepSeconds(int s) { std::this_thread::sleep_for(std::chrono::seconds(s)); }
}

int main(int argc, char** argv) {
    if (argc < 2) {
        std::cerr << "usage: TheiaMCR_hardware_check <port> [TL1250|TL410] [--unplug]\n";
        return 2;
    }
    std::string port = argv[1];
    std::string lens = "TL1250";
    bool unplug = false;
    for (int i = 2; i < argc; ++i) {
        if (std::strcmp(argv[i], "--unplug") == 0) unplug = true;
        else lens = argv[i];
    }
    const bool tl1250 = (lens == "TL1250");
    const int focusSteps = tl1250 ? 8390 : 9353, focusPI = tl1250 ? 7959 : 8652;
    const int zoomSteps = tl1250 ? 3227 : 4073, zoomPI = tl1250 ? 3119 : 154;

    std::cout << "TheiaMCR " << TheiaMCR::MCR_REVISION << " hardware check on " << port << ", lens " << lens << "\n";
    MCRControl::setLogLevel(2);

    std::cout << "\nBoard identification\n";
    MCRControl mcr(port, false);
    MCRControl::setLogLevel(2);
    check(mcr.isInitialized(), "board identified (FW reply 0x76 ... 0x0D, FW 5 or later)");
    if (!mcr.isInitialized()) {
        std::cout << "\n" << passed << " passed, " << failed << " failed\n";
        return 1;
    }
    std::string fw = mcr.readFWRevision();
    check(fw.rfind("5.", 0) == 0, "firmware revision", fw);
    std::string sn = mcr.readBoardSN();
    check(std::regex_match(sn, std::regex("[0-9a-f]{3}-[0-9a-f]{6}")), "serial number format ###-######", sn);

    {
        MCRControl second(port, false);
        MCRControl::setLogLevel(2);
        check(!second.isInitialized(), "a second connection to the same port is refused");
    }
    check(mcr.readFWRevision() == fw, "first connection still works after the refused second one");

    auto [ok, type, wide, tele, maxSteps, minSpeed, maxSpeed, unused] = mcr.focus.readMotorSetup();
    (void)type; (void)wide; (void)tele; (void)unused;
    check(ok && maxSteps > 0, "focus motor setup read",
          "max steps " + std::to_string(maxSteps) + ", speed " + std::to_string(minSpeed) + "-" + std::to_string(maxSpeed));

    std::cout << "\nMotor init (homing)\n";
    check(mcr.focusInit(focusSteps, focusPI, true) && mcr.focus.currentStep == focusPI, "focus init + home");
    check(mcr.zoomInit(zoomSteps, zoomPI, true) && mcr.zoom.currentStep == zoomPI, "zoom init + home");
    check(mcr.irisInit(75, true) && mcr.iris.currentStep == 0, "iris init + home");
    check(mcr.IRCInit(), "IRC init");

    std::cout << "\nMoves (each must get the 74 00 0D reply)\n";
    check(mcr.focus.moveAbs(4000) && mcr.focus.currentStep == 4000, "focus moveAbs(4000)");
    check(mcr.focus.moveRel(-200, 0, false) && mcr.focus.currentStep == 3800, "focus moveRel(-200) no backlash");
    check(mcr.focus.moveRel(300) && mcr.focus.currentStep == 4100, "focus moveRel(300) with backlash");
    check(mcr.focus.moveRel(-13, 0, false) && mcr.focus.currentStep == 4087, "focus moveRel(-13) (0x0D in the command)");
    int zoomTarget = tl1250 ? 1500 : 2000;
    check(mcr.zoom.moveAbs(zoomTarget) && mcr.zoom.currentStep == zoomTarget, "zoom moveAbs(" + std::to_string(zoomTarget) + ")");
    check(mcr.zoom.setMotorSpeed(600) == 0 && mcr.zoom.moveRel(-100) && mcr.zoom.currentStep == zoomTarget - 100,
          "zoom moveRel(-100) at 600 pps");
    mcr.zoom.setMotorSpeed(1200);
    check(mcr.iris.moveRel(20) && mcr.iris.currentStep == 20, "iris moveRel(20)");
    check(mcr.iris.moveAbs(40) && mcr.iris.currentStep == 40, "iris moveAbs(40)");
    check(mcr.IRC.state(2) == 2, "IRC state 2 (clear filter)");
    check(mcr.IRC.state(1) == 1, "IRC state 1 (IR-cut filter)");
    check(mcr.focus.home() && mcr.focus.currentStep == focusPI, "focus home");
    check(mcr.zoom.home() && mcr.zoom.currentStep == zoomPI, "zoom home");
    check(mcr.iris.home() && mcr.iris.currentStep == 0, "iris home");

    std::cout << "\nRejected inputs (nothing sent)\n";
    auto t = std::chrono::steady_clock::now();
    bool rejected = !mcr.focus.moveAbs(-1) && !mcr.focus.moveAbs(10001) && !mcr.focus.moveRel(10001) &&
                    mcr.focus.moveRel(0) && mcr.focus.setMotorSpeed(0) == -1 && mcr.IRC.state(3) == 0 &&
                    !mcr.focus.moveAbs(100, 5000);
    check(rejected && mcr.focus.currentStep == focusPI && secondsSince(t) < 0.1, "invalid values rejected at once");

    std::cout << "\nRepeated queries\n";
    t = std::chrono::steady_clock::now();
    int good = 0;
    for (int i = 0; i < 100; ++i) good += (mcr.readFWRevision() == fw) + (mcr.readBoardSN() == sn);
    check(good == 200, "200 FW / SN reads", std::to_string(good) + " correct in " + std::to_string(secondsSince(t)).substr(0, 4) + " s");

    if (unplug) {
        std::cout << "\nLost USB connection\n";
        std::cout << "  >>> Unplug the USB cable from the MCR board now (waiting up to 180 s)" << std::endl;
        bool gone = false;
        for (int i = 0; i < 180 && !gone; ++i) {
            sleepSeconds(1);
            gone = mcr.readFWRevision().empty();
        }
        check(gone, "unplug detected");
        if (gone) {
            t = std::chrono::steady_clock::now();
            bool moved = mcr.focus.moveAbs(5000);
            double s = secondsSince(t);
            check(!moved && mcr.focus.currentStep == focusPI && s < 3.0, "move fails quickly while unplugged",
                  std::to_string(s).substr(0, 4) + " s");
            std::cout << "  >>> Plug the USB cable in again (waiting up to 180 s)" << std::endl;
            bool back = false;
            for (int i = 0; i < 180 && !back; ++i) {
                sleepSeconds(1);
                back = mcr.checkBoardCommunication();
            }
            check(back, "communication restored after reconnect (checkBoardCommunication)");
            if (back) {
                check(mcr.focus.home() && mcr.focus.moveAbs(4000) && mcr.focus.currentStep == 4000,
                      "home and move after reconnect");
                mcr.focus.home();
            }
        }
    }

    mcr.close();
    std::cout << "\n" << passed << " passed, " << failed << " failed\n";
    return failed == 0 ? 0 : 1;
}
