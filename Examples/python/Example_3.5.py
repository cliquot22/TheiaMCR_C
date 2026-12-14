# Example for using the TheiaMCR C++ library from Python (TheiaMCR_py, the pybind11 bindings).
# A MCR600 series control board must be connected to the computer via USB.
# Run this file and follow the console prompts to select the com port, lens type, and the examples to run.
#
# The bindings are a development and test tool (they are not published to PyPI).  Customers using Python
# should use the TheiaMCR Python module (pip install TheiaMCR); its Examples/Examples.py has the same menu.
# Build the bindings first:  cmake -B build -DENABLE_PYTHON_BINDINGS=ON  then  cmake --build build --config Release --target TheiaMCR_py
#
# updated for MCR version 3.5
#
# pyright: reportOptionalMemberAccess=false
# pyright: reportMissingImports=false

import logging
import time
import os
import serial.tools.list_ports
import sys
import gc
import re

# find the compiled TheiaMCR_py module (.pyd / .so) in the build folders (newest first)
root = os.path.join(os.path.dirname(os.path.abspath(__file__)), '..', '..')
buildFolders = ['build', 'build-tests', os.path.join('out', 'build', 'python'), os.path.join('out', 'build', 'python-examples')]
candidates = []
for folder in buildFolders:
    for sub in ('', 'Release', 'Debug'):
        path = os.path.join(root, folder, sub)
        if os.path.isdir(path):
            for file in os.listdir(path):
                if file.startswith('TheiaMCR_py') and file.endswith(('.pyd', '.so')):
                    candidates.append(os.path.join(path, file))
if candidates:
    newest = max(candidates, key=os.path.getmtime)
    sys.path.insert(0, os.path.dirname(newest))
try:
    import TheiaMCR_py as mcr
except ImportError as e:
    print(f'Error importing TheiaMCR_py: {e}')
    print('Build the TheiaMCR_py target first (cmake -B build -DENABLE_PYTHON_BINDINGS=ON, then cmake --build build --config Release --target TheiaMCR_py).')
    print("The output is a 'TheiaMCR_py.cp3xx-win_amd64.pyd' file in the build/Release folder.")
    sys.exit(1)

lensTypes = ['TL410', 'TL1250']

# example tests (number: description)
tests = {
    1: 'initialize the board and motors',
    2: 'read and write a motor configuration (steps, speed, etc.)',
    3: 'move motors',
    4: 'turn off PI limit to show moving past PI position',
    5: 'close the background logging file',
    6: 'close and release resources before exiting a program',
    7: '(low level) show the byte string communications back and forth to the board',
    8: 'reconnect after the USB cable is unplugged',
}


def init(comport:str, lensType:str='TL1250', moduleDebugLevel=False, communicationDebugLevel=False, logFiles=True):
    '''
    Example: initialize the motor control board.  This will open the com port and send a test command to the board.
    The board response should be the firmware revision.
    Next initialize the motors of the lens through the new controller board.
    ### input:
    - comport: com port string ('COM4' for example)
    - lensType: lens model [TL410 | TL1250]
    - moduleDebugLevel: (optional:False) to see debug level logging from the MCR module
    - communicationDebugLevel: (optional:False) to see the bytes sent to and received from the board
    - logFiles: (optional:True) to create a log file in the AppData/Local/TheiaMCR/log directory
    ### return:
    - handle to the MCR class or None if the board did not initialize
    '''
    # create the motor control board instance
    log.info('Initializing MCR board')
    MCR = mcr.MCRControl(serialPortName=comport, moduleDebugLevel=moduleDebugLevel, communicationDebugLevel=communicationDebugLevel, logFiles=logFiles)
    if not MCR.boardInitialized:
        log.error(f'Board did not initialize on {comport}.  Select the correct com port (option "c" in the menu)')
        release(MCR)
        return None
    log.info('Response (above) in the form: "FW revision: #.#.#.#.#"')

    # initialize the motors (homes focus, zoom and iris)
    # NOTE: not including homingSpeed in focusInit(), etc. sets the default homing speed
    if 'TL1250' in lensType:
        # TL1250 (TW60 or TW90)
        MCR.focusInit(steps=8390, pi=7959)
        MCR.zoomInit(steps=3227, pi=3119)
    else:
        # TL410 (TW50 or TW80)
        MCR.focusInit(steps=9353, pi=8652)
        MCR.zoomInit(steps=4073, pi=154)
    MCR.irisInit(75)
    MCR.IRCInit()
    log.info(f'MCR board initialized: {MCR.boardInitialized},  SN: {MCR.readBoardSN()}')
    time.sleep(1)
    return MCR

def motorConfiguration(comport:str, lensType:str='TL1250'):
    '''
    Read the motor configuration for one motor (min/max speeds, max steps).
    Set the motor configuration programatically for one motor.  The configuration is stored in the board EEPROM, so
    this example writes a changed speed range, reads it back, and then writes the original configuration again.
    ### input
    - comport: com port string ('COM4' for example)
    - lensType: lens model [TL410 | TL1250]
    '''
    MCR = init(comport, lensType)
    if MCR is None: return None
    if not MCR.zoom.initialized:
        log.error('Zoom lens initialization failed in init() function')
        return MCR

    # read the zoom motor configuration
    log.info('Read motor configuration')
    success, motorType, leftStop, rightStop, maxSteps, minSpeed, maxSpeed, errorVal = MCR.zoom.readMotorSetup()
    if not success:
        log.error('Error reading the configuration')
        return MCR
    log.info(f'Motor type: {motorType}, use stops: ({leftStop},{rightStop}), max steps: {maxSteps}, speed range ({minSpeed},{maxSpeed})')

    # write a new speed range
    setMinSpeed = 200
    setMaxSpeed = 1200
    log.info(f'Write motor configuration: use stops: ({leftStop},{rightStop}), max steps: {maxSteps}, speed range: ({setMinSpeed},{setMaxSpeed})')
    result = MCR.zoom.writeMotorSetup(useWideFarStop=leftStop, useTeleNearStop=rightStop, maxSteps=maxSteps, minSpeed=setMinSpeed, maxSpeed=setMaxSpeed)
    log.info(f'Configuration written result: {result}')
    time.sleep(0.5)
    success, _, _, _, newMaxSteps, newMinSpeed, newMaxSpeed, _ = MCR.zoom.readMotorSetup()
    log.info(f'Read back: max steps: {newMaxSteps}, speed range ({newMinSpeed},{newMaxSpeed})')

    # restore the original configuration
    log.info('Restore the original configuration')
    MCR.zoom.writeMotorSetup(useWideFarStop=leftStop, useTeleNearStop=rightStop, maxSteps=maxSteps, minSpeed=minSpeed, maxSpeed=maxSpeed)
    return MCR

def moveMotorsExample(comport:str, lensType:str='TL1250'):
    '''
    Example: initialize the motor control board and move motors.
    ### input
    - comport: com port string ('COM4' for example)
    - lensType: lens model [TL410 | TL1250]
    '''
    MCR = init(comport, lensType)
    if MCR is None: return None

    # move the focus motor
    log.info('Move focus absolute (home and move) to step 6000')
    MCR.focus.moveAbs(6000)
    log.info(f'Final Focus step {MCR.focus.currentStep}')
    time.sleep(1)
    log.info('Move focus relative by -1000')
    MCR.focus.moveRel(-1000)
    log.info(f'Final Focus step {MCR.focus.currentStep}')
    time.sleep(2)

    # move the zoom motor at a slower speed
    log.info(f'Initial zoom step (PI) {MCR.zoom.currentStep}')
    direction = -1 if 'TL1250' in lensType else 1
    log.info(f'Move zoom at 600pps by {"-" if direction < 0 else ""}600 steps')
    MCR.zoom.setMotorSpeed(600)
    MCR.zoom.moveRel(direction * 600)
    log.info(f'Final Zoom step {MCR.zoom.currentStep}')
    time.sleep(2)

    # close the iris half way
    log.info('Setting iris to 1/2 open')
    MCR.iris.moveRel(40)
    log.info(f'Final iris step {MCR.iris.currentStep}')
    time.sleep(2)

    # switch the IRC (1: IR-cut (visible) filter, 2: clear filter)
    log.info('Setting IRC state 1 (IR-cut filter)')
    MCR.IRC.state(1)
    time.sleep(1)

    # reset
    log.info('Reset lens')
    MCR.zoom.setMotorSpeed(1200)
    log.info('Open iris')
    MCR.iris.home()
    log.info('Set IRC state 2 (clear filter)')
    MCR.IRC.state(2)
    log.info('Focus and zoom remain at their set positions')
    return MCR

def limits(comport:str, lensType:str='TL1250'):
    '''
    Turn off the limit check to allow the lens to attempt to move past the PI position.  This may be required to achieve
    focus (especially at some focal lengths of the TL410 lens).
    ### input:
    - comport: the com port string
    - lensType: lens model [TL410 | TL1250]
    '''
    MCR = init(comport, lensType)
    if MCR is None: return None

    # home focus motor
    log.info(f'Homing focus motor to PI position {MCR.focus.PIStep}')
    MCR.focus.home()
    log.info(f'Focus motor at {MCR.focus.currentStep} (home)')
    time.sleep(1)

    # move beyond PI position
    log.info('Moving past PI position by 200 steps (correct for backlash should be off for this move)')
    MCR.focus.setRespectLimits(False)
    MCR.focus.moveRel(steps=200, correctForBL=False)
    log.info(f'Focus motor at {MCR.focus.currentStep}')
    time.sleep(2)

    # move to home
    log.info('Moving motor back to home position')
    MCR.focus.home()
    log.info(f'Focus motor at {MCR.focus.currentStep} (home)')

    # turn PI limit back on.
    MCR.focus.setRespectLimits(True)
    return MCR

def closeLogFile(comport:str, lensType:str='TL1250'):
    '''
    Start with the normal logging to file (in AppData/Local/TheiaMCR/log) and then close the file to stop logging.
    Console logging continues.
    NOTE: the library logger (and its log file) is created once per program, by the first MCRControl.  If an earlier
    example in this session ran, the log file was already set up then.
    ### input:
    - comport: the com port string
    - lensType: lens model [TL410 | TL1250]
    '''
    MCR = init(comport, lensType)
    if MCR is None: return None

    # stop logging moves to the file
    MCR.closeLogFiles()
    MCR.focus.home()
    return MCR

def close(comport:str):
    '''
    Open and initialize the board.  Then close everything to clean up resources simulating the end of a program.
    ### input
    - comport: com port string ('COM4' for example)
    '''
    MCR = init(comport)
    if MCR is None: return None
    log.info('Closing down')
    MCR.close()
    log.info('Resources released, this should give a warning and an empty serial number:')
    log.info(f'SN: "{MCR.readBoardSN()}"')

    # Explicitly delete the MCR variable to ensure Windows releases the COM port handle
    del MCR
    gc.collect()
    return None

def viewCommunications(comport:str):
    '''
    This function demonstrates the low level byte string communication with the board.  If you want to format and send/read byte strings
    yourself, this demonstration function will help show the strings.  Normally, this level of detail is not required.

    View byte strings sent to (TX) and received from (RX) the board.  A move command gets the reply 74 00 0D when the move is done
    (74 01 0D if the move failed).
    ### input:
    - comport: the com port string
    '''
    MCR = init(comport)
    if MCR is None: return None

    # set up to see logging from TheiaMCR (level 5 = trace = communication debug) using the "mcr" module level function
    mcr.setLogLevel(5)

    # move the lens
    log.info('Move the lens using 0x62 or 0x66 depending on direction')
    response = MCR.focus.moveRel(-500)
    log.info(f'moveRel function response is True (move done) or False (error), response = {response}')

    # read the serial number
    response = MCR.readBoardSN()
    log.info(f'readBoardSN function response is SN: {response}')

    # move the lens
    log.info('Move the lens again')
    response = MCR.focus.moveRel(500)
    log.info(f'moveRel function response = {response}')

    # reset
    mcr.setLogLevel(3)  # back to info level
    return MCR

def reconnectExample(comport:str, lensType:str='TL1250'):
    '''
    Example: if the USB connection is lost (cable unplugged), commands return an error at once and the motor positions
    are not updated.  After the cable is plugged in again, checkBoardCommunication() reopens the com port.  Home the
    motors afterwards: a move that was interrupted leaves the lens at an unknown position.
    ### input:
    - comport: com port string ('COM4' for example)
    - lensType: lens model [TL410 | TL1250]
    '''
    MCR = init(comport, lensType)
    if MCR is None: return None

    input('Unplug the USB cable from the MCR board, then press Enter: ')
    response = MCR.focus.moveAbs(4000)
    log.info(f'Move response (expect False): {response},  focus step {MCR.focus.currentStep}')

    input('Plug the USB cable in again, wait a few seconds, then press Enter: ')
    if MCR.checkBoardCommunication():
        log.info('Board communication restored.  Home the motors to get known positions.')
        MCR.focus.home()
        MCR.zoom.home()
        MCR.iris.home()
        log.info(f'Focus at {MCR.focus.currentStep}, zoom at {MCR.zoom.currentStep}')
    else:
        log.error('Board communication was not restored (the com port name may have changed: use "c" in the menu)')
    return MCR


def runTest(test:int, comport:str, lensType:str):
    '''
    Run one example test.  Each example opens the board; the board is closed afterwards so the next test can reopen the com port.
    '''
    log.info(f'---Run test {test}: {tests[test]}')
    MCR = None
    if test == 1:
        MCR = init(comport, lensType, moduleDebugLevel=False)
    elif test == 2:
        MCR = motorConfiguration(comport, lensType)
    elif test == 3:
        MCR = moveMotorsExample(comport, lensType)
    elif test == 4:
        MCR = limits(comport, lensType)
    elif test == 5:
        MCR = closeLogFile(comport, lensType)
    elif test == 6:
        MCR = close(comport)
    ##### special demonstration functions ######
    elif test == 7:
        MCR = viewCommunications(comport)
    elif test == 8:
        MCR = reconnectExample(comport, lensType)
    release(MCR)


######################
### interactive console setup
######################
def searchComPorts():
    '''
    Search the connected com ports and keep only USB devices (the MCR board connects as a USB virtual com port).
    ### return:
    [list of ListPortInfo objects for USB serial ports]
    '''
    usbPorts = [p for p in sorted(serial.tools.list_ports.comports()) if p.vid is not None]
    for p in usbPorts:
        log.info(f'Port: {p.device}  {p.description} [{p.hwid}]')
    log.info(f'USB port list: {[p.device for p in usbPorts]}')
    return usbPorts

def portNumbers(ports:list) -> dict:
    '''
    Number the ports in the menu using the number at the end of the port name ('COM10' -> 10, '/dev/ttyUSB0' -> 0).
    In Linux different device types can have the same number (/dev/ttyUSB0 and /dev/ttyACM0).  In that case
    the ports are numbered in list order instead.
    ### return:
    - {menu number: ListPortInfo}
    '''
    numbers = []
    for p in ports:
        match = re.search(r'(\d+)$', p.device)
        numbers.append(int(match.group(1)) if match else None)
    if None in numbers or len(set(numbers)) != len(numbers):
        numbers = list(range(1, len(ports) + 1))
    return dict(sorted(zip(numbers, ports), key=lambda item: item[0]))

def selectComPort() -> str:
    '''
    Ask the user to select a USB com port from the list of connected devices.
    ### return:
    - com port string ('COM10' for example)
    '''
    while True:
        usbPorts = searchComPorts()
        portMenu = portNumbers(usbPorts)
        print('\nAvailable USB serial ports:')
        if not usbPorts:
            print('  (none found - check the USB cable)')
        for num, p in portMenu.items():
            print(f'  {num}: {p.device}  {p.description}')
        choice = input('Select a com port (or r: rescan,  q: quit): ').strip()
        if choice.lower() == 'q':
            sys.exit(0)
        if choice.lower() == 'r' or choice == '':
            continue
        if choice.isdigit() and int(choice) in portMenu:
            return portMenu[int(choice)].device
        if not choice.isdigit():
            # manually entered port name (in Linux make sure there is permission to access the port: sudo usermod -a -G dialout $USER)
            return choice
        print(f'Invalid selection "{choice}"')

def selectLensType() -> str:
    '''
    Ask the user to select the lens type.
    ### return:
    - lens type string from lensTypes
    '''
    while True:
        print('\nLens types:')
        for i, lens in enumerate(lensTypes):
            print(f'  {i}: {lens}')
        choice = input(f'Select lens: ').strip()
        if choice.isdigit() and int(choice) < len(lensTypes):
            return lensTypes[int(choice)]
        print(f'Invalid selection "{choice}"')

def selectTests(comport:str, lensType:str):
    '''
    Show the test menu and ask the user to select tests.
    ### return:
    - list of test numbers, or 'c' (change com port), 'l' (change lens), 'q' (quit)
    '''
    while True:
        print(f'\nSelect test  (port {comport}, lens {lensType})')
        for num, desc in tests.items():
            print(f'  {num:2d}: {desc}')
        choice = input('Select test(s) (or c: change com port,  l: change lens,  q: quit): ').strip().lower()
        if choice in ('c', 'l', 'q'):
            return choice
        try:
            selected = [int(s) for s in choice.replace(',', ' ').split()]
        except ValueError:
            selected = []
        if selected and all(s in tests for s in selected):
            return selected
        print(f'Invalid selection "{choice}"')

def release(MCR):
    '''
    Close the MCR board and release the com port so the next example can open it again.
    '''
    if MCR is None:
        return
    MCR.close()
    del MCR
    gc.collect()
######################

if __name__ == '__main__':
    log = logging.getLogger(__name__)
    logging.basicConfig(level=logging.DEBUG, format='%(levelname)-7s ln:%(lineno)-4d %(module)-18s  %(message)s')
    log.info(f'Using TheiaMCR_py from {os.path.abspath(mcr.__file__)}')

    try:
        comport = selectComPort()
        lensType = selectLensType()
        while True:
            selection = selectTests(comport, lensType)
            if selection == 'q':
                break
            elif selection == 'c':
                comport = selectComPort()
            elif selection == 'l':
                lensType = selectLensType()
            else:
                for test in selection:
                    runTest(test, comport, lensType)
                    time.sleep(0.2)     # let log output finish before showing the menu
    except (KeyboardInterrupt, EOFError):
        print()
    log.info('Done')
