Open the board connection first, then initialize each motor you use. A motor that isn't initialized rejects every move (the function returns `false` and logs a warning).

```cpp
TheiaMCR::MCRControl MCR("COM4");   // 1. open the board
MCR.focusInit(8390, 7959);          // 2. initialize the motors
MCR.zoomInit(3227, 3119);
MCR.irisInit(75);
MCR.IRCInit();
// ... use the motors ...
MCR.close();                        // 3. optional: the destructor also closes the port
```

**On this page:** [MCRControl](#mcrcontrol) · [focusInit](#focusinit) · [zoomInit](#zoominit) · [irisInit](#irisinit) · [IRCInit](#ircinit) · [close](#close) · [Lens parameters](#lens-parameters) · [Motor variables](#motor-variables)

---

## MCRControl

```cpp
TheiaMCR::MCRControl(const std::string& portName,
                     bool logFiles = true,
                     bool moduleDebugLevel = false,
                     bool communicationDebugLevel = false);
```

Opens the serial port and checks that an MCR board with firmware 5.x or later replies. If it doesn't, the port is closed again and `isInitialized()` returns `false`.

| Parameter | Default | Description |
|---|---|---|
| `portName` | | Serial port, e.g. `"COM4"` or `"/dev/ttyUSB0"` |
| `logFiles` | `true` | Also write the log to a file. See [Logging](Logging-and-troubleshooting#logging) |
| `moduleDebugLevel` | `false` | Log at debug level instead of info |
| `communicationDebugLevel` | `false` | Log every command and reply byte (trace level). For troubleshooting only |

The object can't be copied. It has four motor members: `focus`, `zoom`, `iris` and `IRC`.

### isInitialized

```cpp
bool isInitialized() const;
```

`true` while the port is open and the board replied when the object was created. Check it before initializing the motors.

```cpp
TheiaMCR::MCRControl MCR("COM4");
if (!MCR.isInitialized()) {
    std::cerr << "No MCR board on COM4\n";
    return 1;
}
```

---

## focusInit

```cpp
bool focusInit(int steps, int pi, bool move = true, int accel = 0, int homingSpeed = -1);
```

Sets up the focus motor (`MCR.focus`) and, by default, moves it to its home (PI) position so the step count is known.

| Parameter | Default | Description |
|---|---|---|
| `steps` | | Total steps in the full range of travel (0–65535) |
| `pi` | | Step number of the photo interrupter (PI) home switch (0–`steps`) |
| `move` | `true` | Move to the PI position now. With `false`, `currentStep` stays 0 until you call `home()` |
| `accel` | `0` | Acceleration steps. Reserved for future firmware |
| `homingSpeed` | `-1` | Homing speed in pps (200–2000). `-1` uses the default, 1200 pps |

**Returns** `true` on success. `false` if the board isn't initialized, a parameter is out of range, or the homing move failed.

```cpp
MCR.focusInit(8390, 7959);                    // TL1250, home now
MCR.focusInit(8390, 7959, false);             // don't move yet
MCR.focusInit(8390, 7959, true, 0, 800);      // home at 800 pps
```

## zoomInit

```cpp
bool zoomInit(int steps, int pi, bool move = true, int accel = 0, int homingSpeed = -1);
```

Same as [focusInit](#focusinit), for the zoom motor (`MCR.zoom`).

```cpp
MCR.zoomInit(3227, 3119);   // TL1250: PI near the high end
MCR.zoomInit(4073, 154);    // TL410: PI near step 0
```

## irisInit

```cpp
bool irisInit(int steps, bool move = true, int homingSpeed = -1);
```

Sets up the iris motor (`MCR.iris`). The iris has no PI switch. Homing drives it to its end stop and sets the position to step 0.

| Parameter | Default | Description |
|---|---|---|
| `steps` | | Total steps in the full range of travel |
| `move` | `true` | Move to step 0 now |
| `homingSpeed` | `-1` | Homing speed in pps (10–200). `-1` uses the default, 100 pps |

## IRCInit

```cpp
bool IRCInit();
```

Sets up the IR-cut filter motor (`MCR.IRC`). The IRC is a DC motor: it is switched by [`IRC.state()`](Motor-movement-functions#ircstate), not by step positions. Returns `false` only if the board isn't initialized.

---

## close

```cpp
void close();
```

Closes the serial port and resets all four motors to "not initialized". The destructor calls `close()` for you, so you only need it to release the port early. To connect again, create a new `MCRControl` object.

---

## Lens parameters

From the lens specification sheet:

| Lens | focusInit | zoomInit | irisInit |
|---|---|---|---|
| TL1250 (-N) | `focusInit(8390, 7959)` | `zoomInit(3227, 3119)` | `irisInit(75)` |
| TL410 (-R) | `focusInit(9353, 8652)` | `zoomInit(4073, 154)` | `irisInit(75)` |

The motor travels from step 0 (hard stop) through `PIStep` to `maxSteps` (hard stop). Hitting a hard stop makes the step count wrong. Call `home()` to recover.

## Motor variables

Public members of each motor (`MCR.focus`, `MCR.zoom`, `MCR.iris`, `MCR.IRC`). Read them freely. Change them only through the functions.

| Variable | Description |
|---|---|
| `initialized` | `true` after a successful `...Init()` |
| `currentStep` | Current step position, as tracked by the library |
| `maxSteps` | Total steps in the range of travel |
| `PIStep` | Step number of the PI home switch |
| `PISide` | `1` if the PI is at the high-step end, `-1` if it's at the low end |
| `currentSpeed` | Speed in pps used by moves |
| `homingSpeed` | Speed in pps used by `home()` |
| `respectLimits` | `true` if the board stops the motor at the PI switch (default) |
