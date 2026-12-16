# C++ API reference

Header: `TheiaMCR.h`, namespace `TheiaMCR`. For how-to guides, see the [documentation index](../README.md#guides-by-task).

- **[MCRControl](#mcrcontrol)**: one board connection and its motors
- **[Motor](#motor)**: focus, zoom, iris and IRC
- **[Constants](#constants)**

**Conventions**

- **Errors:** functions don't throw. They return `false`, `-1`, `0` or `""` on error and log a warning.
- **Moves:** each move blocks until the board reports the move done. Inputs are checked before anything is sent.
- **Threads:** not thread-safe. Use each object from one thread at a time.

---

## MCRControl

| Member | Description |
|---|---|
| [`MCRControl(portName, logFiles, moduleDebugLevel, communicationDebugLevel)`](#constructor) | Open the board |
| [`isInitialized()`](#isinitialized) | Board connected? |
| [`focusInit`, `zoomInit`](#focusinit-zoominit) | Initialize focus/zoom and home them |
| [`irisInit`](#irisinit) | Initialize the iris |
| [`IRCInit`](#ircinit) | Initialize the IR-cut filter |
| [`readFWRevision()`](#readfwrevision) | Firmware revision |
| [`readBoardSN()`](#readboardsn) | Serial number |
| [`checkBoardCommunication()`](#checkboardcommunication) | Check and recover the connection |
| [`close()`](#close) | Close the serial port |
| [`closeLogFiles()`](#closelogfiles) | Stop writing the log file |
| [`setLogLevel(level)`](#setloglevel) | Library log level (static) |
| `focus`, `zoom`, `iris`, `IRC` | The four [Motor](#motor) objects |

### Constructor

<!-- signature -->
```cpp
MCRControl(const std::string& portName, bool logFiles = true,
           bool moduleDebugLevel = false, bool communicationDebugLevel = false);
```

Opens the serial port and checks that an MCR board with firmware 5.x or later replies. If it doesn't, the port is closed again and `isInitialized()` returns `false`. The destructor calls `close()`. The object can't be copied.

| Parameter | Default | Description |
|---|---|---|
| `portName` | | e.g. `"COM4"` or `"/dev/ttyUSB0"` |
| `logFiles` | `true` | Also write the log to a file ([Logging](../guides/logging.md)) |
| `moduleDebugLevel` | `false` | Log at debug level instead of info |
| `communicationDebugLevel` | `false` | Log every command and reply byte (trace) |

A second constructor takes a `std::unique_ptr<ISerialPort>` instead of the built-in serial port, for testing with a simulated board.

### isInitialized

<!-- signature -->
```cpp
bool isInitialized() const;
```

`true` while the port is open and the board replied when the object was created.

### focusInit, zoomInit

<!-- signature -->
```cpp
bool focusInit(int steps, int pi, bool move = true, int accel = 0, int homingSpeed = -1);
bool zoomInit(int steps, int pi, bool move = true, int accel = 0, int homingSpeed = -1);
```

Initialize the focus or zoom motor and, by default, move it to the PI home position.

| Parameter | Default | Description |
|---|---|---|
| `steps` | | Total steps, 0 – 65535 ([Lens parameters](../lens-parameters.md)) |
| `pi` | | PI home switch step, 0 – `steps` |
| `move` | `true` | Home now. With `false`, `currentStep` stays 0 until `home()` |
| `accel` | `0` | Reserved |
| `homingSpeed` | `-1` | 200 – 2000 pps, `-1` = 1200 |

**Returns** `true` on success. `false` if the board isn't initialized, a parameter is out of range, or homing failed.

### irisInit

<!-- signature -->
```cpp
bool irisInit(int steps, bool move = true, int homingSpeed = -1);
```

Initialize the iris. It has no PI switch, so homing moves it to step 0. `homingSpeed` is 10 – 200 pps, and `-1` uses 100. Returns as `focusInit`.

### IRCInit

<!-- signature -->
```cpp
bool IRCInit();
```

Initialize the IR-cut filter. Returns `false` only if the board isn't initialized.

### readFWRevision

<!-- signature -->
```cpp
std::string readFWRevision();
```

Returns the firmware revision, e.g. `"5.3.1.0.0"` (each part one hex digit), or `""` on error.

### readBoardSN

<!-- signature -->
```cpp
std::string readBoardSN();
```

Returns the serial number, e.g. `"055-001234"`, or `""` on error.

### checkBoardCommunication

<!-- signature -->
```cpp
bool checkBoardCommunication();
```

Checks the board replies. If not, it reopens the serial port once and checks again. Returns `true` if the board replies. A failed move calls it automatically. See [Troubleshooting](../guides/troubleshooting.md#reconnect-after-a-usb-disconnect).

### close

<!-- signature -->
```cpp
void close();
```

Closes the serial port and resets all motors to not initialized. To connect again, create a new object.

### closeLogFiles

<!-- signature -->
```cpp
void closeLogFiles();
```

Stops writing the log file. Console output continues. Affects all objects.

### setLogLevel

<!-- signature -->
```cpp
static void setLogLevel(int level);
```

`0` off, `1` error, `2` warn, `3` info, `4` debug, `5` trace. Other values set info. Affects all objects.

---

## Motor

Use the members `MCR.focus`, `MCR.zoom`, `MCR.iris` and `MCR.IRC`. Don't create `Motor` objects yourself.

| Function | Focus/zoom | Iris | IRC | Description |
|---|:-:|:-:|:-:|---|
| [`home()`](#home) | ✓ | ✓ | | Go to the home position |
| [`moveAbs(step, speed)`](#moveabs) | ✓ | ✓ | | Go to a step |
| [`moveRel(steps, speed, correctForBL)`](#moverel) | ✓ | ✓ | | Move by a number of steps |
| [`state(newState)`](#state) | | | ✓ | Switch the IR filter |
| [`setMotorSpeed(speed)`](#setmotorspeed-sethomingspeed) | ✓ | ✓ | | Default move speed |
| [`setHomingSpeed(speed)`](#setmotorspeed-sethomingspeed) | ✓ | ✓ | | Homing speed |
| [`setRespectLimits(state)`](#setrespectlimits) | ✓ | | | PI limit on/off (EEPROM) |
| [`readMotorSetup()`](#readmotorsetup) | ✓ | ✓ | ✓ | Read the EEPROM setup |
| [`writeMotorSetup(...)`](#writemotorsetup) | ✓ | ✓ | ✓ | Write the EEPROM setup |

### home

<!-- signature -->
```cpp
bool home();
```

Focus and zoom seek the PI switch (backing away first if past it) and set `currentStep = PIStep`. The PI limit is switched on for the move if it was off, and restored afterwards. The iris moves to step 0. Uses `homingSpeed`. Returns `false` if the motor isn't initialized, it's the IRC, or the move failed.

### moveAbs

<!-- signature -->
```cpp
bool moveAbs(int step, int speed = 0);
```

Go to `step` (0 – 10000; keep it within 0 – `maxSteps`). Focus and zoom seek the PI first, and the iris its end stop. `speed` in pps, where `0` uses `currentSpeed`. Returns `true` if the board reported the move done. On `false` the position is unknown, so call `home()`. See [Move the motors](../guides/move-motors.md).

### moveRel

<!-- signature -->
```cpp
bool moveRel(int steps, int speed = 0, bool correctForBL = true);
```

Move by `steps` (−10000 – +10000, `0` = no move, returns `true`). With `correctForBL`, focus and zoom moves toward the PI overshoot by up to 60 steps and come back. Returns as `moveAbs`.

### state

<!-- signature -->
```cpp
int state(int newState);
```

IRC only. `1` = visible (IR-cut), `2` = clear. Returns the new state, or `0` on error. See [Switch the IR filter](../guides/ir-filter.md).

### setMotorSpeed, setHomingSpeed

<!-- signature -->
```cpp
int setMotorSpeed(int speed);
int setHomingSpeed(int speed);
```

Set `currentSpeed` or `homingSpeed` (focus/zoom 200 – 2000, iris 10 – 200 pps). They are kept in the library, not on the board. Return `0`, or `-1` if out of range or IRC.

### setRespectLimits

<!-- signature -->
```cpp
bool setRespectLimits(bool state);
```

Focus and zoom only. `true` means the board stops the motor at the PI switch, and `false` lets it travel to the hard stop. **Writes the board EEPROM.** Returns `true` if the board confirmed. See [Motor settings](../guides/motor-settings.md#pi-limit).

### readMotorSetup

<!-- signature -->
```cpp
std::tuple<bool, int, bool, bool, int, int, int, int> readMotorSetup();
```

Returns `{success, motorType, useWideFarStop, useTeleNearStop, maxSteps, minSpeed, maxSpeed, error}` from the board EEPROM. If `success` is `false`, the numbers are `-1` and the flags are `false`.

### writeMotorSetup

<!-- signature -->
```cpp
bool writeMotorSetup(bool useWideFarStop, bool useTeleNearStop, int maxSteps, int minSpeed, int maxSpeed);
```

**Writes the board EEPROM** (it stays after a power cycle). Values 1 – 65535. Returns `true` if the board confirmed. Read the setup first and only change what you need.

### Variables

Read freely. Change them only through the functions.

| Variable | Description |
|---|---|
| `initialized` | `true` after a successful init |
| `currentStep` | Current step, as tracked by the library |
| `maxSteps` | Total steps |
| `PIStep` | PI home switch step |
| `PISide` | `1` = PI at the high end, `-1` = low end |
| `currentSpeed` | Speed used by moves (pps) |
| `homingSpeed` | Speed used by `home()` (pps) |
| `respectLimits` | `true` if the board stops at the PI switch |
| `motorID` | Board motor ID: 1 focus, 2 zoom, 3 iris, 4 IRC |

---

## Constants

| Constant | Value | Meaning |
|---|---|---|
| `MCR_REVISION` | `"v.3.5.2"` | Library version |
| `MCR_FZ_MIN_SPEED`, `MCR_FZ_MAX_SPEED` | 200, 2000 | Focus/zoom speed range (pps) |
| `MCR_IRIS_MIN_SPEED`, `MCR_IRIS_MAX_SPEED` | 10, 200 | Iris speed range (pps) |
| `MCR_MAX_ABS_STEP` | 10000 | `moveAbs` range 0 – this value |
| `MCR_MAX_REL_STEPS` | 10000 | `moveRel` range ± this value |
| `MCR_MAX_COMMAND_VALUE` | 65535 | Largest step or speed value sent to the board |
| `MCR_MIN_FW_MAJOR` | 5 | Oldest supported firmware major version |
